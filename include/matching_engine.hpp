#pragma once
#include "order_book.hpp"
#include "trade.hpp"
#include <string>
#include <vector>

namespace marketsim {
struct ExecutionReport {
    OrderId order_id;
    OrderStatus status = OrderStatus::Rejected;
    Quantity executed_quantity = 0;
    Quantity resting_quantity = 0;
    Quantity cancelled_quantity = 0;
    std::string reject_reason;
    std::vector<Trade> trades;
    bool accepted() const { return status != OrderStatus::Rejected; }
};

// Single-threaded, single-instrument price-time-priority matching core.
class MatchingEngine {
public:
    explicit MatchingEngine(OrderBook& book) : book_(book) {}
    ExecutionReport process(Order order);
    // Compatibility convenience: rejected submissions throw invalid_argument.
    std::vector<Trade> submit(Order order);
    bool cancel(OrderId id) { return book_.cancelOrder(id); }
    bool reduce(OrderId id, Quantity qty) { return book_.reduceOrder(id, qty); }
private:
    OrderBook& book_;
    bool crosses(const Order& incoming) const;
};
} // namespace marketsim
