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

require("dotenv").config({ quiet: true });
const express = require("express");
const cors = require("cors");
const path = require("path");
const fs = require("fs");
const WSS = require("ws");
const http = require("http")
const crypto = require("crypto");
const { promisify } = require("util");
const protocol = require("./protocol");
const GameServer = require("./gameserver");
const GameClient = require("./client");
const app = express();
const port = Number(process.env.MASTER_SERVER_PORT || 55554);
const namespace = "/api";

const DIRECTORY_SECRET = "a92pd3nf29d38tny9pr34dn3d908ntgb";
const CLOUD_TOKEN = "cloud.eyJ0eXAiOiJKV1QiLCJhbGciOiJFZERTQSJ9.CKOM_-XtMRCjtLqo-DAaEgoQjUflOmYrT3Sv5ckk4-Nk0yIWOhQKEgoQ6l7BiqssS-iYCw6PaqKKnA.Pgw_qDBaugBIFd7ilYcbbm_6yPNDeqreiDi1VBkKX84ER7CXvS-8abNuRhKtU_hDtgT9Sd4a7JWN68fdLnEKCA";
const NAMESPACE_ID = "04cfba67-e965-4899-bcb9-b7497cc6863b";
const SERVER_SECRET = "ad904nf3adrgnariwpanyf3qap8unri4t9b384wna3g34ytgdr4bwtvd4y";
const MAX_PETAL_COUNT = 28;
const scrypt = promisify(crypto.scrypt);

let database = {accounts: [], links: {}};
let changed = false;
const databaseFilePath = process.env.MASTER_SERVER_DATABASE_PATH ||
    path.join(__dirname, "database.json");

if (fs.existsSync(databaseFilePath))
{
    const databaseData = fs.readFileSync(databaseFilePath, "utf8");
    try {
        database = JSON.parse(databaseData);
        if (Array.isArray(database)) database = {accounts: [], links: {}}; // remove after first run
        if (Array.isArray(database.links)) database.links = {};
    } catch(e) {
        database = {};
    }
}

if (!Array.isArray(database.accounts))
    database.accounts = [];
if (!database.links || typeof database.links !== "object")
    database.links = {};
database.login_accounts = Object.assign(
    Object.create(null),
    database.login_accounts && typeof database.login_accounts === "object"
        ? database.login_accounts
        : {}
);
for (const uuid of database.accounts)
{
    const user = database[uuid];
    if (user && typeof user.login_username === "string" &&
        user.login_username)
        database.login_accounts[user.login_username.toLowerCase()] = uuid;
}

app.use(cors());
app.use(express.json({ limit: "8kb" }));

app.use(function (req, res, next) {
    res.setHeader("X-Powered-By", "custom rrolf http server written in c")
    next();
});

function is_valid_uuid(uuid)
{
    return typeof uuid === "string" &&
        /^[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}$/i.test(uuid);
}

function log(type, args, color = 31)
{
    // todo: save to some sort of log file
    console.log(`\u001b[${color}[${new Date().toJSON()}::[${type}]:\t${args.join("\t")}\u001b[0m`);
}

function get_rivet_url(key)
{
    return `https://kv.api.rivet.gg/v1/entries?namespace_id=${NAMESPACE_ID}&key=${key}`;
}

async function request(method, key, body)
{
    const url = get_rivet_url(key);
    const data_j = await fetch(url, {
        method,
        headers: {
            Authorization: `Bearer ${CLOUD_TOKEN}`
        },
        body: (() => {
            if (method !== "GET")
            {
                return JSON.stringify({
                    namespace_id: NAMESPACE_ID,
                    key,
                    value: body
                });
            }
        })()
    });
    if (method === "POST")
        return;
    try {
        const data = await data_j.json();
        return data;
    }
    catch (e) {
        console.log(e, data_j);
        return {};
    }
}

function apply_missing_defaults(account)
{
    const defaults = {
        password: "",
        username: "",
        xp: 0,
        petals: {"1:0": 5, "29:1":1, "8:1": 1,},
        failed_crafts: {},
        mob_gallery: {},
        checkpoint: 0,
        discord_id: "",
        login_username: "",
        login_password_hash: "",
        // inflated_up_to: 1,
    };

    // Fill in any missing defaults
    for (let prop in defaults) {
        if (!account.hasOwnProperty(prop)) {
            account[prop] = defaults[prop];
        }
    }

    // Remove any extra properties
    for (let prop in account) {
        if (!defaults.hasOwnProperty(prop)) {
            delete account[prop];
        }
    }

    // if (account.inflated_up_to < MAX_PETAL_COUNT)
    // {
    //     log("inflated acc", [account.username]);
    //     for (let i = account.inflated_up_to; i < MAX_PETAL_COUNT; i++)
    //     {
    //         account.failed_crafts[`${i}:0`] = Math.max(4, account.failed_crafts[`${i}:0`] || 0); //  guarantee
    //         account.failed_crafts[`${i}:1`] = Math.max(4, account.failed_crafts[`${i}:1`] || 0); //  47.5%
    //         account.failed_crafts[`${i}:2`] = Math.max(6, account.failed_crafts[`${i}:2`] || 0); //  19.3%
    //         account.failed_crafts[`${i}:3`] = Math.max(8, account.failed_crafts[`${i}:3`] || 0); //  3.04%
    //         account.failed_crafts[`${i}:4`] = Math.max(10, account.failed_crafts[`${i}:4`] || 0); // 1.38%
    //     }
    //     account.inflated_up_to = MAX_PETAL_COUNT;
    // }
    return account;
}

async function write_db_entry(username, data)
{
    if (!database.accounts.includes(username))
        database.accounts.push(username);
    // try {
    changed = true;
    database[username] = data;
    //     await request("PUT", `${DIRECTORY_SECRET}/game/players/${username}`, data);
    // } catch(e) {
    //     console.log(e);
    // }
}

async function db_read_user(username, password)
{
    if (!database.accounts.includes(username))
        database.accounts.push(username);

    if (connected_clients[username] && (connected_clients[username].password === password || password === SERVER_SECRET))
        return connected_clients[username].user;
    const user = {value: database[username]}
    // const user = await request("GET", `${DIRECTORY_SECRET}/game/players/${username}`);
    if (!user.value)
    {
        return null;
    }
    if (password !== SERVER_SECRET && password !== user.value.password)
        return null;
    apply_missing_defaults(user.value);
    return user.value;
}

async function db_read_or_create_user(username, password)
{
    if (!database.accounts.includes(username))
        database.accounts.push(username);

    if (connected_clients[username] && (connected_clients[username].password === password || password === SERVER_SECRET))
        return connected_clients[username].user;
    const user = {value: database[username]}
    // const user = await request("GET", `${DIRECTORY_SECRET}/game/players/${username}`);
    if (!user.value)
    {
        log("account create", [username]);
        const user = apply_missing_defaults({})
        user.password = crypto.randomBytes(32).toString("hex");
        user.username = username;
        await write_db_entry(username, user);
        return user;
    }
    apply_missing_defaults(user.value);
    return user.value;
}

// Octobober 19, 2023 = 102923
function get_today()
{
    const date = new Date();
    
    const day = String(date.getDate()).padStart(2, '0'); // Day with leading zeros
    const month = String(date.getMonth() + 1).padStart(2, '0'); // Month is 0-based
    const year = String(date.getFullYear()).slice(-2); // Last two digits of year

    return `${month}${day}${year}`;
}

function get_unique_petals(petals)
{
    petals = structuredClone(petals);
    for (key in petals)
        petals[key] = 1;
    return petals;
}

async function db_append_petals_to_logs(petals)
{
    // const today = get_today();
    // let entry = (await request("GET", `${DIRECTORY_SECRET}/game/logs/${today}`)).value;
    // if (!entry)
    // {
    //     console.log("new day");
    //     const data = {
    //         games_played: 1,
    //         build_contains: get_unique_petals(petals),
    //         build_sum: structuredClone(petals) 
    //     };
    //     await request("PUT", `${DIRECTORY_SECRET}/game/logs/${today}`, data);
    //     return;
    // }

    // if (entry["7:3"] && today == "102923")
    // {
    //     console.log("wipe");
    //     entry = {games_played: 0, build_sum: {}, build_contains: {}};
    // }

    // entry.games_played++;

    // merge_petals(entry.build_sum, petals);
    // merge_petals(entry.build_contains, get_unique_petals(petals));
    // await request("PUT", `${DIRECTORY_SECRET}/game/logs/${today}`, entry);
}

function merge_petals(obj1, obj2) {
    for (let key in obj2) {
        if (obj1[key]) {
            obj1[key] += obj2[key];
        } else {
            obj1[key] = obj2[key];
        }
    }
}

async function handle_error(res, cb)
{
    try
    {
        res.end(await cb());
    }
    catch (e)
    {
        console.log(e);
        res.end("\x00" + e.stack);
    }
}

function valid_auth_input(username, password)
{
    return typeof username === "string" &&
        /^[a-zA-Z0-9_]{3,24}$/.test(username) &&
        username.toLowerCase() !== "guest" &&
        typeof password === "string" &&
        password.length >= 8 &&
        Buffer.byteLength(password, "utf8") <= 128;
}

async function make_password_hash(password)
{
    const salt = crypto.randomBytes(16);
    const derived = await scrypt(password, salt, 64);
    return `${salt.toString("hex")}:${derived.toString("hex")}`;
}

async function verify_password(password, stored)
{
    if (typeof stored !== "string")
        return false;
    const [saltHex, hashHex] = stored.split(":");
    if (!/^[0-9a-f]{32}$/.test(saltHex || "") ||
        !/^[0-9a-f]{128}$/.test(hashHex || ""))
        return false;
    const expected = Buffer.from(hashHex, "hex");
    const actual = await scrypt(password, Buffer.from(saltHex, "hex"), 64);
    return crypto.timingSafeEqual(actual, expected);
}

const login_attempts = new Map();
const registering_usernames = new Set();
const registering_guest_uuids = new Set();
function auth_rate_limited(username)
{
    const now = Date.now();
    if (login_attempts.size >= 5000)
        for (const [key, attempt] of login_attempts)
            if (now - attempt.started_at >= 15 * 60 * 1000)
                login_attempts.delete(key);
    const attempt = login_attempts.get(username);
    if (!attempt && login_attempts.size >= 5000)
        return true;
    if (!attempt || now - attempt.started_at >= 15 * 60 * 1000)
    {
        login_attempts.set(username, { started_at: now, count: 1 });
        return false;
    }
    attempt.count++;
    return attempt.count > 10;
}

function auth_response(res, status, error)
{
    res.status(status).json({ error });
}

app.post(`${namespace}/account/register`, async (req, res) => {
    const { username, password, guest_uuid, guest_token } = req.body || {};
    if (!valid_auth_input(username, password))
        return auth_response(res, 400,
            "Choose a non-Guest username with 3-24 letters, numbers, or underscores, and a password of at least 8 characters.");
    if (guest_uuid && !is_valid_uuid(guest_uuid))
        return auth_response(res, 400, "The current guest account is invalid. Reload and try again.");

    const displayUsername = username.trim();
    const normalizedUsername = displayUsername.toLowerCase();
    if (auth_rate_limited(normalizedUsername))
        return auth_response(res, 429, "Too many attempts. Try again in 15 minutes.");
    if (database.login_accounts[normalizedUsername])
        return auth_response(res, 409, "That username is already taken.");
    if (registering_usernames.has(normalizedUsername))
        return auth_response(res, 409, "That username is already being registered.");

    const uuid = is_valid_uuid(guest_uuid) ? guest_uuid : crypto.randomUUID();
    if (registering_guest_uuids.has(uuid))
        return auth_response(res, 409, "This guest account is already being registered.");
    registering_usernames.add(normalizedUsername);
    registering_guest_uuids.add(uuid);
    try
    {
        const user = guest_uuid
            ? await db_read_user(uuid, SERVER_SECRET)
            : await db_read_or_create_user(uuid, SERVER_SECRET);
        const suppliedToken = Buffer.from(
            typeof guest_token === "string" ? guest_token : "");
        const expectedToken = Buffer.from(user ? user.password : "");
        if (guest_uuid &&
            (!user || suppliedToken.length !== expectedToken.length ||
             !crypto.timingSafeEqual(suppliedToken, expectedToken)))
            return auth_response(res, 401,
                "Could not verify this guest account. Reload the game and try again.");
        if (!user)
            return auth_response(res, 404, "The guest account was not found.");
        if (user.login_username)
            return auth_response(res, 409, "This guest account already has a username and password.");

        user.login_username = displayUsername;
        user.login_password_hash = await make_password_hash(password);
        user.password = crypto.randomBytes(32).toString("hex");
        database.login_accounts[normalizedUsername] = user.username;
        await write_db_entry(user.username, user);
        saveDatabaseToFile();
        res.status(201).json({
            uuid: user.username,
            token: user.password,
            username: user.login_username
        });
    }
    catch (error)
    {
        console.error("account registration failed", error);
        auth_response(res, 500, "Could not create the account. Please try again.");
    }
    finally
    {
        registering_usernames.delete(normalizedUsername);
        registering_guest_uuids.delete(uuid);
    }
});

app.post(`${namespace}/account/login`, async (req, res) => {
    const { username, password } = req.body || {};
    if (typeof username !== "string" || typeof password !== "string" ||
        !/^[a-zA-Z0-9_]{3,24}$/.test(username) ||
        Buffer.byteLength(password, "utf8") > 128)
        return auth_response(res, 400, "Enter a valid username and password.");

    const normalizedUsername = username.trim().toLowerCase();
    if (auth_rate_limited(normalizedUsername))
        return auth_response(res, 429, "Too many attempts. Try again in 15 minutes.");

    try
    {
        const uuid = database.login_accounts[normalizedUsername];
        const user = uuid ? await db_read_user(uuid, SERVER_SECRET) : null;
        const valid = user &&
            await verify_password(password, user.login_password_hash);
        if (!valid)
            return auth_response(res, 401, "Incorrect username or password.");

        res.json({
            uuid: user.username,
            token: user.password,
            username: user.login_username
        });
    }
    catch (error)
    {
        console.error("account login failed", error);
        auth_response(res, 500, "Could not sign in. Please try again.");
    }
});

app.get(`${namespace}/user_get_server_alias/:alias`, async (req, res) => {
    const {alias} = req.params;
    handle_error(res, async () => {
        if (game_servers[alias])
            return game_servers[alias].rivet_server_id;
        else
            return '';
    });
});


app.use((req, res) => {
    res.status(404).send("404 Not Found\n");
});

const saveDatabaseToFile = () => {
    if (changed)
    {
        changed = false;
        console.log("saving database to file:", databaseFilePath);
        const databaseData = JSON.stringify(database);
        fs.writeFileSync(databaseFilePath, databaseData, "utf8");
    }
};

const server = http.createServer(app);

server.listen(port, () => {
    console.log(`Server running at http://localhost:${port}`);
});

const wss = new WSS.Server({server});
const game_servers = {};
const connected_clients = {};

wss.on("connection", (ws, req) => {
    if (req.url !== `/api/${SERVER_SECRET}`)
       return ws.close();
    const game_server = new GameServer();
    game_server[game_server.alias] = game_server;
    ws.on('message', async (message) => {
        const data = new Uint8Array(message);
        const decoder = new protocol.BinaryReader(data);
        switch(decoder.ReadUint8())
        {
            case 0:
            {
                const uuid = decoder.ReadStringNT();
                const token = decoder.ReadStringNT();
                decoder.ReadStringNT();
                const nonce = decoder.ReadVarUint();
                const pos = decoder.ReadUint8();
                log("attempt init", [uuid]);
                try {
                    let user = await db_read_user(uuid, SERVER_SECRET);
                    if (!user || !is_valid_uuid(uuid) || token !== user.password) {
                        user = await db_read_or_create_user(crypto.randomUUID(), SERVER_SECRET);
                        // log("player force disconnect", [uuid]);
                        // const encoder = new protocol.BinaryWriter();
                        // encoder.WriteUint8(2);
                        // encoder.WriteUint8(pos);
                        // encoder.WriteVarUint(nonce);
                        // ws.send(encoder.data.subarray(0, encoder.at));
                        // break;
                    }
                    write_db_entry(user.username, user);
                    connected_clients[user.username] = new GameClient(
                        user, game_server.alias, nonce,
                        user.login_username || "Guest");
                    game_server.clients[pos] = user.username;
                    const encoder = new protocol.BinaryWriter();
                    encoder.WriteUint8(1);
                    encoder.WriteUint8(pos);
                    connected_clients[user.username].write(encoder);
                    ws.send(encoder.data.subarray(0, encoder.at));
                } catch(e) {
                    console.log(e);
                }
                break;
            }
            case 1:
            {
                const uuid = decoder.ReadStringNT();
                if (connected_clients[uuid] && connected_clients[uuid].server !== game_server.alias)
                    break;
                const pos = game_server.clients.indexOf(uuid);
                if (pos !== -1)
                {
                    log("client delete", [uuid]);
                    const client = connected_clients[uuid];
                    if (!client)
                        break;
                    write_db_entry(client.user.username, client.user);
                    game_server.clients[pos] = 0;
                }
                // delete connected_clients[uuid];
                break;
            }
            case 2:
            {
                const uuid = decoder.ReadStringNT();
                if (!connected_clients[uuid])
                    break;
                if (connected_clients[uuid] && connected_clients[uuid].server !== game_server.alias)
                    break;
                const user = connected_clients[uuid].user;
                user.xp = decoder.ReadFloat64();
                user.checkpoint = decoder.ReadUint8();
                user.petals = {};
                user.failed_crafts = {};
                user.mob_gallery = {};
                let id = decoder.ReadUint8();
                while (id)
                {
                    const rarity = decoder.ReadUint8();
                    const count = decoder.ReadVarUint();
                    user.petals[id+':'+rarity] = count;
                    id = decoder.ReadUint8();
                }
                id = decoder.ReadUint8();
                while (id)
                {
                    const rarity = decoder.ReadUint8();
                    const count = decoder.ReadVarUint();
                    user.failed_crafts[id+':'+rarity] = count;
                    id = decoder.ReadUint8();
                }
                id = decoder.ReadUint8();
                while (id)
                {
                    const rarity = decoder.ReadUint8();
                    const count = decoder.ReadVarUint();
                    user.mob_gallery[(id - 1)+':'+rarity] = count;
                    id = decoder.ReadUint8();
                }
                await write_db_entry(uuid, user);
                break;
            }
            case 3:
            {
                let petals = {};
                let id = decoder.ReadUint8();
                while (id)
                {
                    let rarity = decoder.ReadUint8();
                    petals[`${id}:${rarity}`] ||= 0;
                    petals[`${id}:${rarity}`]++;
                    id = decoder.ReadUint8();
                }

                db_append_petals_to_logs(petals);
                break;
            }
            case 101:
                game_server.rivet_server_id = decoder.ReadStringNT();
                log("server id recv", [game_server.rivet_server_id]);
                break;
        }
    });
    log("game connect", [game_server.alias]);
    game_servers[game_server.alias] = game_server;
    const encoder = new protocol.BinaryWriter();
    encoder.WriteUint8(0);
    encoder.WriteStringNT(game_server.alias);
    ws.send(encoder.data.subarray(0, encoder.at));
    ws.on('close', async () => {
        log("game disconnect", [game_server.alias]);
        for (const uuid of game_server.clients)
        {
            if (connected_clients[uuid] && connected_clients[uuid].server === game_server.alias)
                await write_db_entry(uuid, connected_clients[uuid].user);
            delete connected_clients[uuid];
        }
        delete game_servers[game_server.alias];
    });
});

let quit = false;
const try_save_exit = () =>
{
   if (!quit)
   {
       quit = true;
       saveDatabaseToFile();
   }
   process.exit();
}

for (const error of ["beforeExit", "exit", "SIGTERM", "SIGINT", "uncaughtException"])
    process.on(error, args => { console.log(error, args); try_save_exit() });

setInterval(saveDatabaseToFile, 10000);

setInterval(() =>  {
    // log("player count", [Object.keys(connected_clients).length]);
}, 15000);
