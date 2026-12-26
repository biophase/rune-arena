#include "net/snapshot_codec.h"

#include <enet/enet.h>
#include <memory>

namespace snapshot_codec {
namespace {

// Use the existing ENet range coder as a bounded lossless codec *before*
// fragmentation. This format is shared by the LAN and Valve transports.
void* Coder() {
    thread_local const std::unique_ptr<void, decltype(&enet_range_coder_destroy)>
        coder(enet_range_coder_create(), enet_range_coder_destroy);
    return coder.get();
}

} // namespace

std::vector<uint8_t> Compress(const std::vector<uint8_t>& raw) {
    if (raw.empty() || raw.size() > kMaxBytes || !Coder()) return {};
    ENetBuffer input{};
    input.data = const_cast<uint8_t*>(raw.data());
    input.dataLength = raw.size();
    std::vector<uint8_t> compressed(raw.size());
    const size_t size = enet_range_coder_compress(Coder(), &input, 1, raw.size(), compressed.data(), raw.size());
    compressed.resize(size < raw.size() ? size : 0);
    return compressed;
}

bool Expand(const uint8_t* bytes, size_t size, std::vector<uint8_t>& raw) {
    if (!size || size >= raw.size() || raw.size() > kMaxBytes || !Coder()) return false;
    return enet_range_coder_decompress(Coder(), bytes, size, raw.data(), raw.size()) == raw.size();
}

} // namespace snapshot_codec
