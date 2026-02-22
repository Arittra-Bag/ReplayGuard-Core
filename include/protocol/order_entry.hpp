#pragma once

#include "risk/policy.hpp"
#include "types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace replayguard::protocol {

enum class TimeInForce {
    Day,
    IOC,
    FOK,
};

enum class AckType {
    Ack,
    Reject,
};

struct OrderRequest {
    std::uint64_t cl_ord_id{};
    Side side{Side::Unknown};
    std::int64_t price_ticks{};
    std::int64_t qty{};
    TimeInForce tif{TimeInForce::Day};
    std::string symbol;
};

struct OrderResponse {
    AckType ack_type{AckType::Ack};
    std::uint64_t exch_order_id{};
    risk::RejectCode reject_code{risk::RejectCode::None};
    std::uint64_t ts_ns{};
};

class OrderEntryAdapter {
public:
    void send(const OrderRequest& request, std::uint64_t ts_ns);
    std::vector<OrderResponse> poll_responses();

private:
    std::uint64_t next_exchange_order_id_{1};
    std::vector<OrderResponse> queued_;
};

}  // namespace replayguard::protocol

