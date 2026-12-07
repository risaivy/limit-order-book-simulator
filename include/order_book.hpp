#pragma once
#include "order.hpp"
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace marketsim {
class MatchingEngine;
class OrderBook {
public:
    struct Level { Price price; Quantity total_qty; std::size_t order_count; };
    OrderBook() = default;
    // Index entries own iterators into this exact book.
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;
    OrderBook(OrderBook&&) = delete;
    OrderBook& operator=(OrderBook&&) = delete;

    // Low-level insertion for uncrossed resting LIMIT orders; throws on invalid input.
    void addOrder(const Order& order);
    bool cancelOrder(OrderId id);
    // Reduce BY qty, preserving FIFO. Zero/negative reductions are invalid.
    bool reduceOrder(OrderId id, Quantity qty);
    void clear();
    bool hasBids() const { return !bids_.empty(); }
    bool hasAsks() const { return !asks_.empty(); }
    Price bestBidPrice() const;
    Price bestAskPrice() const;
    const Order& bestBidOrder() const;
    const Order& bestAskOrder() const;
    const Order* find(OrderId id) const;
    std::vector<Level> bidDepth(std::size_t levels) const;
    std::vector<Level> askDepth(std::size_t levels) const;
    std::size_t orderCount() const { return index_.size(); }
    // Debug/test audit; deliberately excluded from the matching hot path.
    bool checkInvariants(std::string* reason = nullptr) const;

private:
    friend class MatchingEngine;
    using Queue = std::list<Order>;
    struct PriceLevel { Queue orders; Quantity total = 0; };
    using Bids = std::map<Price, PriceLevel, std::greater<Price>>;
    using Asks = std::map<Price, PriceLevel, std::less<Price>>;
    struct OrderLocation {
        Side side;
        Queue::iterator order;
        std::variant<Bids::iterator, Asks::iterator> level;
    };
    Bids bids_;
    Asks asks_;
    std::unordered_map<OrderId, OrderLocation> index_;
    void consumeBest(Side resting_side, Quantity qty);
    bool canRest(const Order& order) const;
    bool canFill(const Order& incoming) const;
    template<class Map> static std::vector<Level> depthOf(const Map& levels, std::size_t n);
};
} // namespace marketsim
