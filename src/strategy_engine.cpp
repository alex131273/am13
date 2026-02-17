#include "intraday/strategy_engine.h"
#include <iostream>
#include <cmath>
#include <algorithm>

namespace intraday {

StrategyEngine::StrategyEngine(const StrategyConfig& cfg)
    : cfg_(cfg),
      md_(cfg.bar_period_sec),
      om_(),
      rm_(cfg) {
    // Build composite signal from all three generators
    auto composite = std::make_unique<CompositeSignal>();
    composite->add(std::make_unique<VwapSignal>(cfg), 0.4);
    composite->add(std::make_unique<MomentumSignal>(cfg), 0.3);
    composite->add(std::make_unique<MeanReversionSignal>(cfg), 0.3);
    signal_gen_ = std::move(composite);

    // Wire bar callback
    md_.set_bar_callback([this](const Bar& bar) {
        on_bar(bar);
    });
}

void StrategyEngine::on_tick(const Tick& tick) {
    md_.on_tick(tick);
}

void StrategyEngine::on_bar(const Bar& bar) {
    // 0. Feed bar into market data for signal generation
    md_.push_bar(bar);

    // 1. Mark existing positions to market
    om_.mark_to_market(cfg_.symbol, bar.close);

    // 2. Check daily limits
    if (rm_.daily_limit_breached(om_)) {
        // Close all positions and stop trading
        manage_exits(bar);
        return;
    }

    // 3. Manage stop-loss and take-profit exits
    manage_exits(bar);

    // 4. Evaluate signals for new entries
    evaluate_signals(bar);
}

void StrategyEngine::evaluate_signals(const Bar& bar) {
    Signal sig = signal_gen_->generate(md_);

    if (sig.type == SignalType::Flat) return;

    const auto& pos = om_.position(cfg_.symbol);

    // Don't enter if already in same direction
    if (pos.quantity > 0 && sig.type == SignalType::Long) return;
    if (pos.quantity < 0 && sig.type == SignalType::Short) return;

    // Close opposite position first if exists
    if (pos.quantity != 0) {
        Side close_side = (pos.quantity > 0) ? Side::Sell : Side::Buy;
        Volume close_qty = std::abs(pos.quantity);
        OrderId close_id = om_.submit(cfg_.symbol, close_side, OrderType::Market,
                                       bar.close, close_qty);

        // Apply slippage
        double slippage = bar.close * cfg_.slippage_bps / 10000.0;
        Price fill_price = (close_side == Side::Sell) ?
                           bar.close - slippage : bar.close + slippage;
        auto fill = om_.simulate_fill(close_id, fill_price, close_qty);
        rm_.on_fill(fill, close_side);

        // Record trade
        TradeRecord tr;
        tr.symbol = cfg_.symbol;
        tr.side = (pos.quantity > 0) ? Side::Buy : Side::Sell; // original entry side
        tr.entry_price = pos.avg_entry_price;
        tr.exit_price = fill_price;
        tr.quantity = close_qty;
        tr.pnl = (pos.quantity > 0) ?
                 (fill_price - pos.avg_entry_price) * static_cast<double>(close_qty) :
                 (pos.avg_entry_price - fill_price) * static_cast<double>(close_qty);
        // Apply commission
        tr.pnl -= (tr.entry_price + tr.exit_price) * static_cast<double>(close_qty) *
                  cfg_.commission_bps / 10000.0;
        tr.exit_time = bar.timestamp;
        if (auto it = order_signal_source_.find(close_id); it != order_signal_source_.end()) {
            tr.signal_source = it->second;
        }
        trades_.push_back(tr);
    }

    // Execute new entry
    execute_entry(sig, bar);
}

void StrategyEngine::execute_entry(const Signal& sig, const Bar& bar) {
    Side side = (sig.type == SignalType::Long) ? Side::Buy : Side::Sell;

    // Compute position size (ATR-based if enough data)
    Volume quantity;
    auto bars = md_.last_n_bars(14);
    if (bars.size() >= 2) {
        double atr = 0.0;
        for (size_t i = 1; i < bars.size(); ++i) {
            double tr = std::max({
                bars[i].high - bars[i].low,
                std::abs(bars[i].high - bars[i - 1].close),
                std::abs(bars[i].low - bars[i - 1].close)
            });
            atr += tr;
        }
        atr /= static_cast<double>(bars.size() - 1);
        quantity = rm_.volatility_adjusted_size(bar.close, atr);
    } else {
        quantity = rm_.max_quantity(bar.close);
    }

    // Scale by signal strength
    quantity = static_cast<Volume>(static_cast<double>(quantity) * sig.strength);
    if (quantity <= 0) return;

    // Risk check
    if (!rm_.check_order(om_, cfg_.symbol, side, quantity, bar.close)) return;

    // Submit and fill
    OrderId id = om_.submit(cfg_.symbol, side, OrderType::Market, bar.close, quantity);
    order_signal_source_[id] = signal_gen_->name();

    double slippage = bar.close * cfg_.slippage_bps / 10000.0;
    Price fill_price = (side == Side::Buy) ?
                       bar.close + slippage : bar.close - slippage;
    auto fill = om_.simulate_fill(id, fill_price, quantity);
    rm_.on_fill(fill, side);
}

void StrategyEngine::manage_exits(const Bar& bar) {
    const auto& pos = om_.position(cfg_.symbol);
    if (pos.quantity == 0) return;

    bool should_exit = false;
    std::string exit_reason;

    // Stop-loss check
    double loss_pct = pos.unrealized_pnl / cfg_.capital;
    if (loss_pct < -cfg_.max_loss_per_trade) {
        should_exit = true;
        exit_reason = "StopLoss";
    }

    // Take-profit: close if P&L exceeds 2x risk target
    double profit_pct = pos.unrealized_pnl / cfg_.capital;
    if (profit_pct > cfg_.max_loss_per_trade * 2.0) {
        should_exit = true;
        exit_reason = "TakeProfit";
    }

    // Daily limit -> close everything
    if (rm_.daily_limit_breached(om_)) {
        should_exit = true;
        exit_reason = "DailyLimit";
    }

    if (!should_exit) return;

    Side close_side = (pos.quantity > 0) ? Side::Sell : Side::Buy;
    Volume close_qty = std::abs(pos.quantity);

    OrderId id = om_.submit(cfg_.symbol, close_side, OrderType::Market,
                             bar.close, close_qty);

    double slippage = bar.close * cfg_.slippage_bps / 10000.0;
    Price fill_price = (close_side == Side::Sell) ?
                       bar.close - slippage : bar.close + slippage;
    auto fill = om_.simulate_fill(id, fill_price, close_qty);
    rm_.on_fill(fill, close_side);

    TradeRecord tr;
    tr.symbol = cfg_.symbol;
    tr.side = (pos.quantity > 0) ? Side::Buy : Side::Sell;
    tr.entry_price = pos.avg_entry_price;
    tr.exit_price = fill_price;
    tr.quantity = close_qty;
    tr.pnl = (pos.quantity > 0) ?
             (fill_price - pos.avg_entry_price) * static_cast<double>(close_qty) :
             (pos.avg_entry_price - fill_price) * static_cast<double>(close_qty);
    tr.pnl -= (tr.entry_price + tr.exit_price) * static_cast<double>(close_qty) *
              cfg_.commission_bps / 10000.0;
    tr.exit_time = bar.timestamp;
    tr.signal_source = exit_reason;
    trades_.push_back(tr);
}

} // namespace intraday
