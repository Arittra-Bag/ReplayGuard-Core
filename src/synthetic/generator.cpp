#include "synthetic/generator.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace replayguard::synthetic {
namespace {

std::uint64_t xorshift64(std::uint64_t& s) {
    s ^= s << 13U;
    s ^= s >> 7U;
    s ^= s << 17U;
    return s;
}

std::int64_t clamp_i64(std::int64_t v, std::int64_t lo, std::int64_t hi) { return std::max(lo, std::min(v, hi)); }

}  // namespace

std::vector<Event> generate_events(const GeneratorConfig& config) {
    std::vector<Event> events;
    events.reserve(static_cast<std::size_t>(config.event_count));

    std::uint64_t rng = config.seed == 0 ? 1 : config.seed;
    std::uint64_t ts = config.start_ts_ns;
    std::int64_t mid = config.base_price_ticks;
    std::uint64_t next_order_id = 1;
    std::vector<std::uint64_t> live_ids;
    live_ids.reserve(200'000);

    for (std::uint64_t i = 0; i < config.event_count; ++i) {
        ts += 100 + (xorshift64(rng) % 500);
        const std::uint64_t r = xorshift64(rng);
        const std::uint64_t mode = r % 100;

        Event e;
        e.index = static_cast<std::size_t>(i);
        e.ts_ns = ts;
        e.symbol = config.symbol;

        if (mode < 48 || live_ids.empty()) {
            e.type = EventType::New;
            e.order_id = next_order_id++;
            e.side = (xorshift64(rng) & 1U) ? Side::Buy : Side::Sell;
            mid += static_cast<std::int64_t>(xorshift64(rng) % 5) - 2;
            mid = clamp_i64(mid, config.base_price_ticks - 5'000, config.base_price_ticks + 5'000);
            e.price_ticks = mid + ((e.side == Side::Buy) ? -static_cast<std::int64_t>(xorshift64(rng) % 30)
                                                         : static_cast<std::int64_t>(xorshift64(rng) % 30));
            e.qty = 1 + static_cast<std::int64_t>(xorshift64(rng) % static_cast<std::uint64_t>(config.max_qty));
            live_ids.push_back(e.order_id);
        } else if (mode < 68) {
            e.type = EventType::Cancel;
            const std::size_t idx = static_cast<std::size_t>(xorshift64(rng) % live_ids.size());
            e.order_id = live_ids[idx];
            e.side = Side::Unknown;
            e.price_ticks = 0;
            e.qty = 0;
            live_ids[idx] = live_ids.back();
            live_ids.pop_back();
        } else if (mode < 86) {
            e.type = EventType::Modify;
            const std::size_t idx = static_cast<std::size_t>(xorshift64(rng) % live_ids.size());
            e.order_id = live_ids[idx];
            e.side = (xorshift64(rng) & 1U) ? Side::Buy : Side::Sell;
            mid += static_cast<std::int64_t>(xorshift64(rng) % 5) - 2;
            mid = clamp_i64(mid, config.base_price_ticks - 5'000, config.base_price_ticks + 5'000);
            e.price_ticks = mid + ((e.side == Side::Buy) ? -static_cast<std::int64_t>(xorshift64(rng) % 20)
                                                         : static_cast<std::int64_t>(xorshift64(rng) % 20));
            e.qty = 1 + static_cast<std::int64_t>(xorshift64(rng) % static_cast<std::uint64_t>(config.max_qty));
        } else {
            e.type = EventType::Trade;
            e.order_id = next_order_id++;
            e.side = (xorshift64(rng) & 1U) ? Side::Buy : Side::Sell;
            e.price_ticks = mid;
            e.qty = 1 + static_cast<std::int64_t>(xorshift64(rng) % static_cast<std::uint64_t>(config.max_qty));
        }

        events.push_back(e);
    }

    return events;
}

void write_events_csv(const std::string& path, const std::vector<Event>& events) {
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("cannot write generated events csv: " + path);
    }

    out << "ts_ns,type,order_id,side,price_ticks,qty,symbol\n";
    for (const Event& e : events) {
        out << e.ts_ns << "," << to_string(e.type) << "," << e.order_id << ",";
        if (e.type == EventType::Cancel) {
            out << ",,,";
            out << e.symbol << "\n";
            continue;
        } else {
            out << to_string(e.side);
        }
        out << "," << e.price_ticks << "," << e.qty << "," << e.symbol << "\n";
    }
}

}  // namespace replayguard::synthetic
