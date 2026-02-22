#pragma once

#include <cstdint>
#include <string>

namespace replayguard::risk {

enum class RejectCode {
    None,
    MissingSide,
    SymbolMismatch,
    KillSwitchActive,
    NonPositiveQty,
    NonPositivePrice,
    DuplicateOrderId,
    UnknownOrder,
    ModifySideMismatch,
    MaxOrderQtyBreach,
    MaxNotionalBreach,
    MaxPositionBreach,
    MaxMsgRateBreach,
    MaxLiveOrdersBreach,
    OrderToTradeRatioBreach,
    FatFingerBreach,
    OutOfOrderTimestamp,
};

struct RiskPolicy {
    std::int64_t max_order_qty{};
    std::int64_t max_order_notional{};
    std::int64_t max_position{};
    std::int64_t max_msg_rate_per_sec{};
    std::int64_t max_live_orders{};
    double max_order_to_trade_ratio{};
    std::int64_t fat_finger_bps{};
    bool kill_on_any_risk_breach{true};
};

struct RiskContext {
    std::int64_t net_position{};
    std::int64_t live_orders{};
    std::int64_t submitted_orders{};
    std::int64_t executed_trades{};
    std::int64_t msg_rate_current_second{};
    std::int64_t reference_price_ticks{};
};

struct RiskDecision {
    bool allow{true};
    RejectCode code{RejectCode::None};
    bool trigger_kill_switch{false};
};

const char* to_string(RejectCode code);

}  // namespace replayguard::risk

