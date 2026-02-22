#pragma once

#include "bench/bench_config.hpp"
#include "config.hpp"
#include "types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace replayguard {

struct BenchResult {
    std::uint64_t events_total{};
    std::uint64_t runs{};
    std::uint64_t warmup_events{};
    std::uint64_t measured_events{};
    double throughput_eps{};
    std::uint64_t p50_ns{};
    std::uint64_t p95_ns{};
    std::uint64_t p99_ns{};
    std::uint64_t p999_ns{};
    double run_to_run_variance{};
    std::uint64_t state_hash_last_iter{};
    std::string build_type;
};

BenchResult run_benchmark(const EngineConfig& config, const std::vector<Event>& events, const BenchConfig& config_bench);
void write_bench_json(const std::string& output_path, const BenchResult& result);

}  // namespace replayguard
