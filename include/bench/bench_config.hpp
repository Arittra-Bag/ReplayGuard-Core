#pragma once

#include <cstdint>

namespace replayguard {

struct BenchConfig {
    std::uint64_t warmup_events{50'000};
    std::uint64_t measured_events{200'000};
    bool pinned_core{false};
    std::uint64_t runs{5};
    std::uint64_t histogram_precision{3};
    std::uint64_t seed{42};
};

}  // namespace replayguard

