#include "order_book.hpp"
#include <algorithm>
#include <iterator>
#include <limits>
#include <type_traits>
#include <stdexcept>

namespace marketsim {
bool OrderBook::canRest(const Order& order) const {
    const auto max = std::numeric_limits<Quantity>::max();
    if (order.side == Side::Buy) {
        const auto it = bids_.find(order.price);
        return it == bids_.end() || order.remaining <= max - it->second.total;
    }
    const auto it = asks_.find(order.price);
    return it == asks_.end() || order.remaining <= max - it->second.total;
}

void OrderBook::addOrder(const Order& order) {
    if (order.id == 0 || (order.side != Side::Buy && order.side != Side::Sell) ||
        order.type != OrderType::Limit || order.time_in_force != TimeInForce::GTC ||
        order.price <= 0 || order.quantity <= 0 || order.remaining <= 0 ||
        order.remaining > order.quantity ||
        (order.status != OrderStatus::New && order.status != OrderStatus::PartiallyFilled))
        throw std::invalid_argument("invalid resting limit order");
    if (index_.contains(order.id)) throw std::invalid_argument("duplicate active order ID");
    if ((order.side == Side::Buy && hasAsks() && order.price >= bestAskPrice()) ||
        (order.side == Side::Sell && hasBids() && order.price <= bestBidPrice()))
        throw std::invalid_argument("crossing orders must go through MatchingEngine");
    if (!canRest(order)) throw std::overflow_error("price level quantity overflow");

    // Roll back insertion if an allocation fails; never leave a stale index/empty level.
    auto insert = [&]<class Map>(Map& levels, auto index_tag) {
        constexpr auto tag = decltype(index_tag)::value;
        auto [level, created] = levels.try_emplace(order.price);
        try {
            level->second.orders.push_back(order);
            auto node = std::prev(level->second.orders.end());
            try {
                index_.emplace(order.id, OrderLocation{order.side, node,
                    decltype(OrderLocation::level){std::in_place_index<tag>, level}});
            } catch (...) {
                level->second.orders.pop_back();
                throw;
            }
            level->second.total += order.remaining;
        } catch (...) {
            if (created) levels.erase(level);
            throw;
        }
    };
    if (order.side == Side::Buy) insert(bids_, std::integral_constant<std::size_t, 0>{});
    else insert(asks_, std::integral_constant<std::size_t, 1>{});
}

const Order* OrderBook::find(OrderId id) const {
    auto it = index_.find(id);
    return it == index_.end() ? nullptr : &*it->second.order;
}

bool OrderBook::cancelOrder(OrderId id) {
    auto it = index_.find(id);
    if (it == index_.end()) return false;
    const auto& loc = it->second;
    auto erase = [&](auto& levels, auto level) {
        level->second.total -= loc.order->remaining;
        level->second.orders.erase(loc.order);
        if (level->second.orders.empty()) levels.erase(level);
    };
    if (loc.side == Side::Buy) erase(bids_, std::get<0>(loc.level));
    else erase(asks_, std::get<1>(loc.level));
    index_.erase(it);
    return true;
}

bool OrderBook::reduceOrder(OrderId id, Quantity qty) {
    if (qty <= 0) throw std::invalid_argument("reduction must be positive");
    auto it = index_.find(id);
    if (it == index_.end()) return false;
    auto& loc = it->second;
    if (qty >= loc.order->remaining) return cancelOrder(id);
    loc.order->remaining -= qty;
    loc.order->quantity -= qty; // Amendment is not an execution.
    if (loc.side == Side::Buy) std::get<0>(loc.level)->second.total -= qty;
    else std::get<1>(loc.level)->second.total -= qty;
    return true;
}

Price OrderBook::bestBidPrice() const { return bestBidOrder().price; }
Price OrderBook::bestAskPrice() const { return bestAskOrder().price; }
const Order& OrderBook::bestBidOrder() const {
    if (!hasBids()) throw std::out_of_range("book has no bids");
    return bids_.begin()->second.orders.front();
}
const Order& OrderBook::bestAskOrder() const {
    if (!hasAsks()) throw std::out_of_range("book has no asks");
    return asks_.begin()->second.orders.front();
}

void OrderBook::consumeBest(Side side, Quantity qty) {
    const auto& order = side == Side::Buy ? bestBidOrder() : bestAskOrder();
    if (qty <= 0 || qty > order.remaining) throw std::logic_error("invalid fill quantity");
    if (qty == order.remaining) { cancelOrder(order.id); return; }
    auto& loc = index_.at(order.id);
    loc.order->remaining -= qty;
    loc.order->status = OrderStatus::PartiallyFilled;
    if (side == Side::Buy) std::get<0>(loc.level)->second.total -= qty;
    else std::get<1>(loc.level)->second.total -= qty;
}

bool OrderBook::canFill(const Order& incoming) const {
    Quantity needed = incoming.remaining;
    auto enough = [&](const auto& levels) {
        for (const auto& [price, level] : levels) {
            if (incoming.type == OrderType::Limit &&
                ((incoming.side == Side::Buy && price > incoming.price) ||
                 (incoming.side == Side::Sell && price < incoming.price))) break;
            if (level.total >= needed) return true;
            needed -= level.total; // Subtract instead of summing to avoid overflow.
        }
        return false;
    };
    return incoming.side == Side::Buy ? enough(asks_) : enough(bids_);
}

template<class Map>
std::vector<OrderBook::Level> OrderBook::depthOf(const Map& levels, std::size_t n) {
    std::vector<Level> result;
    result.reserve(std::min(n, levels.size()));
    for (auto it = levels.begin(); it != levels.end() && result.size() < n; ++it)
        result.push_back({it->first, it->second.total, it->second.orders.size()});
    return result;
}
std::vector<OrderBook::Level> OrderBook::bidDepth(std::size_t n) const { return depthOf(bids_, n); }
std::vector<OrderBook::Level> OrderBook::askDepth(std::size_t n) const { return depthOf(asks_, n); }
void OrderBook::clear() { index_.clear(); bids_.clear(); asks_.clear(); }

bool OrderBook::checkInvariants(std::string* reason) const {
    auto fail = [&](const char* message) { if (reason) *reason = message; return false; };
    std::size_t count = 0;
    auto check = [&](const auto& levels, Side side, auto tag) {
        for (auto level = levels.begin(); level != levels.end(); ++level) {
            if (level->second.orders.empty()) return false;
            Quantity total = 0;
            for (auto node = level->second.orders.begin(); node != level->second.orders.end(); ++node) {
                const auto& order = *node;
                if (order.id == 0 || order.side != side || order.price != level->first ||
                    order.type != OrderType::Limit || order.time_in_force != TimeInForce::GTC ||
                    order.remaining <= 0 || order.remaining > order.quantity ||
                    (order.status != OrderStatus::New && order.status != OrderStatus::PartiallyFilled) ||
                    total > std::numeric_limits<Quantity>::max() - order.remaining) return false;
                total += order.remaining;
                auto found = index_.find(order.id);
                if (found == index_.end() || found->second.side != side ||
                    found->second.order != node || found->second.level.index() != decltype(tag)::value ||
                    std::get<decltype(tag)::value>(found->second.level) != level) return false;
                ++count;
            }
            if (total != level->second.total) return false;
        }
        return true;
    };
    if (!check(bids_, Side::Buy, std::integral_constant<std::size_t, 0>{}) ||
        !check(asks_, Side::Sell, std::integral_constant<std::size_t, 1>{}))
        return fail("invalid price level, aggregate or ID index");
    if (count != index_.size()) return fail("index size mismatch");
    if (hasBids() && hasAsks() && bestBidPrice() >= bestAskPrice()) return fail("crossed book");
    if (reason) reason->clear();
    return true;
}
} // namespace marketsim
