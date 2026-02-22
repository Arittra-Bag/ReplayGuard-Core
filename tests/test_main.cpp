#include "bench.hpp"
#include "bench/bench_config.hpp"
#include "engine.hpp"
#include "journal/journal.hpp"
#include "protocol/market_data.hpp"
#include "replay/recovery.hpp"
#include "synthetic/generator.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace replayguard;

namespace {

Event mk(std::size_t i, std::uint64_t ts, EventType t, std::uint64_t id, Side s, std::int64_t px, std::int64_t q,
         const std::string& sym) {
    Event e;
    e.index = i;
    e.ts_ns = ts;
    e.type = t;
    e.order_id = id;
    e.side = s;
    e.price_ticks = px;
    e.qty = q;
    e.symbol = sym;
    return e;
}

EngineConfig base_cfg() {
    EngineConfig c;
    c.max_order_qty = 1000;
    c.max_order_notional = 10000000;
    c.max_position_per_symbol = 100000;
    c.max_msg_rate_per_sec = 1000000;
    c.max_live_orders = 1000000;
    c.max_order_to_trade_ratio = 1000.0;
    c.fat_finger_bps = 2000;
    c.order_pool_capacity = 1000000;
    c.kill_on_any_risk_breach = true;
    c.replay_seed = 1;
    c.symbol = "BTCUSD";
    return c;
}

void require_true(bool v, const std::string& msg) {
    if (!v) {
        throw std::runtime_error(msg);
    }
}

void test_sequence_gap_detection_and_request() {
    std::vector<protocol::MdFrame> frames;
    frames.push_back(protocol::MdFrame{1, 100, protocol::MdFrameType::Add, "a", mk(0, 100, EventType::New, 1, Side::Buy, 100, 1, "BTCUSD")});
    frames.push_back(protocol::MdFrame{3, 200, protocol::MdFrameType::Add, "b", mk(1, 200, EventType::New, 2, Side::Buy, 100, 1, "BTCUSD")});

    protocol::MarketDataAdapter adapter(std::move(frames));
    (void)adapter.next_frame();
    (void)adapter.next_frame();
    const auto gap = adapter.last_detected_gap();
    require_true(gap.has_value(), "expected detected gap");
    require_true(gap->first == 2 && gap->second == 2, "gap bounds mismatch");
    require_true(adapter.request_gap(gap->first, gap->second), "gap request failed");
    require_true(adapter.requested_gaps().size() == 1, "gap request count mismatch");
}

void test_out_of_order_reject() {
    Engine engine(base_cfg());
    std::vector<Event> events = {
        mk(0, 10, EventType::New, 1, Side::Buy, 100, 1, "BTCUSD"),
        mk(1, 9, EventType::Cancel, 1, Side::Unknown, 0, 0, "BTCUSD"),
    };
    ProcessResult r = engine.run(events, true);
    require_true(r.rejected == 1, "expected one out-of-order rejection");
}

void test_fat_finger_and_msg_rate_kill() {
    EngineConfig c = base_cfg();
    c.fat_finger_bps = 10;      // 0.10%
    c.max_msg_rate_per_sec = 2; // third msg same second breaches
    Engine engine(c);

    std::vector<Event> events = {
        mk(0, 1'000'000'010ULL, EventType::New, 1, Side::Buy, 100000, 1, "BTCUSD"),
        mk(1, 1'000'000'020ULL, EventType::New, 2, Side::Buy, 120000, 1, "BTCUSD"), // fat finger
        mk(2, 1'000'000'030ULL, EventType::New, 3, Side::Buy, 100001, 1, "BTCUSD"), // msg rate/kill blocks
    };

    ProcessResult r = engine.run(events, true);
    require_true(r.kill_switch, "kill switch should be active");
    bool saw_fat = false;
    bool saw_kill = false;
    for (const Rejection& rej : r.rejections) {
        if (rej.reason == "fat_finger_breach") {
            saw_fat = true;
        }
        if (rej.reason == "kill_switch_active") {
            saw_kill = true;
        }
    }
    require_true(saw_fat, "missing fat-finger rejection");
    require_true(saw_kill, "missing kill-switch rejection");
}

void test_recovery_replays_to_same_hash() {
    const std::string journal_path = "test_recovery.jnl";
    std::vector<Event> events = {
        mk(0, 1, EventType::New, 1, Side::Buy, 100, 5, "BTCUSD"),
        mk(1, 2, EventType::New, 2, Side::Sell, 101, 3, "BTCUSD"),
        mk(2, 3, EventType::Trade, 3, Side::Buy, 101, 2, "BTCUSD"),
    };

    Engine engine(base_cfg());
    ProcessResult r = engine.run(events, true);

    journal::JournalWriter writer(journal_path, true);
    for (const auto& e : events) {
        writer.append_event(e);
    }
    for (const auto& rej : r.rejections) {
        writer.append_rejection(rej);
    }
    for (const auto& f : r.fills) {
        writer.append_fill(f);
    }

    replay::RecoveryResult rr = replay::recover_state(base_cfg(), journal_path);
    require_true(rr.checksum_ok, "journal checksum failed");
    require_true(rr.final_state_hash == r.final_state_hash, "recovered hash mismatch");
    (void)std::remove(journal_path.c_str());
}

void test_checksum_detects_first_record_corruption() {
    const std::string journal_path = "test_recovery.jnl";
    std::vector<Event> events = {
        mk(0, 1, EventType::New, 1, Side::Buy, 100, 5, "BTCUSD"),
        mk(1, 2, EventType::Trade, 2, Side::Sell, 100, 1, "BTCUSD"),
    };

    journal::JournalWriter writer(journal_path, true);
    for (const auto& e : events) {
        writer.append_event(e);
    }

    std::fstream io(journal_path, std::ios::in | std::ios::out | std::ios::binary);
    require_true(static_cast<bool>(io), "failed to open test journal for corruption");
    io.seekg(16, std::ios::beg);
    char b = 0;
    io.read(&b, 1);
    require_true(static_cast<bool>(io), "failed to read first checksum byte");
    b ^= 0x01;
    io.seekp(16, std::ios::beg);
    io.write(&b, 1);
    io.flush();
    io.close();

    {
        journal::JournalReader reader(journal_path);
        require_true(!reader.checksum_verify(), "checksum verification should fail for first-record corruption");
    }
    (void)std::remove(journal_path.c_str());
}

void test_modify_allowed_at_live_order_cap() {
    EngineConfig c = base_cfg();
    c.max_live_orders = 1;
    c.kill_on_any_risk_breach = false;
    Engine engine(c);

    std::vector<Event> events = {
        mk(0, 1, EventType::New, 1, Side::Buy, 100, 10, "BTCUSD"),
        mk(1, 2, EventType::Modify, 1, Side::Buy, 100, 9, "BTCUSD"),
    };

    ProcessResult r = engine.run(events, true);
    require_true(r.rejected == 0, "modify should not be rejected at live-order cap");
    const auto live = engine.live_order_qty();
    const auto it = live.find(1);
    require_true(it != live.end() && it->second == 9, "modify should update resting quantity");
}

void test_determinism_10_runs() {
    std::vector<Event> events = {
        mk(0, 1, EventType::New, 1, Side::Buy, 100, 5, "BTCUSD"),
        mk(1, 2, EventType::New, 2, Side::Sell, 101, 3, "BTCUSD"),
        mk(2, 3, EventType::Trade, 3, Side::Buy, 101, 2, "BTCUSD"),
        mk(3, 4, EventType::Modify, 1, Side::Buy, 100, 4, "BTCUSD"),
        mk(4, 5, EventType::Cancel, 2, Side::Unknown, 0, 0, "BTCUSD"),
    };

    std::uint64_t expected = 0;
    for (int i = 0; i < 10; ++i) {
        Engine engine(base_cfg());
        ProcessResult r = engine.run(events, true);
        if (i == 0) {
            expected = r.final_state_hash;
        } else {
            require_true(r.final_state_hash == expected, "determinism hash mismatch");
        }
    }
}

void test_large_benchmark_with_warmup() {
    synthetic::GeneratorConfig gc{};
    gc.event_count = 100000;
    gc.seed = 99;
    gc.symbol = "BTCUSD";
    std::vector<Event> events = synthetic::generate_events(gc);

    BenchConfig bc{};
    bc.warmup_events = 1000;
    bc.measured_events = 50000;
    bc.runs = 2;

    BenchResult b = run_benchmark(base_cfg(), events, bc);
    require_true(b.p99_ns > 0, "expected p99 > 0");
    require_true(b.p999_ns > 0, "expected p999 > 0");
    require_true(b.throughput_eps > 0.0, "expected throughput > 0");
}

}  // namespace

int main() {
    int passed = 0;
    int failed = 0;

    const std::vector<std::pair<std::string, void (*)()>> tests = {
        {"sequence_gap_detection_and_request", test_sequence_gap_detection_and_request},
        {"out_of_order_reject", test_out_of_order_reject},
        {"fat_finger_and_msg_rate_kill", test_fat_finger_and_msg_rate_kill},
        {"recovery_replays_to_same_hash", test_recovery_replays_to_same_hash},
        {"checksum_detects_first_record_corruption", test_checksum_detects_first_record_corruption},
        {"modify_allowed_at_live_order_cap", test_modify_allowed_at_live_order_cap},
        {"determinism_10_runs", test_determinism_10_runs},
        {"large_benchmark_with_warmup", test_large_benchmark_with_warmup},
    };

    for (const auto& t : tests) {
        try {
            t.second();
            ++passed;
            std::cout << "[PASS] " << t.first << "\n";
        } catch (const std::exception& ex) {
            ++failed;
            std::cout << "[FAIL] " << t.first << ": " << ex.what() << "\n";
        }
    }

    std::cout << "passed=" << passed << " failed=" << failed << "\n";
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
