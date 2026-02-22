#include "risk/policy.hpp"

namespace replayguard::risk {

const char* to_string(RejectCode code) {
    switch (code) {
        case RejectCode::None:
            return "none";
        case RejectCode::MissingSide:
            return "missing_side";
        case RejectCode::SymbolMismatch:
            return "symbol_mismatch";
        case RejectCode::KillSwitchActive:
            return "kill_switch_active";
        case RejectCode::NonPositiveQty:
            return "non_positive_qty";
        case RejectCode::NonPositivePrice:
            return "non_positive_price";
        case RejectCode::DuplicateOrderId:
            return "duplicate_order_id";
        case RejectCode::UnknownOrder:
            return "unknown_order";
        case RejectCode::ModifySideMismatch:
            return "modify_side_mismatch";
        case RejectCode::MaxOrderQtyBreach:
            return "max_order_qty_breach";
        case RejectCode::MaxNotionalBreach:
            return "max_order_notional_breach";
        case RejectCode::MaxPositionBreach:
            return "max_position_breach";
        case RejectCode::MaxMsgRateBreach:
            return "max_msg_rate_breach";
        case RejectCode::MaxLiveOrdersBreach:
            return "max_live_orders_breach";
        case RejectCode::OrderToTradeRatioBreach:
            return "max_order_to_trade_ratio_breach";
        case RejectCode::FatFingerBreach:
            return "fat_finger_breach";
        case RejectCode::OutOfOrderTimestamp:
            return "out_of_order_timestamp";
    }
    return "unknown_reject_code";
}

}  // namespace replayguard::risk

