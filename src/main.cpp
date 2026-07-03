#include "order.hpp"
#include "order_book.hpp"
#include "matching_engine.hpp"

#include <iostream>

using namespace marketsim;

static void printTrades(const std::vector<Trade>& trades) {
    for (const auto& t : trades) {
        std::cout << "  TRADE: resting#" << t.resting_order_id
                  << " x incoming#" << t.incoming_order_id
                  << " @ " << t.price
                  << " qty " << t.quantity << "\n";
    }
}

int main() {
    OrderBook book;
    MatchingEngine engine(book);
    OrderId next_id = 1;

    // Rest some liquidity
    std::cout << "Adding resting orders...\n";
    engine.submit(Order(next_id++, Side::Buy,  OrderType::Limit, 10050, 100)); // bid 100.50 x100
    engine.submit(Order(next_id++, Side::Buy,  OrderType::Limit, 10025, 200)); // bid 100.25 x200
    engine.submit(Order(next_id++, Side::Sell, OrderType::Limit, 10075, 150)); // ask 100.75 x150
    engine.submit(Order(next_id++, Side::Sell, OrderType::Limit, 10100, 300)); // ask 101.00 x300

    std::cout << "\nBook depth:\n";
    for (auto& lvl : book.bidDepth(5))
        std::cout << "  BID " << lvl.price << " qty=" << lvl.total_qty << "\n";
    for (auto& lvl : book.askDepth(5))
        std::cout << "  ASK " << lvl.price << " qty=" << lvl.total_qty << "\n";

    // Incoming aggressive buy that crosses the spread
    std::cout << "\nSubmitting aggressive BUY limit @ 100.80 x200...\n";
    auto trades = engine.submit(Order(next_id++, Side::Buy, OrderType::Limit, 10080, 200));
    printTrades(trades);

    std::cout << "\nBook depth after match:\n";
    for (auto& lvl : book.bidDepth(5))
        std::cout << "  BID " << lvl.price << " qty=" << lvl.total_qty << "\n";
    for (auto& lvl : book.askDepth(5))
        std::cout << "  ASK " << lvl.price << " qty=" << lvl.total_qty << "\n";

    return 0;
}
