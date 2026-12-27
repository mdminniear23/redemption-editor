#pragma once
#include <cstdint>
#include <ostream>

namespace replay::disk
{
    // Incremental version of clip_file.cpp's Fnv64. Patch the section length
    // after its codec finishes, keeping the original on-disk layout.
    class Sink
    {
        std::ostream& out;
        std::streampos lengthAt{};
        std::uint64_t count = 0;
        std::uint64_t hash = 0;
        bool payload = false;
    public:
        explicit Sink(std::ostream& stream) : out(stream) {}
        void Write(const std::uint8_t* p, std::size_t n)
        {
            out.write(reinterpret_cast<const char*>(p), static_cast<std::streamsize>(n));
            if (!payload) return;
            count += n;
            for (std::size_t i = 0; i < n; ++i)
                hash = (hash ^ p[i]) * 0x100000001B3ull;
        }
        void Begin()
        {
            lengthAt = out.tellp();
            count = 0;
            out.write(reinterpret_cast<const char*>(&count), sizeof count);
            hash = 0xCBF29CE484222325ull;
            payload = true;
        }
        void End()
        {
            payload = false;
            out.write(reinterpret_cast<const char*>(&hash), sizeof hash);
            const auto end = out.tellp();
            out.seekp(lengthAt);
            out.write(reinterpret_cast<const char*>(&count), sizeof count);
            out.seekp(end);
        }
    };
}
