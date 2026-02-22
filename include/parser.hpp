#pragma once

#include "types.hpp"
#include <string>
#include <vector>

namespace replayguard {

std::vector<Event> parse_events_csv(const std::string& path);

}  // namespace replayguard