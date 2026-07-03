#include "matching_engine.hpp"

#include <algorithm>

namespace marketsim {

// Market orders always cross
// Limit orders cross only if their price beats the best resting price on the other side
bool MatchingEngine::crosses(const Order& incoming) const {
    if (incoming.side == Side::Buy) {
        if (!book_.hasAsks()) return false;
        if (incoming.type == OrderType::Market) return true;
        return incoming.price >= book_.bestAskPrice();
    } else {
        if (!book_.hasBids()) return false;
        if (incoming.type == OrderType::Market) return true;
        return incoming.price <= book_.bestBidPrice();
    }
}

// Keep trading either until the order is filled or no longer crosses the resting prices
std::vector<Trade> MatchingEngine::matchIncoming(Order& incoming) {
    std::vector<Trade> trades;

    while (incoming.remaining > 0 && crosses(incoming)) {
        Order& resting = (incoming.side == Side::Buy)
                              ? book_.bestAskOrder()
                              : book_.bestBidOrder();

        Quantity traded = std::min(incoming.remaining, resting.remaining);

        Trade t;
        t.resting_order_id  = resting.id;
        t.incoming_order_id = incoming.id;
        t.aggressor_side    = incoming.side;
        t.price              = resting.price;
        t.quantity           = traded;
        t.timestamp           = std::chrono::steady_clock::now();
        trades.push_back(t);

        incoming.remaining -= traded;
        resting.remaining  -= traded;

        if (resting.remaining == 0) {
            resting.status = OrderStatus::Filled;
            if (incoming.side == Side::Buy) book_.popBestAsk();
            else book_.popBestBid();
        } else {
            resting.status = OrderStatus::PartiallyFilled;
        }
    }

    return trades;
}

// remaining is mutated as we match
std::vector<Trade> MatchingEngine::submit(Order order) {
    std::vector<Trade> trades = matchIncoming(order);

    if (order.remaining > 0) {
        if (order.type == OrderType::Limit) {
            order.status = (order.remaining == order.quantity)
                               ? OrderStatus::New
                               : OrderStatus::PartiallyFilled;
            book_.addOrder(order);
        } else {
            // cancel the remainder of a market order that has no more liquidity to match against
            order.status = (order.remaining == order.quantity)
                               ? OrderStatus::Cancelled
                               : OrderStatus::PartiallyFilled;
        }
    } else {
        order.status = OrderStatus::Filled;
    }

    return trades;
}

}