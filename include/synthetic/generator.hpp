#pragma once

#include "types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace replayguard::synthetic {

struct GeneratorConfig {
    std::uint64_t event_count{1'000'000};
    std::uint64_t seed{42};
    std::string symbol{"BTCUSD"};
    std::uint64_t start_ts_ns{1'000'000'000ULL};
    std::int64_t base_price_ticks{100'000};
    std::int64_t max_qty{100};
};

std::vector<Event> generate_events(const GeneratorConfig& config);
void write_events_csv(const std::string& path, const std::vector<Event>& events);

}  // namespace replayguard::synthetic

