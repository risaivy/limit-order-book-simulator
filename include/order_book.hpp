#pragma once

#include "order.hpp"

#include <map>
#include <deque>
#include <unordered_map>
#include <vector>
#include <stdexcept>
using namespace std;

namespace marketsim
{
    class OrderBook
    {
    public:
        // One aggregated price level: total size and order count at that price,
        // without exposing the individual resting orders.
        struct Level
        {
            Price price;
            Quantity total_qty;
            size_t order_count;
        };

        void addOrder(const Order &order);

        // Remove an order from the book by id. Returns true if found & removed
        bool cancelOrder(OrderId id);

        // Reduce the remaining quantity of an order in the book by id
        // If the remaining quantity drops to 0 or less, the order is removed
        // Returns true if the order was found and modified/removed
        bool reduceOrder(OrderId id, Quantity qty);

        // Clear all resting orders and the ID index from the book.
        void clear();

        // Match crossing bids and asks against each other until the book is no longer crossed
        void resolveCrossedBook();

        bool hasBids() const { return !bids_.empty(); }
        bool hasAsks() const { return !asks_.empty(); }

        Price bestBidPrice() const;
        Price bestAskPrice() const;

        // Mutable access to the order at the front of the best price queue,
        // used by the matching engine to reduce `remaining` as it fills
        Order &bestBidOrder();
        Order &bestAskOrder();

        // Remove the front order of the best bid/ask level entirely
        // (call after it has been fully filled)
        void popBestBid();
        void popBestAsk();

        vector<Level> bidDepth(size_t levels) const;
        vector<Level> askDepth(size_t levels) const;

        size_t orderCount() const { return index_.size(); }

    private:
        struct OrderLocation
        {
            Side side;
            Price price;
        };

        // Bids sorted highest price first, asks sorted lowest price first
        map<Price, deque<Order>, greater<Price>> bids_;
        map<Price, deque<Order>, less<Price>> asks_;

        unordered_map<OrderId, OrderLocation> index_;

        template <typename LevelMap>
        static vector<Level> depthOf(const LevelMap &levels, size_t n);
    };

}