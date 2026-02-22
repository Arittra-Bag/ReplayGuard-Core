#pragma once

#include "types.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace replayguard::protocol {

enum class MdFrameType {
    Add,
    Modify,
    Cancel,
    Trade,
    Heartbeat,
};

struct MdFrame {
    std::uint64_t seq_no{};
    std::uint64_t ts_ns{};
    MdFrameType type{MdFrameType::Heartbeat};
    std::string payload_view;
    Event event;
};

class MarketDataAdapter {
public:
    explicit MarketDataAdapter(std::vector<MdFrame> frames);

    std::optional<MdFrame> next_frame();
    bool request_gap(std::uint64_t begin_seq, std::uint64_t end_seq);

    [[nodiscard]] std::optional<std::pair<std::uint64_t, std::uint64_t>> last_detected_gap() const;
    [[nodiscard]] const std::vector<std::pair<std::uint64_t, std::uint64_t>>& requested_gaps() const;

private:
    std::vector<MdFrame> frames_;
    std::size_t cursor_{0};
    std::uint64_t expected_seq_{0};
    std::optional<std::pair<std::uint64_t, std::uint64_t>> last_gap_;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> requested_gaps_;
};

MdFrameType event_to_md_type(EventType type);
EventType md_to_event_type(MdFrameType type);

}  // namespace replayguard::protocol

