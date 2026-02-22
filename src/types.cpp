#include "types.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace replayguard {

namespace {

std::string upper_copy(const std::string& input) {
    std::string out = input;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return out;
}

}  // namespace

const char* to_string(EventType type) {
    switch (type) {
        case EventType::New:
            return "NEW";
        case EventType::Cancel:
            return "CANCEL";
        case EventType::Modify:
            return "MODIFY";
        case EventType::Trade:
            return "TRADE";
    }
    return "UNKNOWN";
}

const char* to_string(Side side) {
    switch (side) {
        case Side::Buy:
            return "BUY";
        case Side::Sell:
            return "SELL";
        case Side::Unknown:
            return "UNKNOWN";
    }
    return "UNKNOWN";
}

EventType parse_event_type(const std::string& text) {
    const std::string upper = upper_copy(text);
    if (upper == "NEW") {
        return EventType::New;
    }
    if (upper == "CANCEL") {
        return EventType::Cancel;
    }
    if (upper == "MODIFY") {
        return EventType::Modify;
    }
    if (upper == "TRADE") {
        return EventType::Trade;
    }
    throw std::runtime_error("Unknown event type: " + text);
}

Side parse_side(const std::string& text) {
    const std::string upper = upper_copy(text);
    if (upper == "BUY") {
        return Side::Buy;
    }
    if (upper == "SELL") {
        return Side::Sell;
    }
    if (upper.empty()) {
        return Side::Unknown;
    }
    throw std::runtime_error("Unknown side: " + text);
}

}  // namespace replayguard