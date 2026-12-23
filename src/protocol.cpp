#include "tcpbench/protocol.hpp"

#include <arpa/inet.h>

#include <cstring>

namespace tcpbench {

Header encode_length(std::uint32_t length) {
  const std::uint32_t big_endian = htonl(length);
  Header header;
  std::memcpy(header.data(), &big_endian, kHeaderSize);
  return header;
}

std::uint32_t decode_length(const Header& header) {
  std::uint32_t big_endian = 0;
  std::memcpy(&big_endian, header.data(), kHeaderSize);
  return ntohl(big_endian);
}

}  // namespace tcpbench
