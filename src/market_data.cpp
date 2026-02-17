#include "intraday/market_data.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cmath>

namespace intraday {

MarketData::MarketData(int bar_period_sec, size_t max_bars)
    : bar_period_sec_(bar_period_sec), max_bars_(max_bars) {}

Timestamp MarketData::bar_start(Timestamp ts) const {
    auto epoch = ts.time_since_epoch();
    auto secs = std::chrono::duration_cast<std::chrono::seconds>(epoch).count();
    auto aligned = (secs / bar_period_sec_) * bar_period_sec_;
    return Timestamp(std::chrono::seconds(aligned));
}

void MarketData::on_tick(const Tick& tick) {
    recent_ticks_.push_back(tick);
    if (recent_ticks_.size() > 10000) {
        recent_ticks_.pop_front();
    }

    // Update session VWAP
    cum_pv_ += tick.last * static_cast<double>(tick.volume);
    cum_vol_ += tick.volume;

    auto bar_ts = bar_start(tick.timestamp);

    if (!current_bar_.has_value()) {
        // Start new bar
        current_bar_ = Bar{
            tick.symbol, bar_ts,
            tick.last, tick.last, tick.last, tick.last,
            tick.volume, session_vwap()
        };
    } else if (bar_ts != current_bar_->timestamp) {
        // Bar completed; finalize and start new one
        finalize_bar();
        current_bar_ = Bar{
            tick.symbol, bar_ts,
            tick.last, tick.last, tick.last, tick.last,
            tick.volume, session_vwap()
        };
    } else {
        // Update current bar
        current_bar_->high = std::max(current_bar_->high, tick.last);
        current_bar_->low = std::min(current_bar_->low, tick.last);
        current_bar_->close = tick.last;
        current_bar_->volume += tick.volume;
        current_bar_->vwap = session_vwap();
    }
}

void MarketData::finalize_bar() {
    if (!current_bar_.has_value()) return;

    bars_.push_back(*current_bar_);
    if (bars_.size() > max_bars_) {
        bars_.pop_front();
    }

    if (bar_callback_) {
        bar_callback_(bars_.back());
    }
}

void MarketData::push_bar(const Bar& bar) {
    bars_.push_back(bar);
    if (bars_.size() > max_bars_) {
        bars_.pop_front();
    }
    // Update session VWAP tracking
    double tp = typical_price(bar);
    cum_pv_ += tp * static_cast<double>(bar.volume);
    cum_vol_ += bar.volume;
}

std::optional<Bar> MarketData::current_bar() const {
    return current_bar_;
}

std::vector<Bar> MarketData::last_n_bars(size_t n) const {
    size_t count = std::min(n, bars_.size());
    return std::vector<Bar>(bars_.end() - static_cast<ptrdiff_t>(count), bars_.end());
}

double MarketData::session_vwap() const {
    if (cum_vol_ == 0) return 0.0;
    return cum_pv_ / static_cast<double>(cum_vol_);
}

double MarketData::typical_price(const Bar& bar) {
    return (bar.high + bar.low + bar.close) / 3.0;
}

std::vector<Bar> load_bars_csv(const std::string& path, const std::string& symbol) {
    std::vector<Bar> bars;
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open file: " + path);
    }

    std::string line;
    // Skip header
    std::getline(file, line);

    while (std::getline(file, line)) {
        std::istringstream ss(line);
        std::string token;

        Bar bar;
        bar.symbol = symbol;

        // timestamp (epoch seconds)
        std::getline(ss, token, ',');
        bar.timestamp = Timestamp(std::chrono::seconds(std::stoll(token)));

        std::getline(ss, token, ',');
        bar.open = std::stod(token);

        std::getline(ss, token, ',');
        bar.high = std::stod(token);

        std::getline(ss, token, ',');
        bar.low = std::stod(token);

        std::getline(ss, token, ',');
        bar.close = std::stod(token);

        std::getline(ss, token, ',');
        bar.volume = std::stoll(token);

        bar.vwap = MarketData::typical_price(bar);

        bars.push_back(bar);
    }

    return bars;
}

} // namespace intraday
