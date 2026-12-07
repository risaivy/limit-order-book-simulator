#include "matching_engine.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace marketsim {
bool MatchingEngine::crosses(const Order& incoming) const {
    if (incoming.side == Side::Buy)
        return book_.hasAsks() && (incoming.type == OrderType::Market || incoming.price >= book_.bestAskPrice());
    return book_.hasBids() && (incoming.type == OrderType::Market || incoming.price <= book_.bestBidPrice());
}

ExecutionReport MatchingEngine::process(Order order) {
    ExecutionReport report{order.id, OrderStatus::Rejected, 0, 0, 0, {}, {}};
    auto reject = [&](const char* reason) { report.reject_reason = reason; return report; };
    // Validate everything before matching: a rejected order must not change liquidity.
    if (order.id == 0) return reject("order ID must be positive");
    if (order.side != Side::Buy && order.side != Side::Sell) return reject("invalid side");
    if (order.type != OrderType::Limit && order.type != OrderType::Market) return reject("invalid order type");
    if (order.time_in_force != TimeInForce::GTC && order.time_in_force != TimeInForce::IOC &&
        order.time_in_force != TimeInForce::FOK) return reject("invalid time in force");
    if (order.quantity <= 0 || order.remaining != order.quantity || order.status != OrderStatus::New)
        return reject("new orders require positive quantity, untouched remaining and New status");
    if (order.type == OrderType::Limit && order.price <= 0) return reject("limit price must be positive ticks");
    if (book_.find(order.id)) return reject("duplicate active order ID");
    if (order.type == OrderType::Limit && order.time_in_force == TimeInForce::GTC && !book_.canRest(order))
        return reject("price level quantity overflow");
    if (order.time_in_force == TimeInForce::FOK && !book_.canFill(order)) {
        report.status = OrderStatus::Cancelled;
        report.cancelled_quantity = order.quantity;
        return report;
    }

    while (order.remaining > 0 && crosses(order)) {
        const auto& resting = order.side == Side::Buy ? book_.bestAskOrder() : book_.bestBidOrder();
        const Quantity traded = std::min(order.remaining, resting.remaining);
        report.trades.push_back({resting.id, order.id, order.side, resting.price, traded,
                                 std::chrono::steady_clock::now()});
        book_.consumeBest(resting.side, traded);
        order.remaining -= traded;
    }
    report.executed_quantity = order.quantity - order.remaining;
    if (order.remaining == 0) report.status = OrderStatus::Filled;
    else if (order.type == OrderType::Limit && order.time_in_force == TimeInForce::GTC) {
        order.status = report.executed_quantity == 0 ? OrderStatus::New : OrderStatus::PartiallyFilled;
        book_.addOrder(order);
        report.status = order.status;
        report.resting_quantity = order.remaining;
    } else {
        // Status describes the final live state; executed quantity records any partial fill.
        report.status = OrderStatus::Cancelled;
        report.cancelled_quantity = order.remaining;
    }
    return report;
}

std::vector<Trade> MatchingEngine::submit(Order order) {
    auto report = process(order);
    if (!report.accepted()) throw std::invalid_argument(report.reject_reason);
    return std::move(report.trades);
}
} // namespace marketsim
