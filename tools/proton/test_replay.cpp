// Native Linux integration tests. Use the real pose codec, recording gate,
// clock writer and section writer. Only the Windows profiler is stubbed.
#include "../../src/pose_stream.h"
#include "../../src/profiler.h"
#include "../../src/stream_sink.h"
#include "../../src/record_gate.h"
#include "../../src/cutscene_bridge.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <random>
#include <sys/mman.h>
#include <unistd.h>

namespace replay::prof
{
    ZoneId Register(const char*) { return kInvalidZone; }
    std::uint64_t Now() { return 0; }
    void Add(ZoneId, std::uint64_t) {}
}

using namespace replay::pose;

static TrackExport Record()
{
    SkeletonLayout layout;
    layout.boneCount = 1;
    layout.parent = {kRootParent};
    layout.ambiguous = {0};
    layout.highPrecision = {1};
    layout.evaluationOrder = {0};
    PoseTrack track;
    track.Begin(layout, {});
    float world[16]{};
    world[0] = world[5] = world[10] = world[15] = 1;
    BoneQts root;
    for (unsigned ms = 0; ms <= 60000; ms += 20)
    {
        root.translation[0] = static_cast<float>(ms) / 20000;
        world[12] = static_cast<float>(ms) / 1000;
        track.Append({ms, 0, world, &root, &root});
    }
    TrackExport take;
    track.Export(take);
    assert(take.chunks.size() == 31 && take.stats.frames == 3001);
    assert(take.stats.relativeKeyframes > 0);
    return take;
}

static void Check(PoseTrack& track, unsigned ms)
{
    PoseSample pose;
    assert(track.Sample(ms, pose));
    assert(pose.frameTimeA <= ms && (pose.frameTimeB >= ms || pose.frameTimeA == ms));
    assert(pose.locals.size() == 1);
    assert(std::abs(pose.locals[0].translation[0] - ms / 20000.f) < 0.001f);
    const float position = pose.worldA[12] + (pose.worldB[12] - pose.worldA[12]) * pose.t;
    assert(std::abs(position - ms / 1000.f) < 0.001f);
}

static std::weak_ptr<const std::uint8_t> TestMappedReplay()
{
    PoseTrack playback;
    std::weak_ptr<const std::uint8_t> lifetime;
    {
        auto take = Record();
        // A hole crosses the 32-bit offset boundary without writing 4 GiB.
        const std::streamoff base = (1LL << 32) + 4096;
        std::ofstream file("poses.bin", std::ios::binary);
        file.seekp(base);
        replay::disk::Sink sink(file);
        sink.Begin();
        for (const auto& c : take.chunks) sink.Write(c.bytes.data(), c.bytes.size());
        sink.End();
        const auto size = static_cast<std::size_t>(file.tellp());
        file.close();
        assert(file && size == base + take.stats.bytes + 16);
        int fd = open("poses.bin", O_RDONLY);
        assert(fd >= 0);
        void* mapping = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        assert(mapping != MAP_FAILED);
        close(fd);
        assert(unlink("poses.bin") == 0);
        using View = std::shared_ptr<const std::uint8_t>;
        View owner(static_cast<std::uint8_t*>(mapping), [size](const std::uint8_t* p) {
            munmap(const_cast<std::uint8_t*>(p), size);
        });
        lifetime = owner;
        std::uint64_t written;
        std::memcpy(&written, owner.get() + base, 8);
        assert(written == take.stats.bytes);
        auto data = owner.get() + base + 8;
        for (auto& c : take.chunks)
        {
            const auto n = c.bytes.size();
            c.bytes.Borrow(View(owner, data), n);
            data += n;
        }
        std::string error;
        assert(playback.Import(take, error));
        assert(playback.Bytes() == written);
        for (int fault = 0; fault < 5; ++fault)
        {
            auto corrupt = take;
            auto& c = corrupt.chunks[1];
            switch (fault)
            {
                case 0: c.bytes.resize(c.bytes.size() - 1); break;
                case 1: c.frameOffsets[1] = 0; break;
                case 2: c.frameTimes[0] = 1; break;
                case 3: c.anchor = 999999; break;
                case 4: c.frameTimes.clear(); break;
            }
            error.clear();
            assert(!playback.Import(corrupt, error) && !error.empty());
            Check(playback, 2001); // failed import must leave the live take intact
        }
    }
    assert(!lifetime.expired());
    for (unsigned edge = 2000; edge < 60000; edge += 2000)
        for (auto ms : {edge - 1, edge, edge + 1}) Check(playback, ms);
    std::mt19937 rng(42);
    for (int i = 0; i < 1000; ++i) Check(playback, rng() % 60001);
    Check(playback, 60000);
    Check(playback, 0);
    playback.DropBefore(60000);
    Check(playback, 60000);
    return lifetime;
}

static void TestClock()
{
    using namespace replay::gate;
    Gate gate;
    assert(!gate.Update(SignalCinematicCam, true).cutscene);
    for (int i = 0; i < 2; ++i) assert(!gate.Update(SignalAnimSceneCam, true).cutscene);
    auto scene = gate.Update(SignalAnimSceneCam, true);
    assert(scene.cutscene && !scene.paused);
    assert(gate.Update(SignalAnimSceneCam, false).paused);
    for (auto signal : {SignalPauseMenu, SignalFadedOut, SignalLoading})
        assert(gate.Update(SignalAnimSceneCam | signal, true).paused);
    for (int i = 0; i < 9; ++i) assert(gate.Update(0, true).cutscene);
    assert(!gate.Update(0, true).cutscene);

    // Python consumes exactly these rows, including the suppressed duplicate,
    // the 40 ms heartbeat and a save/start pair in the same tick.
    replay::cinema::Journal journal;
    journal.WriteAt(0, L".", 'B', 0);
    journal.WriteAt(100, L".", 'C', 100);
    journal.WriteAt(139, L".", 'C', 139);
    journal.WriteAt(140, L".", 'C', 140);
    journal.WriteAt(160, L".", 'I', 160);
    journal.WriteAt(200, L".", 'I', 200);
    journal.WriteAt(220, L".", 'S', 220, L"clips/first part.rpclip");
    journal.WriteAt(220, L".", 'B', 0);
    journal.WriteAt(230, L".", 'C', 10);
    journal.WriteAt(250, L".", 'S', 30, L"clips/second.rpclip");
}

int main(int argc, char** argv)
{
    // The runner supplies a private, empty scratch directory.
    if (argc != 2 || !std::filesystem::is_directory(argv[1]) || !std::filesystem::is_empty(argv[1]))
        return 2;
    std::filesystem::current_path(argv[1]);
    auto lifetime = TestMappedReplay();
    assert(lifetime.expired());
    std::cout << "PASS mapped replay, 1000 seeks, chunk boundaries and failed imports\n";
    TestClock();
    std::cout << "PASS recording gate and clock generation\n";
}
