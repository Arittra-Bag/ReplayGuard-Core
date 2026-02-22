#pragma once

#include "config.hpp"
#include "risk/policy.hpp"
#include "types.hpp"
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace replayguard {

class Engine {
public:
    explicit Engine(EngineConfig config);

    ProcessResult run(const std::vector<Event>& events, bool verify_invariants);
    std::optional<Rejection> process_one(const Event& event);

    [[nodiscard]] std::uint64_t state_hash() const;
    [[nodiscard]] bool kill_switch_active() const;
    [[nodiscard]] std::int64_t net_position() const;
    [[nodiscard]] std::vector<Fill> fills() const;
    [[nodiscard]] const std::unordered_map<std::uint64_t, std::int64_t>& live_order_qty() const;
    [[nodiscard]] bool check_internal_invariants(std::string* reason) const;

    [[nodiscard]] std::int64_t submitted_orders() const;
    [[nodiscard]] std::int64_t executed_trades() const;

private:
    struct OrderNode {
        std::uint64_t order_id{};
        Side side{Side::Unknown};
        std::int64_t price_ticks{};
        std::int64_t qty{};
        std::uint64_t seq{};
        bool active{false};
    };

    struct ApplyDecision {
        bool accepted{false};
        risk::RejectCode code{risk::RejectCode::None};
    };

    using BidLevels = std::map<std::int64_t, std::deque<std::uint64_t>, std::greater<std::int64_t>>;
    using AskLevels = std::map<std::int64_t, std::deque<std::uint64_t>, std::less<std::int64_t>>;

    EngineConfig config_;
    risk::RiskPolicy risk_policy_;

    bool kill_switch_{false};
    std::uint64_t seq_counter_{0};
    std::int64_t net_position_{0};
    std::int64_t live_orders_{0};
    std::int64_t submitted_orders_{0};
    std::int64_t executed_trades_{0};

    std::uint64_t current_second_{0};
    std::int64_t message_count_this_second_{0};
    std::int64_t reference_price_ticks_{0};

    BidLevels bids_;
    AskLevels asks_;
    std::unordered_map<std::uint64_t, std::size_t> order_index_;
    std::vector<OrderNode> order_pool_;
    std::vector<std::size_t> free_slots_;

    std::vector<Fill> fills_;
    mutable std::unordered_map<std::uint64_t, std::int64_t> live_order_qty_cache_;

    [[nodiscard]] std::size_t allocate_slot();
    void release_slot(std::size_t slot);
    void add_resting_order(const Event& event, std::int64_t qty);
    void remove_from_level(std::uint64_t order_id, Side side, std::int64_t price_ticks);
    [[nodiscard]] std::int64_t match_aggressor(const Event& event, std::int64_t incoming_qty);
    [[nodiscard]] risk::RiskDecision check_risk(const Event& event, bool is_submission, bool enforce_live_order_cap = true);

    [[nodiscard]] ApplyDecision apply_new_like(const Event& event, bool rest_if_remaining);
    [[nodiscard]] ApplyDecision apply_cancel(const Event& event);
    [[nodiscard]] ApplyDecision apply_modify(const Event& event);

    void update_message_rate(std::uint64_t ts_ns);
    void maybe_update_reference_price(const Event& event);
    void rebuild_live_qty_cache() const;
};

}  // namespace replayguard
