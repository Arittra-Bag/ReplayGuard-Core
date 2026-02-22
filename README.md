# ReplayGuard Core

ReplayGuard Core is a C++20 deterministic replay and execution core upgraded toward HFT-style systems rigor:

- deterministic matching and state hashing
- map/deque hot-path price levels (no per-event sort)
- order-pool allocator model for stable steady-state behavior
- expanded pre-trade risk envelope (rate/live-orders/ratio/fat-finger)
- sequence-gap aware protocol simulation layer
- append-only binary journal + deterministic recovery replay
- warmup-aware multi-run benchmark with p99.9 and variance
- sanitizer/fuzzer build hooks

## Build

```bash
cmake -S . -B build
cmake --build build --config Debug
cmake --build build --config Release
```

Sanitizers (clang/gcc):

```bash
cmake -S . -B build-asan -DREPLAYGUARD_ENABLE_SANITIZERS=ON
cmake --build build-asan
```

Fuzz targets (clang + libFuzzer):

```bash
cmake -S . -B build-fuzz -DREPLAYGUARD_ENABLE_FUZZERS=ON
cmake --build build-fuzz
```

## Core Commands

Run engine:

```bash
./build/Debug/replayguard_core run --config config/config.json --events data/events.csv --journal artifacts/session.jnl
```

Verify invariants:

```bash
./build/Debug/replayguard_core verify --events data/events.csv --out artifacts/invariants_report.txt
```

Generate deterministic synthetic feed (1M by default):

```bash
./build/Debug/replayguard_core generate --out data/generated_1m.csv --count 1000000 --seed 42 --symbol BTCUSD
```

Benchmark with warmup/measured/runs:

```bash
./build/Release/replayguard_core bench --config config/config.json --events data/generated_1m.csv --warmup 100000 --measured 500000 --runs 5 --out artifacts/bench_release.json
```

Protocol simulation with injected sequence gap:

```bash
./build/Debug/replayguard_core protocol-sim --config config/config.json --events data/events.csv --inject-gap-index 5
```

Recover from journal:

```bash
./build/Debug/replayguard_core recover --config config/config.json --journal artifacts/session.jnl --offset 0
```

## Test

```bash
./build/Debug/replayguard_tests
```

Current regression covers:

- sequence gap detection + gap request
- out-of-order deterministic reject
- fat-finger + message-rate kill behavior
- journal recovery hash equivalence
- 10-run determinism hash stability
- warmup benchmark path on large synthetic stream

## Event Schema

`ts_ns,type,order_id,side,price_ticks,qty,symbol`

- `type`: `NEW|CANCEL|MODIFY|TRADE`
- `side`: `BUY|SELL` for `NEW/MODIFY/TRADE`; empty for `CANCEL`

## Extended Config Fields

- `max_order_qty`
- `max_order_notional`
- `max_position_per_symbol`
- `max_msg_rate_per_sec`
- `max_live_orders`
- `max_order_to_trade_ratio`
- `fat_finger_bps`
- `order_pool_capacity`
- `kill_on_any_risk_breach`
- `replay_seed`
- `symbol`

## Bench Output Fields

- `events_total`
- `runs`
- `warmup_events`
- `measured_events`
- `throughput_eps`
- `p50_ns`
- `p95_ns`
- `p99_ns`
- `p999_ns`
- `run_to_run_variance`
- `state_hash_last_iter`
- `build_type`

## Sample Results (generated_100k.csv)

| Build | events_total | runs | warmup | measured | throughput_eps | p50_ns | p95_ns | p99_ns | p999_ns |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Debug | 250000 | 5 | 10000 | 50000 | 681954 | 1200 | 2000 | 2400 | 18500 |
| Release | 250000 | 5 | 10000 | 50000 | 6823340 | 100 | 200 | 300 | 600 |

## Resume Bullet

Built a deterministic exchange-replay execution core in C++ with protocol-gap handling, expanded pre-trade risk controls, append-only journal recovery, and reproducible warmup-aware latency benchmarks (p50/p99/p99.9, variance).
