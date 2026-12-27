#pragma once
#ifdef _WIN32
#include <windows.h>
#endif
#include <filesystem>
#include <fstream>
#include <string>
#include <cstdint>

// Script thread only. Unix companion reads this append-only journal in
// ReplayClips. No IPC waits, game audio hooks or microphone access.
namespace replay::cinema
{
#ifdef _WIN32
    inline bool Enabled()
    {
        static const bool enabled = [] {
            wchar_t flag[2]{};
            return GetEnvironmentVariableW(L"RE_CUTSCENE_AUDIO", flag, 2) == 1 && flag[0] == L'1';
        }();
        return enabled;
    }

#endif
    class Journal
    {
        std::ofstream file;
        char last = 0;
        std::wstring lastPath;
        std::uint64_t sent = 0;
    public:
#ifdef _WIN32
        void Write(const std::wstring& directory, char op, std::uint64_t ms, const std::wstring& path = {})
        {
            WriteAt(GetTickCount64(), directory, op, ms, path);
        }
#endif
        void WriteAt(std::uint64_t now, const std::wstring& directory, char op,
            std::uint64_t ms, const std::wstring& path = {})
        {
            if (last == op && lastPath == path && (op == 'I' || now - sent < 40)) return;
            if (!file.is_open())
            {
                file.open(std::filesystem::path(directory) / L"cutscene.clock", std::ios::binary | std::ios::trunc);
                if (!file) return;
            }
            file << op << ' ' << ms << ' ' << std::filesystem::path(path).filename().u8string() << '\n';
            file.flush();
            last = op;
            sent = now;
            lastPath = path;
        }
    };
    inline Journal journal;
}
