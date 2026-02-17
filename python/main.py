"""
Intraday Quant Strategy for QuantConnect (Lean).

Composite signal: VWAP Reversion (40%) + Momentum (30%) + Mean Reversion (30%).
Risk: 10% max position, 1% stop-loss, 3% daily loss cap, ATR-based sizing.

Deploy on QuantConnect cloud or run locally with Lean engine.
"""

from AlgorithmImports import *

from config import StrategyConfig, Side, SignalType
from signals import build_composite
from risk_manager import RiskManager


class IntradayQuantStrategy(QCAlgorithm):
    """Intraday strategy combining VWAP, momentum, and mean-reversion signals."""

    # ─────────────── Initialization ───────────────

    def initialize(self) -> None:
        # Backtest window
        self.set_start_date(2024, 1, 1)
        self.set_end_date(2024, 12, 31)
        self.set_cash(100_000)

        # Configuration
        self._cfg = StrategyConfig()

        # Universe: single equity at minute resolution
        equity = self.add_equity(
            self._cfg.symbol,
            Resolution.MINUTE,
            data_normalization_mode=DataNormalizationMode.ADJUSTED,
        )
        self._symbol = equity.symbol

        # Slippage model: 5 bps constant
        equity.set_slippage_model(
            ConstantSlippageModel(self._cfg.slippage_bps / 10_000)
        )

        # ──── Indicators (QuantConnect built-ins) ────
        self._vwap = self.vwap(self._symbol)
        self._atr = self.atr(self._symbol, self._cfg.atr_period, Resolution.MINUTE)
        self._sma = self.sma(self._symbol, self._cfg.mean_rev_period, Resolution.MINUTE)
        self._std = self.std(self._symbol, self._cfg.mean_rev_period, Resolution.MINUTE)
        self._roc = self.roc(self._symbol, self._cfg.momentum_period, Resolution.MINUTE)

        # Warmup for the longest lookback
        self.set_warm_up(self._cfg.mean_rev_period, Resolution.MINUTE)

        # ──── Signal & Risk ────
        self._signal = build_composite(self._cfg)
        self._risk = RiskManager(self._cfg)

        # ──── Scheduled events ────

        # Reset daily risk tracker at market open
        self.schedule.on(
            self.date_rules.every_day(self._symbol),
            self.time_rules.after_market_open(self._symbol, 1),
            self._on_market_open,
        )

        # Liquidate 5 minutes before close (intraday only)
        self.schedule.on(
            self.date_rules.every_day(self._symbol),
            self.time_rules.before_market_close(self._symbol, 5),
            self._close_all_positions,
        )

        # Trade log for analysis
        self._trade_count = 0

    # ─────────────── Main data handler ───────────────

    def on_data(self, data: Slice) -> None:
        if self.is_warming_up:
            return
        if not data.contains_key(self._symbol):
            return
        if not data[self._symbol]:
            return

        bar = data[self._symbol]
        price = bar.close

        # 1. Check daily loss limit → liquidate if breached
        if self._risk.daily_limit_breached(self):
            if self.portfolio[self._symbol].invested:
                self.liquidate(self._symbol, tag="DailyLimit")
                self.log("Daily loss limit breached — all positions closed.")
            return

        # 2. Manage exits (stop-loss / take-profit)
        should_exit, reason = self._risk.should_exit(self)
        if should_exit:
            self.liquidate(self._symbol, tag=reason)
            self._trade_count += 1
            self.log(
                f"EXIT [{reason}] | "
                f"PnL: ${self.portfolio[self._symbol].last_trade_profit:.2f}"
            )
            return

        # 3. Generate composite signal
        sig = self._signal.generate(self)
        if sig.type == SignalType.FLAT:
            return

        # 4. Don't enter if already in the same direction
        holding = self.portfolio[self._symbol]
        if holding.quantity > 0 and sig.type == SignalType.LONG:
            return
        if holding.quantity < 0 and sig.type == SignalType.SHORT:
            return

        # 5. Close opposite position first
        if holding.invested:
            self.liquidate(self._symbol, tag="ReversePosition")
            self._trade_count += 1

        # 6. Compute position size
        quantity = self._compute_quantity(price, sig.strength)
        if quantity <= 0:
            return

        # 7. Determine side and run risk checks
        side = Side.BUY if sig.type == SignalType.LONG else Side.SELL
        if not self._risk.check_order(self, side, quantity, price):
            return

        # 8. Execute entry
        if sig.type == SignalType.LONG:
            ticket = self.market_order(self._symbol, quantity, tag=f"Long|{sig.strength:.2f}")
        else:
            ticket = self.market_order(self._symbol, -quantity, tag=f"Short|{sig.strength:.2f}")

        self.log(
            f"ENTRY {sig.type.name} | Qty: {quantity} | "
            f"Price: {price:.2f} | Strength: {sig.strength:.2f} | "
            f"Target: {sig.target_price:.2f} | SL: {sig.stop_loss:.2f}"
        )

    # ─────────────── Helpers ───────────────

    def _compute_quantity(self, price: float, strength: float) -> int:
        """ATR-based sizing scaled by signal strength."""
        if self._atr.is_ready and self._atr.current.value > 0:
            quantity = self._risk.volatility_adjusted_size(
                price, self._atr.current.value
            )
        else:
            quantity = self._risk.max_quantity(price)

        # Scale by signal strength
        quantity = int(quantity * strength)
        return max(quantity, 0)

    def _on_market_open(self) -> None:
        """Reset daily risk counters at open."""
        self._risk.reset_daily(self)

    def _close_all_positions(self) -> None:
        """Liquidate everything 5 min before market close."""
        if self.portfolio[self._symbol].invested:
            self.liquidate(self._symbol, tag="EOD")
            self._trade_count += 1
            self.log("EOD liquidation.")

    def on_end_of_algorithm(self) -> None:
        """Summary stats at end of backtest."""
        pnl = self.portfolio.total_profit
        equity = self.portfolio.total_portfolio_value
        self.log(
            f"=== BACKTEST COMPLETE === | "
            f"Total PnL: ${pnl:.2f} | "
            f"Final Equity: ${equity:.2f} | "
            f"Trades: {self._trade_count}"
        )
