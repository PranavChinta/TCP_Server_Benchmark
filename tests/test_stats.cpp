#include <cstdint>
#include <vector>

#include "check.hpp"
#include "tcpbench/stats.hpp"

using namespace tcpbench;

int main() {
  std::vector<std::uint64_t> values;
  CHECK(percentile(values, 50) == 0);

  values = {7};
  CHECK(percentile(values, 50) == 7);
  CHECK(percentile(values, 99) == 7);

  values.clear();
  for (std::uint64_t i = 1; i <= 100; ++i) values.push_back(i);
  CHECK(percentile(values, 50) == 50);
  CHECK(percentile(values, 95) == 95);
  CHECK(percentile(values, 99) == 99);
  CHECK(percentile(values, 100) == 100);

  // 98 fast requests and 2 slow ones: only the tail shows them.
  values.assign(98, 1);
  values.insert(values.end(), 2, 500);
  CHECK(percentile(values, 50) == 1);
  CHECK(percentile(values, 99) == 500);

  // A program name containing spaces and parentheses.
  std::uint64_t ticks = 0;
  CHECK(parse_cpu_ticks(
      "42 (a) b) S 1 2 3 4 5 6 7 8 9 10 250 50 0 0 20 0", ticks));
  CHECK(ticks == 300);
  CHECK(!parse_cpu_ticks("garbage", ticks));
  CHECK(!parse_cpu_ticks("42 (x) S 1", ticks));
  return 0;
}
