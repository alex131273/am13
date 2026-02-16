#pragma once

#include "types.h"
#include <vector>
#include <deque>
#include <functional>
#include <optional>

namespace intraday {

// Aggregates ticks into bars and maintains a rolling window of market data
class MarketData {
public:
    explicit MarketData(int bar_period_sec, size_t max_bars = 500);

    void on_tick(const Tick& tick);

    // Current incomplete bar
    std::optional<Bar> current_bar() const;

    // Completed bars (oldest first)
    const std::deque<Bar>& bars() const { return bars_; }

    // Last N bars
    std::vector<Bar> last_n_bars(size_t n) const;

    // Recent ticks within current bar
    const std::deque<Tick>& recent_ticks() const { return recent_ticks_; }

    // VWAP for current session
    double session_vwap() const;

    // Register callback for completed bar
    using BarCallback = std::function<void(const Bar&)>;
    void set_bar_callback(BarCallback cb) { bar_callback_ = std::move(cb); }

    // Push a completed bar directly (for backtesting)
    void push_bar(const Bar& bar);

    // Compute typical price of a bar
    static double typical_price(const Bar& bar);

private:
    void finalize_bar();
    Timestamp bar_start(Timestamp ts) const;

    int         bar_period_sec_;
    size_t      max_bars_;

    std::deque<Bar>   bars_;
    std::deque<Tick>  recent_ticks_;
    std::optional<Bar> current_bar_;

    // Session VWAP tracking
    double  cum_pv_    = 0.0;   // cumulative price * volume
    Volume  cum_vol_   = 0;

    BarCallback bar_callback_;
};

// Loads bars from CSV file: timestamp,open,high,low,close,volume
std::vector<Bar> load_bars_csv(const std::string& path, const std::string& symbol);

} // namespace intraday
