## Executive summary
ReplayGuard Core is currently a local CLI with no network listener, so the top risks are integrity and availability failures caused by untrusted or malformed input files (`--config`, `--events`, `--journal`) and by weak trust assumptions around output artifacts. The highest-risk themes for a prod-grade trajectory are (1) denial-of-service from oversized/corrupt journal or event inputs, (2) integrity weakness of journal checksums for tamper detection, and (3) configuration tampering or confusion causing weakened risk controls.

## Scope and assumptions
- In-scope paths:
  - `src/main.cpp`
  - `src/engine.cpp`, `include/engine.hpp`
  - `src/config.cpp`, `src/parser.cpp`
  - `src/journal/journal.cpp`, `src/replay/recovery.cpp`
  - `src/protocol/market_data.cpp`, `src/protocol/order_entry.cpp`
  - `config/config.json`, `data/events.csv`
- Out-of-scope:
  - Compiler/runtime CVEs and OS hardening
  - Non-runtime interview materials and benchmark claims in docs
  - CI/release pipeline hardening (not implemented as an internet-facing service)
- Explicit assumptions:
  - Current deployment is local/offline CLI usage (user confirmed).
  - Inputs may become semi-untrusted in near-term MVP (I assume mixed trust for calibration).
  - This is a POC/MVP for future prod-grade usage; security controls should avoid heavy platform redesign unless high value.
- Open questions that could materially change ranking:
  - Will this binary be wrapped by an API service that accepts uploaded config/events/journals?
  - Will journal files be treated as audit/compliance evidence or just engineering artifacts?

## System model
### Primary components
- CLI command router: parses subcommands and options, dispatches run/bench/verify/generate/protocol-sim/recover (`src/main.cpp:276`, `src/main.cpp:287`).
- Config parser: custom JSON-like parsing and conversion to `EngineConfig` (`src/config.cpp:111`, `src/config.cpp:35`).
- Event CSV parser: loads full event stream into memory and normalizes cancel rows (`src/parser.cpp:54`, `src/parser.cpp:74`).
- Matching/risk engine: applies events, updates order book, executes fills, enforces risk checks (`src/engine.cpp:79`, `src/engine.cpp:352`).
- Journal subsystem: append-only binary records with per-record checksum and replay (`src/journal/journal.cpp:139`, `src/journal/journal.cpp:164`).
- Recovery subsystem: verifies journal checksum and replays event records through engine (`src/replay/recovery.cpp:8`, `src/replay/recovery.cpp:12`).
- Protocol simulation adapters: local sequence-gap and ack/reject simulation helpers (`src/protocol/market_data.cpp:7`, `src/protocol/order_entry.cpp:5`).

### Data flows and trust boundaries
- Operator shell -> CLI process (`argv` parsing).
  - Data: command + file paths + numeric params.
  - Channel: local process invocation.
  - Security guarantees: none in code beyond required option presence (`src/main.cpp:55`).
  - Validation: positional-arg rejection and required-arg checks (`src/main.cpp:41`, `src/main.cpp:55`).
- Filesystem input (`config/events/journal`) -> parsers/recovery.
  - Data: JSON-like config, CSV events, binary journal records.
  - Channel: local file I/O (`std::ifstream`).
  - Security guarantees: format checks and exceptions, not sandboxing or auth (`src/config.cpp:111`, `src/parser.cpp:54`, `src/journal/journal.cpp:166`).
  - Validation: field parsing, numeric checks, checksum verification (`src/config.cpp:139`, `src/parser.cpp:76`, `src/journal/journal.cpp:242`).
- Parsed events/config -> engine/risk state machine.
  - Data: normalized `Event` stream and `EngineConfig` limits.
  - Channel: in-process function calls.
  - Security guarantees: deterministic event progression and reject paths (`src/engine.cpp:384`, `src/engine.cpp:352`).
  - Validation: quantity/price/position/rate/live-order/fat-finger checks (`src/engine.cpp:79`).
- Engine outputs -> filesystem artifacts (`journal`, `bench`, `verify report`, generated CSV).
  - Data: result metrics, reports, append-only records.
  - Channel: local file writes (`std::ofstream`).
  - Security guarantees: write success checks only (`src/main.cpp:131`, `src/bench.cpp:116`, `src/journal/journal.cpp:140`).
  - Validation: none on output path ownership/safety.

#### Diagram
```mermaid
flowchart LR
  Operator["Operator"] --> CLI["replayguard_core CLI"]
  Files["Input Files"] --> Config["Config Parser"]
  Files --> Parser["CSV Parser"]
  Files --> Recovery["Recovery Reader"]
  CLI --> Config
  CLI --> Parser
  Config --> Engine["Engine and Risk"]
  Parser --> Engine
  Recovery --> Engine
  Engine --> Journal["Journal Writer"]
  Engine --> Outputs["Reports, Bench, Generate"]
  CLI --> Protocol["Protocol Sim"]
  Protocol --> Engine
```

## Assets and security objectives
| Asset | Why it matters | Security objective (C/I/A) |
|---|---|---|
| Engine final state hash and fill outcomes | Drives determinism claims and downstream correctness | Integrity, Availability |
| Risk policy values (`EngineConfig`) | Controls reject/kill behavior and safety envelope | Integrity |
| Journal files and replay stream | Recovery source of truth and possible audit evidence | Integrity, Availability |
| Benchmark/verify outputs in `artifacts/` | Influences engineering and possibly business decisions | Integrity |
| Local host filesystem reachable via output paths | Could be clobbered if paths are attacker-influenced | Integrity, Availability |

## Attacker model
### Capabilities
- Can run CLI with chosen arguments in local/dev context.
- Can provide crafted config, CSV, or journal files to parser/recovery paths.
- Can modify files in writable project directories.
- Can cause repeated executions (resource exhaustion attempts).

### Non-capabilities
- No direct remote network access to this process in current architecture (no listeners/endpoints in runtime code).
- No in-repo authentication tokens/session layer to bypass.
- No demonstrated privilege escalation primitive beyond permissions of invoking OS user.

## Entry points and attack surfaces
| Surface | How reached | Trust boundary | Notes | Evidence (repo path / symbol) |
|---|---|---|---|---|
| CLI command and options | `replayguard_core <command> ...` | Operator -> process | Missing option policy/auth; local-only trust boundary | `src/main.cpp:276`, `src/main.cpp:55` |
| Config file parsing | `--config <path>` | Filesystem -> parser | Custom string parser, no strict JSON library | `src/config.cpp:111`, `src/config.cpp:35` |
| Event CSV parsing | `--events <path>` | Filesystem -> parser | Full-file stream parsing, line-by-line conversions | `src/parser.cpp:54`, `src/parser.cpp:76` |
| Journal replay/recovery | `recover --journal <path>` | Filesystem -> recovery | Binary header-driven allocations and checksum gate | `src/journal/journal.cpp:164`, `src/replay/recovery.cpp:12` |
| Output artifact paths | `--out`, `--journal` | Process -> filesystem | Writes to caller-selected path | `src/main.cpp:131`, `src/bench.cpp:116`, `src/journal/journal.cpp:140` |
| Protocol simulation inputs | `protocol-sim --events` | Filesystem -> simulation adapter | Sequence and gap request logic impacts workflow assertions | `src/main.cpp:197`, `src/protocol/market_data.cpp:7` |

## Top abuse paths
1. Tamper deterministic recovery result.
- Attacker modifies journal payload and recomputes non-cryptographic checksum -> `recover` accepts file as valid -> engine replays poisoned events -> incorrect recovered state hash.

2. Crash or stall recovery with crafted binary headers.
- Attacker supplies journal with extreme `payload_size` values -> large allocation/read attempts in `read_records_from_file` -> memory pressure or process termination.

3. Weaken risk controls via config manipulation.
- Attacker edits config limits to extreme but syntactically valid values -> engine runs with permissive guardrails -> unsafe events accepted.

4. Cause parser confusion via malformed config text.
- Crafted config with duplicate/ambiguous key-like substrings -> `has_key/find/extract_raw` resolves unexpected token -> wrong runtime limit semantics.

5. Clobber sensitive local files through output path arguments.
- Invoker passes absolute/relative high-value path as `--out` or `--journal` -> process truncates/overwrites target file.

6. Deny service through oversized event streams.
- Large CSV input loads into memory vector and heavy processing loops -> process slowdown/OOM -> unavailable local service/tooling.

7. Inconsistent replay under concurrent file mutation.
- Writer appends journal while reader replays without lock/atomic snapshot -> partial/truncated reads -> failure or inconsistent recover behavior.

## Threat model table
| Threat ID | Threat source | Prerequisites | Threat action | Impact | Impacted assets | Existing controls (evidence) | Gaps | Recommended mitigations | Detection ideas | Likelihood | Impact severity | Priority |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| TM-001 | Local user or pipeline supplying journal | Ability to provide/modify journal file used by `recover` | Forge journal records and recompute FNV checksum | Poisoned recovery state accepted as valid | Journal integrity, final state hash | Per-record checksum verification (`src/journal/journal.cpp:242`) | Checksum is non-cryptographic and forgeable | Add keyed MAC (HMAC-SHA256) or signature over record/segment; store key outside repo; fail closed on auth mismatch | Log checksum/MAC failures and journal source path; alert on repeated failures | Medium | High | high |
| TM-002 | Local attacker with file input control | Ability to hand `recover` crafted binary file | Set extreme `payload_size` to trigger large allocations/read failures | DoS via crash or resource exhaustion | Availability of recovery and CLI workflows | Basic magic/version checks (`src/journal/journal.cpp:183`) | No upper bound on payload size before allocation (`src/journal/journal.cpp:186`) | Enforce strict max payload/record count/file size limits before allocation; reject oversized files early | Emit structured errors with offending record index/size and count rejects | Medium | Medium | medium |
| TM-003 | User/process controlling config content | Can edit/provide config file | Provide permissive or malformed-but-accepted values that weaken risk checks | Unsafe behavior accepted; integrity of risk policy degraded | Risk policy integrity, engine outcomes | Positive-value checks and type conversion (`src/config.cpp:139`) | No hard upper bounds/policy profile; custom parser ambiguity risks | Move to strict JSON parser; enforce bounded ranges and policy profiles (dev/strict/prod); reject duplicate keys | Log effective config at startup with hash; compare against approved profile baseline | Medium | Medium | medium |
| TM-004 | Local caller controlling output paths | Can invoke commands with `--out`/`--journal` | Overwrite/truncate arbitrary writable files | Local file integrity loss, tooling disruption | Filesystem integrity/availability | Write-open failure checks only (`src/bench.cpp:116`, `src/journal/journal.cpp:140`) | No path allowlist, no safe output root, no no-clobber mode | Add safe output-root mode and `--no-clobber`; optional deny absolute/parent traversal paths | Record absolute resolved output path and overwrite mode in logs | Low | Medium | medium |
| TM-005 | Large input provider (intentional or accidental) | Ability to provide very large CSV input | Feed huge event sets for parse/process | Process slowdown/OOM; reduced availability | CLI availability | Basic CSV field count/type checks (`src/parser.cpp:76`) | No explicit max file/event count limits | Add max events/file bytes flags with secure defaults; stream processing option for verify/bench | Track parse counts/time and reject when thresholds exceeded | Medium | Medium | medium |
| TM-006 | Concurrent writer/reader process interaction | Journal read while append ongoing | Induce partial read/TOCTOU inconsistencies | Recovery errors or non-deterministic failure behavior | Recovery availability/integrity confidence | Header checksum and magic checks (`src/journal/journal.cpp:180`) | No lock/snapshot protocol for concurrent access | Add file lock or segment-rotation snapshot strategy before replay | Detect short reads/truncated record metrics and expose as status output | Low | Medium | low |

## Criticality calibration
For this repo and current local MVP context:
- `critical`: loss of integrity or availability that can silently produce trusted-but-wrong recovery/matching outputs in workflows that would drive production decisions.
  - Example: journal tampering accepted with strong authenticity expectation.
  - Example: future network-exposed wrapper with pre-auth arbitrary file processing leading to RCE (not currently observed).
- `high`: realistic local abuse causing high-confidence integrity compromise of core engine/recovery artifacts.
  - Example: forged journal accepted as valid evidence (TM-001).
  - Example: policy manipulation that materially disables risk envelope in environments expecting strict controls.
- `medium`: denial-of-service or integrity degradation requiring local invocation/control with bounded blast radius.
  - Example: oversized payload/event input exhaustion (TM-002, TM-005).
  - Example: output path clobber in same-user privilege context (TM-004).
- `low`: edge-case reliability/security issues with limited exploitability and clear operational workarounds.
  - Example: concurrent read/append replay inconsistency in non-critical runs (TM-006).
  - Example: malformed simulation artifacts affecting only test/protocol-sim workflows.

## Focus paths for security review
| Path | Why it matters | Related Threat IDs |
|---|---|---|
| `src/journal/journal.cpp` | Core binary parsing, checksum logic, and allocation behavior for replay inputs | TM-001, TM-002, TM-006 |
| `src/replay/recovery.cpp` | Recovery trust decision boundary (`checksum_ok` semantics) | TM-001, TM-006 |
| `src/config.cpp` | Custom config parser and risk-limit trust bootstrap | TM-003 |
| `src/parser.cpp` | CSV input validation and potential size/format abuse | TM-005 |
| `src/main.cpp` | Entry-point option handling and output path propagation | TM-004, TM-005 |
| `src/engine.cpp` | Integrity-critical risk enforcement and deterministic behavior | TM-003 |
| `config/config.json` | Default policy profile and deployment hardening baseline | TM-003 |
| `src/bench.cpp` | Output writing path and potential artifact trust misuse | TM-004 |

## Notes on use
- This model is calibrated for your confirmed context: local-only current deployment, POC/MVP trajectory.
- If this gets wrapped in an API or exposed to external uploads, re-run this model and likely upgrade TM-002/TM-005 likelihood.
- Runtime and CI/dev were separated: fuzz/sanitizer/build options are useful assurance signals but not direct runtime trust boundaries in current deployment (`CMakeLists.txt`, `fuzz/*`).
- Coverage check:
  - Entry points discovered: CLI args, config/events/journal inputs, output writers.
  - Trust boundaries represented in threats: operator->process, filesystem->parsers, process->artifacts.
  - User clarifications incorporated and assumptions explicit.
