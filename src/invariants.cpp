#include "invariants.hpp"
#include <sstream>
#include <unordered_set>

namespace replayguard {

EventStreamReport verify_event_stream(const std::vector<Event>& events) {
    EventStreamReport report;
    std::uint64_t prev_ts = 0;
    bool seen_ts = false;
    std::unordered_set<std::uint64_t> live;

    for (const Event& e : events) {
        if (seen_ts && e.ts_ns < prev_ts) {
            report.ok = false;
            report.failure_index = e.index;
            report.reason = "out_of_order_timestamp";
            return report;
        }
        prev_ts = e.ts_ns;
        seen_ts = true;

        switch (e.type) {
            case EventType::New:
                if (live.find(e.order_id) != live.end()) {
                    report.ok = false;
                    report.failure_index = e.index;
                    report.reason = "duplicate_order_id";
                    return report;
                }
                live.insert(e.order_id);
                break;
            case EventType::Cancel:
                if (live.find(e.order_id) == live.end()) {
                    report.ok = false;
                    report.failure_index = e.index;
                    report.reason = "cancel_unknown_order";
                    return report;
                }
                live.erase(e.order_id);
                break;
            case EventType::Modify:
                if (live.find(e.order_id) == live.end()) {
                    report.ok = false;
                    report.failure_index = e.index;
                    report.reason = "modify_unknown_order";
                    return report;
                }
                break;
            case EventType::Trade:
                break;
        }
    }

    return report;
}

std::string format_invariant_report(const EventStreamReport& stream_report, bool engine_ok,
                                    std::size_t engine_fail_index, const std::string& engine_reason) {
    std::ostringstream out;
    out << "event_stream_ok=" << (stream_report.ok ? "true" : "false") << "\n";
    if (!stream_report.ok) {
        out << "event_stream_failure_index=" << stream_report.failure_index << "\n";
        out << "event_stream_failure_reason=" << stream_report.reason << "\n";
    }
    out << "engine_invariants_ok=" << (engine_ok ? "true" : "false") << "\n";
    if (!engine_ok) {
        out << "engine_failure_index=" << engine_fail_index << "\n";
        out << "engine_failure_reason=" << engine_reason << "\n";
    }
    out << "overall_ok=" << ((stream_report.ok && engine_ok) ? "true" : "false") << "\n";
    return out.str();
}

}  // namespace replayguard