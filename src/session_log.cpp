// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "session_log.h"

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <vector>

namespace {
    constexpr DWORD operationByte = 0;
    constexpr DWORD activeSessionByte = 1;
    constexpr DWORD shareReadWrite = FILE_SHARE_READ | FILE_SHARE_WRITE;

    bool lock(HANDLE handle, DWORD offset, DWORD flags) {
        OVERLAPPED range{};
        range.Offset = offset;
        return LockFileEx(handle, flags | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range);
    }

    void unlock(HANDLE handle, DWORD offset) {
        OVERLAPPED range{};
        range.Offset = offset;
        UnlockFileEx(handle, 0, 1, 0, &range);
    }

    bool lockOperation(HANDLE handle) {
        const auto start = GetTickCount64();
        do {
            if (lock(handle, operationByte, LOCKFILE_EXCLUSIVE_LOCK)) return true;
            if (GetLastError() != ERROR_LOCK_VIOLATION) return false;
            Sleep(1);
        } while (GetTickCount64() - start < 100);
        return false;
    }

    class ScopedOperation {
    public:
        explicit ScopedOperation(HANDLE file, bool wait = true)
            : handle(file), locked(wait ? lockOperation(file) : lock(file, operationByte, LOCKFILE_EXCLUSIVE_LOCK)) {}
        ~ScopedOperation() { if (locked) unlock(handle, operationByte); }
        bool acquired() const { return locked; }

    private:
        HANDLE handle;
        bool locked;
    };

    void rotate(const std::filesystem::path &path, const std::filesystem::path &archive,
                const wchar_t *sessionId, uint64_t limit) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size < limit) return;

        std::filesystem::create_directories(archive, error);
        if (error) return;
        auto name = path.stem().wstring() + L"-" + sessionId + path.extension().wstring();
        // MoveFileW leaves both files untouched on a name collision.
        MoveFileW(path.c_str(), (archive / name).c_str());
    }

    bool appendAtEnd(HANDLE handle, const char *data, DWORD size) {
        LARGE_INTEGER end{};
        if (!SetFilePointerEx(handle, end, nullptr, FILE_END)) return false;
        DWORD written = 0;
        if (!WriteFile(handle, data, size, &written, nullptr)) return false;
        if (written == size) return true;
        WriteFile(handle, "\n", 1, &written, nullptr);
        return false;
    }

    bool separatePartialTail(HANDLE handle) {
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(handle, &size)) return false;
        if (!size.QuadPart) return true;
        LARGE_INTEGER last{};
        last.QuadPart = -1;
        char byte = 0;
        DWORD read = 0;
        return SetFilePointerEx(handle, last, nullptr, FILE_END) &&
            ReadFile(handle, &byte, 1, &read, nullptr) && read == 1 &&
            (byte == '\n' || appendAtEnd(handle, "\n", 1));
    }

    // Name parsing for session logs. Each helper advances `at` past what it accepts.
    bool digits(std::wstring_view text, size_t &at, size_t count) {
        for (size_t i = 0; i < count; ++i, ++at)
            if (at >= text.size() || text[at] < L'0' || text[at] > L'9') return false;
        return true;
    }

    bool literal(std::wstring_view text, size_t &at, std::wstring_view expected) {
        if (text.substr(at, expected.size()) != expected) return false;
        at += expected.size();
        return true;
    }

    bool hex(wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F') || (c >= L'a' && c <= L'f');
    }

    bool guid(std::wstring_view text, size_t &at) {
        constexpr size_t groups[] = {8, 4, 4, 4, 12};
        for (size_t group = 0; group < std::size(groups); ++group) {
            if (group && !literal(text, at, L"-")) return false;
            for (size_t i = 0; i < groups[group]; ++i, ++at)
                if (at >= text.size() || !hex(text[at])) return false;
        }
        return true;
    }

    bool versionCharacter(wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'.' || c == L'-';
    }

    // <yyyymmdd>T<hhmmssmmm>Z-<pid>-<GUID>
    bool sessionIdentifier(std::wstring_view text, size_t &at) {
        if (!digits(text, at, 8) || !literal(text, at, L"T") || !digits(text, at, 9) || !literal(text, at, L"Z-"))
            return false;
        const size_t pid = at;
        while (at < text.size() && text[at] >= L'0' && text[at] <= L'9') ++at;
        return at != pid && at - pid <= 10 && literal(text, at, L"-") && guid(text, at);
    }

    // _<version>.log up to the end of the name.
    bool versionSuffix(std::wstring_view name, size_t at) {
        constexpr std::wstring_view extension = L".log";
        if (!literal(name, at, L"_") || name.size() < at + 1 + extension.size() ||
            name.substr(name.size() - extension.size()) != extension) return false;
        const auto version = name.substr(at, name.size() - extension.size() - at);
        return version.size() <= 64 && std::all_of(version.begin(), version.end(), versionCharacter);
    }

    void appendVersion(std::wstring &name, std::string_view version) {
        // VERSION is ASCII; anything else is replaced so the name stays recognizable.
        for (const char c : version) name += versionCharacter(wchar_t(c)) ? wchar_t(c) : L'-';
        if (version.empty()) name += L"unknown";
        name += L".log";
    }

    aao::SessionLogPrune pruneLogs(const std::filesystem::path &directory, std::wstring_view current, unsigned keep,
                                   const wchar_t *pattern, bool (*recognized)(std::wstring_view)) {
        aao::SessionLogPrune result;
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW entry{};
        const auto search = directory / pattern;
        const HANDLE find = FindFirstFileW(search.c_str(), &entry);
        if (find == INVALID_HANDLE_VALUE) return result;
        do {
            // Only regular files whose name is exactly a recognized log name; never directories or other files.
            if (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if (recognized(entry.cFileName)) names.emplace_back(entry.cFileName);
        } while (FindNextFileW(find, &entry));
        FindClose(find);
        result.found = unsigned(names.size());
        if (names.size() <= keep) return result;
        // The UTC timestamp leads the session id, so name order is creation order.
        std::sort(names.begin(), names.end());
        size_t excess = names.size() - keep;
        for (const auto &name : names) {
            if (!excess) break;
            if (name == current) continue;
            // A running process holds its log open without FILE_SHARE_DELETE, so its deletion fails.
            if (DeleteFileW((directory / name).c_str())) {
                ++result.removed;
                --excess;
            } else {
                ++result.active;
            }
        }
        return result;
    }
}

bool aao::sessionLogName(std::wstring_view name) {
    // DK2_AAO_<yyyymmdd>T<hhmmssmmm>Z-<pid>-<GUID>_<version>.log
    size_t at = 0;
    return literal(name, at, L"DK2_AAO_") && sessionIdentifier(name, at) && versionSuffix(name, at);
}

bool aao::matchLogName(std::wstring_view name) {
    // DK2_AAO_MATCH_<yyyymmdd>T<hhmmssmmm>Z-<pid>-<GUID>_<nnnn>_<version>.log and
    // DK2_AAO_MATCH_<...>_<nnnn>_map-<Map>_fog-<on|off|unknown>_<version>.log; both are recognized.
    size_t at = 0;
    if (!literal(name, at, L"DK2_AAO_MATCH_") || !sessionIdentifier(name, at) || !literal(name, at, L"_") ||
        !digits(name, at, 4)) return false;
    if (literal(name, at, L"_map-")) {
        const size_t start = at;
        while (at < name.size() && matchMapCharacter(name[at])) ++at;
        if (at == start || at - start > matchMapNameLimit || !literal(name, at, L"_fog-")) return false;
        if (!literal(name, at, L"unknown") && !literal(name, at, L"off") && !literal(name, at, L"on")) return false;
    }
    return versionSuffix(name, at);
}

std::wstring aao::matchMapToken(std::wstring_view map) {
    // ASCII letters, digits and '-' only: the name stays one token between its '_' separators on every file system.
    std::wstring token;
    for (const wchar_t c : map) {
        if (token.size() >= matchMapNameLimit) break;
        token += matchMapCharacter(c) ? c : L'-';
    }
    while (!token.empty() && token.back() == L'-') token.pop_back();
    size_t lead = 0;
    while (lead < token.size() && token[lead] == L'-') ++lead;
    token.erase(0, lead);
    return token.empty() ? std::wstring(L"unknown") : token;
}

std::wstring aao::matchLogFileName(std::wstring_view sessionId, unsigned mapLoad, std::wstring_view map, int fog,
                                   std::string_view version) {
    std::wstring name = matchLogFileName(sessionId, mapLoad, version);
    // Insert the map and fog tokens before the version suffix of the name without them.
    const size_t suffix = name.rfind(L'_');
    std::wstring tokens = L"_map-" + matchMapToken(map) + L"_fog-" +
        (fog < 0 ? L"unknown" : fog ? L"on" : L"off");
    name.insert(suffix, tokens);
    return name;
}

std::wstring aao::sessionLogFileName(std::wstring_view sessionId, std::string_view version) {
    std::wstring name = L"DK2_AAO_";
    name.append(sessionId);
    name += L'_';
    appendVersion(name, version);
    return name;
}

std::wstring aao::matchLogFileName(std::wstring_view sessionId, unsigned mapLoad, std::string_view version) {
    // A number outside 1..9999 yields a name that matchLogName rejects, so openMatch refuses it.
    wchar_t load[16];
    std::swprintf(load, std::size(load), L"%04u", mapLoad);
    std::wstring name = L"DK2_AAO_MATCH_";
    name.append(sessionId);
    name += L'_';
    name += mapLoad && mapLoad <= maximumMapLoadNumber ? load : L"invalid";
    name += L'_';
    appendVersion(name, version);
    return name;
}

aao::SessionLogPrune aao::pruneSessionLogs(const std::filesystem::path &directory, std::wstring_view current,
                                           unsigned keep) {
    return pruneLogs(directory, current, keep, L"DK2_AAO_*.log", sessionLogName);
}

aao::SessionLogPrune aao::pruneMatchLogs(const std::filesystem::path &directory, std::wstring_view current,
                                         unsigned keep) {
    return pruneLogs(directory, current, keep, L"DK2_AAO_MATCH_*.log", matchLogName);
}

aao::SessionLog::~SessionLog() { close(); }

bool aao::SessionLog::openShared(const std::filesystem::path &path,
                                const std::filesystem::path &archive,
                                const wchar_t *sessionId, uint64_t rotationLimit) {
    close();
    auto lockPath = path;
    lockPath += L".lock";
    locks = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, shareReadWrite,
                        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locks == INVALID_HANDLE_VALUE) return false;
    {
        ScopedOperation operation(locks);
        if (operation.acquired()) {
            if (lock(locks, activeSessionByte, LOCKFILE_EXCLUSIVE_LOCK)) {
                rotate(path, archive, sessionId, rotationLimit);
                unlock(locks, activeSessionByte);
            }
            if (lock(locks, activeSessionByte, 0)) {
                output = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, shareReadWrite,
                                     nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (isOpen() && !separatePartialTail(output)) {
                    CloseHandle(output);
                    output = INVALID_HANDLE_VALUE;
                }
            }
        }
    }
    if (!isOpen()) close();
    return isOpen();
}

bool aao::SessionLog::openLocal(const std::filesystem::path &path) {
    close();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    output = CreateFileW(path.c_str(), GENERIC_WRITE, shareReadWrite, nullptr,
                         CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    return isOpen();
}

bool aao::SessionLog::openSession(const std::filesystem::path &directory, const std::wstring &name) {
    close();
    return sessionLogName(name) && openNew(directory, name);
}

bool aao::SessionLog::openMatch(const std::filesystem::path &directory, const std::wstring &name) {
    close();
    return matchLogName(name) && openNew(directory, name);
}

bool aao::SessionLog::openNew(const std::filesystem::path &directory, const std::wstring &name) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) return false;
    // Readers may open the active log, but no process can delete or rename it while this handle is open.
    output = CreateFileW((directory / name).c_str(), GENERIC_WRITE, shareReadWrite, nullptr,
                         CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    return isOpen();
}

bool aao::SessionLog::append(std::string_view record, bool flush, bool *flushFailed) {
    if (flushFailed) *flushFailed = false;
    if (!isOpen() || record.empty() || record.size() > MAXDWORD) return false;
    const DWORD size = static_cast<DWORD>(record.size());
    if (locks == INVALID_HANDLE_VALUE) {
        if (!appendAtEnd(output, record.data(), size)) return false;
    } else {
        // Telemetry can lose a record under contention without holding up a game tick.
        ScopedOperation operation(locks, flush);
        if (!operation.acquired() || !appendAtEnd(output, record.data(), size)) return false;
    }
    // Use one append per record. Buffer flushes are reserved for lifecycle markers.
    if (flush && !FlushFileBuffers(output)) {
        if (!flushFailed) return false;
        *flushFailed = true;
    }
    return true;
}

void aao::SessionLog::close() {
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    if (locks != INVALID_HANDLE_VALUE) CloseHandle(locks);
    output = locks = INVALID_HANDLE_VALUE;
}
