#pragma once

#include <cstdint>
#include <chrono>

namespace marketsim
{

    using OrderId = std::uint64_t;
    using Price = std::int64_t;
    using Quantity = std::int64_t;
    using Timestamp = std::chrono::steady_clock::time_point;

    enum class Side
    {
        Buy,
        Sell
    };

    enum class OrderType
    {
        Limit,
        Market
    };

    enum class OrderStatus
    {
        New,
        PartiallyFilled,
        Filled,
        Cancelled
    };

    struct Order
    {
        OrderId id;
        Side side;
        OrderType type;
        Price price; // ignored for Market orders
        Quantity quantity;
        Quantity remaining;
        Timestamp timestamp; // used for FIFO priority within a price level
        OrderStatus status = OrderStatus::New;

        Order(OrderId id_, Side side_, OrderType type_, Price price_, Quantity qty_)
            : id(id_), side(side_), type(type_), price(price_),
              quantity(qty_), remaining(qty_),
              timestamp(std::chrono::steady_clock::now()) {}
    };

}