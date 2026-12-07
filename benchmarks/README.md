# Benchmark methodology

Build and run:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
./build/lob_benchmark 1000000 42
```

Arguments are event count (1 through 10,000,000; default 200,000) and unsigned seed (default 42). Invalid arguments fail with a nonzero exit code. Performance has no pass/fail threshold in CI.

## Workload

The generator uses `std::mt19937_64` with explicit modulo operations rather than implementation-dependent standard distribution mappings. It prepares events before timing:

| Event | Target proportion | Details |
| --- | --- | --- |
| GTC limit submission | 60% | Equally likely buy/sell; 21 integer tick prices from 9990 to 10010 |
| Cancellation | 20% | Targets a random ID among the last 1,000 submitted IDs |
| Quantity reduction | 10% | Same ID window; reduces by 1–100 units |
| Market submission | 10% | Equally likely buy/sell; unmatched remainder cancelled |

All submitted quantities are 1–100 units. Targeted IDs can already be filled or cancelled; unsuccessful cancel/reduce attempts are **included** in throughput and latency. Submitted IDs are unique. A separate 10,000-event book warms code paths and allocation behavior; the measured book starts empty. The book can grow throughout the run, so timings are specific to this workload and size.

## Timing

- One owner thread calls the engine directly.
- Total time includes engine work, statistics updates, per-event clocks and appending samples to a preallocated vector.
- Individual samples cover the API operation and its statistics update. Sample-vector append and outer loop overhead are outside those samples but inside total elapsed time.
- Order/trade construction, book allocations and report-vector allocations are included. There is no CSV parsing, workload generation, console output, sorting or final invariant audit inside the timed section.
- Percentiles are observed samples at index `floor((n - 1) * percentile / 100)`, without interpolation.
- Timestamp resolution, clock overhead, CPU frequency, allocator state, OS scheduling and compiler affect results. Sub-microsecond samples can be strongly quantized.

Report event count, seed, build type, compiler, hardware and workload with any performance number. Compare different implementations only under the same workload and environment. This project does not currently make a measured speedup claim against its original implementation.

## Recorded local run

Date: 2026-12-07. Apple M3, Darwin arm64, Apple Clang 15.0.0, CMake Release defaults (`-O3 -DNDEBUG`), sanitizers disabled. Five sequential invocations; no CPU affinity/frequency pinning. [Raw output](results/apple-m3-release.txt).

| Run | Events/second | p50 (ns) | p95 (ns) | p99 (ns) |
| --- | ---: | ---: | ---: | ---: |
| 1 | 6,403,586.01 | 84 | 417 | 625 |
| 2 | 6,626,932.68 | 84 | 375 | 583 |
| 3 | 7,029,154.30 | 84 | 375 | 542 |
| 4 | 7,031,574.10 | 84 | 375 | 541 |
| 5 | 7,031,155.93 | 84 | 375 | 541 |
| Median across runs | **7,029,154.30** | **84** | **375** | **542** |

Each invocation processed 1,000,000 events with seed 42, generated 628,800 trades and volume 16,016,528, completed 22,444 cancellations and 11,221 reductions, and finished with 36,146 resting orders. The trade digest was `7815847755791813698` in every run. The digest is an optimization/regression sanity check, not a complete state hash.

The repeated deterministic counts check that timing runs perform the same work. Latencies are per synthetic event, not client-to-exchange latency. The reported median p99 is a median of five run-level p99 values, not a percentile over pooled samples. Reproduce the result on your own machine before quoting it.
