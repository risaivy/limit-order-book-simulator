#include "matching_engine.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace marketsim;
struct Event { unsigned kind; OrderId id; Side side; Price price; Quantity qty; };
std::uint64_t argument(std::string_view value) {
    std::uint64_t result = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size()) throw std::invalid_argument("invalid integer argument");
    return result;
}
std::vector<Event> generate(std::size_t count, std::uint64_t seed) {
    std::mt19937_64 random(seed);
    std::vector<Event> events;
    events.reserve(count);
    OrderId next_id = 1;
    for (std::size_t i = 0; i < count; ++i) {
        const auto kind = static_cast<unsigned>(random() % 100);
        const auto side = random() % 2 == 0 ? Side::Buy : Side::Sell;
        const Price price = 9990 + static_cast<Price>(random() % 21);
        const Quantity qty = 1 + static_cast<Quantity>(random() % 100);
        OrderId id = next_id;
        if (kind < 60 || kind >= 90) ++next_id;
        else {
            // Target recent submitted IDs, including already completed orders.
            const auto window = std::min<OrderId>(next_id - 1, 1000);
            id = window == 0 ? 0 : next_id - 1 - random() % window;
        }
        events.push_back({kind, id, side, price, qty});
    }
    return events;
}
struct Stats { std::uint64_t trades = 0, volume = 0, cancelled = 0, reduced = 0, digest = 0; };
void apply(MatchingEngine& engine, const Event& event, Stats& stats) {
    if (event.kind < 60 || event.kind >= 90) {
        const auto type = event.kind < 60 ? OrderType::Limit : OrderType::Market;
        const auto report = engine.process(Order{event.id, event.side, type, event.price, event.qty});
        if (!report.accepted()) throw std::logic_error("benchmark generated rejected order");
        stats.trades += static_cast<std::uint64_t>(report.trades.size());
        for (const auto& trade : report.trades) {
            stats.volume += static_cast<std::uint64_t>(trade.quantity);
            stats.digest = stats.digest * 1099511628211ULL ^ trade.resting_order_id ^
                           trade.incoming_order_id ^ static_cast<std::uint64_t>(trade.price) ^
                           static_cast<std::uint64_t>(trade.quantity);
        }
    } else if (event.kind < 80) stats.cancelled += engine.cancel(event.id) ? 1U : 0U;
    else stats.reduced += engine.reduce(event.id, event.qty) ? 1U : 0U;
}
}
int main(int argc, char** argv) {
    try {
        if (argc > 3) throw std::invalid_argument("usage: lob_benchmark [events=200000] [seed=42]");
        const auto count = argc > 1 ? argument(argv[1]) : 200000;
        const auto seed = argc > 2 ? argument(argv[2]) : 42;
        if (count == 0 || count > 10000000) throw std::invalid_argument("event count must be 1..10000000");
        const auto workload = generate(static_cast<std::size_t>(count), seed);
        {
            OrderBook warmup_book;
            MatchingEngine warmup(warmup_book);
            Stats stats;
            for (const auto& event : generate(10000, seed)) apply(warmup, event, stats);
        }
        OrderBook book;
        MatchingEngine engine(book);
        Stats stats;
        std::vector<double> latency;
        latency.reserve(workload.size());
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        for (const auto& event : workload) {
            const auto before = Clock::now();
            apply(engine, event, stats);
            const auto after = Clock::now();
            latency.push_back(std::chrono::duration<double, std::nano>(after - before).count());
        }
        const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
        if (!book.checkInvariants()) throw std::logic_error("benchmark book invariant failure");
        std::sort(latency.begin(), latency.end());
        const auto percentile = [&](std::size_t pct) { return latency[(latency.size() - 1) * pct / 100]; };
        std::cout << std::fixed << std::setprecision(2)
                  << "events=" << count << " seed=" << seed << " seconds=" << seconds
                  << " events_per_second=" << static_cast<double>(count) / seconds << '\n'
                  << "latency_ns p50=" << percentile(50) << " p95=" << percentile(95)
                  << " p99=" << percentile(99) << '\n'
                  << "trades=" << stats.trades << " volume=" << stats.volume
                  << " successful_cancels=" << stats.cancelled << " successful_reductions=" << stats.reduced
                  << " resting_orders=" << book.orderCount() << " trade_digest=" << stats.digest << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
