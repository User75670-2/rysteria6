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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <emscripten.h>

#include <Client/Game.h>
#include <Client/Storage.h>

void rr_account_data_read(void *_this, void *_decoder)
{
    struct rr_game *this = _this;
    struct proto_bug *decoder = _decoder;
    proto_bug_read_string(decoder, this->rivet_account.uuid,
                          sizeof this->rivet_account.uuid, "account uuid");
    proto_bug_read_string(decoder, this->rivet_account.token,
                          sizeof this->rivet_account.token, "account token");
    proto_bug_read_string(decoder, this->rivet_account.name,
                          sizeof this->rivet_account.name, "account name");
    this->account_linked = strcmp(this->rivet_account.name, "Guest") != 0;
    rr_local_storage_store_string("rivet_account_uuid",
                                  this->rivet_account.uuid);
    rr_local_storage_store_string("DO_NOT_SHARE_account_token",
                                  this->rivet_account.token);
    EM_ASM(
        {
            if (UTF8ToString($0) === "Guest")
                window.localStorage.removeItem("rivet_account_username");
            else
                window.localStorage.setItem("rivet_account_username",
                                            UTF8ToString($0));
        },
        this->rivet_account.name);
}

void rr_account_session_on_log_in(char *uuid, char *token, char *username,
                                  void *captures)
{
    struct rr_game *this = captures;
    snprintf(this->rivet_account.uuid, sizeof this->rivet_account.uuid, "%s",
             uuid);
    snprintf(this->rivet_account.token, sizeof this->rivet_account.token, "%s",
             token);
    snprintf(this->rivet_account.name, sizeof this->rivet_account.name, "%s",
             username[0] ? username : "Guest");
    this->account_linked = username[0] != 0;
    free(uuid);
    free(token);
    free(username);
    rr_game_connect_socket(this);
}

void rr_account_session_init(void *captures)
{
    EM_ASM(
        {
            const uuid = window.localStorage.getItem("rivet_account_uuid") || "";
            const token =
                window.localStorage.getItem("DO_NOT_SHARE_account_token") || "";
            const username =
                window.localStorage.getItem("rivet_account_username") || "";
            function toPointer(value) {
                const encoded = new TextEncoder().encode(value);
                const pointer = _malloc(encoded.length + 1);
                HEAPU8.set(encoded, pointer);
                HEAPU8[pointer + encoded.length] = 0;
                return pointer;
            }
            _rr_account_session_on_log_in(
                toPointer(uuid), toPointer(token), toPointer(username), $0);
        },
        captures);
}
