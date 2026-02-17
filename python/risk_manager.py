"""
Risk manager for the intraday quant strategy.

Mirrors the C++ RiskManager: position limits, daily loss cap,
per-trade stop-loss, ATR-based position sizing.
"""

from __future__ import annotations

import math
from config import Side, StrategyConfig


class RiskManager:
    """Pre-trade risk checks and position sizing."""

    def __init__(self, cfg: StrategyConfig) -> None:
        self._capital = cfg.capital
        self._max_position_pct = cfg.max_position_pct
        self._max_loss_per_trade = cfg.max_loss_per_trade
        self._daily_loss_limit = cfg.daily_loss_limit
        self._max_open_orders = cfg.max_open_orders

        # Tracked per day; reset in reset_daily()
        self._daily_start_equity: float = cfg.capital

    # ────────────── Position sizing ──────────────

    def max_quantity(self, price: float) -> int:
        """Maximum shares allowed at *price* given position-size limit."""
        if price <= 0:
            return 0
        return int(self._capital * self._max_position_pct / price)

    def volatility_adjusted_size(self, price: float, atr: float) -> int:
        """
        Position size based on ATR so that a 1.5×ATR adverse move
        equals the per-trade risk budget.
        """
        if price <= 0 or atr <= 0:
            return 0
        risk_amount = self._capital * self._max_loss_per_trade
        stop_distance = atr * 1.5
        size = int(risk_amount / stop_distance)
        return min(size, self.max_quantity(price))

    # ────────────── Pre-trade checks ──────────────

    def check_order(self, algo, side: Side, quantity: int, price: float) -> bool:
        """
        Return True if the order passes all risk gates.

        Checks (same order as the C++ version):
        1. Daily loss limit
        2. Max open orders
        3. Single-order value
        4. Combined position value
        5. Don't add to a losing position beyond threshold
        """
        symbol = algo._symbol

        # 1. Daily loss limit
        if self.daily_limit_breached(algo):
            return False

        # 2. Max open orders
        open_orders = algo.transactions.get_open_orders()
        if len(open_orders) >= self._max_open_orders:
            return False

        # 3. Single order value
        order_value = price * quantity
        max_value = self._capital * self._max_position_pct
        if order_value > max_value:
            return False

        # 4. Combined position + new order
        holding = algo.portfolio[symbol]
        existing_value = abs(holding.quantity) * holding.average_price if holding.invested else 0.0
        if existing_value + order_value > max_value:
            return False

        # 5. Don't add to losing position
        if holding.invested:
            loss_pct = holding.unrealized_profit / self._capital
            adding_to_same = (
                (holding.quantity > 0 and side == Side.BUY) or
                (holding.quantity < 0 and side == Side.SELL)
            )
            if loss_pct < -self._max_loss_per_trade and adding_to_same:
                return False

        return True

    # ────────────── Daily limit ──────────────

    def daily_limit_breached(self, algo) -> bool:
        """True if current equity dropped more than daily_loss_limit from day start."""
        current_equity = algo.portfolio.total_portfolio_value
        loss = (self._daily_start_equity - current_equity) / self._daily_start_equity
        return loss >= self._daily_loss_limit

    def reset_daily(self, algo) -> None:
        """Call at the start of each trading day."""
        self._daily_start_equity = algo.portfolio.total_portfolio_value

    # ────────────── Exit checks ──────────────

    def should_exit(self, algo) -> tuple[bool, str]:
        """
        Check whether the current position must be closed.

        Returns (should_close, reason).
        Reasons: "StopLoss", "TakeProfit", "DailyLimit".
        """
        symbol = algo._symbol
        holding = algo.portfolio[symbol]
        if not holding.invested:
            return False, ""

        pnl_pct = holding.unrealized_profit / self._capital

        # Stop-loss: unrealized loss exceeds 1%
        if pnl_pct < -self._max_loss_per_trade:
            return True, "StopLoss"

        # Take-profit: unrealized gain exceeds 2× risk target
        if pnl_pct > self._max_loss_per_trade * 2.0:
            return True, "TakeProfit"

        # Daily loss limit
        if self.daily_limit_breached(algo):
            return True, "DailyLimit"

        return False, ""
