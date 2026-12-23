#include "tcpbench/stats.hpp"

#include <sstream>

namespace tcpbench {

std::uint64_t percentile(const std::vector<std::uint64_t>& sorted,
                         unsigned percent) {
  if (sorted.empty()) return 0;
  // The smallest value that at least `percent` % of values do not exceed.
  const std::size_t rank = (sorted.size() * percent + 99) / 100;  // rounds up
  return sorted[rank == 0 ? 0 : rank - 1];
}

bool parse_cpu_ticks(const std::string& stat_line, std::uint64_t& ticks) {
  // Field 2 is the program name in parentheses and may contain spaces, so
  // start after the last ')'. utime and stime are fields 14 and 15.
  const std::size_t name_end = stat_line.rfind(')');
  if (name_end == std::string::npos) return false;
  std::istringstream rest(stat_line.substr(name_end + 1));
  std::string skipped;
  for (int field = 3; field < 14; ++field) rest >> skipped;
  std::uint64_t user = 0, system = 0;
  if (!(rest >> user >> system)) return false;
  ticks = user + system;
  return true;
}

}  // namespace tcpbench
