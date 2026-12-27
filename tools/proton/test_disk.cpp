#include "../../src/pose_stream.h"
#include "../../src/disk_take.h"
#include "../../src/stream_sink.h"
#include <cassert>
#include <sstream>
#include <cstring>
#include <string>

int main()
{
    using namespace replay;
    assert(disk::ParseLimit(L"3072") == 3072);
    for (const auto* invalid : {L"", L"31", L"-1", L"3073", L"99x", L"9999999999999"})
        assert(!disk::ParseLimit(invalid));

    pose::SharedBytes view;
    {
        auto storage = std::make_shared<std::vector<std::uint8_t>>(5, 42);
        view.Borrow(std::shared_ptr<const std::uint8_t>(storage, storage->data()+1), 4);
    }
    auto copy = view;
    assert(copy.SharesWith(view) && view.Mapped() && view.size() == 4);
    copy.Mutable()[0] = 9;
    assert(copy[0] == 9 && view[0] == 42 && view.Get()[0] == 42);
    assert(!copy.Mapped() && !copy.SharesWith(view));
    copy = view;
    copy = std::vector<std::uint8_t>{7};
    assert(copy.size() == 1 && copy[0] == 7);

    std::ostringstream out;
    disk::Sink sink(out);
    sink.Begin();
    const auto* hello = reinterpret_cast<const std::uint8_t*>("hello");
    sink.Write(hello, 2);
    sink.Write(hello+2, 3);
    sink.End();
    sink.Begin();
    sink.End();
    auto bytes = out.str();
    auto word = [&](std::size_t at) {
        std::uint64_t value;
        std::memcpy(&value, bytes.data()+at, sizeof value);
        return value;
    };
    assert(bytes.size() == 37 && word(0) == 5 && bytes.substr(8,5) == "hello");
    assert(word(13) == 0xa430d84680aabd0bull);
    assert(word(21) == 0 && word(29) == 0xcbf29ce484222325ull);
}
