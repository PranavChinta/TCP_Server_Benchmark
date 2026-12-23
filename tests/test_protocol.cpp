#include <cstdint>

#include "check.hpp"
#include "tcpbench/protocol.hpp"

using namespace tcpbench;

int main() {
  // Most significant byte goes first on the wire.
  CHECK((encode_length(0x01020304u) == Header{1, 2, 3, 4}));
  CHECK(decode_length(Header{0, 0, 1, 0}) == 256u);

  for (std::uint32_t value : {0u, 1u, kMaxPayload, 0xFFFFFFFFu}) {
    CHECK(decode_length(encode_length(value)) == value);
  }
  return 0;
}
