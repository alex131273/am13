#include "intraday/risk_manager.h"
#include <cmath>
#include <algorithm>

namespace intraday {

RiskManager::RiskManager(const StrategyConfig& cfg)
    : capital_(cfg.capital),
      max_position_pct_(cfg.max_position_pct),
      max_loss_per_trade_(cfg.max_loss_per_trade),
      daily_loss_limit_(cfg.daily_loss_limit),
      max_open_orders_(cfg.max_open_orders) {}

bool RiskManager::check_order(const OrderManager& om, const std::string& symbol,
                               Side side, Volume quantity, Price price) const {
    // 1. Check daily loss limit
    if (daily_limit_breached(om)) return false;

    // 2. Check max open orders
    if (static_cast<int>(om.open_orders().size()) >= max_open_orders_) return false;

    // 3. Check position size limit
    double order_value = price * static_cast<double>(quantity);
    double max_value = capital_ * max_position_pct_;
    if (order_value > max_value) return false;

    // 4. Check existing position + new order doesn't exceed limit
    const auto& pos = om.position(symbol);
    double existing_value = std::abs(static_cast<double>(pos.quantity)) * pos.avg_entry_price;
    if (existing_value + order_value > max_value) return false;

    // 5. Don't add to a losing position beyond threshold
    if (pos.quantity != 0) {
        double loss_pct = pos.unrealized_pnl / capital_;
        if (loss_pct < -max_loss_per_trade_ &&
            ((pos.quantity > 0 && side == Side::Buy) ||
             (pos.quantity < 0 && side == Side::Sell))) {
            return false;
        }
    }

    return true;
}

bool RiskManager::daily_limit_breached(const OrderManager& om) const {
    double total_pnl = om.total_realized_pnl() + daily_pnl_;
    // Also consider unrealized
    for (const auto& [sym, pos] : om.positions()) {
        total_pnl += pos.unrealized_pnl;
    }
    return total_pnl < -(capital_ * daily_loss_limit_);
}

Volume RiskManager::max_quantity(Price price) const {
    if (price <= 0.0) return 0;
    double max_value = capital_ * max_position_pct_;
    return static_cast<Volume>(max_value / price);
}

Price RiskManager::stop_loss_price(Price entry, Side side) const {
    double risk = capital_ * max_loss_per_trade_;
    if (side == Side::Buy) {
        return entry - risk / 100.0; // simplified; real calc depends on qty
    } else {
        return entry + risk / 100.0;
    }
}

Volume RiskManager::volatility_adjusted_size(Price price, double atr) const {
    if (price <= 0.0 || atr <= 0.0) return 0;
    // Risk per trade
    double risk_amount = capital_ * max_loss_per_trade_;
    // Size = risk / (ATR * multiplier)
    double stop_distance = atr * 1.5;
    Volume size = static_cast<Volume>(risk_amount / stop_distance);
    // Cap at max position size
    Volume max_size = max_quantity(price);
    return std::min(size, max_size);
}

void RiskManager::on_fill(const Fill& fill, Side /* side */) {
    // Track fill for daily P&L (simplified)
    (void)fill;
}

void RiskManager::reset_daily() {
    daily_pnl_ = 0.0;
}

} // namespace intraday
