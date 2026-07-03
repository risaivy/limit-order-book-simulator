#pragma once

#include "order.hpp"

namespace marketsim {

struct Trade {
    OrderId    resting_order_id;   // order that was already in the book
    OrderId    incoming_order_id;  // order that triggered the match
    Side       aggressor_side;     // side of the incoming order
    Price      price;              // execution price (resting order's price)
    Quantity   quantity;           // matched quantity
    Timestamp  timestamp;
};

}