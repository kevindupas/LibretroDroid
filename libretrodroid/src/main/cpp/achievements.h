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

#ifndef LIBRETRODROID_ACHIEVEMENTS_H
#define LIBRETRODROID_ACHIEVEMENTS_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct rc_client_t;
struct rc_client_event_t;
struct rc_api_request_t;
struct rc_api_server_response_t;
struct retro_memory_map;

namespace libretrodroid {

/**
 * NewGBA: RetroAchievements, on top of the official rcheevos client.
 *
 * The library decides everything (protocol, unlock rules, retries); this class only gives it what it
 * cannot do alone: the memory of the console, and a way to reach the server. Nothing here calls into
 * Java. Web requests and events are queued, and the app collects them: it sends the requests itself
 * and hands the answers back.
 *
 * Softcore only: save states, rewind, cheats and fast forward stay available.
 */
class Achievements {
public:
    static Achievements& getInstance() {
        static Achievements instance;
        return instance;
    }
    Achievements(Achievements const&) = delete;
    void operator=(Achievements const&) = delete;

    /** [secret] is the password when [password] is true, otherwise a token from an earlier login. */
    void login(const std::string& username, const std::string& secret, bool password);
    void logout();

    /**
     * Starts achievements for the game the core has just loaded. [hash] is the RetroAchievements hash
     * of the ROM, [consoleId] an RC_CONSOLE_ id. Call under the core lock.
     */
    void loadGame(
        const std::string& hash,
        unsigned consoleId,
        const retro_memory_map* memoryMap,
        void* (*getMemoryData)(unsigned),
        size_t (*getMemorySize)(unsigned)
    );
    /** The core is about to unload the game: its memory must not be read any more. */
    void unloadGame();

    /** After each emulated frame. */
    void doFrame();
    /** Now and then while the game is paused: retries and keep-alive. */
    void idle();
    /** A state was loaded or the game rewound: counters started before it mean nothing now. */
    void resetProgress();

    /**
     * Looks up which of the ROMs in [hashes] (RetroAchievements hashes, lower case) have achievements on
     * [consoleId], and how far the user is in each. Answers with a "library" event. Needs a logged in user.
     */
    void syncLibrary(unsigned consoleId, const std::vector<std::string>& hashes);

    /**
     * Fetches the achievements of game [raGameId] and which ones the user has, without loading the game.
     * Answers with a "gameinfo" event. Needs a logged in user.
     */
    void fetchGame(unsigned raGameId);

    /** Queues a web request for the app; [callback] gets the answer. */
    void queueRequest(const rc_api_request_t* request, void (*callback)(const rc_api_server_response_t*, void*), void* data);

    /** Web requests waiting to be sent, as a JSON array of {id, url, post, contentType}. Empties the queue. */
    std::string takeRequests();
    /** Answer to request [id]. [status] is the HTTP status, or 0 when the server could not be reached. */
    void respond(int id, int status, const std::string& body);
    /** What happened since the last call, as a JSON array. Empties the queue. */
    std::string takeEvents();
    /** Game, progress and achievements as JSON; "null" when no game with achievements is loaded. */
    std::string snapshot();
    /**
     * RetroAchievements hash of the ROM file at [path] for [consoleId], or an empty string. Most
     * consoles hash the whole file; the DS hashes its header, both programs and the icon.
     */
    static std::string hashFile(unsigned consoleId, const std::string& path);

    /** Queues an event for the app. */
    void pushEvent(const std::string& json);

    /** What the server expects at the end of the User-Agent. */
    std::string userAgentClause();

private:
    Achievements() = default;

    struct Pending {
        void (*callback)(const rc_api_server_response_t*, void*);
        void* data;
    };

    rc_client_t* client();

    static uint32_t readMemory(uint32_t address, uint8_t* buffer, uint32_t count, rc_client_t* client);
    static void serverCall(
        const rc_api_request_t* request,
        void (*callback)(const rc_api_server_response_t*, void*),
        void* data,
        rc_client_t* client
    );
    static void onEvent(const rc_client_event_t* event, rc_client_t* client);
    static void onLogin(int result, const char* message, rc_client_t* client, void* userdata);
    static void onGameLoaded(int result, const char* message, rc_client_t* client, void* userdata);
    static void onLog(const char* message, const rc_client_t* client);

    std::mutex clientLock;
    rc_client_t* rcClient = nullptr;
    std::atomic<bool> gameActive { false };

    std::mutex queueLock;
    int nextRequestId = 0;
    std::unordered_map<int, Pending> pending;
    std::deque<std::string> requests;
    std::deque<std::string> events;
};

} //namespace libretrodroid

#endif //LIBRETRODROID_ACHIEVEMENTS_H
