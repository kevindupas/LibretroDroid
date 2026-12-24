/*
 *     Copyright (C) 2026  NewGBA contributors
 *
 *     This program is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 *
 *     This program is distributed in the hope that it will be useful,
 *     but WITHOUT ANY WARRANTY; without even the implied warranty of
 *     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *     GNU General Public License for more details.
 *
 *     You should have received a copy of the GNU General Public License
 *     along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "achievements.h"

#include <cstdio>
#include <cstring>
#include <strings.h>

#include "log.h"
#include "libretro/libretro-common/include/libretro.h"

extern "C" {
#include "rcheevos/include/rc_client.h"
#include "rcheevos/include/rc_consoles.h"
#include "rcheevos/include/rc_hash.h"
#include "rcheevos/include/rc_api_runtime.h"
#include "rcheevos/include/rc_api_user.h"
#include "rcheevos/src/rc_libretro.h"
}

namespace libretrodroid {

namespace {

// Memory of the running game, as rcheevos addresses it. Guarded by memoryLock: the library may read
// it from the thread that delivers a web answer while the game is being closed on another.
std::mutex memoryLock;
rc_libretro_memory_regions_t memoryRegions {};
bool memoryReady = false;
void* (*coreMemoryData)(unsigned) = nullptr;
size_t (*coreMemorySize)(unsigned) = nullptr;

void coreMemoryInfo(uint32_t id, rc_libretro_core_memory_info_t* info) {
    info->data = coreMemoryData ? static_cast<uint8_t*>(coreMemoryData(id)) : nullptr;
    info->size = coreMemorySize ? coreMemorySize(id) : 0;
}

void appendJson(std::string& out, const char* text) {
    out += '"';
    for (const char* c = text ? text : ""; *c; c++) {
        switch (*c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(*c) < 0x20) {
                    char escaped[8];
                    snprintf(escaped, sizeof(escaped), "\\u%04x", *c);
                    out += escaped;
                } else {
                    out += *c;
                }
        }
    }
    out += '"';
}

void appendField(std::string& out, const char* name, const char* value, bool last = false) {
    appendJson(out, name);
    out += ':';
    appendJson(out, value);
    if (!last) out += ',';
}

void appendField(std::string& out, const char* name, long long value, bool last = false) {
    appendJson(out, name);
    out += ':';
    out += std::to_string(value);
    if (!last) out += ',';
}

} // namespace

rc_client_t* Achievements::client() {
    std::lock_guard<std::mutex> lock(clientLock);
    if (rcClient == nullptr) {
        rcClient = rc_client_create(&Achievements::readMemory, &Achievements::serverCall);
        rc_client_set_userdata(rcClient, this);
        rc_client_set_event_handler(rcClient, &Achievements::onEvent);
        rc_client_enable_logging(rcClient, RC_CLIENT_LOG_LEVEL_WARN, &Achievements::onLog);
        rc_client_set_hardcore_enabled(rcClient, 0);
    }
    return rcClient;
}

void Achievements::onLog(const char* message, const rc_client_t* client) {
    LOGI("RetroAchievements: %s", message);
}

void Achievements::pushEvent(const std::string& json) {
    std::lock_guard<std::mutex> lock(queueLock);
    events.push_back(json);
}

void Achievements::login(const std::string& username, const std::string& secret, bool password) {
    auto* rc = client();
    if (password) {
        rc_client_begin_login_with_password(rc, username.c_str(), secret.c_str(), &Achievements::onLogin, this);
    } else {
        rc_client_begin_login_with_token(rc, username.c_str(), secret.c_str(), &Achievements::onLogin, this);
    }
}

void Achievements::onLogin(int result, const char* message, rc_client_t* client, void* userdata) {
    auto* self = static_cast<Achievements*>(userdata);
    std::string json = "{";
    appendField(json, "type", "login");
    appendField(json, "ok", result == RC_OK ? 1 : 0);
    // Wrong password or expired token, as opposed to a server that could not be reached.
    appendField(json, "rejected", (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) ? 1 : 0);
    const rc_client_user_t* user = result == RC_OK ? rc_client_get_user_info(client) : nullptr;
    if (user != nullptr) {
        char avatar[256] = "";
        rc_client_user_get_image_url(user, avatar, sizeof(avatar));
        appendField(json, "username", user->username);
        appendField(json, "displayName", user->display_name);
        appendField(json, "token", user->token);
        appendField(json, "avatar", avatar);
        appendField(json, "score", (long long) user->score_softcore);
    }
    appendField(json, "message", message, true);
    json += "}";
    self->pushEvent(json);
}

void Achievements::logout() {
    {
        std::lock_guard<std::mutex> lock(clientLock);
        if (rcClient == nullptr) return;
    }
    gameActive = false;
    rc_client_logout(rcClient);
}

void Achievements::loadGame(
    const std::string& hash,
    unsigned consoleId,
    const retro_memory_map* memoryMap,
    void* (*getMemoryData)(unsigned),
    size_t (*getMemorySize)(unsigned)
) {
    auto* rc = client();
    if (rc_client_get_user_info(rc) == nullptr) return;
    {
        std::lock_guard<std::mutex> lock(memoryLock);
        if (memoryReady) rc_libretro_memory_destroy(&memoryRegions);
        coreMemoryData = getMemoryData;
        coreMemorySize = getMemorySize;
        memoryReady = rc_libretro_memory_init(&memoryRegions, memoryMap, &coreMemoryInfo, consoleId) != 0;
        LOGI("RetroAchievements: memory for console %u: ready=%d, %u regions, %u bytes, core map %s", consoleId, memoryReady ? 1 : 0, memoryRegions.count, (unsigned) memoryRegions.total_size, memoryMap ? "given" : "absent");
    }
    rc_client_begin_load_game(rc, hash.c_str(), &Achievements::onGameLoaded, this);
}

void Achievements::onGameLoaded(int result, const char* message, rc_client_t* client, void* userdata) {
    auto* self = static_cast<Achievements*>(userdata);
    self->gameActive = result == RC_OK && rc_client_is_game_loaded(client);
    std::string json = "{";
    appendField(json, "type", "game");
    appendField(json, "ok", result == RC_OK ? 1 : 0);
    // The server answered, and does not know this ROM: nothing to retry.
    appendField(json, "unknown", result == RC_NO_GAME_LOADED ? 1 : 0);
    appendField(json, "message", message, true);
    json += "}";
    self->pushEvent(json);
}

void Achievements::unloadGame() {
    gameActive = false;
    {
        std::lock_guard<std::mutex> lock(clientLock);
        if (rcClient == nullptr) return;
    }
    rc_client_unload_game(rcClient);
    std::lock_guard<std::mutex> lock(memoryLock);
    if (memoryReady) rc_libretro_memory_destroy(&memoryRegions);
    memoryReady = false;
    coreMemoryData = nullptr;
    coreMemorySize = nullptr;
}

void Achievements::doFrame() {
    if (gameActive) rc_client_do_frame(rcClient);
}

void Achievements::idle() {
    std::lock_guard<std::mutex> lock(clientLock);
    if (rcClient != nullptr) rc_client_idle(rcClient);
}

void Achievements::resetProgress() {
    if (gameActive) rc_client_deserialize_progress_sized(rcClient, nullptr, 0);
}

uint32_t Achievements::readMemory(uint32_t address, uint8_t* buffer, uint32_t count, rc_client_t* client) {
    std::lock_guard<std::mutex> lock(memoryLock);
    if (!memoryReady) return 0;
    return rc_libretro_memory_read(&memoryRegions, address, buffer, count);
}

void Achievements::serverCall(
    const rc_api_request_t* request,
    void (*callback)(const rc_api_server_response_t*, void*),
    void* data,
    rc_client_t* client
) {
    static_cast<Achievements*>(rc_client_get_userdata(client))->queueRequest(request, callback, data);
}

void Achievements::queueRequest(const rc_api_request_t* request, void (*callback)(const rc_api_server_response_t*, void*), void* data) {
    std::lock_guard<std::mutex> lock(queueLock);
    int id = ++nextRequestId;
    pending[id] = Pending { callback, data };
    std::string json = "{";
    appendField(json, "id", (long long) id);
    appendField(json, "url", request->url);
    appendField(json, "post", request->post_data);
    appendField(json, "contentType", request->content_type, true);
    json += "}";
    requests.push_back(json);
}

void Achievements::respond(int id, int status, const std::string& body) {
    Pending call {};
    {
        std::lock_guard<std::mutex> lock(queueLock);
        auto found = pending.find(id);
        if (found == pending.end()) return;
        call = found->second;
        pending.erase(found);
    }
    rc_api_server_response_t response {};
    response.body = body.data();
    response.body_length = body.size();
    // No answer at all: the library keeps what must not be lost (an unlock) and tries again.
    response.http_status_code = status > 0 ? status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    call.callback(&response, call.data);
}

namespace {

struct LibraryMatch {
    std::string hash;
    uint32_t id;
    std::string title;
    std::string icon;
    uint32_t total;
    uint32_t points;
    uint32_t unlocked;
    /** False: the site knows this dump but its achievements were made for another version of the game. */
    bool supported;
};

struct LibrarySync {
    Achievements* self;
    unsigned console;
    std::vector<std::string> wanted;
    std::vector<LibraryMatch> matches;
};

std::string libraryEvent(const LibrarySync& sync, bool ok) {
    std::string json = "{";
    appendField(json, "type", "library");
    appendField(json, "ok", ok ? 1 : 0);
    appendField(json, "console", (long long) sync.console);
    json += "\"games\":[";
    for (size_t i = 0; ok && i < sync.matches.size(); i++) {
        const LibraryMatch& match = sync.matches[i];
        if (i > 0) json += ',';
        json += "{";
        appendField(json, "hash", match.hash.c_str());
        appendField(json, "id", (long long) match.id);
        appendField(json, "title", match.title.c_str());
        appendField(json, "icon", match.icon.c_str());
        appendField(json, "total", (long long) match.total);
        appendField(json, "points", (long long) match.points);
        appendField(json, "supported", match.supported ? 1 : 0);
        appendField(json, "unlocked", (long long) match.unlocked, true);
        json += "}";
    }
    json += "]}";
    return json;
}

} // namespace

void Achievements::syncLibrary(unsigned consoleId, const std::vector<std::string>& hashes) {
    auto* rc = client();
    auto* sync = new LibrarySync { this, consoleId, hashes, {} };
    if (rc_client_get_user_info(rc) == nullptr || hashes.empty()) {
        pushEvent(libraryEvent(*sync, false));
        delete sync;
        return;
    }
    // First every game of the console with its hashes, then how far the user is in each.
    rc_client_begin_fetch_game_list(rc, consoleId, [](int result, const char* message, rc_client_game_list_t* list, rc_client_t* client, void* userdata) {
        auto* sync = static_cast<LibrarySync*>(userdata);
        if (result != RC_OK || list == nullptr) {
            sync->self->pushEvent(libraryEvent(*sync, false));
            delete sync;
            return;
        }
        LOGI("RetroAchievements: console %u has %u games, looking for %zu ROMs", sync->console, list->num_entries, sync->wanted.size());
        for (uint32_t i = 0; i < list->num_entries; i++) {
            const rc_client_game_list_entry_t& entry = list->entries[i];
            // Says why a ROM of the library is left out: known but unsupported dump, or a game without achievements.
            for (uint32_t h = 0; h < entry.num_unsupported_hashes; h++) {
                for (const std::string& wanted : sync->wanted) {
                    if (entry.unsupported_hashes[h] != nullptr && strcasecmp(wanted.c_str(), entry.unsupported_hashes[h]) == 0) {
                        LOGI("RetroAchievements: %s is an unsupported dump of %s", wanted.c_str(), entry.name ? entry.name : "?");
                        // Listed all the same, flagged: the player sees the game and why nothing unlocks.
                        if (entry.num_achievements > 0) {
                            sync->matches.push_back(LibraryMatch {
                                wanted, entry.id, entry.name ? entry.name : "", entry.image_url ? entry.image_url : "",
                                entry.num_achievements, entry.points, 0, false
                            });
                        }
                    }
                }
            }
            if (entry.num_achievements == 0) {
                for (uint32_t h = 0; h < entry.num_supported_hashes; h++) {
                    for (const std::string& wanted : sync->wanted) {
                        if (entry.supported_hashes[h] != nullptr && strcasecmp(wanted.c_str(), entry.supported_hashes[h]) == 0) {
                            LOGI("RetroAchievements: %s is %s, which has no achievements", wanted.c_str(), entry.name ? entry.name : "?");
                        }
                    }
                }
                continue;
            }
            for (uint32_t h = 0; h < entry.num_supported_hashes; h++) {
                const char* hash = entry.supported_hashes[h];
                if (hash == nullptr) continue;
                for (const std::string& wanted : sync->wanted) {
                    if (strcasecmp(wanted.c_str(), hash) != 0) continue;
                    sync->matches.push_back(LibraryMatch {
                        wanted, entry.id, entry.name ? entry.name : "", entry.image_url ? entry.image_url : "",
                        entry.num_achievements, entry.points, 0, true
                    });
                }
            }
        }
        rc_client_destroy_game_list(list);
        for (const std::string& wanted : sync->wanted) {
            bool found = false;
            for (const LibraryMatch& match : sync->matches) found = found || match.hash == wanted;
            LOGI("RetroAchievements: %s %s", wanted.c_str(), found ? "has achievements" : "is not a game with achievements here");
        }
        if (sync->matches.empty()) {
            sync->self->pushEvent(libraryEvent(*sync, true));
            delete sync;
            return;
        }
        rc_client_begin_fetch_all_user_progress(client, sync->console, [](int result, const char* message, rc_client_all_user_progress_t* progress, rc_client_t* client, void* userdata) {
            auto* sync = static_cast<LibrarySync*>(userdata);
            // Without the progress, the games are still worth listing: counts stay at zero until one is played.
            if (result == RC_OK && progress != nullptr) {
                for (uint32_t i = 0; i < progress->num_entries; i++) {
                    for (LibraryMatch& match : sync->matches) {
                        if (match.supported && match.id == progress->entries[i].game_id) match.unlocked = progress->entries[i].num_unlocked_achievements;
                    }
                }
            }
            if (progress != nullptr) rc_client_destroy_all_user_progress(progress);
            sync->self->pushEvent(libraryEvent(*sync, true));
            delete sync;
        }, sync);
    }, sync);
}

namespace {

struct InfoAchievement {
    uint32_t id;
    uint32_t points;
    uint32_t kind;
    int rarity;
    bool unlocked;
    std::string title;
    std::string description;
    std::string badge;
    std::string badgeLocked;
};

struct GameInfo {
    Achievements* self;
    uint32_t gameId;
    std::string username;
    std::string token;
    std::vector<InfoAchievement> achievements;
};

void finishGameInfo(GameInfo* info, bool ok) {
    std::string json = "{";
    appendField(json, "type", "gameinfo");
    appendField(json, "ok", ok ? 1 : 0);
    appendField(json, "id", (long long) info->gameId);
    json += "\"achievements\":[";
    for (size_t i = 0; ok && i < info->achievements.size(); i++) {
        const InfoAchievement& achievement = info->achievements[i];
        if (i > 0) json += ',';
        json += "{";
        appendField(json, "id", (long long) achievement.id);
        appendField(json, "title", achievement.title.c_str());
        appendField(json, "description", achievement.description.c_str());
        appendField(json, "points", (long long) achievement.points);
        appendField(json, "unlocked", achievement.unlocked ? 1 : 0);
        appendField(json, "kind", (long long) achievement.kind);
        appendField(json, "rarity", (long long) achievement.rarity);
        appendField(json, "badge", achievement.badge.c_str());
        appendField(json, "badgeLocked", achievement.badgeLocked.c_str(), true);
        json += "}";
    }
    json += "]}";
    info->self->pushEvent(json);
    delete info;
}

void onGameUnlocks(const rc_api_server_response_t* server, void* data) {
    auto* info = static_cast<GameInfo*>(data);
    rc_api_fetch_user_unlocks_response_t response {};
    // Without the unlocks the list is still right, only all locked: better than no list.
    if (rc_api_process_fetch_user_unlocks_server_response(&response, server) == RC_OK) {
        for (uint32_t i = 0; i < response.num_achievement_ids; i++) {
            for (InfoAchievement& achievement : info->achievements) {
                if (achievement.id == response.achievement_ids[i]) achievement.unlocked = true;
            }
        }
    }
    rc_api_destroy_fetch_user_unlocks_response(&response);
    finishGameInfo(info, true);
}

void onGameSets(const rc_api_server_response_t* server, void* data) {
    auto* info = static_cast<GameInfo*>(data);
    rc_api_fetch_game_sets_response_t response {};
    int result = rc_api_process_fetch_game_sets_server_response(&response, server);
    if (result == RC_OK) {
        for (uint32_t s = 0; s < response.num_sets; s++) {
            const rc_api_achievement_set_definition_t& set = response.sets[s];
            if (set.type != RC_ACHIEVEMENT_SET_TYPE_CORE) continue;
            for (uint32_t i = 0; i < set.num_achievements; i++) {
                const rc_api_achievement_definition_t& definition = set.achievements[i];
                if (definition.category != RC_ACHIEVEMENT_CATEGORY_CORE) continue;
                info->achievements.push_back(InfoAchievement {
                    definition.id, definition.points, definition.type, (int) (definition.rarity * 10.0f), false,
                    definition.title ? definition.title : "", definition.description ? definition.description : "",
                    definition.badge_url ? definition.badge_url : "", definition.badge_locked_url ? definition.badge_locked_url : ""
                });
            }
        }
    }
    rc_api_destroy_fetch_game_sets_response(&response);
    if (result != RC_OK || info->achievements.empty()) {
        finishGameInfo(info, false);
        return;
    }
    rc_api_fetch_user_unlocks_request_t params {};
    params.username = info->username.c_str();
    params.api_token = info->token.c_str();
    params.game_id = info->gameId;
    params.hardcore = 0;
    rc_api_request_t request {};
    if (rc_api_init_fetch_user_unlocks_request(&request, &params) != RC_OK) {
        finishGameInfo(info, true);
        return;
    }
    info->self->queueRequest(&request, &onGameUnlocks, info);
    rc_api_destroy_request(&request);
}

} // namespace

void Achievements::fetchGame(unsigned raGameId) {
    const rc_client_user_t* user = rc_client_get_user_info(client());
    auto* info = new GameInfo { this, raGameId, "", "", {} };
    if (user == nullptr || user->token == nullptr) {
        finishGameInfo(info, false);
        return;
    }
    info->username = user->username;
    info->token = user->token;
    rc_api_fetch_game_sets_request_t params {};
    params.username = info->username.c_str();
    params.api_token = info->token.c_str();
    params.game_id = raGameId;
    rc_api_request_t request {};
    if (rc_api_init_fetch_game_sets_request(&request, &params) != RC_OK) {
        finishGameInfo(info, false);
        return;
    }
    queueRequest(&request, &onGameSets, info);
    rc_api_destroy_request(&request);
}

std::string Achievements::takeRequests() {
    std::lock_guard<std::mutex> lock(queueLock);
    std::string json = "[";
    for (size_t i = 0; i < requests.size(); i++) {
        if (i > 0) json += ',';
        json += requests[i];
    }
    json += "]";
    requests.clear();
    return json;
}

std::string Achievements::takeEvents() {
    std::lock_guard<std::mutex> lock(queueLock);
    std::string json = "[";
    for (size_t i = 0; i < events.size(); i++) {
        if (i > 0) json += ',';
        json += events[i];
    }
    json += "]";
    events.clear();
    return json;
}

void Achievements::onEvent(const rc_client_event_t* event, rc_client_t* client) {
    auto* self = static_cast<Achievements*>(rc_client_get_userdata(client));
    std::string json = "{";
    switch (event->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
            const rc_client_achievement_t* achievement = event->achievement;
            LOGI("RetroAchievements: unlocked %u %s", achievement->id, achievement->title);
            appendField(json, "type", "unlock");
            appendField(json, "id", (long long) achievement->id);
            appendField(json, "title", achievement->title);
            appendField(json, "description", achievement->description);
            appendField(json, "points", (long long) achievement->points);
            appendField(json, "badge", achievement->badge_url, true);
            break;
        }
        case RC_CLIENT_EVENT_GAME_COMPLETED:
            appendField(json, "type", "completed", true);
            break;
        // A challenge is on (finish the level without being hit, for instance): its badge stays on screen
        // until it is won or lost.
        case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW:
        case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_HIDE:
            appendField(json, "type", "challenge");
            appendField(json, "ok", event->type == RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW ? 1 : 0);
            appendField(json, "id", (long long) event->achievement->id);
            appendField(json, "title", event->achievement->title);
            appendField(json, "badge", event->achievement->badge_url, true);
            break;
        // A counted achievement moved forward ("37/100").
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
            appendField(json, "type", "progress");
            appendField(json, "ok", (long long) 1);
            appendField(json, "id", (long long) event->achievement->id);
            appendField(json, "title", event->achievement->title);
            appendField(json, "message", event->achievement->measured_progress);
            appendField(json, "badge", event->achievement->badge_url, true);
            break;
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_HIDE:
            appendField(json, "type", "progress");
            appendField(json, "ok", (long long) 0, true);
            break;
        case RC_CLIENT_EVENT_SERVER_ERROR:
            appendField(json, "type", "error");
            appendField(json, "message", event->server_error ? event->server_error->error_message : "", true);
            break;
        case RC_CLIENT_EVENT_DISCONNECTED:
            appendField(json, "type", "disconnected", true);
            break;
        case RC_CLIENT_EVENT_RECONNECTED:
            appendField(json, "type", "reconnected", true);
            break;
        default:
            // Leaderboards only run in hardcore mode, which this app does not offer.
            return;
    }
    json += "}";
    self->pushEvent(json);
}

std::string Achievements::snapshot() {
    {
        std::lock_guard<std::mutex> lock(clientLock);
        if (rcClient == nullptr) return "null";
    }
    const rc_client_game_t* game = rc_client_get_game_info(rcClient);
    if (game == nullptr || game->id == 0) return "null";

    rc_client_user_game_summary_t summary {};
    rc_client_get_user_game_summary(rcClient, &summary);

    std::string json = "{";
    appendField(json, "id", (long long) game->id);
    appendField(json, "title", game->title);
    appendField(json, "icon", game->badge_url);
    appendField(json, "total", (long long) summary.num_core_achievements);
    appendField(json, "unlocked", (long long) summary.num_unlocked_achievements);
    appendField(json, "points", (long long) summary.points_core);
    appendField(json, "pointsUnlocked", (long long) summary.points_unlocked);
    json += "\"achievements\":[";

    rc_client_achievement_list_t* list = rc_client_create_achievement_list(
        rcClient, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE
    );
    bool first = true;
    if (list != nullptr) {
        for (uint32_t b = 0; b < list->num_buckets; b++) {
            const rc_client_achievement_bucket_t& bucket = list->buckets[b];
            for (uint32_t i = 0; i < bucket.num_achievements; i++) {
                const rc_client_achievement_t* achievement = bucket.achievements[i];
                if (!first) json += ',';
                first = false;
                json += "{";
                appendField(json, "id", (long long) achievement->id);
                appendField(json, "title", achievement->title);
                appendField(json, "description", achievement->description);
                appendField(json, "points", (long long) achievement->points);
                appendField(json, "unlocked", achievement->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE ? 1 : 0);
                appendField(json, "unlockTime", (long long) achievement->unlock_time);
                appendField(json, "supported", bucket.bucket_type != RC_CLIENT_ACHIEVEMENT_BUCKET_UNSUPPORTED ? 1 : 0);
                appendField(json, "kind", (long long) achievement->type);
                // Share of players who have it, in tenths of a percent.
                appendField(json, "rarity", (long long) (achievement->rarity * 10.0f));
                appendField(json, "progress", achievement->measured_progress);
                appendField(json, "badge", achievement->badge_url);
                appendField(json, "badgeLocked", achievement->badge_locked_url, true);
                json += "}";
            }
        }
        rc_client_destroy_achievement_list(list);
    }
    json += "]}";
    return json;
}

std::string Achievements::hashFile(unsigned consoleId, const std::string& path) {
    char hash[33] = "";
    return rc_hash_generate_from_file(hash, consoleId, path.c_str()) ? std::string(hash) : std::string();
}

std::string Achievements::userAgentClause() {
    char clause[64] = "";
    rc_client_get_user_agent_clause(client(), clause, sizeof(clause));
    return clause;
}

} //namespace libretrodroid
