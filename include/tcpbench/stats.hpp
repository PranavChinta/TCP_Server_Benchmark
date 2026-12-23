#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tcpbench {

// Nearest-rank percentile (percent from 1 to 100) of values sorted in
// ascending order. Returns 0 if there are none.
std::uint64_t percentile(const std::vector<std::uint64_t>& sorted,
                         unsigned percent);

// Extracts user + system CPU time, in clock ticks, from the text of
// /proc/<pid>/stat.
bool parse_cpu_ticks(const std::string& stat_line, std::uint64_t& ticks);

}  // namespace tcpbench
