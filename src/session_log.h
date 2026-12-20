// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace aao {
    // Per-session logs. One file per game process session under the project logs/sessions directory:
    // DK2_AAO_<session id>_<version>.log, where the session id is <UTC yyyymmddThhmmssmmmZ>-<pid>-<GUID>.
    // The UTC prefix makes name order chronological. Only names of exactly this form are AAO session logs.
    inline constexpr unsigned sessionLogRetention = 50;
    bool sessionLogName(std::wstring_view name);
    std::wstring sessionLogFileName(std::wstring_view sessionId, std::string_view version);

    // Match logs. One file per successful playable map load, in the `matches` subdirectory of the session
    // log directory: DK2_AAO_MATCH_<session id>_<map load, 4 digits>_<version>.log. The session id leads, so name
    // order is chronological across sessions and the zero-padded load number orders the loads of one session.
    // Every match log record is also in the session log; the match log is a self-contained view of one map load.
    inline constexpr unsigned matchLogRetention = 100;
    inline constexpr unsigned maximumMapLoadNumber = 9999;
    bool matchLogName(std::wstring_view name);
    std::wstring matchLogFileName(std::wstring_view sessionId, unsigned mapLoad, std::string_view version);
    // New match logs name their map and fog setting so a map's logs can be found:
    // DK2_AAO_MATCH_<session id>_<nnnn>_map-<Map>_fog-<on|off|unknown>_<version>.log. The map token keeps letters,
    // digits and '-' (anything else becomes '-'), at most matchMapNameLimit characters, `unknown` when empty. The
    // session id (UTC time, pid and GUID) and the load number keep every name unique; names without the map and fog
    // tokens stay valid.
    inline constexpr size_t matchMapNameLimit = 40;
    inline bool matchMapCharacter(wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'-';
    }
    std::wstring matchMapToken(std::wstring_view map);
    // fog: 1 on, 0 off, negative unknown.
    std::wstring matchLogFileName(std::wstring_view sessionId, unsigned mapLoad, std::wstring_view map, int fog,
                                  std::string_view version);

    struct SessionLogPrune {
        unsigned found = 0;   // recognized session logs, the current one included
        unsigned removed = 0; // oldest inactive logs deleted
        unsigned active = 0;  // deletion refused: the log is open in a running process
    };
    // Keeps the newest `keep` session logs. Never deletes `current`, files that are open in another process (they
    // are opened without delete sharing, so Windows refuses the deletion) or any file of another name.
    SessionLogPrune pruneSessionLogs(const std::filesystem::path &directory, std::wstring_view current,
                                     unsigned keep = sessionLogRetention);
    // The same rule for match logs: only exact match log names, never `current` or a log held by a running process.
    SessionLogPrune pruneMatchLogs(const std::filesystem::path &directory, std::wstring_view current,
                                   unsigned keep = matchLogRetention);

    // The byte locks live in a separate file so readers can open the active log.
    class SessionLog {
    public:
        SessionLog() = default;
        SessionLog(const SessionLog &) = delete;
        SessionLog &operator=(const SessionLog &) = delete;
        ~SessionLog();

        bool openShared(const std::filesystem::path &path, const std::filesystem::path &archive,
                        const wchar_t *sessionId, uint64_t rotationLimit);
        bool openLocal(const std::filesystem::path &path);
        // Creates this session's own log (CREATE_NEW, no delete sharing) in `directory`.
        bool openSession(const std::filesystem::path &directory, const std::wstring &name);
        // Creates one map load's match log the same way; `name` must be a match log name.
        bool openMatch(const std::filesystem::path &directory, const std::wstring &name);
        bool append(std::string_view record, bool flush = false, bool *flushFailed = nullptr);
        void close();
        bool isOpen() const { return output != INVALID_HANDLE_VALUE; }

    private:
        bool openNew(const std::filesystem::path &directory, const std::wstring &name);

        HANDLE output = INVALID_HANDLE_VALUE;
        HANDLE locks = INVALID_HANDLE_VALUE;
    };
}
