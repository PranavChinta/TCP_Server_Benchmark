#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Frame format: 4-byte unsigned big-endian payload length, then the payload.
namespace tcpbench {

constexpr std::size_t kHeaderSize = 4;
constexpr std::uint32_t kMaxPayload = 1u << 20;  // 1 MiB

using Header = std::array<unsigned char, kHeaderSize>;

Header encode_length(std::uint32_t length);
std::uint32_t decode_length(const Header& header);

}  // namespace tcpbench
