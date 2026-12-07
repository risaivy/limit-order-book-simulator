#include "matching_engine.hpp"
#include "replay.hpp"
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc, char** argv) {
    try {
        if (argc == 1 || (argc == 2 && std::string_view(argv[1]) == "demo")) {
            marketsim::OrderBook book;
            marketsim::MatchingEngine engine(book);
            using namespace marketsim;
            engine.submit(Order{1, Side::Buy, OrderType::Limit, 10050, 100});
            engine.submit(Order{2, Side::Sell, OrderType::Limit, 10075, 150});
            engine.submit(Order{3, Side::Sell, OrderType::Limit, 10075, 50});
            const auto report = engine.process(Order{4, Side::Buy, OrderType::Limit, 10080, 180});
            std::cout << "Price-time priority demo (prices in integer ticks)\n";
            for (const auto& t : report.trades)
                std::cout << "TRADE resting=" << t.resting_order_id << " incoming=" << t.incoming_order_id
                          << " price=" << t.price << " quantity=" << t.quantity << '\n';
            std::cout << "executed=" << report.executed_quantity << " resting=" << report.resting_quantity << '\n';
            for (const auto& level : book.bidDepth(5))
                std::cout << "BID " << level.price << " quantity=" << level.total_qty << '\n';
            for (const auto& level : book.askDepth(5))
                std::cout << "ASK " << level.price << " quantity=" << level.total_qty << '\n';
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "Usage: lob_sim [demo | replay INPUT.csv [TRADES.csv]]\n";
            return 0;
        }
        if ((argc == 3 || argc == 4) && std::string_view(argv[1]) == "replay") {
            // Buffer output so malformed input never produces a partial report/export.
            std::ostringstream output, trades;
            marketsim::replayFile(argv[2], output, argc == 4 ? &trades : nullptr);
            if (argc == 4) {
                const auto input = std::filesystem::weakly_canonical(argv[2]);
                const auto destination = std::filesystem::weakly_canonical(argv[3]);
                if (input == destination || (std::filesystem::exists(destination) &&
                    std::filesystem::equivalent(input, destination)))
                    throw std::invalid_argument("trade output must differ from input");
                std::ofstream file(argv[3]);
                file << trades.str();
                file.close();
                if (!file) throw std::runtime_error("cannot write trade output");
            }
            std::cout << output.str();
            return std::cout ? 0 : 1;
        }
        throw std::invalid_argument("usage: lob_sim [demo | replay INPUT.csv [TRADES.csv]]");
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
