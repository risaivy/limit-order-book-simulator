#pragma once
#include <chrono>
#include <cstdint>

namespace marketsim {
using OrderId = std::uint64_t;
using Price = std::int64_t;     // Integer ticks; never floating point.
using Quantity = std::int64_t;
using Timestamp = std::chrono::steady_clock::time_point;
enum class Side { Buy, Sell };
enum class OrderType { Limit, Market };
enum class TimeInForce { GTC, IOC, FOK };
enum class OrderStatus { New, PartiallyFilled, Filled, Cancelled, Rejected };

struct Order {
    OrderId id;
    Side side;
    OrderType type;
    Price price;                // Ignored for market orders.
    Quantity quantity;
    Quantity remaining;
    Timestamp timestamp;       // Diagnostic only: arrival order defines FIFO.
    OrderStatus status = OrderStatus::New;
    TimeInForce time_in_force;

    Order(OrderId id_, Side side_, OrderType type_, Price price_, Quantity qty_,
          TimeInForce tif = TimeInForce::GTC)
        : id(id_), side(side_), type(type_), price(price_), quantity(qty_),
          remaining(qty_), timestamp(std::chrono::steady_clock::now()), time_in_force(tif) {}
};
} // namespace marketsim
