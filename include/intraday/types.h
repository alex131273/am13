#pragma once

#include <cstdint>
#include <string>
#include <chrono>

namespace intraday {

using Timestamp = std::chrono::system_clock::time_point;
using Price = double;
using Volume = int64_t;
using OrderId = uint64_t;

enum class Side { Buy, Sell };

enum class OrderType { Market, Limit, StopLoss };

enum class OrderStatus { Pending, Filled, PartiallyFilled, Cancelled, Rejected };

enum class SignalType { Long, Short, Flat };

struct Tick {
    std::string symbol;
    Timestamp   timestamp;
    Price       bid;
    Price       ask;
    Price       last;
    Volume      volume;
    Volume      cumulative_volume;
};

struct Bar {
    std::string symbol;
    Timestamp   timestamp;
    Price       open;
    Price       high;
    Price       low;
    Price       close;
    Volume      volume;
    double      vwap;
};

struct Order {
    OrderId     id;
    std::string symbol;
    Side        side;
    OrderType   type;
    Price       price;
    Volume      quantity;
    Volume      filled_quantity;
    OrderStatus status;
    Timestamp   created_at;
    Timestamp   updated_at;
};

struct Fill {
    OrderId   order_id;
    Price     fill_price;
    Volume    fill_quantity;
    Timestamp timestamp;
};

struct Position {
    std::string symbol;
    Volume      quantity;       // positive = long, negative = short
    Price       avg_entry_price;
    Price       unrealized_pnl;
    Price       realized_pnl;
};

struct Signal {
    std::string symbol;
    SignalType  type;
    double      strength;      // [-1.0, 1.0]
    Price       target_price;
    Price       stop_loss;
    Timestamp   timestamp;
};

struct StrategyConfig {
    // General
    std::string symbol;
    double      capital           = 100000.0;
    int         bar_period_sec    = 60;       // 1-minute bars

    // Signal thresholds
    double      vwap_threshold    = 0.002;    // 0.2% deviation from VWAP
    double      momentum_period   = 20;       // bars for momentum calc
    double      mean_rev_period   = 50;       // bars for mean reversion
    double      mean_rev_z_entry  = 2.0;      // z-score entry threshold
    double      mean_rev_z_exit   = 0.5;      // z-score exit threshold

    // Risk
    double      max_position_pct  = 0.10;     // max 10% of capital per position
    double      max_loss_per_trade= 0.01;     // max 1% loss per trade
    double      daily_loss_limit  = 0.03;     // max 3% daily loss
    int         max_open_orders   = 5;

    // Execution
    double      slippage_bps      = 5.0;      // 5 bps slippage
    double      commission_bps    = 2.0;      // 2 bps commission
};

} // namespace intraday
