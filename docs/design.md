# ReplayGuard Core Design Notes

## Objective

Push an interview-grade matching project closer to HFT-system expectations by improving:

- hot-path consistency
- risk breadth
- protocol sequencing realism
- recovery determinism
- benchmark credibility

## Key Design Upgrades

1. Price levels: `std::map<price, deque<order_id>>`
- Removes per-event price sorting in matching.
- Preserves explicit best-price iteration and deterministic queue behavior.

2. Order storage: pooled slots with free list
- Reduces allocation churn in steady state.
- Supports predictable live-order lifecycle and replay consistency.

3. Risk policy expansion
- Added message-rate guard, live-order cap, order-to-trade ratio, and fat-finger bps controls.
- Optional fail-closed kill-on-risk behavior.

4. Protocol/session abstraction
- `MarketDataAdapter` with sequence-gap detection and explicit gap request API.
- `OrderEntryAdapter` with ack/reject response queue for offline protocol simulation.

5. Journal + recovery
- Append-only binary record format with per-record checksum.
- Replay-from-offset and checksum verification.
- Recovery path replays journaled events and re-derives final state hash.

6. Benchmark quality
- Warmup and measured phases are separated.
- Multi-run throughput averaged with run-to-run variance.
- Tail latency includes p99.9.

## Tradeoffs

1. Maps/deques over custom intrusive trees
- More transparent and safer for interview review.
- Slower than highly tuned exchange internals, but structurally aligned.

2. Offline protocol simulation over full network stack
- Fast to validate sequencing semantics and gap behavior.
- Does not replace AF_XDP/DPDK live-path engineering.

3. Binary journal with compact custom format
- Dependency-light and deterministic.
- Simpler than production WAL/segment systems.

## Determinism Contract

- Input order and timestamps drive strict event progression.
- Out-of-order timestamps are deterministic rejects.
- Final hash includes live book state + fills + kill-switch state.
- Replay and recovery are expected to converge to identical final hash for identical inputs.

