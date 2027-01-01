// Copyright (C) 2024 Paul Johnson
// Copyright (C) 2024-2025 Maxim Nesterov

#include <Client/Assets/Render.h>

#include <Client/Renderer/Renderer.h>

void rr_fish_tail_draw(struct rr_renderer *renderer)
{
    rr_renderer_set_fill(renderer, 0xff00738f);
    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, 0.00, 28.62);
    rr_renderer_bezier_curve_to(renderer, -7.00, 28.62, -16.73, 52.38,
                                -16.73, 55.02);
    rr_renderer_bezier_curve_to(renderer, -16.73, 58.20, 16.73, 58.20,
                                16.73, 55.02);
    rr_renderer_bezier_curve_to(renderer, 16.73, 52.38, 7.00, 28.62, 0.00,
                                28.62);
    rr_renderer_fill(renderer);
    rr_renderer_stroke(renderer);
}

void rr_fish_fin1_draw(struct rr_renderer *renderer)
{
    rr_renderer_set_fill(renderer, 0xff00728f);
    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, 8.76, -24.16);
    rr_renderer_bezier_curve_to(renderer, 8.00, -23.37, 24.44, 0.22, 27.02,
                                2.05);
    rr_renderer_bezier_curve_to(renderer, 29.61, 3.87, 36.44, -3.31, 34.62,
                                -5.93);
    rr_renderer_bezier_curve_to(renderer, 32.79, -8.55, 9.52, -24.96, 8.76,
                                -24.16);
    rr_renderer_line_to(renderer, 8.76, -24.16);
    rr_renderer_fill(renderer);
    rr_renderer_stroke(renderer);
}

void rr_fish_fin2_draw(struct rr_renderer *renderer)
{
    rr_renderer_set_fill(renderer, 0xff00728f);
    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, -8.76, -24.16);
    rr_renderer_bezier_curve_to(renderer, -8.00, -23.37, -24.44, 0.22,
                                -27.02, 2.05);
    rr_renderer_bezier_curve_to(renderer, -29.61, 3.87, -36.44, -3.31,
                                -34.62, -5.93);
    rr_renderer_bezier_curve_to(renderer, -32.79, -8.55, -9.52, -24.96,
                                -8.76, -24.16);
    rr_renderer_line_to(renderer, -8.76, -24.16);
    rr_renderer_fill(renderer);
    rr_renderer_stroke(renderer);
}

void rr_fish_draw(struct rr_renderer *renderer)
{
    rr_renderer_set_fill(renderer, 0xff0088aa);
    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_ellipse(renderer, 0.00, -9.13, 20.92, 52.43);
    rr_renderer_fill(renderer);
    rr_renderer_stroke(renderer);

    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, 0.00, -43.89);
    rr_renderer_line_to(renderer, 0.00, 29.29);
    rr_renderer_set_line_cap(renderer, 1);
    rr_renderer_stroke(renderer);
    rr_renderer_set_line_cap(renderer, 0);

    rr_renderer_set_fill(renderer, 0xff00738f);
    rr_renderer_set_stroke(renderer, 0xff005266);
    rr_renderer_set_line_width(renderer, 4.26231);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, 0.00, -23.96);
    rr_renderer_bezier_curve_to(renderer, 2.46, -23.96, 7.61, 2.87, 7.22,
                                5.86);
    rr_renderer_bezier_curve_to(renderer, 6.82, 8.84, -6.82, 8.84, -7.22,
                                5.86);
    rr_renderer_bezier_curve_to(renderer, -7.61, 2.87, -2.46, -23.96, 0.00,
                                -23.96);
    rr_renderer_line_to(renderer, 0.00, -23.96);
    rr_renderer_fill(renderer);
    rr_renderer_stroke(renderer);
}
