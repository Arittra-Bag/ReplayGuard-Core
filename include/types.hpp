#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace replayguard {

enum class EventType {
    New,
    Cancel,
    Modify,
    Trade,
};

enum class Side {
    Buy,
    Sell,
    Unknown,
};

struct Event {
    std::uint64_t ts_ns{};
    EventType type{};
    std::uint64_t order_id{};
    Side side{Side::Unknown};
    std::int64_t price_ticks{};
    std::int64_t qty{};
    std::string symbol;
    std::size_t index{};
};

struct Fill {
    std::uint64_t aggressor_order_id{};
    std::uint64_t resting_order_id{};
    Side aggressor_side{Side::Unknown};
    std::int64_t price_ticks{};
    std::int64_t qty{};
};

struct Rejection {
    std::size_t event_index{};
    std::string reason;
};

struct ProcessResult {
    std::uint64_t events_total{};
    std::uint64_t accepted{};
    std::uint64_t rejected{};
    std::uint64_t fills_count{};
    std::int64_t net_position{};
    bool kill_switch{};
    std::uint64_t final_state_hash{};
    std::vector<Fill> fills;
    std::vector<Rejection> rejections;
    bool invariants_ok{true};
    std::size_t invariant_failure_index{};
    std::string invariant_failure_reason;
};

const char* to_string(EventType type);
const char* to_string(Side side);
EventType parse_event_type(const std::string& text);
Side parse_side(const std::string& text);

}  // namespace replayguard