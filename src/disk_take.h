#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#include <mutex>
#endif

namespace replay::disk
{
    constexpr std::uint64_t MiB = 1024ull * 1024;
    constexpr std::uint64_t FileLimit = 4096 * MiB;

    inline unsigned ParseLimit(const wchar_t* text)
    {
        unsigned n = 0;
        while (*text)
        {
            if (*text < L'0' || *text > L'9') return 0;
            n = 10 * n + (*text++ - L'0');
            if (n > 3072) return 0;
        }
        return n >= 32 ? n : 0;
    }

#if defined(_WIN32)
    inline unsigned Limit()
    {
        static const unsigned limit = [] {
            wchar_t value[16]{};
            const DWORD size = GetEnvironmentVariableW(L"RE_DISK_MB", value, 16);
            return size && size < 16 ? ParseLimit(value) : 0u;
        }();
        return limit;
    }

    using View = std::shared_ptr<const std::uint8_t>;
    inline View Map(HANDLE file, DWORD size = 0)
    {
        HANDLE mapping = CreateFileMappingW(file, nullptr, size ? PAGE_READWRITE : PAGE_READONLY, 0, size, nullptr);
        if (!mapping) return {};
        void* base = MapViewOfFile(mapping, size ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, 0);
        CloseHandle(mapping);
        if (!base) return {};
        return View(static_cast<const std::uint8_t*>(base), [](const void* p) { UnmapViewOfFile(p); });
    }

    inline View Open(const std::wstring& path, std::uint64_t expected)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return {};
        LARGE_INTEGER bytes{};
        const bool ok = GetFileSizeEx(file, &bytes) && static_cast<std::uint64_t>(bytes.QuadPart) == expected;
        View view = ok ? Map(file) : View{};
        CloseHandle(file);
        return view;
    }

    // Only the recording worker appends. Views live through async saves, even
    // after the next recording starts. Never reuse an occupied range.
    class Pool
    {
        static constexpr DWORD Capacity = 32 * 1024 * 1024;
        std::mutex lock;
        std::wstring directory;
        View slab;
        DWORD used = 0;
        bool failed = false;

        View Allocate()
        {
            ULARGE_INTEGER freeBytes{};
            if (!GetDiskFreeSpaceExW(directory.c_str(), &freeBytes, nullptr, nullptr) ||
                freeBytes.QuadPart < (Limit() + 512ull) * MiB) return {};
            wchar_t path[MAX_PATH]{};
            if (directory.size() > MAX_PATH - 16 || !GetTempFileNameW(directory.c_str(), L"rpt", 0, path)) return {};
            HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            if (file == INVALID_HANDLE_VALUE) { DeleteFileW(path); return {}; }
            auto view = Map(file, Capacity);
            CloseHandle(file);
            return view;
        }

    public:
        void Reset(const std::wstring& folder = {})
        {
            std::lock_guard<std::mutex> guard(lock);
            directory = folder;
            slab.reset();
            used = 0;
            failed = false;
        }
        bool Failed()
        {
            std::lock_guard<std::mutex> guard(lock);
            return failed;
        }
        View Append(const std::uint8_t* data, std::size_t size)
        {
            if (!size || size > Capacity) return {};
            std::lock_guard<std::mutex> guard(lock);
            if (directory.empty() || failed) return {};
            if (!slab || size > Capacity - used)
            {
                slab = Allocate();
                used = 0;
                if (!slab) { failed = true; return {}; }
            }
            View slice(slab, slab.get() + used);
            std::memcpy(const_cast<std::uint8_t*>(slice.get()), data, size);
            used += static_cast<DWORD>(size);
            return slice;
        }
    };
    inline Pool pool;
    // Scoped to one plain-file decode. Vector and compressed decodes never borrow memory.
    inline thread_local View source;
    struct Borrow
    {
        explicit Borrow(View view) { source.swap(view); previous.swap(view); }
        ~Borrow() { source.swap(previous); }
        View previous;
    };
#else
    inline unsigned Limit() { return 0; }
#endif
}
