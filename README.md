# Limit Order Book Simulator

A C++ simulator for a price-time-priority limit order book and matching engine, similar in spirit to the matching core of an exchange.

## Features
- Order book with separate bid/ask sides, price levels aggregated for depth queries — each side is a map of prices and corresponding bids/asks (bids sorted descending, asks ascending), giving sorted price levels with FIFO order within each level
- Price-time priority matching: at each price level, orders fill FIFO by arrival time
- Limit and market orders, with partial fills and resting of unfilled limit remainders
- Order cancellation and quantity reduction by order ID — a hashmap index gives O(1) lookup of an order's side/price without scanning the entire book
- Trade generation — each match produces a Trade record (resting/incoming order IDs, price, quantity)