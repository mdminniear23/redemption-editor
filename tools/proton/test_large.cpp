// Optional real I/O test. The default suite uses a sparse file instead.
#include "../../src/stream_sink.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    if (argc != 2 || !fs::is_directory(argv[1]) || !fs::is_empty(argv[1])) return 2;
    constexpr std::size_t MiB = 1024 * 1024;
    constexpr unsigned blocks = 1100;
    if (fs::space(argv[1]).available < (blocks + 256) * MiB)
    {
        std::cerr << "Need 1356 MiB free for the optional disk test\n";
        return 2;
    }
    auto path = fs::path(argv[1]) / "large.bin";
    std::ofstream out(path, std::ios::binary);
    replay::disk::Sink sink(out);
    std::vector<std::uint8_t> block(MiB, 1);
    sink.Begin();
    for (unsigned i = 0; i < blocks; ++i)
    {
        block[0] = static_cast<std::uint8_t>(i);
        block[1] = static_cast<std::uint8_t>(i >> 8);
        sink.Write(block.data(), block.size());
        assert(out);
    }
    sink.End();
    out.close();
    assert(out && fs::file_size(path) == blocks * MiB + 16);

    std::ifstream in(path, std::ios::binary);
    std::uint64_t count = 0, hash = 0xcbf29ce484222325ull, stored = 0;
    in.read(reinterpret_cast<char*>(&count), 8);
    assert(count == blocks * MiB);
    for (unsigned i = 0; i < blocks; ++i)
    {
        in.read(reinterpret_cast<char*>(block.data()), block.size());
        assert(in && block[0] + (block[1] << 8u) == static_cast<int>(i));
        for (auto b : block) hash = (hash ^ b) * 1099511628211ull;
    }
    in.read(reinterpret_cast<char*>(&stored), 8);
    assert(in && hash == stored);
    std::cout << "PASS 1100 MiB section size, block order and checksum\n";
}
