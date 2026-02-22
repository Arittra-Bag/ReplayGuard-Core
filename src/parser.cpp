#include "parser.hpp"
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace replayguard {
namespace {

std::string trim_copy(const std::string& value) {
    std::size_t left = 0;
    while (left < value.size() && std::isspace(static_cast<unsigned char>(value[left]))) {
        ++left;
    }
    std::size_t right = value.size();
    while (right > left && std::isspace(static_cast<unsigned char>(value[right - 1]))) {
        --right;
    }
    return value.substr(left, right - left);
}

std::vector<std::string> split_csv(const std::string& line) {
    std::vector<std::string> out;
    std::stringstream ss(line);
    std::string token;
    while (std::getline(ss, token, ',')) {
        out.push_back(trim_copy(token));
    }
    return out;
}

std::uint64_t parse_u64(const std::string& value, const std::string& field) {
    try {
        return static_cast<std::uint64_t>(std::stoull(value));
    } catch (...) {
        throw std::runtime_error("Invalid uint field " + field + ": " + value);
    }
}

std::int64_t parse_i64_or_zero(const std::string& value, const std::string& field) {
    if (value.empty()) {
        return 0;
    }
    try {
        return std::stoll(value);
    } catch (...) {
        throw std::runtime_error("Invalid int field " + field + ": " + value);
    }
}

}  // namespace

std::vector<Event> parse_events_csv(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("Cannot open events file: " + path);
    }

    std::vector<Event> events;
    std::string line;
    std::size_t line_no = 0;

    while (std::getline(in, line)) {
        ++line_no;
        const std::string trimmed = trim_copy(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }
        if (line_no == 1 && trimmed.find("ts_ns") == 0) {
            continue;
        }

        std::vector<std::string> cols = split_csv(trimmed);
        if (cols.size() != 7) {
            throw std::runtime_error("Invalid column count at line " + std::to_string(line_no));
        }

        Event e;
        e.index = events.size();
        e.ts_ns = parse_u64(cols[0], "ts_ns");
        e.type = parse_event_type(cols[1]);
        e.order_id = parse_u64(cols[2], "order_id");
        e.side = parse_side(cols[3]);
        e.price_ticks = parse_i64_or_zero(cols[4], "price_ticks");
        e.qty = parse_i64_or_zero(cols[5], "qty");
        e.symbol = cols[6];

        if (e.type == EventType::Cancel) {
            e.side = Side::Unknown;
            e.price_ticks = 0;
            e.qty = 0;
        }

        events.push_back(e);
    }

    return events;
}

}  // namespace replayguard