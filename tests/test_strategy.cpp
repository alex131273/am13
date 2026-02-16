#include "intraday/types.h"
#include "intraday/market_data.h"
#include "intraday/signal_generator.h"
#include "intraday/order_manager.h"
#include "intraday/risk_manager.h"
#include "intraday/strategy_engine.h"
#include "intraday/backtester.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <random>
#include <vector>

using namespace intraday;

// Helpers
static constexpr double EPS = 1e-6;

bool approx_eq(double a, double b, double eps = EPS) {
    return std::abs(a - b) < eps;
}

Bar make_bar(const std::string& sym, double o, double h, double l, double c,
             Volume v, int sec_offset = 0) {
    Bar bar;
    bar.symbol = sym;
    bar.timestamp = std::chrono::system_clock::now() +
                    std::chrono::seconds(sec_offset);
    bar.open = o;
    bar.high = h;
    bar.low = l;
    bar.close = c;
    bar.volume = v;
    bar.vwap = (h + l + c) / 3.0;
    return bar;
}

// ──────────────────── Test: MarketData ────────────────────

void test_market_data() {
    std::cout << "test_market_data... ";

    MarketData md(60, 100);

    // Typical price calculation
    Bar bar = make_bar("TEST", 100, 110, 90, 105, 1000);
    assert(approx_eq(MarketData::typical_price(bar), (110.0 + 90.0 + 105.0) / 3.0));

    std::cout << "PASSED\n";
}

// ──────────────────── Test: OrderManager ────────────────────

void test_order_manager() {
    std::cout << "test_order_manager... ";

    OrderManager om;

    // Submit order
    OrderId id1 = om.submit("AAPL", Side::Buy, OrderType::Market, 150.0, 100);
    assert(id1 == 1);

    auto order = om.get_order(id1);
    assert(order.has_value());
    assert(order->status == OrderStatus::Pending);
    assert(order->quantity == 100);

    // Fill order
    {
        Fill fill = om.simulate_fill(id1, 150.5, 100);
        (void)fill; // used in assertions below
        assert(om.get_order(id1)->status == OrderStatus::Filled);
    }

    order = om.get_order(id1);
    assert(order->status == OrderStatus::Filled);

    // Position should be updated
    assert(om.position("AAPL").quantity == 100);
    assert(approx_eq(om.position("AAPL").avg_entry_price, 150.5));

    // Submit sell order to close
    OrderId id2 = om.submit("AAPL", Side::Sell, OrderType::Market, 155.0, 100);
    om.simulate_fill(id2, 155.0, 100);

    assert(om.position("AAPL").quantity == 0);
    assert(om.position("AAPL").realized_pnl > 0); // Should have profit

    // Cancel test
    OrderId id3 = om.submit("AAPL", Side::Buy, OrderType::Limit, 145.0, 50);
    assert(om.cancel(id3));
    order = om.get_order(id3);
    assert(order->status == OrderStatus::Cancelled);

    // Can't cancel already cancelled
    assert(!om.cancel(id3));

    std::cout << "PASSED\n";
}

// ──────────────────── Test: RiskManager ────────────────────

void test_risk_manager() {
    std::cout << "test_risk_manager... ";

    StrategyConfig cfg;
    cfg.capital = 100000.0;
    cfg.max_position_pct = 0.10;
    cfg.max_loss_per_trade = 0.01;
    cfg.daily_loss_limit = 0.03;
    cfg.max_open_orders = 5;

    RiskManager rm(cfg);
    OrderManager om;

    // Max quantity check
    assert(rm.max_quantity(100.0) == 100); // 100000 * 0.10 / 100 = 100

    // Order passes risk check
    assert(rm.check_order(om, "AAPL", Side::Buy, 50, 150.0));

    // Order exceeds position size limit
    assert(!rm.check_order(om, "AAPL", Side::Buy, 1000, 150.0));

    // Volatility-adjusted sizing
    assert(rm.volatility_adjusted_size(150.0, 2.0) > 0);
    assert(rm.volatility_adjusted_size(150.0, 2.0) <= rm.max_quantity(150.0));

    std::cout << "PASSED\n";
}

// ──────────────────── Test: Signal Generators ────────────────────

void test_signals() {
    std::cout << "test_signals... ";

    StrategyConfig cfg;
    cfg.symbol = "TEST";
    cfg.vwap_threshold = 0.002;
    cfg.momentum_period = 5;
    cfg.mean_rev_period = 10;
    cfg.mean_rev_z_entry = 2.0;
    cfg.mean_rev_z_exit = 0.5;

    // Need market data with enough bars
    MarketData md(60, 100);

    // Manually push bars (simulate by creating ticks)
    // For simplicity, we create bars with trending upward data
    for (int i = 0; i < 60; ++i) {
        Tick tick;
        tick.symbol = "TEST";
        tick.timestamp = std::chrono::system_clock::now() +
                         std::chrono::seconds(i * 60);
        tick.last = 100.0 + static_cast<double>(i) * 0.1;
        tick.bid = tick.last - 0.01;
        tick.ask = tick.last + 0.01;
        tick.volume = 100;
        tick.cumulative_volume = static_cast<Volume>(100 * (i + 1));
        md.on_tick(tick);
    }

    // Test VWAP signal
    VwapSignal vwap_gen(cfg);
    Signal vwap_sig = vwap_gen.generate(md);
    // Signal should be defined (may be Flat if near VWAP)
    assert(vwap_sig.symbol == "TEST");

    // Test Momentum signal
    MomentumSignal mom_gen(cfg);
    Signal mom_sig = mom_gen.generate(md);
    assert(mom_sig.symbol == "TEST");

    // Test Mean Reversion signal
    MeanReversionSignal mr_gen(cfg);
    Signal mr_sig = mr_gen.generate(md);
    assert(mr_sig.symbol == "TEST");

    // Test Composite signal
    CompositeSignal composite;
    composite.add(std::make_unique<VwapSignal>(cfg), 0.4);
    composite.add(std::make_unique<MomentumSignal>(cfg), 0.3);
    composite.add(std::make_unique<MeanReversionSignal>(cfg), 0.3);
    Signal comp_sig = composite.generate(md);
    // Composite signal should be valid
    assert(comp_sig.strength >= 0.0 && comp_sig.strength <= 1.0);

    std::cout << "PASSED\n";
}

// ──────────────────── Test: Strategy Engine ────────────────────

void test_strategy_engine() {
    std::cout << "test_strategy_engine... ";

    StrategyConfig cfg;
    cfg.symbol = "TEST";
    cfg.capital = 100000.0;
    cfg.bar_period_sec = 60;
    cfg.momentum_period = 10;
    cfg.mean_rev_period = 20;

    StrategyEngine engine(cfg);

    // Feed bars
    std::mt19937 rng(123);
    std::normal_distribution<double> noise(0.0, 0.001);
    double price = 100.0;

    for (int i = 0; i < 200; ++i) {
        price *= (1.0 + noise(rng));
        Bar bar = make_bar("TEST",
                           price * (1.0 + noise(rng)),
                           price * 1.002,
                           price * 0.998,
                           price,
                           1000,
                           i * 60);
        engine.on_bar(bar);
    }

    // Engine should have processed bars without crashing
    // Trades may or may not have occurred depending on signals
    std::cout << "PASSED (trades: " << engine.trades().size() << ")\n";
}

// ──────────────────── Test: Backtester ────────────────────

void test_backtester() {
    std::cout << "test_backtester... ";

    StrategyConfig cfg;
    cfg.symbol = "TEST";
    cfg.capital = 100000.0;
    cfg.bar_period_sec = 60;
    cfg.momentum_period = 10;
    cfg.mean_rev_period = 20;

    // Generate bars with some volatility
    std::vector<Bar> bars;
    std::mt19937 rng(42);
    std::normal_distribution<double> noise(0.0, 0.002);
    double price = 100.0;
    double mean = 100.0;

    for (int i = 0; i < 500; ++i) {
        double mr = (mean - price) / mean * 0.005;
        price *= (1.0 + noise(rng) + mr);
        bars.push_back(make_bar("TEST",
                                price * (1.0 + noise(rng)),
                                price * 1.003,
                                price * 0.997,
                                price,
                                1000 + rng() % 5000,
                                i * 60));
    }

    Backtester bt(cfg);
    auto result = bt.run(bars);

    // Basic sanity checks
    assert(result.equity_curve.size() == bars.size() + 1);
    assert(result.equity_curve[0] == cfg.capital);
    assert(result.winning_trades + result.losing_trades == result.total_trades);
    assert(result.max_drawdown >= 0.0 && result.max_drawdown <= 1.0);

    std::cout << "PASSED (trades: " << result.total_trades
              << ", PnL: " << result.total_pnl << ")\n";
}

// ──────────────────── Main ────────────────────

int main() {
    std::cout << "=== Running Strategy Tests ===\n\n";

    test_market_data();
    test_order_manager();
    test_risk_manager();
    test_signals();
    test_strategy_engine();
    test_backtester();

    std::cout << "\nAll tests passed.\n";
    return 0;
}
