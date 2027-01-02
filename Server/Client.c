// Copyright (C) 2024 Paul Johnson
// Copyright (C) 2024-2025 Maxim Nesterov

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.

// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include <Server/Client.h>

#include <ctype.h>
#include <libwebsockets.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Server/EntityAllocation.h>
#include <Server/Server.h>
#include <Server/Simulation.h>
#include <Shared/Binary.h>
#include <Shared/Component/PlayerInfo.h>
#include <Shared/Crypto.h>
#include <Shared/Entity.h>
#include <Shared/pb.h>
#include <Shared/MagicNumber.h>

double CRAFT_XP_GAINS[rr_rarity_id_max - 1] = {1, 8, 60, 750, 25000, 1000000, 100000000, 1500000000, 100000000000, 1000000000000};

static uint8_t token_in_env_list(char const *tokens,
                                 char const *token)
{
    if (tokens == NULL)
        return 0;
    const char *cursor = tokens;
    while (*cursor != 0)
    {
        while (*cursor != 0 &&
               (*cursor == '[' || *cursor == ']' ||
                *cursor == '"' || *cursor == ',' ||
                isspace((unsigned char)*cursor)))
            ++cursor;
        const char *start = cursor;
        while (*cursor != 0 && *cursor != '"' &&
               *cursor != ',' && *cursor != ']')
            ++cursor;
        size_t length = (size_t)(cursor - start);
        while (length > 0 && isspace((unsigned char)start[length - 1]))
            --length;
        if (length == strlen(token) &&
            strncmp(start, token, length) == 0)
            return 1;
        if (*cursor == 0)
            break;
        if (*cursor == '"')
        {
            ++cursor;
            continue;
        }
        ++cursor;
    }
    return 0;
}

void rr_server_client_refresh_account_authorization(
    struct rr_server_client *this)
{
    uint8_t is_guest = this->rivet_account.token[0] == 0;
    this->beta_tester =
        !is_guest &&
        token_in_env_list(getenv("BETA_TESTER_TOKENS"),
                          this->rivet_account.token);
    this->developer_account =
        !is_guest &&
        token_in_env_list(getenv("DEV_TOKENS"),
                          this->rivet_account.token);
#ifdef SANDBOX
    this->dev = 1;
#else
    this->dev = this->developer_account;
#endif
}

void rr_server_client_init(struct rr_server_client *this)
{
    memset(this, 0, sizeof *this);
    this->clientbound_encryption_key = rr_get_rand();
    this->serverbound_encryption_key = rr_get_rand();
    this->requested_verification = rr_get_rand();
    this->quick_verification = RR_SECRET8;
    this->nonce = rr_get_rand();
    this->biome = RR_GLOBAL_BIOME;
    memset(&this->dev_cheats, 0, sizeof(struct rr_server_client_dev_cheats));
    this->dev_cheats.speed_percent = 1;
    this->dev_cheats.fov_percent = 1;
}

void rr_server_client_create_flower(struct rr_server_client *this)
{
    
    if (this->player_info == NULL)
        return;
    if (this->player_info->flower_id != RR_NULL_ENTITY)
        return;
    struct rr_simulation *simulation = &this->server->simulation;
    EntityIdx p = rr_simulation_alloc_player(
        simulation, RR_BIOME_ARENA_ID(this->biome),
        this->player_info->parent_id);
    struct rr_component_physical *physical =
        rr_simulation_get_physical(simulation, p);
    struct rr_component_arena *arena =
        rr_simulation_get_arena(simulation, physical->arena);
    struct rr_maze_declaration *decl = arena->maze;
    if (decl->checkpoint_count == 0)
    {
        rr_component_physical_set_x(
            physical, arena->respawn_zone.x + 2 * decl->grid_size * rr_frand());
        rr_component_physical_set_y(
            physical, arena->respawn_zone.y + 2 * decl->grid_size * rr_frand());
    }
    else
    {
        if (this->checkpoint >= decl->checkpoint_count)
            this->checkpoint = 0;
        rr_component_physical_set_x(
            physical,
            2 * decl->grid_size *
                (decl->checkpoints[this->checkpoint].spawn_x + rr_frand()));
        rr_component_physical_set_y(
            physical,
            2 * decl->grid_size *
                (decl->checkpoints[this->checkpoint].spawn_y + rr_frand()));
    }
    struct rr_binary_encoder encoder;
    rr_binary_encoder_init(&encoder, outgoing_message);
    rr_binary_encoder_write_uint8(&encoder, 3);
    for (uint64_t i = 0; i < RR_MAX_SLOT_COUNT; i++)
    {
        struct rr_component_player_info_petal_slot *slot =
            this->player_info->slots + i;
        rr_binary_encoder_write_uint8(&encoder, slot->id);
        rr_binary_encoder_write_uint8(&encoder, slot->rarity);
    }
    for (uint64_t i = 0; i < RR_MAX_SLOT_COUNT; i++)
    {
        struct rr_component_player_info_petal_slot *slot =
            this->player_info->secondary_slots + i;
        rr_binary_encoder_write_uint8(&encoder, slot->id);
        rr_binary_encoder_write_uint8(&encoder, slot->rarity);
    }
    rr_binary_encoder_write_uint8(&encoder, 0);
    lws_write(this->server->api_client, encoder.start,
              encoder.at - encoder.start, LWS_WRITE_BINARY);
}

void rr_server_client_write_message(struct rr_server_client *this,
                                    uint8_t *data, uint64_t size)
{
    if (this->message_length++ >= 512)
    {
        this->pending_kick = 1;
        lws_callback_on_writable(this->socket_handle);
        return;
    }
    if (this->received_first_packet)
    {
        this->clientbound_encryption_key =
            rr_get_hash(this->clientbound_encryption_key);
        rr_encrypt(data, size, this->clientbound_encryption_key);
    }
    struct rr_server_client_message *message = malloc(sizeof *message);
    uint8_t *packet = malloc(LWS_PRE + size);
    memcpy(packet + LWS_PRE, data, size);
    message->next = NULL;
    message->len = size;
    message->packet = packet;
    if (this->message_root == NULL)
        this->message_root = message;
    else
        this->message_at->next = message;
    this->message_at = message;
    lws_callback_on_writable(this->socket_handle);
    // lws_write(this->socket_handle, data, size, LWS_WRITE_BINARY);
}

void rr_server_client_write_account(struct rr_server_client *client)
{
    struct proto_bug encoder;
    proto_bug_init(&encoder, outgoing_message);
    proto_bug_write_uint8(&encoder, rr_clientbound_account_result, "header");
    proto_bug_write_float64(&encoder, client->experience, "xp");
    for (uint8_t id = 1; id < rr_petal_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (client->inventory[id][rarity] == 0)
                continue;
            proto_bug_write_uint8(&encoder, id, "id");
            proto_bug_write_uint8(&encoder, rarity, "rarity");
            proto_bug_write_varuint(&encoder, client->inventory[id][rarity],
                                    "count");
        }
    proto_bug_write_uint8(&encoder, 0, "id");
    for (uint8_t id = 1; id < rr_petal_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (client->craft_fails[id][rarity] == 0)
                continue;
            proto_bug_write_uint8(&encoder, id, "id");
            proto_bug_write_uint8(&encoder, rarity, "rarity");
            proto_bug_write_varuint(&encoder, client->craft_fails[id][rarity],
                                    "count");
        }
    proto_bug_write_uint8(&encoder, 0, "id");
    for (uint8_t id = 0; id < rr_mob_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (client->mob_gallery[id][rarity] == 0)
                continue;
            proto_bug_write_uint8(&encoder, id + 1, "id");
            proto_bug_write_uint8(&encoder, rarity, "rarity");
            proto_bug_write_varuint(&encoder, client->mob_gallery[id][rarity],
                                    "count");
        }
    proto_bug_write_uint8(&encoder, 0, "id");
    rr_server_client_write_message(client, encoder.start,
                                   encoder.current - encoder.start);
}

void rr_server_client_write_account_data(struct rr_server_client *client) {
    struct proto_bug encoder;
    proto_bug_init(&encoder, outgoing_message);
    proto_bug_write_uint8(&encoder, rr_clientbound_account_data, "header");
    proto_bug_write_string(&encoder, client->rivet_account.uuid,
                           sizeof client->rivet_account.uuid, "uuid");
    proto_bug_write_string(&encoder, client->rivet_account.token,
                           sizeof client->rivet_account.token, "token");
    proto_bug_write_string(&encoder, client->rivet_account.name,
                           sizeof client->rivet_account.name, "name");
    rr_server_client_write_message(client, encoder.start,
                                   encoder.current - encoder.start);
}

void rr_server_client_craft_petal(struct rr_server_client *this,
                                  struct rr_server *server, uint8_t id,
                                  uint8_t rarity, uint32_t count)
{
    if (id >= rr_petal_id_max || rarity >= rr_rarity_id_max - 1)
        return;
    if (count < 5)
        return;
    if (this->inventory[id][rarity] < count)
        return;
    uint32_t now = count;
    uint32_t success = 0;
    uint32_t last_fails = this->craft_fails[id][rarity];
    double base = RR_CRAFT_CHANCES[rarity];
    double xp_gain = 0;
    while (now >= 5)
    {
        last_fails = this->craft_fails[id][rarity];
        if (id == rr_petal_id_basic ||
            rr_frand() < base * (++this->craft_fails[id][rarity]))
        {
            ++success;
            this->craft_fails[id][rarity] = 0;
            now -= 5;
        }
        else
            now -= 1 + rand() % 4;
        xp_gain += CRAFT_XP_GAINS[rarity];
    }
    if (success > 0)
        printf("[craft] %s: %s %s x%u\n", this->rivet_account.uuid,
               RR_RARITY_NAMES[rarity + 1], RR_PETAL_NAMES[id], success);
    this->inventory[id][rarity] -= (count - now);
    this->inventory[id][rarity + 1] += success;
    this->experience += xp_gain;
    uint32_t level = level_from_xp(this->experience);
    if (this->in_squad)
        rr_squad_get_client_slot(server, this)->level = level;
    if (this->player_info != NULL)
    {
        this->player_info->level = level;
        if (this->player_info->flower_id != RR_NULL_ENTITY)
        {
            rr_component_flower_set_level(
                rr_simulation_get_flower(&server->simulation,
                                         this->player_info->flower_id), level);
            struct rr_component_health *health =
                rr_simulation_get_health(&server->simulation,
                                         this->player_info->flower_id);
            rr_component_health_set_max_health(health,
                                               200 * pow(1.0256, level - 1));
            health->damage = health->max_health * 0.1;
        }
    }
    rr_server_client_write_to_api(this);

    struct proto_bug encoder;
    proto_bug_init(&encoder, outgoing_message);
    proto_bug_write_uint8(&encoder, rr_clientbound_craft_result, "header");
    proto_bug_write_uint8(&encoder, id, "craft id");
    proto_bug_write_uint8(&encoder, rarity, "craft rarity");
    proto_bug_write_varuint(&encoder, success, "success count");
    proto_bug_write_varuint(&encoder, count - now, "fail count");
    proto_bug_write_varuint(&encoder, this->craft_fails[id][rarity],
                            "attempts");
    proto_bug_write_varuint(&encoder, last_fails, "last attempts");
    proto_bug_write_float64(&encoder, xp_gain, "craft xp");
    rr_server_client_write_message(this, encoder.start,
                                   encoder.current - encoder.start);
}

int rr_server_client_read_from_api(struct rr_server_client *this,
                                   struct rr_binary_encoder *encoder)
{
    char previous_uuid[sizeof this->rivet_account.uuid];
    char previous_token[sizeof this->rivet_account.token];
    strncpy(previous_uuid, this->rivet_account.uuid,
            sizeof previous_uuid - 1);
    previous_uuid[sizeof previous_uuid - 1] = 0;
    strncpy(previous_token, this->rivet_account.token,
            sizeof previous_token - 1);
    previous_token[sizeof previous_token - 1] = 0;

    memset(this->inventory, 0, sizeof this->inventory);
    memset(this->craft_fails, 0, sizeof this->craft_fails);
    memset(this->mob_gallery, 0, sizeof this->mob_gallery);
    if (rr_binary_encoder_read_varuint(encoder) != this->nonce)
        return 0;
    rr_binary_encoder_read_nt_string(encoder, this->rivet_account.uuid);
    rr_binary_encoder_read_nt_string(encoder, this->rivet_account.token);
    rr_binary_encoder_read_nt_string(encoder, this->rivet_account.name);
    rr_binary_encoder_read_nt_string(encoder, this->rivet_account.id);
    if (this->rivet_account.token[0] == 0)
    {
        memset(this->rivet_account.uuid, 0,
               sizeof this->rivet_account.uuid);
        memset(this->rivet_account.token, 0,
               sizeof this->rivet_account.token);
        strcpy(this->rivet_account.name, "Guest");
    }
    if (strcmp(previous_uuid, this->rivet_account.uuid) != 0 ||
        strcmp(previous_token, this->rivet_account.token) != 0)
    {
        this->beta_dev_enabled = 0;
        this->beta_snapshot_valid = 0;
        memset(&this->dev_cheats, 0, sizeof this->dev_cheats);
        this->dev_cheats.speed_percent = 1;
        this->dev_cheats.fov_percent = 1;
    }
    rr_server_client_refresh_account_authorization(this);
    if (this->dev)
    {
        this->checkpoint = 0;
        this->experience = 0;
        for (uint32_t lvl = 2; lvl <= 200; ++lvl)
            this->experience += xp_to_reach_level(lvl);
        for (uint8_t id = 1; id < rr_petal_id_max; ++id)
            for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
                this->inventory[id][rarity] = 1000;
        for (uint8_t id = 0; id < rr_mob_id_max; ++id)
            for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
                this->mob_gallery[id][rarity] = 1;
        return 1;
    }
    this->experience = rr_binary_encoder_read_float64(encoder);
    this->checkpoint = rr_binary_encoder_read_uint8(encoder);
    if (this->checkpoint >=
        rr_simulation_get_arena(
            &this->server->simulation,
            RR_BIOME_ARENA_ID(this->biome))->maze->checkpoint_count)
        this->checkpoint = 0;
    uint8_t id = rr_binary_encoder_read_uint8(encoder);
    while (id)
    {
        uint8_t rarity = rr_binary_encoder_read_uint8(encoder);
        uint32_t count = rr_binary_encoder_read_varuint(encoder);
        if (id < rr_petal_id_max && rarity < rr_rarity_id_max)
            this->inventory[id][rarity] = count;
        id = rr_binary_encoder_read_uint8(encoder);
    }
    id = rr_binary_encoder_read_uint8(encoder);
    while (id)
    {
        uint8_t rarity = rr_binary_encoder_read_uint8(encoder);
        uint32_t count = rr_binary_encoder_read_varuint(encoder);
        if (id < rr_petal_id_max && rarity < rr_rarity_id_max)
            this->craft_fails[id][rarity] = count;
        id = rr_binary_encoder_read_uint8(encoder);
    }
    id = rr_binary_encoder_read_uint8(encoder);
    while (id)
    {
        uint8_t rarity = rr_binary_encoder_read_uint8(encoder);
        uint32_t count = rr_binary_encoder_read_varuint(encoder);
        if (id - 1 < rr_mob_id_max && rarity < rr_rarity_id_max)
            this->mob_gallery[id - 1][rarity] = count;
        id = rr_binary_encoder_read_uint8(encoder);
    }
    return 1;
}

void rr_server_client_write_to_api(struct rr_server_client *this)
{
    if (this->dev)
        return;
    struct rr_binary_encoder encoder;
    rr_binary_encoder_init(&encoder, outgoing_message);
    rr_binary_encoder_write_uint8(&encoder, 2);
    rr_binary_encoder_write_nt_string(&encoder, this->rivet_account.uuid);
    rr_binary_encoder_write_float64(&encoder, this->experience);
    rr_binary_encoder_write_uint8(&encoder, this->checkpoint);
    for (uint8_t id = 1; id < rr_petal_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (this->inventory[id][rarity] == 0)
                continue;
            rr_binary_encoder_write_uint8(&encoder, id);
            rr_binary_encoder_write_uint8(&encoder, rarity);
            rr_binary_encoder_write_varuint(&encoder,
                                            this->inventory[id][rarity]);
        }
    rr_binary_encoder_write_uint8(&encoder, 0);
    for (uint8_t id = 1; id < rr_petal_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (this->craft_fails[id][rarity] == 0)
                continue;
            rr_binary_encoder_write_uint8(&encoder, id);
            rr_binary_encoder_write_uint8(&encoder, rarity);
            rr_binary_encoder_write_varuint(&encoder,
                                            this->craft_fails[id][rarity]);
        }
    rr_binary_encoder_write_uint8(&encoder, 0);
    for (uint8_t id = 0; id < rr_mob_id_max; ++id)
        for (uint8_t rarity = 0; rarity < rr_rarity_id_max; ++rarity)
        {
            if (this->mob_gallery[id][rarity] == 0)
                continue;
            rr_binary_encoder_write_uint8(&encoder, id + 1);
            rr_binary_encoder_write_uint8(&encoder, rarity);
            rr_binary_encoder_write_varuint(&encoder,
                                            this->mob_gallery[id][rarity]);
        }
    rr_binary_encoder_write_uint8(&encoder, 0);
    lws_write(this->server->api_client, encoder.start,
              encoder.at - encoder.start, LWS_WRITE_BINARY);
}