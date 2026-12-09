# Context

What this project is and what it should show. `AGENTS.md` has the working rules.

## What it is

A small exchange simulator. Each exchange is one process started from a config file; external trading engines connect to it and supply all orders.

- `exsim_exchanged`: one exchange process. Single-threaded reactor, matching engine, order entry gateways, market data, and an optional Unix admin socket for runtime commands. Signals stop it.
- Order entry over TCP: OUCH 4.2 (SoupBinTCP), FIX 4.4, CME iLink 3.
- Market data over UDP: ITCH 5.0 (MoldUDP64), CME MDP 3.0.

## Layout

| Path | Holds |
|---|---|
| `src/book` | Order book storage |
| `src/common` | Shared vocabulary: ids, enums, prices, clocks, price text |
| `src/engine` | Matching engine, commands, events |
| `src/protocol` | Wire codecs |
| `src/gateway` | Order entry sessions per protocol |
| `src/md` | Market data publishers and recovery |
| `src/net` | Sockets, poller, TCP and UDP servers |
| `src/server` | Exchange core, runtime loop, config, journal, admin commands and socket |
| `src/util` | Hash map, object pool, SPSC queue |
| `src/main.cpp` | The exchange binary |
| `src/journal_replay.cpp` | The journal replay binary |
| `config/` | Your exchange configs, ignored by git; `config/examples/` holds the tracked examples |
| `spec/` | Pinned CME XML schemas |
| `tools/` | The CME schema generator, which the build runs |
| `test/` | Unit and integration tests, fuzz harnesses |
| `benchmark/` | Benchmarks, ITCH replay, profiling scripts and the latest results |

## Design goal

Simple, straightforward, lightweight. A reader should understand the whole system from the README and one pass through `src/`. If a feature needs a long explanation, it is probably too much for this project.

## Themes the project should demonstrate

These are what a reviewer should be able to see in the code. They are the review checklist for every change.

### 1. Modern C++

- Type safety: strong types for ids, prices, quantities. `std::byte` for raw bytes. Enums with a fixed underlying type.
- Ownership is visible in the types. RAII for every resource, including file descriptors and threads.
- Use what C++23 provides (`std::variant`, `std::span`, `std::expected`, concepts, `[[likely]]`, `std::jthread`) before writing a custom version.
- When a custom structure is used instead, the reason is written down.

### 2. Linux and networking

- BSD sockets used directly: `socket`, `bind`, `listen`, `accept`, `recv`, `send`.
- An event loop on epoll (kqueue on macOS).
- Hand-written binary serialization and correct TCP semantics: partial reads and writes, framing, backpressure.
- Trade-offs are stated, for example raw TCP with epoll versus gRPC and protobuf.

### 3. Distributed systems

- Clear client and server roles. Data moves between processes and machines over defined, framed protocols.
- Sequencing, replay, and recovery are explicit.

### 4. Data structures and algorithms

- Performance is a design-time decision: preallocate, reserve, use ring buffers, keep hot data together.
- State the worst case and how each structure scales with input.
- Percentiles come from histograms.

### 5. Profiling and benchmarking

- A benchmark harness that measures the production path.
- Linux `perf` and flame graphs show where time goes.
- No performance claim without numbers from the current code.

### 6. Testing

I want to avoid useless test as much as possible. the goal for exsim is for it to be EXCHANGE SIMULATOR for internal use, to test quantitative trading strategy. It it not design to handle real transaction or any attacker. so the test should reflect that. We prioritise functionality and perfectly correct behaviour, not immunity to prevent it from vicious attack as it never design to handle them in the first place.

- Unit tests for components, integration tests for sockets and processes.
- Tests mirror the `src/` layout and run in CI with sanitizers.

### 7. README

- A new reader understands the project in 5 to 10 minutes and builds it with one command.
