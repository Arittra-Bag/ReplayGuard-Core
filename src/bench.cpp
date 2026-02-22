#include "bench.hpp"
#include "engine.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace replayguard {
namespace {

std::uint64_t percentile(std::vector<std::uint64_t> values, double q) {
    if (values.empty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    const std::size_t idx = static_cast<std::size_t>(q * static_cast<double>(values.size() - 1));
    return values[idx];
}

double variance(const std::vector<double>& values) {
    if (values.size() < 2) {
        return 0.0;
    }
    double mean = 0.0;
    for (double v : values) {
        mean += v;
    }
    mean /= static_cast<double>(values.size());

    double acc = 0.0;
    for (double v : values) {
        const double d = v - mean;
        acc += d * d;
    }
    return acc / static_cast<double>(values.size() - 1);
}

std::string build_type() {
#ifdef NDEBUG
    return "Release";
#else
    return "Debug";
#endif
}

}  // namespace

BenchResult run_benchmark(const EngineConfig& config, const std::vector<Event>& events, const BenchConfig& config_bench) {
    if (events.empty()) {
        throw std::runtime_error("benchmark events cannot be empty");
    }
    if (config_bench.runs == 0) {
        throw std::runtime_error("benchmark runs must be > 0");
    }

    const std::uint64_t warmup = config_bench.warmup_events;
    const std::uint64_t measured = config_bench.measured_events == 0 ? static_cast<std::uint64_t>(events.size())
                                                                      : config_bench.measured_events;

    std::vector<std::uint64_t> all_latencies;
    all_latencies.reserve(static_cast<std::size_t>(measured * config_bench.runs));
    std::vector<double> run_throughputs;
    run_throughputs.reserve(static_cast<std::size_t>(config_bench.runs));
    std::uint64_t final_hash = 0;

    for (std::uint64_t r = 0; r < config_bench.runs; ++r) {
        Engine engine(config);

        for (std::uint64_t i = 0; i < warmup; ++i) {
            const Event& e = events[static_cast<std::size_t>(i % events.size())];
            (void)engine.process_one(e);
        }

        const auto run_start = std::chrono::steady_clock::now();
        for (std::uint64_t i = 0; i < measured; ++i) {
            const Event& e = events[static_cast<std::size_t>((warmup + i) % events.size())];
            const auto t0 = std::chrono::steady_clock::now();
            (void)engine.process_one(e);
            const auto t1 = std::chrono::steady_clock::now();
            all_latencies.push_back(static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
        }
        const auto run_end = std::chrono::steady_clock::now();
        const double secs = std::chrono::duration<double>(run_end - run_start).count();
        run_throughputs.push_back(secs > 0.0 ? static_cast<double>(measured) / secs : 0.0);
        final_hash = engine.state_hash();
    }

    double avg_throughput = 0.0;
    for (double t : run_throughputs) {
        avg_throughput += t;
    }
    avg_throughput /= static_cast<double>(run_throughputs.size());

    BenchResult out;
    out.events_total = measured * config_bench.runs;
    out.runs = config_bench.runs;
    out.warmup_events = warmup;
    out.measured_events = measured;
    out.throughput_eps = avg_throughput;
    out.p50_ns = percentile(all_latencies, 0.50);
    out.p95_ns = percentile(all_latencies, 0.95);
    out.p99_ns = percentile(all_latencies, 0.99);
    out.p999_ns = percentile(all_latencies, 0.999);
    out.run_to_run_variance = variance(run_throughputs);
    out.state_hash_last_iter = final_hash;
    out.build_type = build_type();
    return out;
}

void write_bench_json(const std::string& output_path, const BenchResult& r) {
    std::ofstream out(output_path);
    if (!out) {
        throw std::runtime_error("Cannot write bench file: " + output_path);
    }

    out << "{\n";
    out << "  \"events_total\": " << r.events_total << ",\n";
    out << "  \"runs\": " << r.runs << ",\n";
    out << "  \"warmup_events\": " << r.warmup_events << ",\n";
    out << "  \"measured_events\": " << r.measured_events << ",\n";
    out << "  \"throughput_eps\": " << r.throughput_eps << ",\n";
    out << "  \"p50_ns\": " << r.p50_ns << ",\n";
    out << "  \"p95_ns\": " << r.p95_ns << ",\n";
    out << "  \"p99_ns\": " << r.p99_ns << ",\n";
    out << "  \"p999_ns\": " << r.p999_ns << ",\n";
    out << "  \"run_to_run_variance\": " << r.run_to_run_variance << ",\n";
    out << "  \"state_hash_last_iter\": " << r.state_hash_last_iter << ",\n";
    out << "  \"build_type\": \"" << r.build_type << "\"\n";
    out << "}\n";
}

}  // namespace replayguard

