# Limit Order Book & Matching Engine

A C++20, single-instrument exchange simulator with price-time priority, explicit execution reports, deterministic event replay, and a measured synthetic benchmark. The focus is on correct order lifecycles, data structures, and testable market mechanics.

**At a glance:** GTC / IOC / FOK · integer tick prices · direct cancellation by ID · cached level depth · 40,000 differential test events · ASan / UBSan · CMake / CTest / GitHub Actions

## Run it in one minute

Requires a C++20 compiler and CMake 3.20+. No third-party runtime or test dependencies.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
./build/lob_sim demo
./build/lob_sim replay examples/session.csv build/trades.csv
./build/lob_benchmark 1000000 42
```

With Visual Studio's multi-config generator on Windows, executables are under `build/Release/`.

The replay fixture produces **13 events, 4 trades, 15 units traded**, two rejected submissions, one unsuccessful cancellation, and final checksum `fbacf867953d70c0`. See [the full expected output](examples/expected.txt) and [trade export](examples/expected_trades.csv).

```text
ADD 4 FILLED executed=8 resting=0 cancelled=0
TRADE 2 4 price=101 quantity=5
TRADE 3 4 price=101 quantity=3
...
ADD 5 CANCELLED executed=0 resting=0 cancelled=3
...
SUMMARY events=13 trades=4 volume=15 rejected=2 failed=1 resting_orders=1 checksum=fbacf867953d70c0
```

## Matching behavior

- **Price, then arrival:** highest bid / lowest ask first; FIFO at equal prices. Submission order determines priority; timestamps are diagnostic.
- **Resting execution price:** an incoming buy at 105 against an ask at 101 trades at 101.
- **GTC limit:** fill eligible liquidity and rest the remainder.
- **IOC limit:** fill eligible liquidity immediately and cancel the remainder.
- **FOK limit or market:** preflight executable depth; execute the entire quantity or cancel without any trades. A failed FOK is accepted and cancelled, rather than rejected.
- **Market:** never rests; any unmatched remainder is cancelled, including when the supplied TIF is GTC.
- **Cancel / reduce:** target an active ID directly. Reduction is *by* a positive quantity and retains FIFO position. Reduction at or above the remaining quantity cancels the order. Price changes and size increases are deliberately outside this API.
- **Validation before matching:** reject duplicate active IDs, zero IDs, invalid enums, nonpositive quantities/limit prices, altered new-order state, and per-level quantity overflow before modifying liquidity. Market prices are ignored. Inactive IDs may be reused.

`ExecutionReport` returns trades plus executed, resting, and cancelled quantities. For every accepted submission:

```text
submitted quantity = executed quantity + resting quantity + cancelled quantity
```

A partially executed IOC/market order ends with `Cancelled` status, with its fills preserved in `executed_quantity` and `trades`. A partially executed GTC limit ends with `PartiallyFilled` status and a resting remainder. Rejected orders contain a reason and zero disposition quantities; they do not enter the book.

## Data structures and complexity

Each side is a sorted `std::map<Price, PriceLevel>`. Each price level holds a `std::list<Order>` for stable FIFO iterators and a cached remaining-quantity total. An `unordered_map<OrderId, Location>` stores both the order iterator and price-map iterator.

| Operation | Complexity | Reason |
| --- | --- | --- |
| Best bid / ask | O(1) | First price level and queue head |
| Rest limit order | O(log P) expected | Price-level lookup and average constant-time ID insertion |
| Cancel / reduce by ID | O(1) expected amortized | Hash lookup, list erase, price-map erase **by iterator** if the level empties |
| Depth of K levels | O(min(K, P)) | Cached quantities; no queue scan |
| Match F resting orders, removing E levels | O(F + E) expected amortized | Visit matched orders and erase exhausted levels |
| FOK preflight over L eligible levels | O(L) | Inspect cached totals before execution |

P is the number of price levels on the relevant side. Hash-table worst cases can be linear; these are not hard real-time bounds. List nodes improve cancellation simplicity but have allocation and cache-locality costs.

See [architecture and correctness](docs/architecture.md) for invariants, API boundaries, and design tradeoffs.

## Replay your own session

CSV uses exactly seven fields and this header:

```csv
action,id,side,type,price,quantity,tif
ADD,1,BUY,LIMIT,100,10,GTC
ADD,2,SELL,LIMIT,102,5,GTC
ADD,3,BUY,LIMIT,102,7,IOC
REDUCE,1,,,,3,
CANCEL,1,,,,,
```

Prices are positive integer ticks for limit orders; a deployment chooses the tick size. For example, tick size ₹0.05 makes price `2000` equal to ₹100.00. Quantities are positive integer units. Use `MARKET` with price `0` and any supported TIF. `REDUCE` uses the quantity field; unused fields must be empty. Whitespace, blank lines, and full-line `#` comments are supported. Quoted fields are not supported.

Malformed syntax fails with a line number before executing any events or writing an export. Well-formed business-rule failures appear as rejected reports and replay continues. `failed` counts unsuccessful/invalid cancel and reduce operations. Reports include complete final depth, spread and midpoint in ticks when both sides exist, and top-five-level imbalance `(bid_qty - ask_qty) / (bid_qty + ask_qty)`; empty-book imbalance is zero.

Replay checksums cover ordered trade fields and complete final aggregated depth, excluding timestamps. They are regression checks, not cryptographic hashes or proofs of identical individual order state. Replay is buffered in memory for a concise educational CLI, rather than streaming large market feeds.

## Correctness and CI

The dependency-free test executable has **12 named cases**, including:

- FIFO and resting-price execution, buy/sell sweeps, price boundaries, and partial fills.
- Market/IOC remainder cancellation and FOK success/failure without partial execution.
- Duplicate-ID rejection before matching, malformed order state, integer overflow, and empty-book behavior.
- Cancel/reduce preservation of queue order and iterator validity through 10,000 inserts plus arbitrary removals.
- **40,000 generated events across eight seeds**, comparing every execution report, trade, active order, and depth level against an independent, vector-based reference matcher. Book invariants are audited after every event.

CTest also checks the replay golden fixture, deterministic output, trade export, malformed CSV handling, and input-file overwrite protection. GitHub Actions runs Release builds/tests on Linux, macOS and Windows, and a Linux sanitizer build.

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DLOB_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

Sanitizer flags are available for GCC/Clang. Tests use explicit checks, so Release builds retain their assertions.

## Measured benchmark

On an **Apple M3, Apple Clang 15, Release build**, five sequential runs of **1,000,000 seeded events** achieved median throughput of approximately **7.03 million events/second** on this synthetic workload. The median reported p99 operation latency across those runs was **542 ns**. [Raw results and environment](benchmarks/results/apple-m3-release.txt) · [methodology and limitations](benchmarks/README.md).

These are local simulator measurements, including submissions and cancel/reduce attempts, with per-operation clock sampling. They are not exchange/network latency, guaranteed performance, or a speedup claim over the original project. Re-run on your own machine before using the numbers in an interview.

## Project layout

```text
include/       Public order, trade, book and matching APIs
src/           Matching core, replay parser, demo/CLI
examples/      Synthetic event session and reviewed expected outputs
tests/         Unit, differential and CLI integration tests
benchmarks/    Seeded mixed workload, methodology and raw local results
docs/          Architecture and placement interview guide
.github/       Cross-platform CI and sanitizer workflow
```

For placement preparation, start with [the demo walkthrough and interview questions](docs/interview-guide.md). This is an educational, in-memory, single-threaded matching core. It does not implement networking, persistence/recovery, real market data, multi-symbol routing, self-trade prevention, auctions, fees or regulatory controls.
