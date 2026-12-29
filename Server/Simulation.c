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

#include <Server/Simulation.h>

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <Server/Client.h>
#include <Server/EntityAllocation.h>
#include <Server/EntityDetection.h>
#include <Server/MobAi/Ai.h>
#include <Server/SpatialHash.h>
#include <Server/System/System.h>
#include <Server/Waves.h>
#include <Shared/Bitset.h>
#include <Shared/Crypto.h>
#include <Shared/Utilities.h>
#include <Shared/pb.h>

static void set_respawn_zone(struct rr_component_arena *arena, uint32_t x,
                             uint32_t y)
{
    float dim = arena->maze->grid_size;
    arena->respawn_zone.x = 2 * x * dim;
    arena->respawn_zone.y = 2 * y * dim;
}

#define SPAWN_ZONE_X 1
#define SPAWN_ZONE_Y 1

static void set_special_zone(uint8_t biome, uint8_t (*fun)(), uint32_t x,
                             uint32_t y, uint32_t w, uint32_t h)
{
    x *= 2;
    y *= 2;
    w *= 2;
    h *= 2;
    uint32_t dim = RR_MAZES[biome].maze_dim;
    for (uint32_t Y = 0; Y < h; ++Y)
        for (uint32_t X = 0; X < w; ++X)
            RR_MAZES[biome].maze[(Y + y) * dim + (X + x)].spawn_function = fun;
}

#define ALL_MOBS 255
#define DIFFICULT_MOBS 254

uint8_t fern_tree_zone()
{
    return rr_frand() > 0.2 ? rr_mob_id_fern :
                            rr_frand() > 0.5 ? rr_mob_id_tree : ALL_MOBS;
}
uint8_t pter_meteor_zone()
{
    return rr_frand() > 0.02 ? rr_mob_id_pteranodon : rr_mob_id_meteor;
}
uint8_t ornith_pachy_zone()
{
    return rr_frand() > 0.5 ? rr_mob_id_ornithomimus : rr_mob_id_pachycephalosaurus;
}
uint8_t trice_dako_zone()
{
    return rr_frand() > 0.2 ? rr_mob_id_dakotaraptor : rr_mob_id_triceratops;
}

uint8_t old_trex_anky_zone()
{
    return rr_frand() > 0.2 ? rr_mob_id_ankylosaurus : rr_mob_id_trex;
}
uint8_t edmo_zone() { return rr_mob_id_edmontosaurus; }
// ~x6 tree chance
uint8_t tree_zone()
{
    return rr_frand() > 0.00325 ? DIFFICULT_MOBS : rr_mob_id_tree;
}
uint8_t pter_zone()
{
    return rr_frand() > 0.2 ? rr_mob_id_pteranodon : ALL_MOBS;
}
uint8_t trex_pecti_zone()
{
    return rr_frand() > 0.4 ? rr_mob_id_trex : rr_mob_id_pectinodon;
}
uint8_t quetz_pecti_zone()
{
    return rr_frand() > 0.3 ? rr_mob_id_quetzalcoatlus : rr_mob_id_pectinodon;
}
uint8_t fern_pachy_zone()
{
    return rr_frand() > 0.3 ? rr_mob_id_pachycephalosaurus : rr_mob_id_fern;
}
uint8_t anky_zone()
{
    return rr_frand() > 0.5 ? DIFFICULT_MOBS : rr_mob_id_ankylosaurus;
}
uint8_t pter_edmo_zone()
{
    float seed = rr_frand();
    return seed > 0.7 ? rr_mob_id_edmontosaurus : seed > 0.4 ? rr_mob_id_pteranodon : ALL_MOBS;
}
uint8_t pachy_orni_zone()
{
    return rr_frand() > 0.4 ? rr_mob_id_pachycephalosaurus : rr_mob_id_ornithomimus;
}
uint8_t dako_orni_zone()
{
    return rr_frand() > 0.4 ? rr_mob_id_dakotaraptor : rr_mob_id_ornithomimus;
}
uint8_t pter_bee_zone()
{
    return rr_frand() > 0.4 ? rr_mob_id_pteranodon : rr_mob_id_honeybee;
}
// x15 tree chance
uint8_t pachy_rex_tree_zone() {
    float seed = rr_frand();
    return seed > 
    0.4 ? rr_mob_id_pachycephalosaurus : seed > 0.0078 ? rr_mob_id_trex : rr_mob_id_tree;
}
uint8_t pter_fern_pecti() {
    float seed = rr_frand();
    return seed > 0.3 ? rr_mob_id_pteranodon : seed > 0.15 ? rr_mob_id_pectinodon : rr_mob_id_fern;
}
uint8_t trex_dako_pter_zone() { 
    return rr_frand() > 0.6 ? rr_mob_id_trex : rr_frand() > 0.5 ? rr_mob_id_dakotaraptor : rr_mob_id_pteranodon; 
}
uint8_t dako_quetz_zone() {
    return rr_frand() > 0.3 ? rr_mob_id_dakotaraptor : rr_mob_id_quetzalcoatlus;
}
uint8_t trice_quetz_fern() {
    return rr_frand() > 0.6 ? rr_mob_id_triceratops : rr_frand() > 0.1 ? rr_mob_id_quetzalcoatlus : rr_mob_id_fern;
}
uint8_t meteor_pter_anky() {
    return rr_frand() > 0.8 ? rr_mob_id_ankylosaurus: rr_frand() > 0.05 ? rr_mob_id_pteranodon : rr_mob_id_meteor;
}
uint8_t edmo_pecti_orni_zone(){
    return rr_frand() > 0.5 ? rr_mob_id_edmontosaurus : rr_frand() > 0.3 ? rr_mob_id_pectinodon : rr_mob_id_ornithomimus;
}
uint8_t trex_trice_zone() {
    return rr_frand() > 0.7 ? rr_mob_id_trex : rr_frand() > 0.5 ? rr_mob_id_triceratops : ALL_MOBS;
}
uint8_t dako_spider_pecti_zone() { 
    return rr_frand() > 0.5 ? rr_mob_id_pectinodon : rr_frand() > 0.3 ? rr_mob_id_dakotaraptor : rr_mob_id_spider; 
}

uint8_t garden_zone()
{
    if (rr_frand() < 0.85) {
    float seed = rr_frand();

    if ((seed -= 0.03053) < 0)
        return rr_mob_id_fern;
    if ((seed -= 0.00051) < 0)
        return rr_mob_id_tree;
    if ((seed -= 0.00204) < 0)
        return rr_mob_id_meteor;
    if ((seed -= 0.23) < 0)
        return rr_mob_id_ant;
    if ((seed -= 0.06) < 0)
        return rr_mob_id_hornet;
    if ((seed -= 0.21) < 0)
        return rr_mob_id_dragonfly;
    if ((seed -= 0.03) < 0)
        return rr_mob_id_honeybee;
    if ((seed -= 0.22) < 0)
        return rr_mob_id_spider;
    if ((seed -= 0.015) < 0)
        return rr_mob_id_house_centipede;
    if ((seed -= 0.2) < 0)
        return rr_mob_id_lanternfly;
    return rr_mob_id_beehive; //0.001915
    } else return rr_frand() < 0.5 ? rr_mob_id_triceratops : rr_mob_id_pectinodon;
}
uint8_t ant_centi_zone() {
    return rr_frand() > 0.2 ? rr_mob_id_ant : rr_mob_id_house_centipede;
}
uint8_t spider_lanternfly_zone() {
    return rr_frand() > 0.5 ? rr_mob_id_spider : rr_mob_id_lanternfly;
}
uint8_t hornet_pter_zone() {
    return rr_frand() > 0.5 ? rr_mob_id_hornet : rr_mob_id_pteranodon;
}
uint8_t dragonfly_quetz_zone() {
    return rr_frand() > 0.4 ? rr_mob_id_dragonfly : rr_mob_id_quetzalcoatlus;
}
uint8_t hornet_bee_zone() {
    return rr_frand() > 0.5 ? rr_mob_id_hornet : rr_mob_id_honeybee;
}
uint8_t lanternfly_centi() {
    return rr_frand() > 0.2 ? rr_mob_id_lanternfly : rr_mob_id_house_centipede;
}
uint8_t dragonfly_spider() {
    return rr_frand() > 0.4 ? rr_mob_id_spider : rr_mob_id_dragonfly;
}
uint8_t tree_meteor_zone() {
    return rr_frand() > 0.2 ? rr_mob_id_tree : 
                                rr_frand() > 0.5 ? rr_mob_id_meteor : garden_zone();
}
uint8_t hornet_tree_zone() {
    return rr_frand() > 0.02 ? rr_mob_id_hornet : rr_mob_id_tree;
}
uint8_t spider_zone() { 
    return rr_frand() > 0.1 ? rr_mob_id_spider : rr_mob_id_dragonfly; 
}
uint8_t hornet_trice_meteor_zone() {
    float seed = rr_frand();
    return seed > 0.2 ? rr_mob_id_hornet : seed > 0.02 ? rr_mob_id_triceratops : rr_mob_id_meteor;
}
uint8_t ant_bee_zone() {
    return rr_frand() > 0.4 ? rr_mob_id_ant : rr_mob_id_honeybee;
}
uint8_t pecti_zone() {
    return rr_frand() > 0.5 ? rr_mob_id_pectinodon : garden_zone();
}
uint8_t spider_fern_ant_zone() {
    return rr_frand() > 0.5 ? rr_mob_id_spider :
                                rr_frand() > 0.2 ? rr_mob_id_ant : rr_mob_id_fern;
}
uint8_t centi_pecti_spider_hornet_zone() {
    float seed = rr_frand();
    return seed > 0.75 ? rr_mob_id_house_centipede : 
            seed > 0.5 ? rr_mob_id_pectinodon : 
            seed > 0.25 ? rr_mob_id_spider : rr_mob_id_hornet;
}
uint8_t hornet_spider_meteor_zone() {
    float seed = rr_frand();
    return seed > 0.4 ? rr_mob_id_spider : 
            seed > 0.005 ? rr_mob_id_hornet : rr_mob_id_meteor;
}
uint8_t ant_lanternfly_zone() {
    return rr_frand() > 0.3 ? rr_mob_id_lanternfly : rr_mob_id_ant;
}
struct zone
{
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint8_t (*spawn_func)();
};

static const struct zone hell_creek_zone_positions[] = {
    {2, 36, 2,  2, fern_tree_zone},
    {2, 27, 7,  3, pter_meteor_zone},
    {15,32, 3,  2, old_trex_anky_zone},
    {23, 34, 4,  2, trice_dako_zone},
    {25, 23, 3,  2, pter_fern_pecti},
    {30, 28,  3,  4, anky_zone},
    {1, 17,  3,  2, quetz_pecti_zone},
    {5, 12, 4,  3, dako_quetz_zone},
    {1, 11, 3, 5, dako_quetz_zone},
    {13, 9, 3, 4, meteor_pter_anky},
    {38, 21,  2,  4, pter_edmo_zone},
    {26, 19, 2, 3, trice_quetz_fern},
    {0,  0, 4, 3, edmo_pecti_orni_zone},
    {25, 5, 2, 3, trex_trice_zone},
};

static const struct zone garden_zone_positions[] = {
    {0, 0, 40, 40, garden_zone},
    {14, 21, 2, 2, tree_meteor_zone},
    {20, 17, 3, 3, hornet_tree_zone},
    {15, 30, 5, 2, spider_zone},
    {5, 21, 3, 3, hornet_trice_meteor_zone},
    {0, 19, 3, 3, hornet_trice_meteor_zone},
    {22, 24, 2, 2, ant_bee_zone},
    {30, 22, 2, 3, pecti_zone},
    {24, 35, 4, 3, spider_fern_ant_zone},
    {11, 36, 3, 3, hornet_bee_zone},
    {33, 7, 3, 3, centi_pecti_spider_hornet_zone},
    {37, 19, 3, 4, hornet_spider_meteor_zone},
    {17, 6, 3, 3, ant_centi_zone},
    {27, 11, 2, 5, spider_lanternfly_zone},
    {25, 0, 3, 4, hornet_pter_zone},
    {34, 7, 2, 3, dragonfly_quetz_zone},
    {38, 19, 2, 4, hornet_bee_zone},
    {30, 29, 2, 3, lanternfly_centi},
    {14, 0, 1, 3, dragonfly_spider},
    {1, 23, 6, 5, ant_lanternfly_zone},
};

static void set_spawn_zones(uint8_t biome)
{
    const struct zone *zone_positions;
    size_t zone_position_count;
    switch (biome)
    {
    case rr_biome_id_hell_creek:
        zone_positions = hell_creek_zone_positions;
        zone_position_count =
            sizeof hell_creek_zone_positions / sizeof hell_creek_zone_positions[0];
        break;
    case rr_biome_id_garden:
        zone_positions = garden_zone_positions;
        zone_position_count =
            sizeof garden_zone_positions / sizeof garden_zone_positions[0];
        break;
    default:
        assert(0 && "unsupported global biome");
        return;
    }

    for (size_t i = 0; i < zone_position_count; ++i)
    {
        const struct zone *zone = &zone_positions[i];
        set_special_zone(biome, zone->spawn_func, zone->x, zone->y,
                         zone->w, zone->h);
    }
}

void rr_simulation_init(struct rr_simulation *this)
{
    memset(this, 0, sizeof *this);
    for (uint8_t biome = rr_biome_id_hell_creek;
         biome <= rr_biome_id_garden; ++biome)
    {
        EntityIdx id = rr_simulation_alloc_entity(this);
        struct rr_component_arena *arena = rr_simulation_add_arena(this, id);
        arena->biome = biome;
        rr_component_arena_spatial_hash_init(arena, this);
        set_respawn_zone(arena, SPAWN_ZONE_X, SPAWN_ZONE_Y);
        set_spawn_zones(biome);
    }
}

struct too_close_captures
{
    struct rr_simulation *simulation;
    float x;
    float y;
    float closest_dist;
    uint8_t done;
};

static void too_close_cb(EntityIdx potential, void *_captures)
{
    struct too_close_captures *captures = _captures;
    if (captures->done)
        return;
    struct rr_simulation *simulation = captures->simulation;
    if (!rr_simulation_has_mob(simulation, potential) &&
            !rr_simulation_has_flower(simulation, potential) ||
        rr_simulation_has_arena(simulation, potential))
        return;
    if (rr_simulation_get_relations(simulation, potential)->team ==
        rr_simulation_team_id_mobs)
        return;
    if (rr_simulation_get_health(simulation, potential)->health == 0)
        return;
    struct rr_component_physical *t_physical =
        rr_simulation_get_physical(simulation, potential);
    struct rr_vector delta = {captures->x - t_physical->x,
                              captures->y - t_physical->y};
    float dist = rr_vector_get_magnitude(&delta);
    if (dist > captures->closest_dist)
        return;
    captures->done = 1;
}

static int too_close(struct rr_simulation *this, EntityIdx arena_id, float x,
                     float y, float r)
{
    struct too_close_captures shg_captures = {this, x, y, r, 0};
    struct rr_spatial_hash *shg =
        &rr_simulation_get_arena(this, arena_id)->spatial_hash;
    rr_spatial_hash_query(shg, x, y, r, r, &shg_captures, too_close_cb);
    return shg_captures.done;
}

static void spawn_mob(struct rr_simulation *this, EntityIdx arena_id,
                      uint32_t grid_x, uint32_t grid_y)
{
    struct rr_component_arena *arena =
        rr_simulation_get_arena(this, arena_id);
    struct rr_maze_grid *grid =
        rr_component_arena_get_grid(arena, grid_x, grid_y);
    uint8_t id;
    if (grid->spawn_function != NULL && rr_frand() < 1)
    {
        id = grid->spawn_function();
        if (id == ALL_MOBS)
            id = get_spawn_id(arena->biome, grid);
        else if (id == DIFFICULT_MOBS)
            for (uint8_t i = 0; i < 10; ++i)
            {
                id = get_spawn_id(arena->biome, grid);
                if (id != rr_mob_id_dakotaraptor &&
                    id != rr_mob_id_ornithomimus &&
                    id != rr_mob_id_triceratops &&
                    id != rr_mob_id_fern &&
                    id != rr_mob_id_tree &&
                    id != rr_mob_id_meteor)
                    break;
            }
    }
    else
        id = get_spawn_id(arena->biome, grid);
    uint8_t rarity =
        get_spawn_rarity(grid->difficulty + grid->local_difficulty * 0);
    if (!should_spawn_at(id, rarity))
        return;
    for (uint32_t n = 0; n < 10; ++n)
    {
        struct rr_vector pos = {(grid_x + rr_frand()) * arena->maze->grid_size,
                                (grid_y + rr_frand()) * arena->maze->grid_size};
        if (too_close(this, arena_id, pos.x, pos.y,
                      RR_MOB_DATA[id].radius *
                              RR_MOB_RARITY_SCALING[rarity].radius +
                          500))
            continue;
        EntityIdx mob_id = rr_simulation_alloc_mob(
            this, arena_id, pos.x, pos.y, id, rarity,
            rr_simulation_team_id_mobs);
        rr_simulation_get_mob(this, mob_id)->zone = grid;
        grid->grid_points += RR_MOB_DIFFICULTY_COEFFICIENTS[id];
        grid->spawn_timer = 0;
        break;
    }
}

#define PLAYER_COUNT_CAP (12)

static void count_flower_vicinity(EntityIdx entity, void *_simulation)
{
    struct rr_simulation *this = _simulation;
    struct rr_component_physical *physical =
        rr_simulation_get_physical(this, entity);
    struct rr_component_arena *arena =
        rr_simulation_get_arena(this, physical->arena);
    struct rr_component_relations *relations =
        rr_simulation_get_relations(this, entity);
    struct rr_component_player_info *player_info =
        rr_simulation_get_player_info(this, relations->owner);
    if (is_dead_flower(this, entity))
        return;
    if (physical->bubbling_to_death)
        return;
    if (player_info->client->disconnected)
        return;
    if (dev_cheat_enabled(this, entity, no_grid_influence))
        return;
#define FOV 3072
    uint32_t sx = rr_fclamp((physical->x - FOV) / arena->maze->grid_size, 0,
                            arena->maze->maze_dim - 1);
    uint32_t sy = rr_fclamp((physical->y - FOV) / arena->maze->grid_size, 0,
                            arena->maze->maze_dim - 1);
    uint32_t ex = rr_fclamp((physical->x + FOV) / arena->maze->grid_size, 0,
                            arena->maze->maze_dim - 1);
    uint32_t ey = rr_fclamp((physical->y + FOV) / arena->maze->grid_size, 0,
                            arena->maze->maze_dim - 1);
#undef FOV
    uint32_t level = rr_simulation_get_flower(_simulation, entity)->level;
    for (uint32_t x = sx; x <= ex; ++x)
        for (uint32_t y = sy; y <= ey; ++y)
        {
            struct rr_maze_grid *grid =
                rr_component_arena_get_grid(arena, x, y);
            grid->player_count += grid->player_count < PLAYER_COUNT_CAP;
            grid->local_difficulty +=
                rr_fclamp((level - (grid->difficulty - 1) * 2.1) / 10, -1, 1);
        }
}

static void despawn_mob(EntityIdx entity, void *_simulation)
{
    struct rr_simulation *this = _simulation;
    struct rr_component_physical *physical =
        rr_simulation_get_physical(this, entity);
    if (physical->arena != RR_BIOME_ARENA_ID(rr_biome_id_hell_creek) &&
        physical->arena != RR_BIOME_ARENA_ID(rr_biome_id_garden))
        return;
    if (rr_simulation_has_arena(this, entity))
        return;
    struct rr_component_arena *arena =
        rr_simulation_get_arena(this, physical->arena);
    struct rr_component_mob *mob = rr_simulation_get_mob(this, entity);
    struct rr_component_ai *ai = rr_simulation_get_ai(this, entity);
    if (mob->player_spawned)
        return;
    if (rr_component_arena_get_grid(
            arena,
            rr_fclamp(physical->x / arena->maze->grid_size, 0,
                      arena->maze->maze_dim - 1),
            rr_fclamp(physical->y / arena->maze->grid_size, 0,
                      arena->maze->maze_dim - 1))
            ->player_count == 0)
    {
        if (mob->rarity == rr_rarity_id_max - 2) {
            if (mob->ticks_to_despawn > 120 * 25)
               mob->ticks_to_despawn = 120 * 25;
        } else {
            if (mob->ticks_to_despawn > 30 * 25)
                mob->ticks_to_despawn = 30 * 25;
        }
        if (--mob->ticks_to_despawn == 0 && mob->rarity < rr_rarity_id_max - 1)
        {
            mob->no_drop = 1;
            rr_simulation_request_entity_deletion(this, entity);
        }
    }
    else {
        if (mob->rarity == rr_rarity_id_max - 2){
            mob->ticks_to_despawn = 120 * 25;
        } else {
            mob->ticks_to_despawn = 30 * 25;
        }
    }
}

static float get_max_points(struct rr_simulation *this,
                            struct rr_maze_grid *grid)
{
    return 2 * (0.2 + (grid->player_count) * 1.2) *
           powf(1.1, grid->overload_factor);
}
static int tick_grid(struct rr_simulation *this, EntityIdx arena_id,
                     struct rr_maze_grid *grid, uint32_t grid_x,
                     uint32_t grid_y)
{
    if (grid->value == 0 || (grid->value & 8))
        return 0;
    grid->local_difficulty =
        rr_fclamp(grid->local_difficulty, -0.5, PLAYER_COUNT_CAP);
    if (grid->local_difficulty > 0)
    {
        grid->overload_factor = rr_fclamp(
            grid->overload_factor + 0.005 * grid->local_difficulty / 25, 0,
            1.5 * grid->local_difficulty);
    }
    else
    {
        grid->overload_factor = rr_fclamp(grid->overload_factor - 0.025 / 25, 0,
                                          grid->overload_factor);
    }
    float player_modifier = 1 + grid->player_count * 4.0 / 3;
    float difficulty_modifier = 150 + 3 * grid->difficulty;
    float overload_modifier =
        powf(1.2, grid->local_difficulty + grid->overload_factor);
    float max_points = get_max_points(this, grid);
    if (grid->grid_points >= max_points)
        return 0;
    float base_modifier = (max_points) / (max_points - grid->grid_points);
    float spawn_at = base_modifier * difficulty_modifier * overload_modifier /
                     (player_modifier);
    if (grid->player_count == 0)
    {
        grid->overload_factor =
            rr_fclamp(grid->overload_factor - 0.025 / 25, 0, 15);
        grid->spawn_timer = rr_frand() * 0.75 * spawn_at;
    }
    else if (grid->spawn_timer >= spawn_at)
    {
        spawn_mob(this, arena_id, grid_x, grid_y);
        return 1;
    }
    else
        ++grid->spawn_timer;
    return 0;
}

static void tick_maze(struct rr_simulation *this)
{
    for (uint8_t biome = rr_biome_id_hell_creek;
         biome <= rr_biome_id_garden; ++biome)
    {
        struct rr_component_arena *arena = rr_simulation_get_arena(
            this, RR_BIOME_ARENA_ID(biome));
        for (uint32_t i = 0;
             i < arena->maze->maze_dim * arena->maze->maze_dim; ++i)
            arena->maze->maze[i].local_difficulty =
                arena->maze->maze[i].player_count = 0;
    }

    rr_simulation_for_each_flower(this, this, count_flower_vicinity);
    rr_simulation_for_each_mob(this, this, despawn_mob);

    for (uint8_t biome = rr_biome_id_hell_creek;
         biome <= rr_biome_id_garden; ++biome)
    {
        EntityIdx arena_id = RR_BIOME_ARENA_ID(biome);
        struct rr_component_arena *arena =
            rr_simulation_get_arena(this, arena_id);
        for (uint32_t grid_x = 0; grid_x < arena->maze->maze_dim; grid_x += 2)
        {
            for (uint32_t grid_y = 0; grid_y < arena->maze->maze_dim;
                 grid_y += 2)
            {
                struct rr_maze_grid *nw =
                    rr_component_arena_get_grid(arena, grid_x, grid_y);
                struct rr_maze_grid *ne =
                    rr_component_arena_get_grid(arena, grid_x + 1, grid_y);
                struct rr_maze_grid *sw =
                    rr_component_arena_get_grid(arena, grid_x, grid_y + 1);
                struct rr_maze_grid *se =
                    rr_component_arena_get_grid(arena, grid_x + 1, grid_y + 1);
                float max_overall =
                    get_max_points(this, nw) + get_max_points(this, ne) +
                    get_max_points(this, sw) + get_max_points(this, se);
                if (nw->grid_points + ne->grid_points + sw->grid_points +
                        se->grid_points >
                    max_overall)
                    continue;
                if (tick_grid(this, arena_id, nw, grid_x, grid_y))
                    continue;
                if (tick_grid(this, arena_id, ne, grid_x + 1, grid_y))
                    continue;
                if (tick_grid(this, arena_id, sw, grid_x, grid_y + 1))
                    continue;
                if (tick_grid(this, arena_id, se, grid_x + 1, grid_y + 1))
                    continue;
            }
        }
    }
}

#define RR_TIME_BLOCK_(_, CODE)                                                \
    {                                                                          \
        struct timeval start;                                                  \
        struct timeval end;                                                    \
        gettimeofday(&start, NULL);                                            \
        CODE;                                                                  \
        gettimeofday(&end, NULL);                                              \
        uint64_t elapsed_time = (end.tv_sec - start.tv_sec) * 1000000 +        \
                                (end.tv_usec - start.tv_usec);                 \
        if (elapsed_time > 3000)                                               \
        {                                                                      \
            printf(_ " took %lu microseconds with %d entities\n",              \
                   elapsed_time, this->physical_count);                        \
        }                                                                      \
    };

#define RR_TIME_BLOCK(_, CODE)                                                 \
    {                                                                          \
        CODE;                                                                  \
    };

static int64_t last_zone_epoch = -1;

void rr_simulation_tick(struct rr_simulation *this)
{
    rr_simulation_create_component_vectors(this);
    RR_TIME_BLOCK("collision_detection",
                  { rr_system_collision_detection_tick(this); });
    RR_TIME_BLOCK("ai", { rr_system_ai_tick(this); });
    RR_TIME_BLOCK("drops", { rr_system_drops_tick(this); });
    RR_TIME_BLOCK("petal_behavior", { rr_system_petal_behavior_tick(this); });
    RR_TIME_BLOCK("collision_resolution",
                  { rr_system_collision_resolution_tick(this); });
    RR_TIME_BLOCK("web", { rr_system_web_tick(this); });
    RR_TIME_BLOCK("velocity", { rr_system_velocity_tick(this); });
    RR_TIME_BLOCK("centipede", { rr_system_centipede_tick(this); });
    RR_TIME_BLOCK("health", { rr_system_health_tick(this); });
    RR_TIME_BLOCK("camera", { rr_system_camera_tick(this); });
    RR_TIME_BLOCK("checkpoints", { rr_system_checkpoints_tick(this); });
    RR_TIME_BLOCK("spawn_tick", { tick_maze(this); });
    memcpy(this->deleted_last_tick, this->pending_deletions,
           sizeof this->pending_deletions);
    memset(this->pending_deletions, 0, sizeof this->pending_deletions);
    RR_TIME_BLOCK("free_component", {
        rr_bitset_for_each_bit(
            this->deleted_last_tick,
            this->deleted_last_tick + (RR_BITSET_ROUND(RR_MAX_ENTITY_COUNT)),
            this, __rr_simulation_pending_deletion_free_components);
    });
    RR_TIME_BLOCK("unset_entity", {
        rr_bitset_for_each_bit(
            this->deleted_last_tick,
            this->deleted_last_tick + RR_BITSET_ROUND(RR_MAX_ENTITY_COUNT),
            this, __rr_simulation_pending_deletion_unset_entity);
    });
}

int rr_simulation_entity_alive(struct rr_simulation *this, EntityHash hash)
{
    return this->entity_tracker[(EntityIdx)hash] &&
           this->entity_hash_tracker[(EntityIdx)hash] == (hash >> 16) &&
           !rr_bitset_get(this->deleted_last_tick, (EntityIdx)hash);
}

EntityHash rr_simulation_get_entity_hash(struct rr_simulation *this,
                                         EntityIdx id)
{
    return ((uint32_t)(this->entity_hash_tracker[id]) << 16) | id;
}
