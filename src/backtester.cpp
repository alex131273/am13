#include "intraday/backtester.h"
#include <iostream>
#include <fstream>
#include <iomanip>
#include <cmath>
#include <numeric>
#include <algorithm>

namespace intraday {

Backtester::Backtester(const StrategyConfig& cfg)
    : cfg_(cfg) {}

BacktestResult Backtester::run(const std::vector<Bar>& bars) {
    StrategyEngine engine(cfg_);

    std::vector<double> equity;
    equity.reserve(bars.size());
    equity.push_back(cfg_.capital);

    for (const auto& bar : bars) {
        engine.on_bar(bar);

        // Compute equity = capital + realized + unrealized
        double current_equity = cfg_.capital + engine.order_manager().total_realized_pnl();
        for (const auto& [sym, pos] : engine.order_manager().positions()) {
            current_equity += pos.unrealized_pnl;
        }
        equity.push_back(current_equity);
    }

    // Compile results
    BacktestResult result{};
    result.trades = engine.trades();
    result.equity_curve = equity;
    result.total_trades = static_cast<int>(result.trades.size());

    double total_pnl = 0.0;
    double total_win = 0.0;
    double total_loss = 0.0;
    int wins = 0, losses = 0;
    int consecutive_losses = 0;
    int max_consecutive = 0;

    for (const auto& tr : result.trades) {
        total_pnl += tr.pnl;
        if (tr.pnl > 0) {
            wins++;
            total_win += tr.pnl;
            consecutive_losses = 0;
        } else {
            losses++;
            total_loss += std::abs(tr.pnl);
            consecutive_losses++;
            max_consecutive = std::max(max_consecutive, consecutive_losses);
        }
    }

    result.total_pnl = total_pnl;
    result.winning_trades = wins;
    result.losing_trades = losses;
    result.win_rate = (result.total_trades > 0) ?
                      static_cast<double>(wins) / result.total_trades : 0.0;
    result.avg_win = (wins > 0) ? total_win / wins : 0.0;
    result.avg_loss = (losses > 0) ? total_loss / losses : 0.0;
    result.profit_factor = (total_loss > 0) ? total_win / total_loss : 0.0;
    result.max_consecutive_loss = max_consecutive;
    result.sharpe_ratio = compute_sharpe(equity, 252 * 390); // 1-min bars
    result.max_drawdown = compute_max_drawdown(equity);

    return result;
}

double Backtester::compute_sharpe(const std::vector<double>& equity, int periods_per_year) {
    if (equity.size() < 2) return 0.0;

    std::vector<double> returns;
    returns.reserve(equity.size() - 1);
    for (size_t i = 1; i < equity.size(); ++i) {
        if (equity[i - 1] > 0) {
            returns.push_back((equity[i] - equity[i - 1]) / equity[i - 1]);
        }
    }

    if (returns.empty()) return 0.0;

    double mean = std::accumulate(returns.begin(), returns.end(), 0.0) /
                  static_cast<double>(returns.size());
    double sq_sum = 0.0;
    for (double r : returns) {
        sq_sum += (r - mean) * (r - mean);
    }
    double stddev = std::sqrt(sq_sum / static_cast<double>(returns.size()));

    if (stddev < 1e-10) return 0.0;

    return (mean / stddev) * std::sqrt(static_cast<double>(periods_per_year));
}

double Backtester::compute_max_drawdown(const std::vector<double>& equity) {
    if (equity.empty()) return 0.0;

    double peak = equity[0];
    double max_dd = 0.0;

    for (double val : equity) {
        peak = std::max(peak, val);
        double dd = (peak - val) / peak;
        max_dd = std::max(max_dd, dd);
    }

    return max_dd;
}

void Backtester::print_report(const BacktestResult& result) {
    std::cout << "\n"
              << "=================================================\n"
              << "           BACKTEST REPORT\n"
              << "=================================================\n"
              << std::fixed << std::setprecision(2)
              << "Total P&L:            $" << result.total_pnl << "\n"
              << "Total Trades:         " << result.total_trades << "\n"
              << "Win Rate:             " << result.win_rate * 100.0 << "%\n"
              << "Winning Trades:       " << result.winning_trades << "\n"
              << "Losing Trades:        " << result.losing_trades << "\n"
              << "Avg Win:              $" << result.avg_win << "\n"
              << "Avg Loss:             $" << result.avg_loss << "\n"
              << "Profit Factor:        " << result.profit_factor << "\n"
              << "Sharpe Ratio:         " << result.sharpe_ratio << "\n"
              << "Max Drawdown:         " << result.max_drawdown * 100.0 << "%\n"
              << "Max Consec. Losses:   " << result.max_consecutive_loss << "\n"
              << "=================================================\n"
              << std::endl;
}

void Backtester::export_equity_csv(const BacktestResult& result,
                                    const std::string& path) {
    std::ofstream file(path);
    if (!file.is_open()) {
        std::cerr << "Cannot open file for writing: " << path << "\n";
        return;
    }

    file << "bar_index,equity\n";
    for (size_t i = 0; i < result.equity_curve.size(); ++i) {
        file << i << "," << std::fixed << std::setprecision(2)
             << result.equity_curve[i] << "\n";
    }
}

} // namespace intraday
