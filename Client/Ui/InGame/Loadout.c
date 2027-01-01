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

#include <Client/Ui/Ui.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Client/Assets/RenderFunctions.h>
#include <Client/Game.h>
#include <Client/InputData.h>
#include <Client/Renderer/Renderer.h>

#include <Client/Ui/Engine.h>

#include <Shared/SimulationCommon.h>
#include <Shared/Utilities.h>
#include <Shared/pb.h>

struct loadout_button_metadata
{
    uint8_t pos;
    uint8_t prev_id;
    uint8_t prev_rarity;
    uint8_t display_id;
    uint8_t display_rarity;
    float secondary_animation;
    float lerp_cd;
    float lerp_hp;
};

static struct rr_component_player_info_petal_slot *
get_loadout_slot(struct rr_game *game, uint8_t pos)
{
    return pos < RR_MAX_SLOT_COUNT
               ? &game->player_info->slots[pos]
               : &game->player_info->secondary_slots[pos -
                                                       RR_MAX_SLOT_COUNT];
}

static void sync_loadout_cache_from_player_info(struct rr_game *game)
{
    if (!game->simulation_ready)
        return;
    for (uint8_t pos = 0; pos < RR_MAX_SLOT_COUNT * 2; ++pos)
    {
        if (game->loadout_update_pending_slots[pos])
            continue;
        struct rr_component_player_info_petal_slot *slot =
            get_loadout_slot(game, pos);
        game->cache.loadout[pos].id = slot->id;
        game->cache.loadout[pos].rarity = slot->rarity;
    }
}

static void send_petal_switch(struct rr_game *game, uint8_t pos)
{
    if (!game->simulation_ready)
        return;
    game->loadout_update_pending_slots[pos] = 0;
    game->loadout_update_pending_slots[pos + RR_MAX_SLOT_COUNT] = 0;
    struct proto_bug encoder;
    proto_bug_init(&encoder, RR_OUTGOING_PACKET);
    proto_bug_write_uint8(&encoder, game->socket.quick_verification, "qv");
    proto_bug_write_uint8(&encoder, rr_serverbound_petal_switch, "header");
    proto_bug_write_uint8(&encoder, pos + 1, "petal switch");
    proto_bug_write_uint8(&encoder, 0, "petal switch");
    rr_websocket_send(&game->socket, encoder.current - encoder.start);
}

static void send_loadout_update(struct rr_game *game)
{
    if (!game->simulation_ready)
        return;
    struct proto_bug encoder;
    proto_bug_init(&encoder, RR_OUTGOING_PACKET);
    proto_bug_write_uint8(&encoder, game->socket.quick_verification, "qv");
    proto_bug_write_uint8(&encoder, rr_serverbound_loadout_update, "header");
    proto_bug_write_uint8(&encoder, game->slots_unlocked, "loadout count");
    for (uint8_t i = 0; i < game->slots_unlocked; ++i)
    {
        proto_bug_write_uint8(&encoder, game->cache.loadout[i].id,
                              "primary id");
        proto_bug_write_uint8(&encoder, game->cache.loadout[i].rarity,
                              "primary rarity");
        proto_bug_write_uint8(
            &encoder, game->cache.loadout[i + RR_MAX_SLOT_COUNT].id,
            "secondary id");
        proto_bug_write_uint8(
            &encoder, game->cache.loadout[i + RR_MAX_SLOT_COUNT].rarity,
            "secondary rarity");
    }
    rr_websocket_send(&game->socket, encoder.current - encoder.start);
}

static uint8_t loadout_animation_uses_position(
    struct rr_game_loadout_animation const *animation, uint8_t pos)
{
    return (animation->source_pos == pos || animation->target_pos == pos);
}

static void queue_loadout_animation(
    struct rr_game *game, uint8_t source_pos, uint8_t target_pos,
    struct rr_id_rarity_pair source_petal,
    struct rr_id_rarity_pair target_petal, float source_x, float source_y,
    float source_scale)
{
    uint8_t slot_count = RR_MAX_SLOT_COUNT * 2;
    uint8_t target_is_inventory = target_pos == slot_count;
    if ((!target_is_inventory &&
         (game->loadout_target_width[target_pos] <= 0 ||
          game->loadout_target_height[target_pos] <= 0)) ||
        (source_pos < slot_count &&
         (game->loadout_target_width[source_pos] <= 0 ||
          game->loadout_target_height[source_pos] <= 0)))
        return;
    struct rr_game_loadout_animation *animation = NULL;
    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
        if (!game->loadout_animations[i].active)
        {
            animation = &game->loadout_animations[i];
            break;
        }
    if (animation == NULL)
        return;

    animation->active = 1;
    animation->started = 1;
    animation->source_pos = source_pos;
    animation->target_pos = target_pos;
    animation->has_source_petal = source_petal.id != 0;
    animation->has_target_petal = target_petal.id != 0;
    animation->source_petal = source_petal;
    animation->target_petal = target_petal;
    animation->source_x = source_x;
    animation->source_y = source_y;
    if (target_is_inventory)
    {
        animation->target_x =
            game->inventory_abs_x[source_petal.id][source_petal.rarity];
        animation->target_y =
            game->inventory_abs_y[source_petal.id][source_petal.rarity];
    }
    else
    {
        animation->target_x = game->loadout_target_abs_x[target_pos];
        animation->target_y = game->loadout_target_abs_y[target_pos];
    }
    animation->source_scale = source_scale;
    animation->target_scale =
        target_is_inventory ? 50.0f / 60.0f
                            : game->loadout_target_width[target_pos] / 60.0f;
    animation->elapsed = 0;
    animation->order = game->loadout_animation_order++;

    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
    {
        struct rr_game_loadout_animation const *other =
            &game->loadout_animations[i];
        if (other == animation || !other->active)
            continue;
        if ((source_pos < slot_count &&
             loadout_animation_uses_position(other, source_pos)) ||
            loadout_animation_uses_position(other, target_pos))
        {
            animation->started = 0;
            break;
        }
    }
}

void rr_ui_tick_loadout_animations(struct rr_game *game, float delta)
{
    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
    {
        struct rr_game_loadout_animation *animation =
            &game->loadout_animations[i];
        if (!animation->active || !animation->started)
            continue;
        animation->elapsed += delta;
        if (animation->elapsed >= RR_LOADOUT_DRAG_RETURN_DURATION)
            animation->active = 0;
    }

    uint8_t slot_count = RR_MAX_SLOT_COUNT * 2;
    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
    {
        struct rr_game_loadout_animation *animation =
            &game->loadout_animations[i];
        if (!animation->active || animation->started)
            continue;
        uint8_t blocked = 0;
        for (uint16_t j = 0; j < RR_LOADOUT_ANIMATION_COUNT; ++j)
        {
            struct rr_game_loadout_animation const *other =
                &game->loadout_animations[j];
            if (other == animation || !other->active)
                continue;
            if ((other->started || other->order < animation->order) &&
                ((animation->source_pos < slot_count &&
                  loadout_animation_uses_position(
                      other, animation->source_pos)) ||
                 loadout_animation_uses_position(other,
                                                 animation->target_pos)))
            {
                blocked = 1;
                break;
            }
        }
        if (!blocked)
        {
            animation->started = 1;
            animation->elapsed = 0;
        }
    }
}

void rr_ui_release_inventory_drag_reservation(struct rr_game *game)
{
    if (!game->loadout_drag_inventory_reserved)
        return;
    struct rr_id_rarity_pair petal = game->loadout_drag_petal;
    if (petal.id != 0 && game->loadout_counts[petal.id][petal.rarity] > 0)
        --game->loadout_counts[petal.id][petal.rarity];
    game->loadout_drag_inventory_reserved = 0;
}

void rr_ui_animate_petal_switch(struct rr_game *game, uint8_t source_pos)
{
    if (source_pos >= RR_MAX_SLOT_COUNT * 2 ||
        source_pos % RR_MAX_SLOT_COUNT >= game->slots_unlocked)
        return;
    uint8_t mouse_drag =
        game->loadout_drag_active && game->loadout_drag_source == 1 &&
        game->loadout_drag_pos == source_pos;
    if (game->loadout_drag_active && !mouse_drag)
        return;
    uint8_t target_pos =
        source_pos < RR_MAX_SLOT_COUNT ? source_pos + RR_MAX_SLOT_COUNT
                                       : source_pos - RR_MAX_SLOT_COUNT;
    sync_loadout_cache_from_player_info(game);
    struct rr_id_rarity_pair source_petal =
        mouse_drag && game->loadout_drag_has_petal
            ? game->loadout_drag_petal
            : game->cache.loadout[source_pos];
    struct rr_id_rarity_pair target_petal = game->cache.loadout[target_pos];
    if (mouse_drag)
        send_petal_switch(game, source_pos % RR_MAX_SLOT_COUNT);
    if (source_petal.id || target_petal.id)
    {
        game->cache.loadout[source_pos] = target_petal;
        game->cache.loadout[target_pos] = source_petal;
        game->loadout_update_pending_slots[source_pos] = 1;
        game->loadout_update_pending_slots[target_pos] = 1;
        queue_loadout_animation(
            game, source_pos, target_pos, source_petal, target_petal,
            game->loadout_target_abs_x[source_pos],
            game->loadout_target_abs_y[source_pos],
            game->loadout_target_width[source_pos] / 60.0f);
    }
    if (mouse_drag)
    {
        game->loadout_drag_active = 0;
        game->loadout_drag_canceling = 0;
        game->loadout_drag_equipping = 0;
        game->loadout_drag_click_swapping = 0;
        game->loadout_drag_swap_active = 0;
        game->loadout_drag_source_element = NULL;
    }
}

uint8_t rr_ui_equip_inventory_petal(struct rr_game *game, uint8_t id,
                                    uint8_t rarity)
{
    sync_loadout_cache_from_player_info(game);
    for (uint8_t pos = 0; pos < RR_MAX_SLOT_COUNT * 2; ++pos)
    {
        if (pos % RR_MAX_SLOT_COUNT >= game->slots_unlocked)
            continue;
        if (game->cache.loadout[pos].id != 0)
            continue;
        game->cache.loadout[pos].id = id;
        game->cache.loadout[pos].rarity = rarity;
        if (game->loadout_drag_inventory_reserved)
            game->loadout_drag_inventory_reserved = 0;
        else
            ++game->loadout_counts[id][rarity];
        game->loadout_update_pending_slots[pos] = 1;
        send_loadout_update(game);
        if (game->loadout_target_width[pos] > 0 &&
            game->loadout_target_height[pos] > 0 &&
            game->loadout_drag_source_element != NULL)
        {
            queue_loadout_animation(
                game, RR_MAX_SLOT_COUNT * 2, pos,
                (struct rr_id_rarity_pair){id, rarity},
                (struct rr_id_rarity_pair){0, 0},
                game->loadout_drag_return_x,
                game->loadout_drag_return_y, 1.25f);
        }
        game->loadout_drag_active = 0;
        game->loadout_drag_canceling = 0;
        game->loadout_drag_equipping = 0;
        game->loadout_drag_swap_active = 0;
        game->loadout_drag_source_element = NULL;
        return 1;
    }
    rr_ui_release_inventory_drag_reservation(game);
    return 0;
}

void rr_ui_apply_loadout_drag(struct rr_game *game, uint8_t target_pos)
{
    if (!game->loadout_drag_active ||
        target_pos >= RR_MAX_SLOT_COUNT * 2 ||
        target_pos % RR_MAX_SLOT_COUNT >= game->slots_unlocked)
        return;
    game->loadout_drag_click_swapping = 0;
    game->loadout_drag_swap_active = 0;
    if (game->loadout_drag_source == 1 &&
        game->loadout_drag_pos == target_pos &&
        game->loadout_drag_hold_time < RR_LOADOUT_DRAG_HOLD_THRESHOLD)
    {
        rr_ui_animate_petal_switch(game, game->loadout_drag_pos);
        return;
    }
    if (game->loadout_drag_source == 1 &&
        game->loadout_drag_pos == target_pos)
    {
        if (game->loadout_target_width[target_pos] > 0 &&
            game->loadout_target_height[target_pos] > 0)
        {
            game->loadout_drag_canceling = 1;
            game->loadout_drag_equipping = 1;
            game->loadout_drag_animation = 1;
            game->loadout_drag_return_start_x = game->loadout_drag_x;
            game->loadout_drag_return_start_y = game->loadout_drag_y;
            game->loadout_drag_return_x =
                game->loadout_target_abs_x[target_pos];
            game->loadout_drag_return_y =
                game->loadout_target_abs_y[target_pos];
            game->loadout_drag_return_elapsed = 0;
        }
        else
        {
            game->loadout_drag_active = 0;
            game->loadout_drag_source_element = NULL;
        }
        return;
    }
    if (!game->loadout_drag_has_petal)
    {
        rr_ui_release_inventory_drag_reservation(game);
        game->loadout_drag_active = 0;
        game->loadout_drag_equipping = 0;
        game->loadout_drag_source_element = NULL;
        return;
    }

    sync_loadout_cache_from_player_info(game);
    uint8_t source_pos = game->loadout_drag_pos;
    if (game->loadout_drag_source == 0)
    {
        struct rr_id_rarity_pair displaced_petal =
            game->cache.loadout[target_pos];
        if (displaced_petal.id != 0 &&
            game->loadout_counts[displaced_petal.id]
                                [displaced_petal.rarity] > 0)
            --game->loadout_counts[displaced_petal.id]
                                  [displaced_petal.rarity];
        game->cache.loadout[target_pos] = game->loadout_drag_petal;
        if (displaced_petal.id != 0 &&
            game->loadout_target_width[target_pos] > 0 &&
            game->loadout_target_height[target_pos] > 0)
            queue_loadout_animation(
                game, target_pos, RR_MAX_SLOT_COUNT * 2,
                displaced_petal, (struct rr_id_rarity_pair){0, 0},
                game->loadout_target_abs_x[target_pos],
                game->loadout_target_abs_y[target_pos],
                game->loadout_target_width[target_pos] / 60.0f);
        if (game->loadout_drag_inventory_reserved)
            game->loadout_drag_inventory_reserved = 0;
        else
            ++game->loadout_counts[game->loadout_drag_petal.id]
                                  [game->loadout_drag_petal.rarity];
    }
    else
    {
        struct rr_id_rarity_pair dragged_petal =
            game->cache.loadout[game->loadout_drag_pos];
        struct rr_id_rarity_pair displaced_petal =
            game->cache.loadout[target_pos];
        game->cache.loadout[game->loadout_drag_pos] = displaced_petal;
        game->cache.loadout[target_pos] = dragged_petal;
        game->loadout_update_pending_slots[game->loadout_drag_pos] = 1;
        if (displaced_petal.id != 0 &&
            game->loadout_target_width[source_pos] > 0 &&
            game->loadout_target_height[source_pos] > 0 &&
            game->loadout_target_width[target_pos] > 0 &&
            game->loadout_target_height[target_pos] > 0)
        {
            game->loadout_drag_swap_active = 1;
            game->loadout_drag_swap_petal = displaced_petal;
            game->loadout_drag_swap_start_x =
                game->loadout_target_abs_x[target_pos];
            game->loadout_drag_swap_start_y =
                game->loadout_target_abs_y[target_pos];
            game->loadout_drag_swap_return_x =
                game->loadout_target_abs_x[source_pos];
            game->loadout_drag_swap_return_y =
                game->loadout_target_abs_y[source_pos];
        }
    }
    game->loadout_update_pending_slots[target_pos] = 1;
    send_loadout_update(game);
    if (game->loadout_target_width[target_pos] > 0 &&
        game->loadout_target_height[target_pos] > 0)
    {
        game->loadout_drag_pos = target_pos;
        game->loadout_drag_canceling = 1;
        game->loadout_drag_equipping = 1;
        game->loadout_drag_animation = 1;
        game->loadout_drag_return_start_x = game->loadout_drag_x;
        game->loadout_drag_return_start_y = game->loadout_drag_y;
        game->loadout_drag_return_x = game->loadout_target_abs_x[target_pos];
        game->loadout_drag_return_y = game->loadout_target_abs_y[target_pos];
        game->loadout_drag_return_elapsed = 0;
        return;
    }
    game->loadout_drag_active = 0;
    game->loadout_drag_equipping = 0;
    game->loadout_drag_swap_active = 0;
    game->loadout_drag_source_element = NULL;
}

void rr_ui_return_loadout_drag_to_inventory(struct rr_game *game)
{
    if (!game->loadout_drag_active)
        return;
    game->loadout_drag_click_swapping = 0;
    game->loadout_drag_swap_active = 0;
    if (!game->loadout_drag_has_petal)
    {
        rr_ui_release_inventory_drag_reservation(game);
        game->loadout_drag_active = 0;
        game->loadout_drag_source_element = NULL;
        return;
    }
    if (game->loadout_drag_source == 1)
    {
        sync_loadout_cache_from_player_info(game);
        struct rr_id_rarity_pair *slot =
            &game->cache.loadout[game->loadout_drag_pos];
        if (slot->id == game->loadout_drag_petal.id &&
            slot->rarity == game->loadout_drag_petal.rarity)
        {
            slot->id = 0;
            slot->rarity = 0;
            game->loadout_update_pending_slots[game->loadout_drag_pos] = 1;
            send_loadout_update(game);
        }
        if (game->inventory_toggle_position_valid)
        {
            game->loadout_drag_return_x = game->inventory_toggle_abs_x;
            game->loadout_drag_return_y = game->inventory_toggle_abs_y;
        }
    }
    game->loadout_drag_canceling = 1;
    game->loadout_drag_equipping = 0;
    game->loadout_drag_animation = 1;
    game->loadout_drag_return_start_x = game->loadout_drag_x;
    game->loadout_drag_return_start_y = game->loadout_drag_y;
    game->loadout_drag_return_elapsed = 0;
}

static void loadout_button_on_event(struct rr_ui_element *this,
                                    struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    if ((game->input_data->mouse_buttons_up_this_tick & 1) &&
        game->pressed == this)
    {
        game->cache.loadout[data->pos].id = 0;
        game->cache.loadout[data->pos].rarity = 0;
    }
    if (game->cache.loadout[data->pos].id != 0)
    {
        rr_ui_set_tooltip_metadata(
            game->petal_tooltips[data->prev_id][data->prev_rarity], 0,
            data->pos % RR_MAX_SLOT_COUNT);
        rr_ui_render_tooltip_above(
            this, game->petal_tooltips[data->prev_id][data->prev_rarity], game);
        game->cursor = rr_game_cursor_pointer;
    }
}

static void petal_switch_button_event(struct rr_ui_element *this,
                                      struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    struct rr_component_player_info_petal_slot *slot =
        get_loadout_slot(game, data->pos);
    struct rr_component_player_info_petal_slot *paired_slot =
        data->pos < RR_MAX_SLOT_COUNT
            ? &game->player_info->secondary_slots[data->pos]
            : &game->player_info->slots[data->pos - RR_MAX_SLOT_COUNT];
    uint8_t visible_id = game->loadout_update_pending_slots[data->pos]
                             ? game->cache.loadout[data->pos].id
                             : slot->id;
    if ((game->input_data->mouse_buttons_down_this_tick & 1) &&
        game->pressed == this && game->simulation_ready &&
        !game->loadout_drag_active &&
        (visible_id != 0 || paired_slot->id != 0))
    {
        game->loadout_drag_active = 1;
        game->loadout_drag_source = 1;
        game->loadout_drag_pos = data->pos;
        game->loadout_drag_has_petal = visible_id != 0;
        game->loadout_drag_petal =
            game->loadout_update_pending_slots[data->pos]
                ? game->cache.loadout[data->pos]
                : (struct rr_id_rarity_pair){slot->id, slot->rarity};
        game->loadout_drag_source_element = this;
        game->loadout_drag_source_pos = data->pos;
        game->loadout_drag_hold_time = 0;
        game->loadout_drag_rotation = 0;
        game->loadout_drag_animation = 0.8f;
        game->loadout_drag_x = game->input_data->mouse_x;
        game->loadout_drag_y = game->input_data->mouse_y;
        game->loadout_drag_return_x = this->abs_x;
        game->loadout_drag_return_y = this->abs_y;
        game->loadout_drag_canceling = 0;
        game->loadout_drag_equipping = 0;
        game->loadout_drag_click_swapping = 0;
        game->loadout_drag_swap_active = 0;
    }
    struct rr_component_player_info_petal_slot *slot1 =
        &game->player_info->slots[data->pos % RR_MAX_SLOT_COUNT];
    struct rr_component_player_info_petal_slot *slot2 =
        &game->player_info->secondary_slots[data->pos % RR_MAX_SLOT_COUNT];
    if (!game->loadout_drag_active && slot->id != 0)
    {
        rr_ui_set_tooltip_metadata(
            game->petal_tooltips[slot->id][slot->rarity], 0,
            data->pos % RR_MAX_SLOT_COUNT);
        rr_ui_render_tooltip_above(this,
            game->petal_tooltips[slot->id][slot->rarity], game);
    }
    if (slot1->id != 0 || slot2->id != 0)
        game->cursor = rr_game_cursor_pointer;
}

static uint8_t
title_screen_loadout_button_should_show(struct rr_ui_element *this,
                                        struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    return !game->simulation_ready &&
           data->pos % RR_MAX_SLOT_COUNT < game->slots_unlocked;
}

static void title_screen_loadout_button_animate(struct rr_ui_element *this,
                                                struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    if (this->completely_hidden)
        return;
    struct rr_renderer *renderer = game->renderer;
    this->width = this->abs_width * (1 - this->animation);
    this->height = this->abs_height * (1 - this->animation);
    rr_renderer_scale(game->renderer, (1 - this->animation));
    rr_renderer_scale(renderer, renderer->scale * this->width / 60);
    rr_renderer_draw_background(renderer, rr_rarity_id_max + 1, 1);
    game->loadout_target_abs_x[data->pos] = this->abs_x;
    game->loadout_target_abs_y[data->pos] = this->abs_y;
    game->loadout_target_width[data->pos] = this->width;
    game->loadout_target_height[data->pos] = this->height;
    uint8_t id = game->cache.loadout[data->pos].id;
    uint8_t rarity = game->cache.loadout[data->pos].rarity;
    game->loadout_update_pending_slots[data->pos] = 0;
    if (game->loadout_drag_active &&
        game->loadout_drag_source == 1 &&
        game->loadout_drag_pos == data->pos)
        id = 0;
    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
        if (game->loadout_animations[i].active &&
            loadout_animation_uses_position(
                &game->loadout_animations[i], data->pos))
            id = 0;
    data->display_id = id;
    data->display_rarity = rarity;
    data->secondary_animation = 0;
    if (id != 0)
    {
        data->prev_id = id;
        data->prev_rarity = rarity;
    }
}

static void title_screen_loadout_button_on_event(struct rr_ui_element *this,
                                                 struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    struct rr_id_rarity_pair petal = game->cache.loadout[data->pos];
    if (!game->simulation_ready &&
        (game->input_data->mouse_buttons_down_this_tick & 1) &&
        game->pressed == this && !game->loadout_drag_active &&
        petal.id != 0)
    {
        game->loadout_drag_active = 1;
        game->loadout_drag_source = 1;
        game->loadout_drag_pos = data->pos;
        game->loadout_drag_has_petal = 1;
        game->loadout_drag_petal = petal;
        game->loadout_drag_source_element = this;
        game->loadout_drag_source_pos = data->pos;
        game->loadout_drag_hold_time = 0;
        game->loadout_drag_rotation = 0;
        game->loadout_drag_animation = 0.8f;
        game->loadout_drag_x = game->input_data->mouse_x;
        game->loadout_drag_y = game->input_data->mouse_y;
        game->loadout_drag_return_x = this->abs_x;
        game->loadout_drag_return_y = this->abs_y;
        game->loadout_drag_canceling = 0;
        game->loadout_drag_equipping = 0;
        game->loadout_drag_click_swapping = 0;
        game->loadout_drag_swap_active = 0;
    }
    if (petal.id != 0)
    {
        rr_ui_set_tooltip_metadata(
            game->petal_tooltips[petal.id][petal.rarity], 0,
            data->pos % RR_MAX_SLOT_COUNT);
        rr_ui_render_tooltip_above(this,
                                   game->petal_tooltips[petal.id][petal.rarity],
                                   game);
        game->cursor = rr_game_cursor_pointer;
    }
}

static uint8_t loadout_button_should_show(struct rr_ui_element *this,
                                          struct rr_game *game)
{
    if (!game->simulation_ready)
        return 0;
    struct rr_component_player_info *player_info = game->player_info;
    struct loadout_button_metadata *data = this->data;
    return player_info->slot_count > data->pos % RR_MAX_SLOT_COUNT;
}

static uint8_t secondary_loadout_should_show(struct rr_ui_element *this,
                                             struct rr_game *game)
{
    return this->elements.start[0]->should_show(this->elements.start[0], game);
}

static void loadout_button_animate(struct rr_ui_element *this,
                                   struct rr_game *game)
{
    if (this->completely_hidden)
        return;
    struct rr_component_player_info *player_info = game->player_info;
    struct loadout_button_metadata *data = this->data;
    struct rr_renderer *renderer = game->renderer;
    this->width = this->abs_width * (1 - this->animation);
    this->height = this->abs_height * (1 - this->animation);
    rr_renderer_scale(game->renderer, (1 - this->animation));
    rr_renderer_scale(renderer, renderer->scale * this->width / 60);
    rr_renderer_draw_background(renderer, rr_rarity_id_max + 1, 1);
    game->loadout_target_abs_x[data->pos] = this->abs_x;
    game->loadout_target_abs_y[data->pos] = this->abs_y;
    game->loadout_target_width[data->pos] = this->width;
    game->loadout_target_height[data->pos] = this->height;
    struct rr_component_player_info_petal_slot *slot =
        get_loadout_slot(game, data->pos);
    uint8_t id = slot->id;
    uint8_t rarity = slot->rarity;
    if (game->loadout_update_pending_slots[data->pos])
    {
        if (slot->id == game->cache.loadout[data->pos].id &&
            slot->rarity == game->cache.loadout[data->pos].rarity)
            game->loadout_update_pending_slots[data->pos] = 0;
        else
        {
            id = game->cache.loadout[data->pos].id;
            rarity = game->cache.loadout[data->pos].rarity;
        }
    }
    if (game->loadout_drag_active &&
        game->loadout_drag_source == 1 &&
        game->loadout_drag_has_petal &&
        game->loadout_drag_pos == data->pos)
        id = 0;
    for (uint16_t i = 0; i < RR_LOADOUT_ANIMATION_COUNT; ++i)
        if (game->loadout_animations[i].active &&
            loadout_animation_uses_position(
                &game->loadout_animations[i], data->pos))
            id = 0;
    data->display_id = id;
    data->display_rarity = rarity;
    if (game->loadout_drag_equipping &&
        game->loadout_drag_source == 1 &&
        game->loadout_drag_source_pos == data->pos &&
        game->loadout_drag_source_pos != game->loadout_drag_pos)
        data->display_id = 0;
    if (game->loadout_drag_equipping &&
        game->loadout_drag_pos == data->pos)
        data->display_id = 0;
    if (id != 0 && id == slot->id && rarity == slot->rarity)
    {
        data->prev_id = id;
        data->prev_rarity = rarity;
        float cd =
            (game->flower_dead ? 0 : slot->client_cooldown) * (1.0f / 255);
        data->lerp_cd = rr_lerp(data->lerp_cd, cd, 12 * game->lerp_delta);
        float hp =
            (game->flower_dead ? 255 : slot->client_health) * (1.0f / 255);
        data->lerp_hp = rr_lerp(data->lerp_hp, hp, 12 * game->lerp_delta);
    }
    else
    {
        data->lerp_cd = 0;
        data->lerp_hp = 1;
    }
}

static void title_screen_loadout_button_on_render(struct rr_ui_element *this,
                                                  struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    struct rr_renderer *renderer = game->renderer;
    if (data->display_id != 0)
    {
        rr_renderer_draw_background(renderer, data->display_rarity, 1);
        rr_renderer_draw_petal_with_name(renderer, data->display_id,
                                         data->display_rarity);
    }
}

static void loadout_button_on_render(struct rr_ui_element *this,
                                     struct rr_game *game)
{
    struct loadout_button_metadata *data = this->data;
    struct rr_renderer *renderer = game->renderer;
    float pct = data->lerp_cd * data->lerp_cd * (3 - 2 * data->lerp_cd);
    if (data->display_id != 0)
        rr_renderer_draw_background(renderer, data->display_rarity, 1);
    if (data->pos < RR_MAX_SLOT_COUNT && data->display_id != 0)
    {
        rr_renderer_set_fill(renderer, 0x40000000);
        rr_renderer_begin_path(renderer);
        rr_renderer_move_to(renderer, 0, 0);
        rr_renderer_partial_arc(renderer, 0, 0, 90, -M_PI / 2 - pct * M_PI * 10,
                                -M_PI / 2 - pct * M_PI * 8, 0);
        rr_renderer_fill(renderer);
        rr_renderer_fill_rect(renderer, -30.0f, -30.0f, 60.0f,
                              60.0f * (1 - data->lerp_hp));
    }
    if (data->display_id != 0)
        rr_renderer_draw_petal_with_name(renderer, data->display_id,
                                         data->display_rarity);
}

struct rr_ui_element *rr_ui_title_screen_loadout_button_init(uint8_t pos)
{
    struct rr_ui_element *this = rr_ui_element_init();
    struct loadout_button_metadata *data = malloc(sizeof *data);
    data->pos = pos;
    data->prev_id = 0;
    data->prev_rarity = 0;
    data->display_id = 0;
    data->display_rarity = 0;
    data->secondary_animation = 1;
    this->data = data;
    this->abs_width = this->width = pos < RR_MAX_SLOT_COUNT ? 60 : 50;
    this->abs_height = this->height = pos < RR_MAX_SLOT_COUNT ? 60 : 50;
    this->on_render = title_screen_loadout_button_on_render;
    this->animate = title_screen_loadout_button_animate;
    this->should_show = title_screen_loadout_button_should_show;
    this->on_event = title_screen_loadout_button_on_event;
    return this;
}

struct rr_ui_element *rr_ui_title_screen_secondary_loadout_button_init(
    uint8_t pos)
{
    struct rr_ui_element *this =
        rr_ui_title_screen_loadout_button_init(pos + RR_MAX_SLOT_COUNT);
    char *text = pos == 0   ? "[1]"
                 : pos == 1 ? "[2]"
                 : pos == 2 ? "[3]"
                 : pos == 3 ? "[4]"
                 : pos == 4 ? "[5]"
                 : pos == 5 ? "[6]"
                 : pos == 6 ? "[7]"
                 : pos == 7 ? "[8]"
                 : pos == 8 ? "[9]"
                 : pos == 9 ? "[0]"
                 : pos == 10 ? "[-]" : "[=]";
    struct rr_ui_element *c =
        rr_ui_v_container_init(rr_ui_container_init(), 0, 10, this,
                               rr_ui_text_init(text, 14, 0xffffffff), NULL);
    c->should_show = secondary_loadout_should_show;
    return c;
}

struct rr_ui_element *rr_ui_loadout_button_init(uint8_t pos)
{
    struct rr_ui_element *this = rr_ui_element_init();
    struct loadout_button_metadata *data = malloc(sizeof *data);
    data->pos = pos;
    data->prev_id = 0;
    data->prev_rarity = 0;
    data->display_id = 0;
    data->display_rarity = 0;
    data->secondary_animation = 1;
    data->lerp_cd = 0;
    data->lerp_hp = 255;
    this->data = data;
    this->abs_width = this->width = pos < RR_MAX_SLOT_COUNT ? 60 : 50;
    this->abs_height = this->height = pos < RR_MAX_SLOT_COUNT ? 60 : 50;
    this->on_render = loadout_button_on_render;
    this->animate = loadout_button_animate;
    this->should_show = loadout_button_should_show;
    this->on_event = petal_switch_button_event;
    return this;
}

struct rr_ui_element *rr_ui_secondary_loadout_button_init(uint8_t pos)
{
    struct rr_ui_element *this =
        rr_ui_loadout_button_init(pos + RR_MAX_SLOT_COUNT);
    char *text = pos == 0   ? "[1]"
                 : pos == 1 ? "[2]"
                 : pos == 2 ? "[3]"
                 : pos == 3 ? "[4]"
                 : pos == 4 ? "[5]"
                 : pos == 5 ? "[6]"
                 : pos == 6 ? "[7]"
                 : pos == 7 ? "[8]"
                 : pos == 8 ? "[9]"
                 : pos == 9 ? "[0]"
                 : pos == 10 ? "[-]" : "[=]";
    struct rr_ui_element *c =
        rr_ui_v_container_init(rr_ui_container_init(), 0, 10, this,
                               rr_ui_text_init(text, 14, 0xffffffff), NULL);
    c->should_show = secondary_loadout_should_show;
    return c;
}