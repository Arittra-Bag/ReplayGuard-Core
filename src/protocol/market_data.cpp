#include "protocol/market_data.hpp"

namespace replayguard::protocol {

MarketDataAdapter::MarketDataAdapter(std::vector<MdFrame> frames) : frames_(std::move(frames)) {}

std::optional<MdFrame> MarketDataAdapter::next_frame() {
    if (cursor_ >= frames_.size()) {
        return std::nullopt;
    }

    MdFrame frame = frames_[cursor_++];
    if (expected_seq_ == 0) {
        expected_seq_ = frame.seq_no;
    }

    if (frame.seq_no > expected_seq_) {
        last_gap_ = std::make_pair(expected_seq_, frame.seq_no - 1);
    } else {
        last_gap_.reset();
    }

    if (frame.seq_no >= expected_seq_) {
        expected_seq_ = frame.seq_no + 1;
    }

    return frame;
}

bool MarketDataAdapter::request_gap(std::uint64_t begin_seq, std::uint64_t end_seq) {
    if (begin_seq > end_seq) {
        return false;
    }
    requested_gaps_.push_back({begin_seq, end_seq});
    return true;
}

std::optional<std::pair<std::uint64_t, std::uint64_t>> MarketDataAdapter::last_detected_gap() const { return last_gap_; }

const std::vector<std::pair<std::uint64_t, std::uint64_t>>& MarketDataAdapter::requested_gaps() const {
    return requested_gaps_;
}

MdFrameType event_to_md_type(EventType type) {
    switch (type) {
        case EventType::New:
            return MdFrameType::Add;
        case EventType::Cancel:
            return MdFrameType::Cancel;
        case EventType::Modify:
            return MdFrameType::Modify;
        case EventType::Trade:
            return MdFrameType::Trade;
    }
    return MdFrameType::Heartbeat;
}

EventType md_to_event_type(MdFrameType type) {
    switch (type) {
        case MdFrameType::Add:
            return EventType::New;
        case MdFrameType::Cancel:
            return EventType::Cancel;
        case MdFrameType::Modify:
            return EventType::Modify;
        case MdFrameType::Trade:
            return EventType::Trade;
        case MdFrameType::Heartbeat:
            return EventType::Trade;
    }
    return EventType::Trade;
}

}  // namespace replayguard::protocol

