# Placement demo and interview guide

## A three-minute demonstration

1. **Build and verify:** run the README build commands and CTest. Explain that correctness is checked against an independent slow model, in addition to example tests.
2. **Show price-time priority:** run `./build/lob_sim demo`. Ask orders 2 and 3 share a price. The 180-unit buy fills 150 units from order 2 before 30 units from order 3, leaving 20 units at that ask price.
3. **Show order lifecycle decisions:** replay `examples/session.csv`. Order 5 requests a FOK fill larger than eligible liquidity and cancels without a trade. Order 6 then consumes the preserved quantity. Duplicate ID 1 is rejected before it can hit a resting order.
4. **Show measurement:** run `./build/lob_benchmark 1000000 42`. Point out seed, event count, throughput, percentile samples and deterministic trade digest. State that it is a local mixed synthetic workload with failed cancel/reduce attempts included.

## Resume wording

Use wording you can explain and reproduce. A concise project entry:

**Limit Order Book & Matching Engine | C++20, STL, CMake, GitHub Actions**

- Implemented price-time-priority matching for limit and market orders with GTC, IOC and FOK execution reports, partial fills, and deterministic CSV replay.
- Indexed FIFO list nodes and price-level iterators by order ID for expected amortized O(1) cancellation; maintained cached level quantities for O(K) depth queries.
- Validated 40,000 generated events against an independent reference matcher; added overflow/rejection tests, sanitizer checks, and cross-platform CI.

Optional fourth bullet **after reproducing the benchmark**:

- Measured approximately 7.03M synthetic events/s and 542 ns median run-level p99 on an Apple M3 Release build, using five seeded one-million-event runs.

Do not describe the number as live exchange throughput, networking latency, or a speedup over the original version. If your local result differs, quote your measured hardware/result or leave the benchmark number out.

## Questions to prepare

**Why integer prices?**
Floating point can make equal-looking decimal prices compare differently. Prices are integer ticks, so comparison and map keys are exact. Tick size is an instrument-level interpretation outside the core.

**How do you preserve FIFO?**
Orders append to a list at each price level. The matcher consumes from the front. A reduction does not remove and reinsert an order, so it retains priority. Timestamps do not decide matching order.

**Why not just use a priority queue?**
A heap provides the best price but does not directly support arbitrary cancellation, stable FIFO at equal prices, or ordered depth queries. A map plus FIFO queues and an ID index serves all three operations explicitly.

**Is cancellation really O(1)?**
Expected amortized O(1), including ID hash lookup and list erase. Each index entry also stores the map iterator, so deleting the final order at a price does not require a price lookup. Hashing can degrade in the worst case, and map erasure by iterator is amortized constant time. Avoid claiming a hard latency bound.

**What bug does validation before matching prevent?**
A duplicate incoming ID could otherwise consume opposite-side liquidity and then overwrite its existing index entry when the remainder rests. Both liquidity and cancellation state could be corrupted. Reject before doing either.

**How do you make FOK atomic?**
Inspect eligible cached depth first. Under single-thread ownership, nothing can change between preflight and matching. If there is insufficient quantity, emit no trades. Process or allocation failure is outside this guarantee; the implementation has no transaction log or recovery system.

**Why a second reference engine?**
Tests that restate the optimized implementation can repeat the same mistake. The oracle stores orders in an arrival-ordered vector and linearly chooses the next eligible best-price order. Randomized tests compare executions and complete live state after each command, exercising interactions as well as isolated cases.

**What does the checksum prove?**
It checks ordered trade fields and final aggregated depth for repeatability, excluding timestamps. It is neither a cryptographic proof nor a complete record of individual live orders. Unit/differential tests separately compare live-order state.

**What would you optimize next?**
Profile first. Allocation and pointer chasing are plausible costs of lists and maps. A bounded tick ladder, object pool or intrusive queue could improve locality, but each adds ownership complexity. Keep the reference tests before replacing storage.

**How would you scale across symbols or threads?**
Give each instrument a single matching owner and route commands through a sequenced gateway. Partition instruments across workers. Define command ordering, risk checks and event logging before attempting shared access to a book.

**What separates this from an exchange?**
Durable event logging/recovery, market-data protocols, participant identities, risk limits, self-trade prevention, venue-specific rules, fault tolerance, monitoring and operational controls. This project is the matching core and its verification tools.
