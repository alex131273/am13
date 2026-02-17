"""Configuration and data types for the intraday quant strategy."""

from dataclasses import dataclass, field
from enum import Enum, auto


class Side(Enum):
    BUY = auto()
    SELL = auto()


class SignalType(Enum):
    LONG = auto()
    SHORT = auto()
    FLAT = auto()


@dataclass
class Signal:
    symbol: str = ""
    type: SignalType = SignalType.FLAT
    strength: float = 0.0          # [0.0, 1.0]
    target_price: float = 0.0
    stop_loss: float = 0.0


@dataclass
class StrategyConfig:
    """All strategy parameters — mirrors C++ StrategyConfig."""

    symbol: str = "AAPL"
    capital: float = 100_000.0
    resolution_minutes: int = 1

    # Signal thresholds
    vwap_threshold: float = 0.002       # 0.2% deviation from VWAP
    momentum_period: int = 20           # bars for ROC
    momentum_roc_threshold: float = 0.005  # 0.5% minimum move
    mean_rev_period: int = 50           # bars for SMA / STD
    mean_rev_z_entry: float = 2.0       # z-score entry
    mean_rev_z_exit: float = 0.5        # z-score exit (used for exit logic)
    atr_period: int = 14                # ATR lookback

    # Composite signal weights
    vwap_weight: float = 0.4
    momentum_weight: float = 0.3
    mean_rev_weight: float = 0.3

    # Risk management
    max_position_pct: float = 0.10      # 10% of capital per position
    max_loss_per_trade: float = 0.01    # 1% stop-loss
    daily_loss_limit: float = 0.03      # 3% daily drawdown limit
    max_open_orders: int = 5

    # Execution costs
    slippage_bps: float = 5.0           # 5 basis points
    commission_bps: float = 2.0         # 2 basis points per side
