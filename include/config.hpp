#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace replayguard {

struct EngineConfig {
    std::int64_t max_order_qty{};
    std::int64_t max_order_notional{};
    std::int64_t max_position_per_symbol{};
    std::int64_t max_msg_rate_per_sec{};
    std::int64_t max_live_orders{};
    double max_order_to_trade_ratio{};
    std::int64_t fat_finger_bps{};
    std::size_t order_pool_capacity{};
    bool kill_on_any_risk_breach{true};
    std::uint64_t replay_seed{};
    std::string symbol;
};

EngineConfig load_config(const std::string& path);

}  // namespace replayguard
