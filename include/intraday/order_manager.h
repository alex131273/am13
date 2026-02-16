#pragma once

#include "types.h"
#include <vector>
#include <unordered_map>
#include <optional>

namespace intraday {

class OrderManager {
public:
    OrderManager();

    // Submit a new order; returns order id
    OrderId submit(const std::string& symbol, Side side, OrderType type,
                   Price price, Volume quantity);

    // Cancel an order
    bool cancel(OrderId id);

    // Simulate fill (used in backtesting)
    Fill simulate_fill(OrderId id, Price fill_price, Volume fill_quantity);

    // Get order by id
    std::optional<Order> get_order(OrderId id) const;

    // All open orders
    std::vector<Order> open_orders() const;

    // All fills
    const std::vector<Fill>& fills() const { return fills_; }

    // Position tracking
    const Position& position(const std::string& symbol) const;
    std::unordered_map<std::string, Position>& positions() { return positions_; }
    const std::unordered_map<std::string, Position>& positions() const { return positions_; }

    // Update unrealized P&L for current market prices
    void mark_to_market(const std::string& symbol, Price current_price);

    // Total realized P&L
    double total_realized_pnl() const;

private:
    OrderId next_id_ = 1;
    std::unordered_map<OrderId, Order>       orders_;
    std::vector<Fill>                         fills_;
    std::unordered_map<std::string, Position> positions_;

    void update_position(const std::string& symbol, Side side,
                         Price price, Volume quantity);
};

} // namespace intraday
