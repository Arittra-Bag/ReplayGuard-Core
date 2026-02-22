#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

namespace replayguard {
namespace {

std::uint64_t fnv1a(std::uint64_t h, std::uint64_t v) {
    constexpr std::uint64_t prime = 1099511628211ULL;
    h ^= v;
    h *= prime;
    return h;
}

std::int64_t signed_qty(Side side, std::int64_t qty) {
    if (side == Side::Buy) {
        return qty;
    }
    if (side == Side::Sell) {
        return -qty;
    }
    return 0;
}

}  // namespace

Engine::Engine(EngineConfig config) : config_(std::move(config)) {
    risk_policy_.max_order_qty = config_.max_order_qty;
    risk_policy_.max_order_notional = config_.max_order_notional;
    risk_policy_.max_position = config_.max_position_per_symbol;
    risk_policy_.max_msg_rate_per_sec = config_.max_msg_rate_per_sec;
    risk_policy_.max_live_orders = config_.max_live_orders;
    risk_policy_.max_order_to_trade_ratio = config_.max_order_to_trade_ratio;
    risk_policy_.fat_finger_bps = config_.fat_finger_bps;
    risk_policy_.kill_on_any_risk_breach = config_.kill_on_any_risk_breach;

    order_pool_.reserve(config_.order_pool_capacity);
    order_index_.reserve(config_.order_pool_capacity);
    free_slots_.reserve(config_.order_pool_capacity / 2U);
}

std::size_t Engine::allocate_slot() {
    if (!free_slots_.empty()) {
        const std::size_t slot = free_slots_.back();
        free_slots_.pop_back();
        return slot;
    }
    order_pool_.push_back(OrderNode{});
    return order_pool_.size() - 1U;
}

void Engine::release_slot(std::size_t slot) {
    if (slot < order_pool_.size()) {
        order_pool_[slot].active = false;
        free_slots_.push_back(slot);
    }
}

void Engine::update_message_rate(std::uint64_t ts_ns) {
    const std::uint64_t second = ts_ns / 1'000'000'000ULL;
    if (second != current_second_) {
        current_second_ = second;
        message_count_this_second_ = 0;
    }
    ++message_count_this_second_;
}

void Engine::maybe_update_reference_price(const Event& event) {
    if (event.price_ticks > 0) {
        reference_price_ticks_ = event.price_ticks;
    }
}

risk::RiskDecision Engine::check_risk(const Event& event, bool is_submission, bool enforce_live_order_cap) {
    if (event.qty <= 0) {
        return risk::RiskDecision{false, risk::RejectCode::NonPositiveQty, risk_policy_.kill_on_any_risk_breach};
    }
    if (event.price_ticks <= 0) {
        return risk::RiskDecision{false, risk::RejectCode::NonPositivePrice, risk_policy_.kill_on_any_risk_breach};
    }
    if (event.qty > risk_policy_.max_order_qty) {
        return risk::RiskDecision{false, risk::RejectCode::MaxOrderQtyBreach, risk_policy_.kill_on_any_risk_breach};
    }
    if (event.price_ticks > 0 && event.qty > 0 &&
        event.price_ticks > (risk_policy_.max_order_notional / std::max<std::int64_t>(1, event.qty))) {
        return risk::RiskDecision{false, risk::RejectCode::MaxNotionalBreach, risk_policy_.kill_on_any_risk_breach};
    }

    const std::int64_t projected_position = net_position_ + signed_qty(event.side, event.qty);
    if (std::llabs(projected_position) > risk_policy_.max_position) {
        return risk::RiskDecision{false, risk::RejectCode::MaxPositionBreach, risk_policy_.kill_on_any_risk_breach};
    }

    if (message_count_this_second_ > risk_policy_.max_msg_rate_per_sec) {
        return risk::RiskDecision{false, risk::RejectCode::MaxMsgRateBreach, risk_policy_.kill_on_any_risk_breach};
    }

    if (is_submission && enforce_live_order_cap && live_orders_ >= risk_policy_.max_live_orders) {
        return risk::RiskDecision{false, risk::RejectCode::MaxLiveOrdersBreach, risk_policy_.kill_on_any_risk_breach};
    }

    if (is_submission) {
        const double denom = std::max<std::int64_t>(1, executed_trades_);
        const double ratio = static_cast<double>(submitted_orders_ + 1) / static_cast<double>(denom);
        if (ratio > risk_policy_.max_order_to_trade_ratio) {
            return risk::RiskDecision{false, risk::RejectCode::OrderToTradeRatioBreach, risk_policy_.kill_on_any_risk_breach};
        }
    }

    if (reference_price_ticks_ > 0 && risk_policy_.fat_finger_bps > 0) {
        const std::int64_t diff = std::llabs(event.price_ticks - reference_price_ticks_);
        const std::int64_t lhs = diff * 10'000LL;
        const std::int64_t rhs = reference_price_ticks_ * risk_policy_.fat_finger_bps;
        if (lhs > rhs) {
            return risk::RiskDecision{false, risk::RejectCode::FatFingerBreach, risk_policy_.kill_on_any_risk_breach};
        }
    }

    return risk::RiskDecision{};
}

void Engine::remove_from_level(std::uint64_t order_id, Side side, std::int64_t price_ticks) {
    if (side == Side::Buy) {
        auto it = bids_.find(price_ticks);
        if (it == bids_.end()) {
            return;
        }
        auto& q = it->second;
        q.erase(std::remove(q.begin(), q.end(), order_id), q.end());
        if (q.empty()) {
            bids_.erase(it);
        }
        return;
    }

    auto it = asks_.find(price_ticks);
    if (it == asks_.end()) {
        return;
    }
    auto& q = it->second;
    q.erase(std::remove(q.begin(), q.end(), order_id), q.end());
    if (q.empty()) {
        asks_.erase(it);
    }
}

void Engine::add_resting_order(const Event& event, std::int64_t qty) {
    const std::size_t slot = allocate_slot();
    OrderNode& node = order_pool_[slot];
    node.order_id = event.order_id;
    node.side = event.side;
    node.price_ticks = event.price_ticks;
    node.qty = qty;
    node.seq = ++seq_counter_;
    node.active = true;

    order_index_[node.order_id] = slot;
    ++live_orders_;

    if (node.side == Side::Buy) {
        bids_[node.price_ticks].push_back(node.order_id);
    } else {
        asks_[node.price_ticks].push_back(node.order_id);
    }
}

std::int64_t Engine::match_aggressor(const Event& event, std::int64_t incoming_qty) {
    std::int64_t remaining = incoming_qty;

    auto execute_fill = [&](OrderNode& rest, std::int64_t price, std::int64_t traded) {
        remaining -= traded;
        rest.qty -= traded;
        net_position_ += signed_qty(event.side, traded);
        ++executed_trades_;
        fills_.push_back(Fill{event.order_id, rest.order_id, event.side, price, traded});
    };

    if (event.side == Side::Buy) {
        auto it = asks_.begin();
        while (it != asks_.end() && remaining > 0) {
            if (it->first > event.price_ticks) {
                break;
            }
            auto& q = it->second;
            while (!q.empty() && remaining > 0) {
                const std::uint64_t resting_id = q.front();
                auto idx_it = order_index_.find(resting_id);
                if (idx_it == order_index_.end()) {
                    q.pop_front();
                    continue;
                }

                OrderNode& node = order_pool_[idx_it->second];
                if (!node.active || node.qty <= 0) {
                    order_index_.erase(idx_it);
                    q.pop_front();
                    continue;
                }

                const std::int64_t traded = std::min(remaining, node.qty);
                execute_fill(node, it->first, traded);

                if (node.qty == 0) {
                    const std::size_t slot = idx_it->second;
                    q.pop_front();
                    order_index_.erase(node.order_id);
                    release_slot(slot);
                    --live_orders_;
                }
            }
            if (q.empty()) {
                it = asks_.erase(it);
            } else {
                ++it;
            }
        }
    } else if (event.side == Side::Sell) {
        auto it = bids_.begin();
        while (it != bids_.end() && remaining > 0) {
            if (it->first < event.price_ticks) {
                break;
            }
            auto& q = it->second;
            while (!q.empty() && remaining > 0) {
                const std::uint64_t resting_id = q.front();
                auto idx_it = order_index_.find(resting_id);
                if (idx_it == order_index_.end()) {
                    q.pop_front();
                    continue;
                }

                OrderNode& node = order_pool_[idx_it->second];
                if (!node.active || node.qty <= 0) {
                    order_index_.erase(idx_it);
                    q.pop_front();
                    continue;
                }

                const std::int64_t traded = std::min(remaining, node.qty);
                execute_fill(node, it->first, traded);

                if (node.qty == 0) {
                    const std::size_t slot = idx_it->second;
                    q.pop_front();
                    order_index_.erase(node.order_id);
                    release_slot(slot);
                    --live_orders_;
                }
            }
            if (q.empty()) {
                it = bids_.erase(it);
            } else {
                ++it;
            }
        }
    }

    return remaining;
}

Engine::ApplyDecision Engine::apply_new_like(const Event& event, bool rest_if_remaining) {
    if (event.side == Side::Unknown) {
        return ApplyDecision{false, risk::RejectCode::MissingSide};
    }

    if (event.type == EventType::New && order_index_.find(event.order_id) != order_index_.end()) {
        return ApplyDecision{false, risk::RejectCode::DuplicateOrderId};
    }

    const risk::RiskDecision risk_check = check_risk(event, true);
    if (!risk_check.allow) {
        if (risk_check.trigger_kill_switch) {
            kill_switch_ = true;
        }
        return ApplyDecision{false, risk_check.code};
    }

    ++submitted_orders_;
    const std::int64_t remaining = match_aggressor(event, event.qty);
    if (rest_if_remaining && remaining > 0) {
        Event rest = event;
        rest.qty = remaining;
        add_resting_order(rest, remaining);
    }
    maybe_update_reference_price(event);
    return ApplyDecision{true, risk::RejectCode::None};
}

Engine::ApplyDecision Engine::apply_cancel(const Event& event) {
    auto it = order_index_.find(event.order_id);
    if (it == order_index_.end()) {
        return ApplyDecision{false, risk::RejectCode::UnknownOrder};
    }

    const std::size_t slot = it->second;
    OrderNode& node = order_pool_[slot];
    remove_from_level(node.order_id, node.side, node.price_ticks);
    order_index_.erase(it);
    release_slot(slot);
    --live_orders_;
    return ApplyDecision{true, risk::RejectCode::None};
}

Engine::ApplyDecision Engine::apply_modify(const Event& event) {
    auto it = order_index_.find(event.order_id);
    if (it == order_index_.end()) {
        return ApplyDecision{false, risk::RejectCode::UnknownOrder};
    }

    OrderNode& existing = order_pool_[it->second];
    if (!existing.active || existing.side != event.side || event.side == Side::Unknown) {
        return ApplyDecision{false, risk::RejectCode::ModifySideMismatch};
    }

    const risk::RiskDecision risk_check = check_risk(event, true, false);
    if (!risk_check.allow) {
        if (risk_check.trigger_kill_switch) {
            kill_switch_ = true;
        }
        return ApplyDecision{false, risk_check.code};
    }

    const bool preserve_priority = (event.price_ticks == existing.price_ticks && event.qty <= existing.qty);
    if (preserve_priority) {
        existing.qty = event.qty;
        maybe_update_reference_price(event);
        return ApplyDecision{true, risk::RejectCode::None};
    }

    const std::size_t slot = it->second;
    remove_from_level(existing.order_id, existing.side, existing.price_ticks);
    order_index_.erase(existing.order_id);
    release_slot(slot);
    --live_orders_;

    ++submitted_orders_;
    const std::int64_t remaining = match_aggressor(event, event.qty);
    if (remaining > 0) {
        Event rest = event;
        rest.qty = remaining;
        add_resting_order(rest, remaining);
    }
    maybe_update_reference_price(event);
    return ApplyDecision{true, risk::RejectCode::None};
}

std::optional<Rejection> Engine::process_one(const Event& event) {
    update_message_rate(event.ts_ns);

    if (event.symbol != config_.symbol) {
        return Rejection{event.index, risk::to_string(risk::RejectCode::SymbolMismatch)};
    }
    if (kill_switch_ && event.type != EventType::Cancel) {
        return Rejection{event.index, risk::to_string(risk::RejectCode::KillSwitchActive)};
    }

    ApplyDecision d{};
    switch (event.type) {
        case EventType::New:
            d = apply_new_like(event, true);
            break;
        case EventType::Cancel:
            d = apply_cancel(event);
            break;
        case EventType::Modify:
            d = apply_modify(event);
            break;
        case EventType::Trade:
            d = apply_new_like(event, false);
            break;
    }

    if (!d.accepted) {
        return Rejection{event.index, risk::to_string(d.code)};
    }
    return std::nullopt;
}

ProcessResult Engine::run(const std::vector<Event>& events, bool verify_invariants) {
    ProcessResult out;
    std::uint64_t prev_ts = 0;
    bool seen_ts = false;

    for (const Event& e : events) {
        ++out.events_total;
        if (seen_ts && e.ts_ns < prev_ts) {
            ++out.rejected;
            out.rejections.push_back(Rejection{e.index, risk::to_string(risk::RejectCode::OutOfOrderTimestamp)});
            continue;
        }
        prev_ts = e.ts_ns;
        seen_ts = true;

        const std::optional<Rejection> rej = process_one(e);
        if (rej.has_value()) {
            ++out.rejected;
            out.rejections.push_back(rej.value());
        } else {
            ++out.accepted;
        }

        if (verify_invariants) {
            std::string reason;
            if (!check_internal_invariants(&reason)) {
                out.invariants_ok = false;
                out.invariant_failure_index = e.index;
                out.invariant_failure_reason = reason;
                break;
            }
        }
    }

    out.fills = fills_;
    out.fills_count = fills_.size();
    out.net_position = net_position_;
    out.kill_switch = kill_switch_;
    out.final_state_hash = state_hash();
    rebuild_live_qty_cache();

    return out;
}

void Engine::rebuild_live_qty_cache() const {
    live_order_qty_cache_.clear();
    live_order_qty_cache_.reserve(order_index_.size());
    for (const auto& kv : order_index_) {
        const std::size_t idx = kv.second;
        const OrderNode& node = order_pool_[idx];
        if (node.active && node.qty > 0) {
            live_order_qty_cache_[kv.first] = node.qty;
        }
    }
}

const std::unordered_map<std::uint64_t, std::int64_t>& Engine::live_order_qty() const {
    rebuild_live_qty_cache();
    return live_order_qty_cache_;
}

std::vector<Fill> Engine::fills() const { return fills_; }

bool Engine::kill_switch_active() const { return kill_switch_; }

std::int64_t Engine::net_position() const { return net_position_; }

std::int64_t Engine::submitted_orders() const { return submitted_orders_; }

std::int64_t Engine::executed_trades() const { return executed_trades_; }

std::uint64_t Engine::state_hash() const {
    std::uint64_t h = 1469598103934665603ULL;
    h = fnv1a(h, static_cast<std::uint64_t>(kill_switch_ ? 1 : 0));
    h = fnv1a(h, static_cast<std::uint64_t>(net_position_));
    h = fnv1a(h, static_cast<std::uint64_t>(live_orders_));
    h = fnv1a(h, static_cast<std::uint64_t>(fills_.size()));

    std::vector<std::uint64_t> ids;
    ids.reserve(order_index_.size());
    for (const auto& kv : order_index_) {
        ids.push_back(kv.first);
    }
    std::sort(ids.begin(), ids.end());

    for (std::uint64_t id : ids) {
        const auto idx_it = order_index_.find(id);
        if (idx_it == order_index_.end()) {
            continue;
        }
        const OrderNode& o = order_pool_[idx_it->second];
        if (!o.active) {
            continue;
        }
        h = fnv1a(h, id);
        h = fnv1a(h, static_cast<std::uint64_t>(o.side == Side::Buy ? 1 : 2));
        h = fnv1a(h, static_cast<std::uint64_t>(o.price_ticks));
        h = fnv1a(h, static_cast<std::uint64_t>(o.qty));
        h = fnv1a(h, o.seq);
    }

    for (const Fill& f : fills_) {
        h = fnv1a(h, f.aggressor_order_id);
        h = fnv1a(h, f.resting_order_id);
        h = fnv1a(h, static_cast<std::uint64_t>(f.aggressor_side == Side::Buy ? 1 : 2));
        h = fnv1a(h, static_cast<std::uint64_t>(f.price_ticks));
        h = fnv1a(h, static_cast<std::uint64_t>(f.qty));
    }

    return h;
}

bool Engine::check_internal_invariants(std::string* reason) const {
    std::size_t counted = 0;

    auto check_levels = [&](Side side, const auto& levels) -> bool {
        for (const auto& lv : levels) {
            const std::int64_t price = lv.first;
            const auto& q = lv.second;
            for (std::uint64_t id : q) {
                const auto it = order_index_.find(id);
                if (it == order_index_.end()) {
                    if (reason) {
                        *reason = "order_missing_from_index";
                    }
                    return false;
                }
                const OrderNode& node = order_pool_[it->second];
                if (!node.active) {
                    if (reason) {
                        *reason = "inactive_order_in_level";
                    }
                    return false;
                }
                if (node.side != side || node.price_ticks != price || node.qty <= 0) {
                    if (reason) {
                        *reason = "order_metadata_mismatch";
                    }
                    return false;
                }
                ++counted;
            }
        }
        return true;
    };

    if (!check_levels(Side::Buy, bids_) || !check_levels(Side::Sell, asks_)) {
        return false;
    }

    if (counted != order_index_.size()) {
        if (reason) {
            *reason = "order_count_mismatch";
        }
        return false;
    }

    if (!bids_.empty() && !asks_.empty()) {
        const std::int64_t best_bid = bids_.begin()->first;
        const std::int64_t best_ask = asks_.begin()->first;
        if (best_bid >= best_ask) {
            if (reason) {
                *reason = "crossed_book";
            }
            return false;
        }
    }

    return true;
}

}  // namespace replayguard
