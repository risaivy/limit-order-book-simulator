#include "order_book.hpp"

namespace marketsim {

// Rest the order in the book on its side, at its price and update the id index
void OrderBook::addOrder(const Order& order) {
    index_[order.id] = OrderLocation{order.side, order.price};

    if (order.side == Side::Buy) {
        bids_[order.price].push_back(order);
    } else {
        asks_[order.price].push_back(order);
    }
}

// Looks the order up in the id index first (O(1)) to find which side and
// price it's resting at, then does a short linear scan of just that
// price level's deque to erase it
bool OrderBook::cancelOrder(OrderId id) {
    auto it = index_.find(id);
    if (it == index_.end()) {
        return false; // unknown or already-filled/cancelled order
    }

    const OrderLocation loc = it->second;

    if (loc.side == Side::Buy) {
        auto level_it = bids_.find(loc.price);
        if (level_it == bids_.end()) return false;

        auto& dq = level_it->second;
        for (auto dq_it = dq.begin(); dq_it != dq.end(); ++dq_it) {
            if (dq_it->id == id) {
                dq.erase(dq_it);
                break;
            }
        }
        if (dq.empty()) bids_.erase(level_it);
    }
    else {
        auto level_it = asks_.find(loc.price);
        if (level_it == asks_.end()) return false;

        auto& dq = level_it->second;
        for (auto dq_it = dq.begin(); dq_it != dq.end(); ++dq_it) {
            if (dq_it->id == id) {
                dq.erase(dq_it);
                break;
            }
        }
        if (dq.empty()) asks_.erase(level_it);
    }

    index_.erase(it);
    return true;
}

Price OrderBook::bestBidPrice() const {
    if (bids_.empty()) throw std::runtime_error("bestBidPrice: no bids in book");
    return bids_.begin()->first;
}

Price OrderBook::bestAskPrice() const {
    if (asks_.empty()) throw std::runtime_error("bestAskPrice: no asks in book");
    return asks_.begin()->first;
}

Order& OrderBook::bestBidOrder() {
    if (bids_.empty()) throw std::runtime_error("bestBidOrder: no bids in book");
    return bids_.begin()->second.front();
}

Order& OrderBook::bestAskOrder() {
    if (asks_.empty()) throw std::runtime_error("bestAskOrder: no asks in book");
    return asks_.begin()->second.front();
}

void OrderBook::popBestBid() {
    if (bids_.empty()) return;
    auto level_it = bids_.begin();
    OrderId id = level_it->second.front().id;
    level_it->second.pop_front();
    index_.erase(id);
    if (level_it->second.empty()) bids_.erase(level_it);
}

void OrderBook::popBestAsk() {
    if (asks_.empty()) return;
    auto level_it = asks_.begin();
    OrderId id = level_it->second.front().id;
    level_it->second.pop_front();
    index_.erase(id);
    if (level_it->second.empty()) asks_.erase(level_it);
}

template <typename LevelMap>
std::vector<OrderBook::Level> OrderBook::depthOf(const LevelMap& levels, std::size_t n) {
    std::vector<OrderBook::Level> result;
    result.reserve(n);
    for (auto it = levels.begin(); it != levels.end() && result.size() < n; ++it) {
        Quantity total = 0;
        for (const auto& o : it->second) total += o.remaining;
        result.push_back(OrderBook::Level{it->first, total, it->second.size()});
    }
    return result;
}

std::vector<OrderBook::Level> OrderBook::bidDepth(std::size_t levels) const {
    return depthOf(bids_, levels);
}

std::vector<OrderBook::Level> OrderBook::askDepth(std::size_t levels) const {
    return depthOf(asks_, levels);
}

bool OrderBook::reduceOrder(OrderId id, Quantity qty) {
    auto it = index_.find(id);
    if (it == index_.end()) {
        return false;
    }

    const OrderLocation loc = it->second;

    if (loc.side == Side::Buy) {
        auto level_it = bids_.find(loc.price);
        if (level_it == bids_.end()) return false;

        auto& dq = level_it->second;
        for (auto dq_it = dq.begin(); dq_it != dq.end(); ++dq_it) {
            if (dq_it->id == id) {
                if (dq_it->remaining <= qty) {
                    dq.erase(dq_it);
                    if (dq.empty()) bids_.erase(level_it);
                    index_.erase(it);
                } else {
                    dq_it->remaining -= qty;
                }
                return true;
            }
        }
    } else {
        auto level_it = asks_.find(loc.price);
        if (level_it == asks_.end()) return false;

        auto& dq = level_it->second;
        for (auto dq_it = dq.begin(); dq_it != dq.end(); ++dq_it) {
            if (dq_it->id == id) {
                if (dq_it->remaining <= qty) {
                    dq.erase(dq_it);
                    if (dq.empty()) asks_.erase(level_it);
                    index_.erase(it);
                } else {
                    dq_it->remaining -= qty;
                }
                return true;
            }
        }
    }

    return false;
}

void OrderBook::clear() {
    bids_.clear();
    asks_.clear();
    index_.clear();
}

void OrderBook::resolveCrossedBook() {
    while (hasBids() && hasAsks() && bestBidPrice() >= bestAskPrice()) {
        Order& bid = bestBidOrder();
        Order& ask = bestAskOrder();
        Quantity traded = std::min(bid.remaining, ask.remaining);

        bid.remaining -= traded;
        ask.remaining -= traded;

        if (bid.remaining == 0) {
            popBestBid();
        }
        if (ask.remaining == 0) {
            popBestAsk();
        }
    }
}

} // namespace marketsim
