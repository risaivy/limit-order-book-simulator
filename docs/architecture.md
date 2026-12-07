# Architecture and correctness

## Request path

```mermaid
flowchart LR
    Input[CLI demo or CSV replay] --> Engine[MatchingEngine: validate and dispatch]
    Engine --> Preflight[FOK liquidity preflight]
    Preflight --> Match[Match best price then FIFO]
    Engine --> Match
    Match --> Book[OrderBook: maps, FIFO lists, ID index]
    Match --> Report[ExecutionReport and trades]
    Book --> Depth[Cached depth and quote metrics]
```

`lob_core` is a reusable library. It has no CLI, file I/O, external market connectivity or third-party dependencies. `lob_sim` owns parsing and presentation. `lob_benchmark` calls the core API directly, excluding CSV parsing and console output from measured time.

## Ownership and invariants

The order book owns all resting orders. Price maps own price levels; levels own FIFO lists; the hash index stores iterators into those containers. Rehashing the hash index does not invalidate the stored list or map iterators. A map insertion preserves existing map iterators. A list erase only invalidates the erased node. Cancellation removes the list node and its index entry, then erases an empty level using the stored price-map iterator.

Copy/move operations on the book are deleted to prevent accidentally copying indexes that point into another book. Public lookups return const views; callers must not retain pointers across fills, cancels, reductions or clear operations. The matching engine holds a reference to a book that must outlive it. All calls require a single owning thread or external synchronization.

`checkInvariants()` checks:

1. Every level is nonempty and contains orders on its own side and price.
2. Resting orders are GTC limits with positive remaining quantities and valid live states.
3. Every resting order has exactly one matching ID-index entry and correct iterators.
4. Cached level totals equal the sum of remaining quantities without overflow.
5. Index cardinality equals the number of live orders.
6. The book is uncrossed after each public operation.

The audit is O(number of active orders) and is deliberately outside the matching hot path. Differential tests call it after every generated event. The benchmark calls it after timing ends.

## Lifecycle and validation

Only `MatchingEngine::process` should accept incoming orders. Its validation happens before matching, particularly the active-ID check: allowing a duplicate aggressor ID to match first could consume liquidity before rejection. Invalid input returns `Rejected` with a reason. `submit` is a convenience wrapper preserving the original trade-vector API, throwing `invalid_argument` on rejection.

The low-level `addOrder` method exists for building uncrossed resting books; it validates inputs and refuses crossing orders. Mutable best-order access, public front-pop operations, and the original `resolveCrossedBook` method were removed. The latter silently consumed crossed orders without generating trades. Applications should express all executions through the matching engine.

FOK examines eligible levels before any fill. It subtracts available totals from the outstanding requirement rather than accumulating them, avoiding signed overflow when total executable liquidity exceeds `int64_t`. This preflight is atomic under the single-thread ownership model; concurrent modification would violate the API contract.

Both prices and quantities use signed 64-bit integers. Limit prices must be positive, so an uncrossed spread subtraction fits that type. Cached totals are checked before addition. Midpoint and imbalance presentation use `long double`; these derived display values do not affect price comparison or matching.

A reduction changes order quantity and remaining quantity by the same amount, preserving past executions and queue priority. A fill only reduces remaining quantity. Filling a resting order to zero removes it from the book and index. There is no permanent order-history store: callers retain execution reports if they need one.

## Determinism

The same event sequence yields the same execution order, prices, quantities and final state. FIFO uses insertion order, so altering an order's diagnostic timestamp cannot jump a queue. Trade timestamps are sampled from `steady_clock` and are deliberately excluded from replay output and checksums. The checksum uses explicitly ordered integer bytes, so host endianness does not change it.

CSV syntax is checked for the complete file before execution. Business-rule rejection is an event result, not a parser failure. Replay output and trade exports are buffered before opening an export file. The CLI refuses to use its input as export destination, including equivalent existing file paths. Export writes are checked but are not an atomic crash-safe file replacement.

## Tradeoffs and boundaries

- **List versus deque:** the original deque required a queue scan for cancellation. Lists provide stable order iterators and constant-time arbitrary erasure, at the cost of one allocation per order and poorer locality.
- **Map versus tick array:** maps support arbitrary positive prices without reserving a price range. A dense tick-indexed ladder could improve locality for a bounded instrument, at higher memory cost and implementation complexity.
- **Cached totals:** faster depth and FOK checks require updating aggregates on every insert, fill, cancel and reduction. Invariant audits and differential tests cover these update paths.
- **No global ID history:** IDs only need to be unique while active. This bounds index storage by live orders. A real gateway might enforce session-wide monotonic IDs or keep a separate lifecycle ledger.
- **Allocation failure:** normal business rejections leave the book unchanged, and resting insertion rolls back its own failed allocation. A submission spanning multiple fills does not offer transaction rollback if memory allocation fails mid-submission. FOK's no-partial-fill guarantee covers insufficient liquidity during normal operation, not process/resource failure.
- **No concurrency guarantee:** one owner makes matching order explicit and FOK preflight consistent. A future gateway could queue commands to a single matching thread. Making the maps independently thread-safe would not by itself define deterministic request ordering.

No attempt is made to reproduce a specific venue's full matching rules. There is no self-trade prevention because the model has no participant identity. It also omits order replacement, iceberg orders, minimum tick/lot configuration, trading sessions, auctions and risk checks. Those are explicit extensions, not features to claim on a resume.
