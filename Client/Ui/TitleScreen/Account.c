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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <Client/DOM.h>
#include <Client/Game.h>
#include <Client/InputData.h>
#include <Client/Renderer/Renderer.h>
#include <Client/Ui/Engine.h>

#include <Shared/Utilities.h>

static uint8_t account_container_should_show(struct rr_ui_element *this,
                                             struct rr_game *game)
{
    return game->menu_open == rr_game_menu_account;
}

static uint8_t account_button_should_show(struct rr_ui_element *this,
                                          struct rr_game *game)
{
    // if (game->account_linked == 0 && !game->simulation_ready)
    // {
    //     rr_ui_render_tooltip_right(this, game->link_reminder_tooltip, game);
    // }
    return 1;
}

static void account_container_animate(struct rr_ui_element *this,
                                      struct rr_game *game)
{
    this->width = this->abs_width;
    this->height = this->abs_height;
    rr_renderer_translate(
        game->renderer, -(this->x + this->abs_width / 2) * 2 * this->animation,
        0);
}

static void account_toggle_button_on_render(struct rr_ui_element *this,
                                            struct rr_game *game)
{
    struct rr_renderer *renderer = game->renderer;
    if (game->focused == this)
        renderer->state.filter.amount = 0.2;
    rr_renderer_scale(renderer, renderer->scale);
    rr_renderer_set_fill(renderer, this->fill);
    renderer->state.filter.amount += 0.2;
    rr_renderer_begin_path(renderer);
    rr_renderer_round_rect(renderer, -this->abs_width / 2,
                           -this->abs_height / 2, this->abs_width,
                           this->abs_height, 6);
    rr_renderer_fill(renderer);
    rr_renderer_scale(renderer, 0.025);
    rr_renderer_set_fill(renderer, 0xffffffff);
    rr_renderer_begin_path(renderer);
    rr_renderer_move_to(renderer, 211.43, -3.40);
    rr_renderer_bezier_curve_to(renderer, 157.31, 44.35, 85.45, 73.66, 6.27,
                                73.66);
    rr_renderer_bezier_curve_to(renderer, -74.10, 73.66, -147.13, 43.40,
                                -201.50, -5.76);
    rr_renderer_bezier_curve_to(renderer, -327.95, 27.33, -406.19, 140.31,
                                -406.19, 275.28);
    rr_renderer_line_to(renderer, -406.19, 344.06);
    rr_renderer_bezier_curve_to(renderer, -406.19, 505.03, 406.20, 505.03,
                                406.20, 344.06);
    rr_renderer_line_to(renderer, 406.20, 275.28);
    rr_renderer_bezier_curve_to(renderer, 406.19, 143.86, 331.98, 32.77, 211.43,
                                -3.40);
    rr_renderer_move_to(renderer, 6.27, 24.73);
    rr_renderer_bezier_curve_to(renderer, 146.43, 24.73, 260.36, -84.71, 260.36,
                                -219.91);
    rr_renderer_bezier_curve_to(renderer, 260.36, -355.11, 146.67, -464.78,
                                6.27, -464.78);
    rr_renderer_bezier_curve_to(renderer, -133.66, -464.78, -247.59, -355.11,
                                -247.59, -219.91);
    rr_renderer_bezier_curve_to(renderer, -247.59, -84.70, -133.66, 24.73, 6.27,
                                24.73);
    rr_renderer_fill(renderer);
}

static void account_toggle_button_on_event(struct rr_ui_element *this,
                                           struct rr_game *game)
{
    if (game->input_data->mouse_buttons_up_this_tick & 1)
    {
        if (game->pressed != this)
            return;
        if (game->menu_open == rr_game_menu_account)
            game->menu_open = rr_game_menu_none;
        else
            game->menu_open = rr_game_menu_account;
    }
    rr_ui_render_tooltip_below(this, game->account_tooltip, game);
    game->cursor = rr_game_cursor_pointer;
}

struct rr_ui_element *rr_ui_account_toggle_button_init()
{
    struct rr_ui_element *this = rr_ui_element_init();
    rr_ui_set_background(this, 0x80888888);
    this->abs_width = this->abs_height = this->width = this->height = 40;
    this->on_event = account_toggle_button_on_event;
    this->on_render = account_toggle_button_on_render;
    this->should_show = account_button_should_show;
    return this;
}

static char account_username[25];
static char account_password[129];

static void submit_authentication(uint8_t register_account)
{
#ifdef __EMSCRIPTEN__
    EM_ASM(
        {
            const username = document.getElementById("_account_username").value;
            const password = document.getElementById("_account_password").value;
            const guestUuid =
                window.localStorage.getItem("rivet_account_uuid") || "";
            const guestToken =
                window.localStorage.getItem("DO_NOT_SHARE_account_token") || "";
            if ($0 && (!guestUuid || !guestToken)) {
                window.alert("Wait for the game to connect before creating an account.");
                return;
            }
            const endpoint = $0 ? "/api/account/register" : "/api/account/login";
            fetch(endpoint, {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({
                    "username": username,
                    "password": password,
                    "guest_uuid": guestUuid,
                    "guest_token": guestToken
                })
            }).then(async response => {
                const result = await response.json();
                if (!response.ok)
                    throw new Error(result["error"] || "Account request failed.");
                return result;
            }).then(account => {
                window.localStorage.setItem("rivet_account_uuid", account["uuid"]);
                window.localStorage.setItem("DO_NOT_SHARE_account_token", account["token"]);
                window.localStorage.setItem("rivet_account_username", account["username"]);
                window.location.reload();
            }).catch(error => {
                window.alert(error.message || "Could not reach the account server.");
            });
        },
        register_account);
#else
    (void)register_account;
#endif
}

static void register_account_on_event(struct rr_ui_element *this,
                                      struct rr_game *game)
{
    struct rr_ui_labeled_button_metadata *data = this->data;
    data->clickable = 1;
    if ((game->input_data->mouse_buttons_up_this_tick & 1) &&
        game->pressed == this)
        submit_authentication(1);
    game->cursor = rr_game_cursor_pointer;
}

static void login_account_on_event(struct rr_ui_element *this,
                                   struct rr_game *game)
{
    struct rr_ui_labeled_button_metadata *data = this->data;
    data->clickable = 1;
    if ((game->input_data->mouse_buttons_up_this_tick & 1) &&
        game->pressed == this)
        submit_authentication(0);
    game->cursor = rr_game_cursor_pointer;
}

static void logout_account_on_event(struct rr_ui_element *this,
                                    struct rr_game *game)
{
    struct rr_ui_labeled_button_metadata *data = this->data;
    data->clickable = 1;
    if ((game->input_data->mouse_buttons_up_this_tick & 1) &&
        game->pressed == this)
    {
#ifdef __EMSCRIPTEN__
        EM_ASM(
            {
                window.localStorage.removeItem("rivet_account_uuid");
                window.localStorage.removeItem("DO_NOT_SHARE_account_token");
                window.localStorage.removeItem("rivet_account_username");
                window.location.reload();
            });
#endif
    }
    game->cursor = rr_game_cursor_pointer;
}

static uint8_t guest_only(struct rr_ui_element *this, struct rr_game *game)
{
    return !game->account_linked;
}

static uint8_t authenticated_only(struct rr_ui_element *this,
                                 struct rr_game *game)
{
    return game->account_linked;
}

static uint8_t beta_tester_account_only(struct rr_ui_element *this,
                                        struct rr_game *game)
{
    return game->is_beta_tester;
}

static uint8_t developer_account_only(struct rr_ui_element *this,
                                      struct rr_game *game)
{
    return game->is_developer_account;
}

static void copy_uuid(struct rr_ui_element *this, struct rr_game *game)
{
    if (game->input_data->mouse_buttons_up_this_tick & 1)
        rr_copy_string(game->rivet_account.uuid);
    rr_ui_render_tooltip_right(this, game->click_to_copy_tooltip, game);
    game->cursor = rr_game_cursor_pointer;
}

// clang-format off
struct rr_ui_element *rr_ui_account_container_init(struct rr_game *game)
{
    struct rr_ui_element *uuid = rr_ui_text_init(game->rivet_account.uuid, 15, 0xffffffff);
    uuid->on_event = copy_uuid;
    struct rr_ui_element *register_button =
        rr_ui_labeled_button_init("Create account", 32, NULL);
    register_button->on_event = register_account_on_event;
    struct rr_ui_element *login_button =
        rr_ui_labeled_button_init("Log in", 32, NULL);
    login_button->on_event = login_account_on_event;
    struct rr_ui_element *guest_controls =
        rr_ui_v_container_init(rr_ui_container_init(), 0, 6,
                               rr_ui_text_init("Create an account to save progress across devices", 14, 0xffffffff),
                               rr_ui_text_init("Username: 3-24 letters, numbers, or underscores", 12, 0xffffffff),
                               rr_ui_text_input_init(230, 28, account_username,
                                                     sizeof account_username - 1,
                                                     "_account_username"),
                               rr_ui_text_init("Password: at least 8 characters", 12, 0xffffffff),
                               rr_ui_text_input_init(230, 28, account_password,
                                                     sizeof account_password - 1,
                                                     "_account_password"),
                               rr_ui_h_container_init(rr_ui_container_init(), 0, 8,
                                                      register_button, login_button, NULL),
                               NULL);
    rr_dom_set_password_type("_account_password");
    guest_controls->should_show = guest_only;

    struct rr_ui_element *logout_button =
        rr_ui_labeled_button_init("Log out", 32, NULL);
    logout_button->on_event = logout_account_on_event;
    struct rr_ui_element *signed_in_controls =
        rr_ui_v_container_init(rr_ui_container_init(), 0, 8,
                               rr_ui_text_init("Account saved. You can log in with this username on another site or tunnel.", 14, 0xffffffff),
                               logout_button, NULL);
    signed_in_controls->should_show = authenticated_only;
    struct rr_ui_element *beta_tester_disclaimer =
        rr_ui_text_init("Beta Tester Account", 14, 0xff55ccff);
    beta_tester_disclaimer->should_show = beta_tester_account_only;
    struct rr_ui_element *developer_disclaimer =
        rr_ui_text_init("Developer Account", 14, 0xff55ccff);
    developer_disclaimer->should_show = developer_account_only;

    struct rr_ui_element *this = rr_ui_pad(
        rr_ui_set_background(
            rr_ui_v_pad(
                rr_ui_set_justify(
                    rr_ui_v_container_init(
                        rr_ui_container_init(), 10, 5,
                        rr_ui_text_init("Account", 24, 0xffffffff),
                        rr_ui_static_space_init(10),
                        rr_ui_h_container_init(rr_ui_container_init(), 0, 0, 
                            rr_ui_text_init("Account Name: ", 15, 0xffffffff),
                            rr_ui_text_init(game->rivet_account.name, 15, 0xffffffff),
                            NULL
                        ),
                        uuid,
                        rr_ui_static_space_init(10),
                        beta_tester_disclaimer,
                        developer_disclaimer,
                        guest_controls,
                        signed_in_controls,
                        NULL
                    ), -1, -1
                ), 50
            ), 0x40ffffff
        ), 10
    );
    this->animate = account_container_animate;
    this->should_show = account_container_should_show;
    return this;
}
// clang-format on
