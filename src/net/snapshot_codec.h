#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace snapshot_codec {
// Limit storage before decompressing untrusted data.
constexpr size_t kMaxBytes = 2 * 1024 * 1024;
std::vector<uint8_t> Compress(const std::vector<uint8_t>& raw);
bool Expand(const uint8_t* bytes, size_t size, std::vector<uint8_t>& raw);
} // namespace snapshot_codec
