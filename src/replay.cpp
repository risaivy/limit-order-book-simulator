#include "replay.hpp"
#include "matching_engine.hpp"
#include <array>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace marketsim {
namespace {
struct Event {
    std::string action;
    OrderId id = 0;
    Side side = Side::Buy;
    OrderType type = OrderType::Limit;
    Price price = 0;
    Quantity quantity = 0;
    TimeInForce tif = TimeInForce::GTC;
};
std::string_view trim(std::string_view s) {
    auto first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}
std::array<std::string_view, 7> fields(std::string_view line) {
    std::array<std::string_view, 7> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto pos = line.find(',');
        if ((i < 6 && pos == std::string_view::npos) || (i == 6 && pos != std::string_view::npos))
            throw std::invalid_argument("expected exactly 7 CSV fields");
        result[i] = trim(line.substr(0, pos));
        if (i < 6) line.remove_prefix(pos + 1);
    }
    return result;
}
template<class T> T number(std::string_view s) {
    T value{};
    if (s.empty()) throw std::invalid_argument("missing integer");
    auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (error != std::errc{} || end != s.data() + s.size())
        throw std::invalid_argument("invalid or out-of-range integer");
    return value;
}
std::vector<Event> parse(const std::string& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open input: " + path);
    std::vector<Event> events;
    std::string line;
    std::size_t line_number = 0;
    bool header = false;
    while (std::getline(file, line)) {
        ++line_number;
        const auto text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        try {
            const auto f = fields(text);
            if (!header) {
                if (f != fields("action,id,side,type,price,quantity,tif"))
                    throw std::invalid_argument("expected header action,id,side,type,price,quantity,tif");
                header = true;
                continue;
            }
            Event e;
            e.action = f[0];
            e.id = number<OrderId>(f[1]);
            if (e.action == "ADD") {
                if (f[2] == "BUY") e.side = Side::Buy;
                else if (f[2] == "SELL") e.side = Side::Sell;
                else throw std::invalid_argument("side must be BUY or SELL");
                if (f[3] == "LIMIT") e.type = OrderType::Limit;
                else if (f[3] == "MARKET") e.type = OrderType::Market;
                else throw std::invalid_argument("type must be LIMIT or MARKET");
                e.price = number<Price>(f[4]);
                e.quantity = number<Quantity>(f[5]);
                if (f[6] == "GTC") e.tif = TimeInForce::GTC;
                else if (f[6] == "IOC") e.tif = TimeInForce::IOC;
                else if (f[6] == "FOK") e.tif = TimeInForce::FOK;
                else throw std::invalid_argument("tif must be GTC, IOC or FOK");
            } else if (e.action == "CANCEL" || e.action == "REDUCE") {
                if (!f[2].empty() || !f[3].empty() || !f[4].empty() || !f[6].empty() ||
                    (e.action == "CANCEL" && !f[5].empty()))
                    throw std::invalid_argument("unexpected field for CANCEL/REDUCE");
                if (e.action == "REDUCE") e.quantity = number<Quantity>(f[5]);
            } else throw std::invalid_argument("unknown action");
            events.push_back(e);
        } catch (const std::exception& error) {
            throw std::runtime_error("line " + std::to_string(line_number) + ": " + error.what());
        }
    }
    if (file.bad()) throw std::runtime_error("failed reading input: " + path);
    if (!header) throw std::runtime_error("missing CSV header");
    return events;
}
const char* statusName(OrderStatus status) {
    switch (status) {
    case OrderStatus::New: return "NEW";
    case OrderStatus::PartiallyFilled: return "PARTIALLY_FILLED";
    case OrderStatus::Filled: return "FILLED";
    case OrderStatus::Cancelled: return "CANCELLED";
    case OrderStatus::Rejected: return "REJECTED";
    }
    return "UNKNOWN";
}
// FNV-1a over explicit little-endian integer bytes; excludes wall-clock timestamps.
void hashValue(std::uint64_t& hash, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        hash ^= value & 0xffU;
        hash *= 1099511628211ULL;
        value >>= 8;
    }
}
} // namespace

void replayFile(const std::string& input_path, std::ostream& output, std::ostream* trade_output) {
    const auto events = parse(input_path); // Validate syntax before executing any event.
    OrderBook book;
    MatchingEngine engine(book);
    std::uint64_t checksum = 14695981039346656037ULL;
    std::uint64_t volume = 0;
    std::size_t trades = 0, rejected = 0, failed = 0;
    if (trade_output) *trade_output << "resting_id,incoming_id,aggressor,price,quantity\n";
    for (const auto& e : events) {
        if (e.action == "ADD") {
            const auto report = engine.process(Order{e.id, e.side, e.type, e.price, e.quantity, e.tif});
            output << "ADD " << e.id << ' ' << statusName(report.status)
                   << " executed=" << report.executed_quantity << " resting=" << report.resting_quantity
                   << " cancelled=" << report.cancelled_quantity;
            if (!report.accepted()) { ++rejected; output << " reason=" << report.reject_reason; }
            output << '\n';
            for (const auto& t : report.trades) {
                ++trades;
                const auto qty = static_cast<std::uint64_t>(t.quantity);
                if (qty > std::numeric_limits<std::uint64_t>::max() - volume)
                    throw std::overflow_error("replay volume overflow");
                volume += qty;
                hashValue(checksum, t.resting_order_id); hashValue(checksum, t.incoming_order_id);
                hashValue(checksum, static_cast<std::uint64_t>(t.aggressor_side));
                hashValue(checksum, static_cast<std::uint64_t>(t.price)); hashValue(checksum, qty);
                output << "TRADE " << t.resting_order_id << ' ' << t.incoming_order_id
                       << " price=" << t.price << " quantity=" << t.quantity << '\n';
                if (trade_output) *trade_output << t.resting_order_id << ',' << t.incoming_order_id << ','
                    << (t.aggressor_side == Side::Buy ? "BUY" : "SELL") << ',' << t.price << ',' << t.quantity << '\n';
            }
        } else {
            bool success = false;
            try {
                success = e.action == "CANCEL" ? engine.cancel(e.id) : engine.reduce(e.id, e.quantity);
                output << e.action << ' ' << e.id << (success ? " OK" : " NOT_FOUND") << '\n';
            } catch (const std::invalid_argument& error) {
                output << e.action << ' ' << e.id << " INVALID reason=" << error.what() << '\n';
            }
            if (!success) ++failed;
        }
    }
    std::string reason;
    if (!book.checkInvariants(&reason)) throw std::logic_error("book invariant: " + reason);
    // Checksum covers ordered executions and the complete final aggregated depth.
    for (Side side : {Side::Buy, Side::Sell}) {
        hashValue(checksum, static_cast<std::uint64_t>(side));
        const auto depth = side == Side::Buy ? book.bidDepth(book.orderCount()) : book.askDepth(book.orderCount());
        for (const auto& level : depth) {
            output << (side == Side::Buy ? "BID " : "ASK ") << level.price
                   << " quantity=" << level.total_qty << " orders=" << level.order_count << '\n';
            hashValue(checksum, static_cast<std::uint64_t>(level.price));
            hashValue(checksum, static_cast<std::uint64_t>(level.total_qty));
            hashValue(checksum, static_cast<std::uint64_t>(level.order_count));
        }
    }
    if (book.hasBids() && book.hasAsks()) {
        const auto bid = book.bestBidPrice(), ask = book.bestAskPrice();
        output << "QUOTE spread_ticks=" << ask - bid << " midpoint_ticks=" << std::fixed << std::setprecision(1)
               << (static_cast<long double>(bid) + static_cast<long double>(ask)) / 2.0L << '\n';
    } else output << "QUOTE spread_ticks=NA midpoint_ticks=NA\n";
    long double bids = 0, asks = 0;
    for (const auto& level : book.bidDepth(5)) bids += static_cast<long double>(level.total_qty);
    for (const auto& level : book.askDepth(5)) asks += static_cast<long double>(level.total_qty);
    output << "DEPTH imbalance_top5=" << std::fixed << std::setprecision(4)
           << (bids + asks == 0 ? 0 : (bids - asks) / (bids + asks)) << '\n';
    output << "SUMMARY events=" << events.size() << " trades=" << trades << " volume=" << volume
           << " rejected=" << rejected << " failed=" << failed << " resting_orders=" << book.orderCount()
           << " checksum=" << std::hex << checksum << std::dec << '\n';
    if (!output || (trade_output && !*trade_output)) throw std::runtime_error("failed writing replay output");
}
} // namespace marketsim
