#include "matching_engine.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace marketsim;
#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #expr); } while (false)

template<class Exception, class Function> void throws(Function f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    REQUIRE(caught);
}
Order limit(OrderId id, Side side, Price price, Quantity qty, TimeInForce tif = TimeInForce::GTC) {
    return {id, side, OrderType::Limit, price, qty, tif};
}
void valid(const OrderBook& book) {
    std::string reason;
    if (!book.checkInvariants(&reason)) throw std::runtime_error(reason);
}
void empty_book() {
    OrderBook book;
    MatchingEngine engine(book);
    REQUIRE(book.orderCount() == 0);
    REQUIRE(book.bidDepth(10).empty()); REQUIRE(book.askDepth(0).empty());
    REQUIRE(!engine.cancel(42)); REQUIRE(!engine.reduce(42, 1));
    throws<std::out_of_range>([&] { book.bestBidPrice(); });
    throws<std::out_of_range>([&] { book.bestAskOrder(); });
    auto r = engine.process({1, Side::Buy, OrderType::Market, 0, 5});
    REQUIRE(r.accepted()); REQUIRE(r.status == OrderStatus::Cancelled);
    REQUIRE(r.cancelled_quantity == 5); REQUIRE(book.orderCount() == 0);
    valid(book);
}
void fifo_and_resting_price() {
    OrderBook book; MatchingEngine engine(book);
    auto first = limit(1, Side::Sell, 101, 5);
    auto second = limit(2, Side::Sell, 101, 7);
    second.timestamp = first.timestamp - std::chrono::hours(1); // FIFO is submission order.
    engine.submit(first); engine.submit(second);
    engine.submit(limit(3, Side::Sell, 102, 2));
    auto r = engine.process(limit(4, Side::Buy, 105, 13));
    REQUIRE(r.status == OrderStatus::Filled); REQUIRE(r.trades.size() == 3);
    REQUIRE(r.trades[0].resting_order_id == 1); REQUIRE(r.trades[0].quantity == 5);
    REQUIRE(r.trades[1].resting_order_id == 2); REQUIRE(r.trades[1].quantity == 7);
    REQUIRE(r.trades[2].price == 102); REQUIRE(r.trades[2].quantity == 1);
    REQUIRE(r.trades[0].price == 101); REQUIRE(book.askDepth(1)[0].total_qty == 1);
    REQUIRE(book.find(1) == nullptr); REQUIRE(book.find(3)->remaining == 1);
    valid(book);
}
void sell_sweep_and_remainder() {
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Buy, 100, 3)); engine.submit(limit(2, Side::Buy, 99, 4));
    auto r = engine.process(limit(3, Side::Sell, 99, 10));
    REQUIRE(r.trades.size() == 2); REQUIRE(r.trades[0].price == 100);
    REQUIRE(r.executed_quantity == 7); REQUIRE(r.resting_quantity == 3);
    REQUIRE(r.status == OrderStatus::PartiallyFilled); REQUIRE(!book.hasBids());
    REQUIRE(book.bestAskOrder().remaining == 3); valid(book);
}
void price_boundary() {
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Sell, 101, 3));
    auto r = engine.process(limit(2, Side::Buy, 100, 4));
    REQUIRE(r.trades.empty()); REQUIRE(r.resting_quantity == 4);
    REQUIRE(book.bestBidPrice() == 100); REQUIRE(book.bestAskPrice() == 101);
    valid(book);
}
void cancel_and_reduce() {
    OrderBook book; MatchingEngine engine(book);
    for (OrderId id = 1; id <= 4; ++id) engine.submit(limit(id, Side::Buy, 100, 10));
    REQUIRE(engine.cancel(2)); REQUIRE(!engine.cancel(2));
    REQUIRE(engine.reduce(3, 4)); REQUIRE(book.find(3)->remaining == 6);
    REQUIRE(book.find(3)->quantity == 6);
    REQUIRE(book.bidDepth(1)[0].total_qty == 26);
    throws<std::invalid_argument>([&] { engine.reduce(3, -2); });
    throws<std::invalid_argument>([&] { engine.reduce(3, 0); });
    REQUIRE(book.find(3)->remaining == 6);
    auto r = engine.process({5, Side::Sell, OrderType::Market, 0, 11});
    REQUIRE(r.trades.size() == 2); REQUIRE(r.trades[0].resting_order_id == 1);
    REQUIRE(r.trades[1].resting_order_id == 3); REQUIRE(book.find(3)->remaining == 5);
    REQUIRE(engine.reduce(3, 100)); REQUIRE(engine.cancel(4));
    REQUIRE(!book.hasBids()); REQUIRE(book.orderCount() == 0); valid(book);
}
void ioc_and_market() {
    for (auto type : {OrderType::Limit, OrderType::Market}) {
        OrderBook book; MatchingEngine engine(book);
        engine.submit(limit(1, Side::Sell, 101, 3));
        auto r = engine.process({2, Side::Buy, type, 101, 5, TimeInForce::IOC});
        REQUIRE(r.status == OrderStatus::Cancelled); REQUIRE(r.executed_quantity == 3);
        REQUIRE(r.cancelled_quantity == 2); REQUIRE(r.resting_quantity == 0);
        REQUIRE(book.orderCount() == 0); valid(book);
    }
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Sell, 102, 5));
    auto r = engine.process(limit(2, Side::Buy, 101, 10, TimeInForce::IOC));
    REQUIRE(r.trades.empty()); REQUIRE(r.cancelled_quantity == 10);
    REQUIRE(book.find(1)->remaining == 5); valid(book);
}
void fok_atomicity() {
    for (Side side : {Side::Buy, Side::Sell}) {
        OrderBook book; MatchingEngine engine(book);
        const Side opposite = side == Side::Buy ? Side::Sell : Side::Buy;
        const Price first = side == Side::Buy ? 100 : 101;
        const Price second = side == Side::Buy ? 101 : 100;
        engine.submit(limit(1, opposite, first, 3)); engine.submit(limit(2, opposite, second, 4));
        auto r = engine.process(limit(3, side, first, 4, TimeInForce::FOK));
        REQUIRE(r.status == OrderStatus::Cancelled); REQUIRE(r.executed_quantity == 0);
        REQUIRE(r.trades.empty()); REQUIRE(book.find(1)->remaining == 3);
        r = engine.process(limit(4, side, second, 7, TimeInForce::FOK));
        REQUIRE(r.status == OrderStatus::Filled); REQUIRE(r.trades.size() == 2);
        REQUIRE(book.orderCount() == 0); valid(book);
    }
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Buy, 100, 5));
    auto r = engine.process({2, Side::Sell, OrderType::Market, 0, 6, TimeInForce::FOK});
    REQUIRE(r.trades.empty()); REQUIRE(book.find(1)->remaining == 5);
    r = engine.process({3, Side::Sell, OrderType::Market, 0, 5, TimeInForce::FOK});
    REQUIRE(r.status == OrderStatus::Filled); valid(book);
}
void reject_before_match() {
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Buy, 99, 3)); engine.submit(limit(2, Side::Sell, 101, 5));
    auto check = [&](Order order) {
        auto r = engine.process(order);
        REQUIRE(!r.accepted()); REQUIRE(!r.reject_reason.empty()); REQUIRE(r.trades.empty());
        REQUIRE(book.find(1)->remaining == 3); REQUIRE(book.find(2)->remaining == 5);
        REQUIRE(book.orderCount() == 2); valid(book);
    };
    check(limit(1, Side::Buy, 102, 10)); // Duplicate would otherwise consume ask 2.
    check(limit(0, Side::Buy, 102, 10));
    check(limit(3, Side::Buy, 102, -1)); check(limit(3, Side::Buy, 102, 0));
    check(limit(3, Side::Buy, 0, 10)); check(limit(3, Side::Buy, -5, 10));
    auto bad = limit(3, Side::Buy, 102, 10); bad.remaining = 5; check(bad);
    bad = limit(3, Side::Buy, 102, 10); bad.status = OrderStatus::Filled; check(bad);
    bad = limit(3, Side::Buy, 102, 10); bad.side = static_cast<Side>(99); check(bad);
    bad = limit(3, Side::Buy, 102, 10); bad.type = static_cast<OrderType>(99); check(bad);
    bad = limit(3, Side::Buy, 102, 10); bad.time_in_force = static_cast<TimeInForce>(99); check(bad);
    throws<std::invalid_argument>([&] { engine.submit(limit(1, Side::Sell, 98, 10)); });
}
void overflow_and_large_depth() {
    const auto max = std::numeric_limits<Quantity>::max();
    OrderBook book; MatchingEngine engine(book);
    engine.submit(limit(1, Side::Buy, 99, max));
    REQUIRE(!engine.process(limit(2, Side::Buy, 99, 1)).accepted());
    REQUIRE(book.bidDepth(std::numeric_limits<std::size_t>::max()).size() == 1);
    REQUIRE(book.find(1)->remaining == max); valid(book);
    book.clear();
    engine.submit(limit(1, Side::Sell, 100, max - 1)); engine.submit(limit(2, Side::Sell, 101, max - 1));
    auto r = engine.process(limit(3, Side::Buy, 101, max, TimeInForce::FOK));
    REQUIRE(r.status == OrderStatus::Filled); REQUIRE(r.executed_quantity == max);
    REQUIRE(book.find(2)->remaining == max - 2); valid(book);
}
void low_level_guards_and_clear() {
    OrderBook book;
    book.addOrder(limit(1, Side::Buy, 100, 5));
    throws<std::invalid_argument>([&] { book.addOrder(limit(1, Side::Buy, 99, 1)); });
    throws<std::invalid_argument>([&] { book.addOrder(limit(2, Side::Sell, 100, 1)); });
    throws<std::invalid_argument>([&] { book.addOrder({2, Side::Buy, OrderType::Market, 0, 1}); });
    throws<std::invalid_argument>([&] { book.addOrder(limit(2, Side::Buy, 99, 1, TimeInForce::IOC)); });
    valid(book); book.clear(); valid(book);
    REQUIRE(!book.find(1)); REQUIRE(!book.hasBids()); REQUIRE(!book.cancelOrder(1));
    book.addOrder(limit(1, Side::Sell, 100, 2)); valid(book); // IDs may be reused once inactive.
}
void iterator_stability() {
    OrderBook book; MatchingEngine engine(book);
    for (OrderId id = 1; id <= 10000; ++id)
        engine.submit(limit(id, Side::Buy, 90 + static_cast<Price>(id % 10), 1));
    for (OrderId id = 2; id <= 10000; id += 2) REQUIRE(engine.cancel(id));
    valid(book);
    REQUIRE(book.orderCount() == 5000);
    for (OrderId id = 1; id <= 10000; id += 2) REQUIRE(engine.cancel(id));
    valid(book); REQUIRE(book.orderCount() == 0);
}

// Deliberately slow oracle: one arrival-ordered vector, linear best-price selection,
// cancellation and aggregation. Shares data types, but no matching/index helpers.
struct Reference {
    std::vector<Order> active;
    auto find(OrderId id) { return std::find_if(active.begin(), active.end(), [&](const Order& o) { return o.id == id; }); }
    bool cancel(OrderId id) {
        auto it = find(id); if (it == active.end()) return false;
        active.erase(it); return true;
    }
    bool reduce(OrderId id, Quantity qty) {
        if (qty <= 0) throw std::invalid_argument("bad reduction");
        auto it = find(id); if (it == active.end()) return false;
        if (qty >= it->remaining) active.erase(it);
        else { it->remaining -= qty; it->quantity -= qty; }
        return true;
    }
    ExecutionReport process(Order incoming) {
        ExecutionReport r{incoming.id, OrderStatus::Rejected, 0, 0, 0, {}, {}};
        if (incoming.id == 0 || incoming.quantity <= 0 ||
            (incoming.type == OrderType::Limit && incoming.price <= 0) || find(incoming.id) != active.end()) {
            r.reject_reason = "invalid"; return r;
        }
        auto eligible = [&](const Order& o) {
            return o.side != incoming.side && (incoming.type == OrderType::Market ||
                (incoming.side == Side::Buy ? o.price <= incoming.price : o.price >= incoming.price));
        };
        if (incoming.time_in_force == TimeInForce::FOK) {
            Quantity available = 0; // Generated workloads use bounded small quantities.
            for (const auto& o : active) if (eligible(o)) available += o.remaining;
            if (available < incoming.quantity) {
                r.status = OrderStatus::Cancelled; r.cancelled_quantity = incoming.quantity; return r;
            }
        }
        while (incoming.remaining > 0) {
            auto best = active.end();
            for (auto it = active.begin(); it != active.end(); ++it) {
                if (!eligible(*it)) continue;
                if (best == active.end() || (incoming.side == Side::Buy ? it->price < best->price : it->price > best->price)) best = it;
            }
            if (best == active.end()) break;
            const auto qty = std::min(incoming.remaining, best->remaining);
            r.trades.push_back({best->id, incoming.id, incoming.side, best->price, qty, {}});
            incoming.remaining -= qty; best->remaining -= qty;
            if (best->remaining == 0) active.erase(best);
            else best->status = OrderStatus::PartiallyFilled;
        }
        r.executed_quantity = incoming.quantity - incoming.remaining;
        if (incoming.remaining == 0) r.status = OrderStatus::Filled;
        else if (incoming.type == OrderType::Limit && incoming.time_in_force == TimeInForce::GTC) {
            incoming.status = r.executed_quantity == 0 ? OrderStatus::New : OrderStatus::PartiallyFilled;
            active.push_back(incoming); r.resting_quantity = incoming.remaining; r.status = incoming.status;
        } else { r.status = OrderStatus::Cancelled; r.cancelled_quantity = incoming.remaining; }
        return r;
    }
};
void compareReports(const ExecutionReport& a, const ExecutionReport& b) {
    REQUIRE(a.order_id == b.order_id); REQUIRE(a.status == b.status);
    REQUIRE(a.executed_quantity == b.executed_quantity); REQUIRE(a.resting_quantity == b.resting_quantity);
    REQUIRE(a.cancelled_quantity == b.cancelled_quantity); REQUIRE(a.trades.size() == b.trades.size());
    for (std::size_t i = 0; i < a.trades.size(); ++i) {
        REQUIRE(a.trades[i].resting_order_id == b.trades[i].resting_order_id);
        REQUIRE(a.trades[i].incoming_order_id == b.trades[i].incoming_order_id);
        REQUIRE(a.trades[i].price == b.trades[i].price); REQUIRE(a.trades[i].quantity == b.trades[i].quantity);
        REQUIRE(a.trades[i].aggressor_side == b.trades[i].aggressor_side);
    }
}
void compareBook(const OrderBook& book, const Reference& reference) {
    valid(book); REQUIRE(book.orderCount() == reference.active.size());
    for (const auto& order : reference.active) {
        auto found = book.find(order.id); REQUIRE(found != nullptr);
        REQUIRE(found->remaining == order.remaining); REQUIRE(found->quantity == order.quantity);
        REQUIRE(found->price == order.price); REQUIRE(found->side == order.side); REQUIRE(found->status == order.status);
    }
    for (Side side : {Side::Buy, Side::Sell}) {
        std::map<Price, std::pair<Quantity, std::size_t>> expected;
        for (const auto& o : reference.active) if (o.side == side) {
            expected[o.price].first += o.remaining; ++expected[o.price].second;
        }
        const auto depth = side == Side::Buy ? book.bidDepth(book.orderCount()) : book.askDepth(book.orderCount());
        REQUIRE(depth.size() == expected.size());
        for (std::size_t i = 0; i < depth.size(); ++i) {
            auto it = expected.begin();
            const auto index = side == Side::Buy ? depth.size() - 1 - i : i;
            std::advance(it, static_cast<std::ptrdiff_t>(index));
            REQUIRE(depth[i].price == it->first); REQUIRE(depth[i].total_qty == it->second.first);
            REQUIRE(depth[i].order_count == it->second.second);
        }
    }
}
void randomized_differential() {
    for (const std::uint64_t seed : {1ULL, 7ULL, 42ULL, 100ULL, 2026ULL, 9001ULL, 123456ULL, 987654ULL}) {
        OrderBook book; MatchingEngine engine(book); Reference reference;
        std::mt19937_64 random(seed); OrderId next = 1;
        for (int step = 0; step < 5000; ++step) {
            try {
                const auto action = random() % 100;
                OrderId target = next++;
                if (!reference.active.empty() && random() % 2 == 0)
                    target = reference.active[static_cast<std::size_t>(random() % reference.active.size())].id;
                if (action < 65) {
                    const auto side = random() % 2 == 0 ? Side::Buy : Side::Sell;
                    const auto type = random() % 5 == 0 ? OrderType::Market : OrderType::Limit;
                    const auto price = 95 + static_cast<Price>(random() % 11);
                    const auto qty = static_cast<Quantity>(random() % 23) - 1;
                    const auto tif = static_cast<TimeInForce>(random() % 3);
                    Order order{target, side, type, price, qty, tif};
                    const auto actual = engine.process(order);
                    const auto expected = reference.process(order);
                    compareReports(actual, expected);
                    if (actual.accepted()) REQUIRE(actual.executed_quantity + actual.resting_quantity + actual.cancelled_quantity == qty);
                } else if (action < 85) {
                    const auto actual = engine.cancel(target); const auto expected = reference.cancel(target);
                    REQUIRE(actual == expected);
                } else {
                    const auto qty = 1 + static_cast<Quantity>(random() % 25);
                    const auto actual = engine.reduce(target, qty); const auto expected = reference.reduce(target, qty);
                    REQUIRE(actual == expected);
                }
                compareBook(book, reference);
            } catch (const std::exception& error) {
                throw std::runtime_error("seed=" + std::to_string(seed) + " step=" + std::to_string(step) + " " + error.what());
            }
        }
    }
}
int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> cases = {
        {"empty book", empty_book}, {"FIFO and resting execution price", fifo_and_resting_price},
        {"sell sweep and resting remainder", sell_sweep_and_remainder}, {"price boundary", price_boundary},
        {"cancel and reduce", cancel_and_reduce}, {"IOC and market remainders", ioc_and_market},
        {"FOK atomicity", fok_atomicity}, {"rejection before matching", reject_before_match},
        {"overflow and depth bounds", overflow_and_large_depth}, {"low-level guards and clear", low_level_guards_and_clear},
        {"iterator stability after rehash", iterator_stability}, {"40000 differential events across 8 seeds", randomized_differential}
    };
    std::size_t failed = 0;
    for (const auto& [name, test] : cases) {
        try { test(); std::cout << "PASS " << name << '\n'; }
        catch (const std::exception& error) { ++failed; std::cerr << "FAIL " << name << ": " << error.what() << '\n'; }
    }
    std::cout << cases.size() - failed << '/' << cases.size() << " cases passed\n";
    return failed == 0 ? 0 : 1;
}
