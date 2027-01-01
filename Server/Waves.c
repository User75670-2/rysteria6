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

#include <Server/Waves.h>

#include <math.h>
#include <stdlib.h>

#include <Server/Simulation.h>
#include <Shared/StaticData.h>
#include <Shared/Utilities.h>

uint32_t get_spawn_rarity(float difficulty)
{
    if (difficulty < 1)
        difficulty = 1;
    long double rarity_seed = rr_frand();
    uint32_t rarity_cap = rr_rarity_id_common + (difficulty + 7) / 8;
    if (rarity_cap > rr_rarity_id_max - 1)
        rarity_cap = rr_rarity_id_max - 1;
    uint32_t rarity = rarity_cap >= rr_rarity_id_eternal ? rarity_cap - 3 : rarity_cap >= 2 ? rarity_cap - 2 : 0;
    for (; rarity < rarity_cap; ++rarity)
        if (powl(1 - (1 - RR_MOB_WAVE_RARITY_COEFFICIENTS[rarity + 1]) * 0.3L,
                 powl(1.5L, (long double)difficulty)) >= rarity_seed)
            break;
    return rarity;
}

uint8_t get_spawn_id(uint8_t biome, struct rr_maze_grid *zone)
{
    if (biome == rr_biome_id_ocean)
    {
        float seed = rr_frand();
        if (seed < 0.34)
            return rr_mob_id_bubble;
        if (seed < 0.67)
            return rr_mob_id_coral;
        return rr_mob_id_fish;
    }
    if (biome == rr_biome_id_garden)
    {
        if (rr_frand() < 0.85)
        {
            double seed = rr_frand();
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
            return rr_mob_id_beehive;
        }
        return rr_frand() < 0.5 ? rr_mob_id_triceratops
                                : rr_mob_id_pectinodon;
    }

    double *table = RR_HELL_CREEK_MOB_ID_RARITY_COEFFICIENTS;
    double seed = rr_frand();
    uint8_t id = 0;
    for (; id < rr_mob_id_max - 1; ++id)
        if (seed <= table[id])
            break;
    return id;
}

int should_spawn_at(uint8_t id, uint8_t rarity)
{
    return rarity >= RR_MOB_DATA[id].min_rarity &&
           rarity <= RR_MOB_DATA[id].max_rarity;
}