#pragma once

#include "types.h"
#include "market_data.h"
#include "signal_generator.h"
#include "order_manager.h"
#include "risk_manager.h"
#include <memory>
#include <vector>

namespace intraday {

// The main strategy engine that ties everything together
class StrategyEngine {
public:
    explicit StrategyEngine(const StrategyConfig& cfg);

    // Process a new bar
    void on_bar(const Bar& bar);

    // Process a tick (delegates to market data -> bar aggregation)
    void on_tick(const Tick& tick);

    // Getters
    const OrderManager& order_manager() const { return om_; }
    const RiskManager&  risk_manager() const { return rm_; }
    const MarketData&   market_data() const { return md_; }
    const StrategyConfig& config() const { return cfg_; }

    // Trade log
    struct TradeRecord {
        std::string symbol;
        Side        side;
        Price       entry_price;
        Price       exit_price;
        Volume      quantity;
        double      pnl;
        Timestamp   entry_time;
        Timestamp   exit_time;
        std::string signal_source;
    };
    const std::vector<TradeRecord>& trades() const { return trades_; }

private:
    void evaluate_signals(const Bar& bar);
    void manage_exits(const Bar& bar);
    void execute_entry(const Signal& sig, const Bar& bar);

    StrategyConfig                          cfg_;
    MarketData                              md_;
    std::unique_ptr<ISignalGenerator>       signal_gen_;
    OrderManager                            om_;
    RiskManager                             rm_;
    std::vector<TradeRecord>                trades_;
    std::unordered_map<OrderId, std::string> order_signal_source_;
};

} // namespace intraday
