#pragma once

#include "types.h"
#include "market_data.h"
#include <deque>
#include <vector>

namespace intraday {

// Interface for signal generators
class ISignalGenerator {
public:
    virtual ~ISignalGenerator() = default;
    virtual Signal generate(const MarketData& md) = 0;
    virtual std::string name() const = 0;
};

// VWAP reversion: trade deviations from session VWAP
class VwapSignal : public ISignalGenerator {
public:
    explicit VwapSignal(const StrategyConfig& cfg);
    Signal generate(const MarketData& md) override;
    std::string name() const override { return "VWAP"; }

private:
    double threshold_;
    std::string symbol_;
};

// Momentum: follow the trend based on rate of change
class MomentumSignal : public ISignalGenerator {
public:
    explicit MomentumSignal(const StrategyConfig& cfg);
    Signal generate(const MarketData& md) override;
    std::string name() const override { return "Momentum"; }

private:
    int    period_;
    std::string symbol_;
};

// Mean Reversion: trade z-score deviations from moving average
class MeanReversionSignal : public ISignalGenerator {
public:
    explicit MeanReversionSignal(const StrategyConfig& cfg);
    Signal generate(const MarketData& md) override;
    std::string name() const override { return "MeanReversion"; }

private:
    int    period_;
    double z_entry_;
    double z_exit_;
    std::string symbol_;
};

// Composite signal: weighted combination of multiple generators
class CompositeSignal : public ISignalGenerator {
public:
    void add(std::unique_ptr<ISignalGenerator> gen, double weight);
    Signal generate(const MarketData& md) override;
    std::string name() const override { return "Composite"; }

private:
    struct WeightedGenerator {
        std::unique_ptr<ISignalGenerator> generator;
        double weight;
    };
    std::vector<WeightedGenerator> generators_;
    std::string symbol_;
};

} // namespace intraday
