#pragma once

#include "types.hpp"
#include <string>
#include <vector>

namespace replayguard {

struct EventStreamReport {
    bool ok{true};
    std::size_t failure_index{};
    std::string reason;
};

EventStreamReport verify_event_stream(const std::vector<Event>& events);
std::string format_invariant_report(const EventStreamReport& stream_report, bool engine_ok,
                                    std::size_t engine_fail_index, const std::string& engine_reason);

}  // namespace replayguard