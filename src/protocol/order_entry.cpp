#include "protocol/order_entry.hpp"

namespace replayguard::protocol {

void OrderEntryAdapter::send(const OrderRequest& request, std::uint64_t ts_ns) {
    OrderResponse response;
    response.ts_ns = ts_ns;

    if (request.side == Side::Unknown || request.qty <= 0 || request.price_ticks <= 0 || request.symbol.empty()) {
        response.ack_type = AckType::Reject;
        response.reject_code = risk::RejectCode::NonPositiveQty;
        queued_.push_back(response);
        return;
    }

    response.ack_type = AckType::Ack;
    response.reject_code = risk::RejectCode::None;
    response.exch_order_id = next_exchange_order_id_++;
    queued_.push_back(response);
}

std::vector<OrderResponse> OrderEntryAdapter::poll_responses() {
    std::vector<OrderResponse> out = queued_;
    queued_.clear();
    return out;
}

}  // namespace replayguard::protocol

