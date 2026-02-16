#include "intraday/types.h"
#include "intraday/market_data.h"
#include "intraday/backtester.h"

#include <iostream>
#include <cmath>
#include <random>
#include <vector>

using namespace intraday;

// Generate synthetic intraday bars (1-min) for testing
std::vector<Bar> generate_synthetic_bars(const std::string& symbol,
                                          int num_bars,
                                          double start_price,
                                          unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> returns(0.0, 0.001);  // 0.1% vol per bar
    std::uniform_int_distribution<int> vol_dist(100, 5000);

    std::vector<Bar> bars;
    bars.reserve(static_cast<size_t>(num_bars));

    double price = start_price;
    auto base_time = std::chrono::system_clock::now() -
                     std::chrono::seconds(num_bars * 60);

    // Add a mean-reverting component + trend + noise
    double mean_level = start_price;
    double trend = 0.00001; // slight upward drift

    for (int i = 0; i < num_bars; ++i) {
        double ret = returns(rng);
        // Mean reversion pull
        double mr_pull = (mean_level - price) / mean_level * 0.01;
        price *= (1.0 + ret + mr_pull + trend);

        double vol_factor = 1.0 + std::abs(returns(rng)) * 5.0;
        double high = price * (1.0 + std::abs(returns(rng)) * vol_factor);
        double low = price * (1.0 - std::abs(returns(rng)) * vol_factor);
        double open = price * (1.0 + returns(rng) * 0.3);

        Bar bar;
        bar.symbol = symbol;
        bar.timestamp = base_time + std::chrono::seconds(i * 60);
        bar.open = open;
        bar.high = std::max({open, high, price});
        bar.low = std::min({open, low, price});
        bar.close = price;
        bar.volume = vol_dist(rng);
        bar.vwap = (bar.high + bar.low + bar.close) / 3.0;

        bars.push_back(bar);

        // Slowly shift the mean to simulate trending regimes
        if (i % 100 == 0) {
            mean_level *= (1.0 + returns(rng) * 10.0);
        }
    }

    return bars;
}

int main(int argc, char* argv[]) {
    std::cout << "=== Intraday Quant Strategy Engine ===\n\n";

    // Configuration
    StrategyConfig cfg;
    cfg.symbol           = "AAPL";
    cfg.capital           = 100000.0;
    cfg.bar_period_sec    = 60;
    cfg.vwap_threshold    = 0.002;
    cfg.momentum_period   = 20;
    cfg.mean_rev_period   = 50;
    cfg.mean_rev_z_entry  = 2.0;
    cfg.mean_rev_z_exit   = 0.5;
    cfg.max_position_pct  = 0.10;
    cfg.max_loss_per_trade= 0.01;
    cfg.daily_loss_limit  = 0.03;
    cfg.max_open_orders   = 5;
    cfg.slippage_bps      = 5.0;
    cfg.commission_bps    = 2.0;

    // Load data: CSV or synthetic
    std::vector<Bar> bars;
    if (argc > 1) {
        std::string csv_path = argv[1];
        std::cout << "Loading bars from: " << csv_path << "\n";
        try {
            bars = load_bars_csv(csv_path, cfg.symbol);
            std::cout << "Loaded " << bars.size() << " bars\n";
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << "\n";
            return 1;
        }
    } else {
        int num_bars = 2000; // ~5 trading days of 1-min bars
        std::cout << "Generating " << num_bars << " synthetic 1-min bars for "
                  << cfg.symbol << "\n";
        bars = generate_synthetic_bars(cfg.symbol, num_bars, 150.0, 42);
    }

    std::cout << "Running backtest...\n";

    // Run backtest
    Backtester bt(cfg);
    auto result = bt.run(bars);

    // Print results
    Backtester::print_report(result);

    // Export equity curve
    std::string equity_path = "equity_curve.csv";
    Backtester::export_equity_csv(result, equity_path);
    std::cout << "Equity curve exported to: " << equity_path << "\n";

    // Print sample trades
    if (!result.trades.empty()) {
        std::cout << "\n--- Sample Trades (first 10) ---\n";
        int count = 0;
        for (const auto& tr : result.trades) {
            if (count++ >= 10) break;
            std::cout << (tr.side == Side::Buy ? "LONG " : "SHORT")
                      << " | Entry: " << tr.entry_price
                      << " | Exit: " << tr.exit_price
                      << " | Qty: " << tr.quantity
                      << " | PnL: $" << tr.pnl
                      << " | Signal: " << tr.signal_source
                      << "\n";
        }
    }

    return 0;
}
