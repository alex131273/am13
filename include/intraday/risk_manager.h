#pragma once

#include "types.h"
#include "order_manager.h"

namespace intraday {

class RiskManager {
public:
    explicit RiskManager(const StrategyConfig& cfg);

    // Check if a new order is allowed
    bool check_order(const OrderManager& om, const std::string& symbol,
                     Side side, Volume quantity, Price price) const;

    // Check if daily loss limit breached
    bool daily_limit_breached(const OrderManager& om) const;

    // Compute max quantity allowed for given price
    Volume max_quantity(Price price) const;

    // Compute stop-loss price for a given entry
    Price stop_loss_price(Price entry, Side side) const;

    // Get position size based on volatility (ATR-based)
    Volume volatility_adjusted_size(Price price, double atr) const;

    // Update daily P&L tracker
    void on_fill(const Fill& fill, Side side);

    // Reset for new trading day
    void reset_daily();

    double daily_pnl() const { return daily_pnl_; }

private:
    double capital_;
    double max_position_pct_;
    double max_loss_per_trade_;
    double daily_loss_limit_;
    int    max_open_orders_;
    double daily_pnl_ = 0.0;
};

} // namespace intraday
