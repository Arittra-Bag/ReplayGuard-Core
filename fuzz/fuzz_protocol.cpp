#include "protocol/market_data.hpp"
#include "types.hpp"
#include <cstdint>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::vector<replayguard::protocol::MdFrame> frames;
    std::uint64_t seq = 1;
    for (std::size_t i = 0; i + 7 < size; i += 8) {
        replayguard::Event e;
        e.index = i / 8;
        e.ts_ns = seq * 100;
        e.type = replayguard::EventType::Trade;
        e.order_id = seq;
        e.side = (data[i] & 1U) ? replayguard::Side::Buy : replayguard::Side::Sell;
        e.price_ticks = 100 + static_cast<std::int64_t>(data[i + 1]);
        e.qty = 1 + static_cast<std::int64_t>(data[i + 2] % 20);
        e.symbol = "BTCUSD";

        replayguard::protocol::MdFrame f;
        f.seq_no = seq + static_cast<std::uint64_t>(data[i + 3] % 2);  // sometimes introduces gaps
        f.ts_ns = e.ts_ns;
        f.type = replayguard::protocol::MdFrameType::Trade;
        f.event = e;
        frames.push_back(f);
        ++seq;
    }

    replayguard::protocol::MarketDataAdapter adapter(std::move(frames));
    while (true) {
        const auto frame = adapter.next_frame();
        if (!frame.has_value()) {
            break;
        }
        const auto gap = adapter.last_detected_gap();
        if (gap.has_value()) {
            (void)adapter.request_gap(gap->first, gap->second);
        }
    }

    return 0;
}

