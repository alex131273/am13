#include "intraday/signal_generator.h"
#include <cmath>
#include <numeric>
#include <algorithm>

namespace intraday {

// ─────────────────────────── VWAP Signal ───────────────────────────

VwapSignal::VwapSignal(const StrategyConfig& cfg)
    : threshold_(cfg.vwap_threshold), symbol_(cfg.symbol) {}

Signal VwapSignal::generate(const MarketData& md) {
    Signal sig{symbol_, SignalType::Flat, 0.0, 0.0, 0.0, {}};

    double vwap = md.session_vwap();
    if (vwap <= 0.0 || md.bars().empty()) return sig;

    const auto& last_bar = md.bars().back();
    double price = last_bar.close;
    double deviation = (price - vwap) / vwap;

    sig.timestamp = last_bar.timestamp;

    if (deviation < -threshold_) {
        // Price below VWAP -> buy signal (expect reversion up)
        sig.type = SignalType::Long;
        sig.strength = std::clamp(-deviation / (threshold_ * 3.0), 0.0, 1.0);
        sig.target_price = vwap;
        sig.stop_loss = price * (1.0 - threshold_ * 2.0);
    } else if (deviation > threshold_) {
        // Price above VWAP -> sell signal (expect reversion down)
        sig.type = SignalType::Short;
        sig.strength = std::clamp(deviation / (threshold_ * 3.0), 0.0, 1.0);
        sig.target_price = vwap;
        sig.stop_loss = price * (1.0 + threshold_ * 2.0);
    }

    return sig;
}

// ─────────────────────────── Momentum Signal ───────────────────────

MomentumSignal::MomentumSignal(const StrategyConfig& cfg)
    : period_(static_cast<int>(cfg.momentum_period)), symbol_(cfg.symbol) {}

Signal MomentumSignal::generate(const MarketData& md) {
    Signal sig{symbol_, SignalType::Flat, 0.0, 0.0, 0.0, {}};

    auto bars = md.last_n_bars(static_cast<size_t>(period_));
    if (static_cast<int>(bars.size()) < period_) return sig;

    // Rate of change
    double price_now = bars.back().close;
    double price_prev = bars.front().close;
    double roc = (price_now - price_prev) / price_prev;

    // Average True Range for stop-loss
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

    sig.timestamp = bars.back().timestamp;

    double threshold = 0.005; // 0.5% minimum move

    if (roc > threshold) {
        sig.type = SignalType::Long;
        sig.strength = std::clamp(roc / 0.03, 0.0, 1.0); // normalize to 3%
        sig.target_price = price_now + atr * 2.0;
        sig.stop_loss = price_now - atr * 1.5;
    } else if (roc < -threshold) {
        sig.type = SignalType::Short;
        sig.strength = std::clamp(-roc / 0.03, 0.0, 1.0);
        sig.target_price = price_now - atr * 2.0;
        sig.stop_loss = price_now + atr * 1.5;
    }

    return sig;
}

// ─────────────────────── Mean Reversion Signal ─────────────────────

MeanReversionSignal::MeanReversionSignal(const StrategyConfig& cfg)
    : period_(static_cast<int>(cfg.mean_rev_period)),
      z_entry_(cfg.mean_rev_z_entry),
      z_exit_(cfg.mean_rev_z_exit),
      symbol_(cfg.symbol) {}

Signal MeanReversionSignal::generate(const MarketData& md) {
    Signal sig{symbol_, SignalType::Flat, 0.0, 0.0, 0.0, {}};

    auto bars = md.last_n_bars(static_cast<size_t>(period_));
    if (static_cast<int>(bars.size()) < period_) return sig;

    // Compute mean and std of close prices
    double sum = 0.0;
    for (const auto& b : bars) sum += b.close;
    double mean = sum / static_cast<double>(bars.size());

    double sq_sum = 0.0;
    for (const auto& b : bars) {
        double d = b.close - mean;
        sq_sum += d * d;
    }
    double stddev = std::sqrt(sq_sum / static_cast<double>(bars.size()));

    if (stddev < 1e-10) return sig;

    double price = bars.back().close;
    double z_score = (price - mean) / stddev;

    sig.timestamp = bars.back().timestamp;

    if (z_score < -z_entry_) {
        // Price significantly below mean -> long (expect reversion)
        sig.type = SignalType::Long;
        sig.strength = std::clamp((-z_score - z_entry_) / z_entry_, 0.0, 1.0);
        sig.target_price = mean;
        sig.stop_loss = price - stddev * 0.5;
    } else if (z_score > z_entry_) {
        // Price significantly above mean -> short (expect reversion)
        sig.type = SignalType::Short;
        sig.strength = std::clamp((z_score - z_entry_) / z_entry_, 0.0, 1.0);
        sig.target_price = mean;
        sig.stop_loss = price + stddev * 0.5;
    }
    // Flat signal if within z_exit_ (used for exit logic in strategy engine)

    return sig;
}

// ─────────────────────── Composite Signal ──────────────────────────

void CompositeSignal::add(std::unique_ptr<ISignalGenerator> gen, double weight) {
    if (!symbol_.empty()) {
        // already set
    }
    generators_.push_back({std::move(gen), weight});
}

Signal CompositeSignal::generate(const MarketData& md) {
    Signal result{symbol_, SignalType::Flat, 0.0, 0.0, 0.0, {}};
    if (generators_.empty()) return result;

    double total_weight = 0.0;
    double weighted_strength = 0.0;
    double best_target = 0.0;
    double best_sl = 0.0;
    int long_votes = 0;
    int short_votes = 0;

    for (auto& [gen, w] : generators_) {
        Signal s = gen->generate(md);
        if (s.type == SignalType::Long) {
            long_votes++;
            weighted_strength += s.strength * w;
        } else if (s.type == SignalType::Short) {
            short_votes++;
            weighted_strength -= s.strength * w;
        }
        total_weight += w;

        if (s.type != SignalType::Flat) {
            if (best_target == 0.0) {
                best_target = s.target_price;
                best_sl = s.stop_loss;
            }
        }
    }

    if (total_weight == 0.0) return result;
    weighted_strength /= total_weight;

    if (!md.bars().empty()) {
        result.timestamp = md.bars().back().timestamp;
        result.symbol = md.bars().back().symbol;
    }

    // Require majority agreement
    if (long_votes > short_votes && weighted_strength > 0.1) {
        result.type = SignalType::Long;
        result.strength = std::clamp(weighted_strength, 0.0, 1.0);
        result.target_price = best_target;
        result.stop_loss = best_sl;
    } else if (short_votes > long_votes && weighted_strength < -0.1) {
        result.type = SignalType::Short;
        result.strength = std::clamp(-weighted_strength, 0.0, 1.0);
        result.target_price = best_target;
        result.stop_loss = best_sl;
    }

    return result;
}

} // namespace intraday
