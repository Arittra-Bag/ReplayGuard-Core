#include "bench.hpp"
#include "bench/bench_config.hpp"
#include "config.hpp"
#include "engine.hpp"
#include "invariants.hpp"
#include "journal/journal.hpp"
#include "parser.hpp"
#include "protocol/market_data.hpp"
#include "protocol/order_entry.hpp"
#include "replay/recovery.hpp"
#include "synthetic/generator.hpp"
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using ArgMap = std::unordered_map<std::string, std::string>;

void usage() {
    std::cout << "Usage:\n"
              << "  replayguard_core run --config <path> --events <path> [--journal <path>]\n"
              << "  replayguard_core bench --config <path> [--events <path>] [--count <n>] [--warmup <n>] [--measured <n>] [--runs <n>] [--out <path>]\n"
              << "  replayguard_core verify --events <path> --out <path>\n"
              << "  replayguard_core generate --out <path> [--count <n>] [--seed <n>] [--symbol <s>]\n"
              << "  replayguard_core protocol-sim --config <path> --events <path> [--inject-gap-index <n>]\n"
              << "  replayguard_core recover --config <path> --journal <path> [--offset <n>]\n";
}

ArgMap parse_options(int argc, char** argv, int start_index) {
    ArgMap out;
    for (int i = start_index; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg.rfind("--", 0) != 0) {
            throw std::runtime_error("Unknown positional argument: " + arg);
        }
        if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
            out[arg] = argv[++i];
        } else {
            out[arg] = "true";
        }
    }
    return out;
}

std::string require_opt(const ArgMap& options, const std::string& key) {
    auto it = options.find(key);
    if (it == options.end()) {
        throw std::runtime_error("Missing required argument: " + key);
    }
    return it->second;
}

std::uint64_t opt_u64(const ArgMap& options, const std::string& key, std::uint64_t def) {
    auto it = options.find(key);
    if (it == options.end()) {
        return def;
    }
    return static_cast<std::uint64_t>(std::stoull(it->second));
}

std::string opt_str(const ArgMap& options, const std::string& key, std::string def = "") {
    auto it = options.find(key);
    if (it == options.end()) {
        return def;
    }
    return it->second;
}

void command_run(const ArgMap& options) {
    const replayguard::EngineConfig config = replayguard::load_config(require_opt(options, "--config"));
    const std::vector<replayguard::Event> events = replayguard::parse_events_csv(require_opt(options, "--events"));
    const std::string journal_path = opt_str(options, "--journal");

    replayguard::Engine engine(config);
    replayguard::ProcessResult result = engine.run(events, true);

    if (!journal_path.empty()) {
        replayguard::journal::JournalWriter writer(journal_path, true);
        for (const auto& e : events) {
            writer.append_event(e);
        }
        for (const auto& rej : result.rejections) {
            writer.append_rejection(rej);
        }
        for (const auto& fill : result.fills) {
            writer.append_fill(fill);
        }
    }

    std::cout << "events_total=" << result.events_total << "\n";
    std::cout << "accepted=" << result.accepted << "\n";
    std::cout << "rejected=" << result.rejected << "\n";
    std::cout << "fills=" << result.fills_count << "\n";
    std::cout << "net_position=" << result.net_position << "\n";
    std::cout << "kill_switch=" << (result.kill_switch ? "true" : "false") << "\n";
    std::cout << "final_state_hash=" << result.final_state_hash << "\n";
    std::cout << "invariants_ok=" << (result.invariants_ok ? "true" : "false") << "\n";
}

void command_verify(const ArgMap& options) {
    const std::vector<replayguard::Event> events = replayguard::parse_events_csv(require_opt(options, "--events"));
    const replayguard::EventStreamReport stream_report = replayguard::verify_event_stream(events);

    replayguard::EngineConfig permissive{};
    permissive.max_order_qty = std::numeric_limits<std::int64_t>::max() / 4;
    permissive.max_order_notional = std::numeric_limits<std::int64_t>::max() / 4;
    permissive.max_position_per_symbol = std::numeric_limits<std::int64_t>::max() / 4;
    permissive.max_msg_rate_per_sec = std::numeric_limits<std::int64_t>::max() / 4;
    permissive.max_live_orders = std::numeric_limits<std::int64_t>::max() / 4;
    permissive.max_order_to_trade_ratio = 1e9;
    permissive.fat_finger_bps = 0;
    permissive.order_pool_capacity = 1'000'000;
    permissive.kill_on_any_risk_breach = false;
    permissive.replay_seed = 1;
    permissive.symbol = events.empty() ? "BTCUSD" : events.front().symbol;

    replayguard::Engine engine(permissive);
    const replayguard::ProcessResult run_result = engine.run(events, true);

    const std::string report = replayguard::format_invariant_report(
        stream_report, run_result.invariants_ok, run_result.invariant_failure_index, run_result.invariant_failure_reason);

    const std::string out_path = require_opt(options, "--out");
    std::ofstream out(out_path);
    if (!out) {
        throw std::runtime_error("Cannot write verify output path: " + out_path);
    }
    out << report;
    std::cout << "wrote=" << out_path << "\n";
    std::cout << report;
}

std::vector<replayguard::Event> load_or_generate_events(const ArgMap& options, const replayguard::EngineConfig& config) {
    const std::string events_path = opt_str(options, "--events");
    if (!events_path.empty()) {
        return replayguard::parse_events_csv(events_path);
    }

    replayguard::synthetic::GeneratorConfig gen{};
    gen.event_count = opt_u64(options, "--count", 1'000'000);
    gen.seed = opt_u64(options, "--seed", config.replay_seed);
    gen.symbol = config.symbol;
    return replayguard::synthetic::generate_events(gen);
}

void command_bench(const ArgMap& options) {
    const replayguard::EngineConfig config = replayguard::load_config(require_opt(options, "--config"));
    const std::vector<replayguard::Event> events = load_or_generate_events(options, config);

    replayguard::BenchConfig bench_cfg{};
    bench_cfg.warmup_events = opt_u64(options, "--warmup", bench_cfg.warmup_events);
    bench_cfg.measured_events = opt_u64(options, "--measured", bench_cfg.measured_events);
    bench_cfg.runs = opt_u64(options, "--runs", bench_cfg.runs);
    bench_cfg.seed = opt_u64(options, "--seed", bench_cfg.seed);

    const replayguard::BenchResult result = replayguard::run_benchmark(config, events, bench_cfg);
    const std::string out_path = opt_str(options, "--out", "artifacts/bench.json");
    replayguard::write_bench_json(out_path, result);

    std::cout << "wrote=" << out_path << "\n";
    std::cout << "events_total=" << result.events_total << "\n";
    std::cout << "runs=" << result.runs << "\n";
    std::cout << "warmup_events=" << result.warmup_events << "\n";
    std::cout << "measured_events=" << result.measured_events << "\n";
    std::cout << "throughput_eps=" << result.throughput_eps << "\n";
    std::cout << "p50_ns=" << result.p50_ns << "\n";
    std::cout << "p95_ns=" << result.p95_ns << "\n";
    std::cout << "p99_ns=" << result.p99_ns << "\n";
    std::cout << "p999_ns=" << result.p999_ns << "\n";
    std::cout << "run_to_run_variance=" << result.run_to_run_variance << "\n";
    std::cout << "state_hash_last_iter=" << result.state_hash_last_iter << "\n";
}

void command_generate(const ArgMap& options) {
    replayguard::synthetic::GeneratorConfig cfg{};
    cfg.event_count = opt_u64(options, "--count", cfg.event_count);
    cfg.seed = opt_u64(options, "--seed", cfg.seed);
    cfg.symbol = opt_str(options, "--symbol", cfg.symbol);
    cfg.base_price_ticks = static_cast<std::int64_t>(opt_u64(options, "--base-price", static_cast<std::uint64_t>(cfg.base_price_ticks)));
    cfg.max_qty = static_cast<std::int64_t>(opt_u64(options, "--max-qty", static_cast<std::uint64_t>(cfg.max_qty)));
    const std::string out_path = require_opt(options, "--out");

    const std::vector<replayguard::Event> events = replayguard::synthetic::generate_events(cfg);
    replayguard::synthetic::write_events_csv(out_path, events);

    std::cout << "wrote=" << out_path << "\n";
    std::cout << "events_generated=" << events.size() << "\n";
}

void command_protocol_sim(const ArgMap& options) {
    const replayguard::EngineConfig config = replayguard::load_config(require_opt(options, "--config"));
    std::vector<replayguard::Event> events = replayguard::parse_events_csv(require_opt(options, "--events"));
    const std::uint64_t gap_index = opt_u64(options, "--inject-gap-index", std::numeric_limits<std::uint64_t>::max());

    std::vector<replayguard::protocol::MdFrame> frames;
    frames.reserve(events.size());
    std::uint64_t seq = 1;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (static_cast<std::uint64_t>(i) == gap_index) {
            seq += 1;  // creates a sequence hole
        }
        replayguard::protocol::MdFrame f;
        f.seq_no = seq++;
        f.ts_ns = events[i].ts_ns;
        f.type = replayguard::protocol::event_to_md_type(events[i].type);
        f.payload_view = "offline";
        f.event = events[i];
        frames.push_back(f);
    }

    replayguard::protocol::MarketDataAdapter md(std::move(frames));
    replayguard::protocol::OrderEntryAdapter oe;
    replayguard::Engine engine(config);

    std::size_t gaps = 0;
    while (true) {
        auto frame = md.next_frame();
        if (!frame.has_value()) {
            break;
        }
        const auto gap = md.last_detected_gap();
        if (gap.has_value()) {
            ++gaps;
            (void)md.request_gap(gap->first, gap->second);
        }

        const replayguard::Event& e = frame->event;
        if (e.type != replayguard::EventType::Trade) {
            replayguard::protocol::OrderRequest req;
            req.cl_ord_id = e.order_id;
            req.side = e.side;
            req.price_ticks = e.price_ticks;
            req.qty = e.qty;
            req.symbol = e.symbol;
            oe.send(req, e.ts_ns);
        }
        (void)engine.process_one(e);
    }

    const auto responses = oe.poll_responses();
    std::size_t rejects = 0;
    for (const auto& r : responses) {
        if (r.ack_type == replayguard::protocol::AckType::Reject) {
            ++rejects;
        }
    }

    std::cout << "gaps_detected=" << gaps << "\n";
    std::cout << "gap_requests=" << md.requested_gaps().size() << "\n";
    std::cout << "order_entry_responses=" << responses.size() << "\n";
    std::cout << "order_entry_rejects=" << rejects << "\n";
    std::cout << "final_state_hash=" << engine.state_hash() << "\n";
}

void command_recover(const ArgMap& options) {
    const replayguard::EngineConfig config = replayguard::load_config(require_opt(options, "--config"));
    const std::string journal_path = require_opt(options, "--journal");
    const std::size_t offset = static_cast<std::size_t>(opt_u64(options, "--offset", 0));

    const replayguard::replay::RecoveryResult result = replayguard::replay::recover_state(config, journal_path, offset);
    std::cout << "checksum_ok=" << (result.checksum_ok ? "true" : "false") << "\n";
    std::cout << "replayed_events=" << result.replayed_events << "\n";
    std::cout << "final_state_hash=" << result.final_state_hash << "\n";
    std::cout << "net_position=" << result.net_position << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 1;
    }

    try {
        const std::string command = argv[1];
        const ArgMap options = parse_options(argc, argv, 2);

        if (command == "run") {
            command_run(options);
            return 0;
        }
        if (command == "bench") {
            command_bench(options);
            return 0;
        }
        if (command == "verify") {
            command_verify(options);
            return 0;
        }
        if (command == "generate") {
            command_generate(options);
            return 0;
        }
        if (command == "protocol-sim") {
            command_protocol_sim(options);
            return 0;
        }
        if (command == "recover") {
            command_recover(options);
            return 0;
        }

        usage();
        return 1;
    } catch (const std::exception& ex) {
        std::cerr << "error: " << ex.what() << "\n";
        return 2;
    }
}
