#pragma once

#include "types.h"
#include "strategy_engine.h"
#include <vector>
#include <string>

namespace intraday {

struct BacktestResult {
    double total_pnl;
    double max_drawdown;
    double sharpe_ratio;
    double win_rate;
    int    total_trades;
    int    winning_trades;
    int    losing_trades;
    double avg_win;
    double avg_loss;
    double profit_factor;
    double max_consecutive_loss;
    std::vector<double> equity_curve;
    std::vector<StrategyEngine::TradeRecord> trades;
};

class Backtester {
public:
    explicit Backtester(const StrategyConfig& cfg);

    // Run backtest on historical bars
    BacktestResult run(const std::vector<Bar>& bars);

    // Print report to stdout
    static void print_report(const BacktestResult& result);

    // Export equity curve to CSV
    static void export_equity_csv(const BacktestResult& result,
                                  const std::string& path);

private:
    StrategyConfig cfg_;

    static double compute_sharpe(const std::vector<double>& equity, int periods_per_year);
    static double compute_max_drawdown(const std::vector<double>& equity);
};

} // namespace intraday
