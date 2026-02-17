"""
Signal generators for the intraday quant strategy.

Each generator reads QuantConnect indicators from the algorithm instance
and returns a Signal with type (LONG/SHORT/FLAT) and strength [0..1].
"""

from abc import ABC, abstractmethod
from config import Signal, SignalType, StrategyConfig


class ISignalGenerator(ABC):
    """Interface that all signal generators implement."""

    @abstractmethod
    def generate(self, algo) -> Signal:
        ...

    @abstractmethod
    def name(self) -> str:
        ...


# ──────────────────────── VWAP Reversion ────────────────────────


class VwapSignal(ISignalGenerator):
    """
    Trade deviations from session VWAP.
    Price below VWAP → LONG  (expect reversion up).
    Price above VWAP → SHORT (expect reversion down).
    """

    def __init__(self, cfg: StrategyConfig) -> None:
        self._threshold = cfg.vwap_threshold
        self._symbol = cfg.symbol

    def name(self) -> str:
        return "VWAP"

    def generate(self, algo) -> Signal:
        sig = Signal(symbol=self._symbol)

        vwap_indicator = algo._vwap
        if not vwap_indicator.is_ready:
            return sig

        vwap = vwap_indicator.current.value
        if vwap <= 0:
            return sig

        price = algo.securities[algo._symbol].price
        deviation = (price - vwap) / vwap

        if deviation < -self._threshold:
            sig.type = SignalType.LONG
            sig.strength = max(0.0, min(-deviation / (self._threshold * 3.0), 1.0))
            sig.target_price = vwap
            sig.stop_loss = price * (1.0 - self._threshold * 2.0)

        elif deviation > self._threshold:
            sig.type = SignalType.SHORT
            sig.strength = max(0.0, min(deviation / (self._threshold * 3.0), 1.0))
            sig.target_price = vwap
            sig.stop_loss = price * (1.0 + self._threshold * 2.0)

        return sig


# ──────────────────────── Momentum ──────────────────────────────


class MomentumSignal(ISignalGenerator):
    """
    Trend-following: enter in the direction of the Rate of Change.
    Uses ATR for dynamic stop-loss and target placement.
    """

    def __init__(self, cfg: StrategyConfig) -> None:
        self._roc_threshold = cfg.momentum_roc_threshold
        self._symbol = cfg.symbol

    def name(self) -> str:
        return "Momentum"

    def generate(self, algo) -> Signal:
        sig = Signal(symbol=self._symbol)

        roc_indicator = algo._roc
        atr_indicator = algo._atr
        if not roc_indicator.is_ready or not atr_indicator.is_ready:
            return sig

        # QuantConnect ROC returns percentage (e.g. 1.5 for 1.5%)
        roc = roc_indicator.current.value / 100.0
        atr = atr_indicator.current.value
        price = algo.securities[algo._symbol].price

        if roc > self._roc_threshold:
            sig.type = SignalType.LONG
            sig.strength = max(0.0, min(roc / 0.03, 1.0))
            sig.target_price = price + atr * 2.0
            sig.stop_loss = price - atr * 1.5

        elif roc < -self._roc_threshold:
            sig.type = SignalType.SHORT
            sig.strength = max(0.0, min(-roc / 0.03, 1.0))
            sig.target_price = price - atr * 2.0
            sig.stop_loss = price + atr * 1.5

        return sig


# ──────────────────── Mean Reversion ────────────────────────────


class MeanReversionSignal(ISignalGenerator):
    """
    Enter when price deviates ≥ z_entry standard deviations from SMA.
    Target: revert to mean.  Stop: 0.5 * stddev away.
    """

    def __init__(self, cfg: StrategyConfig) -> None:
        self._z_entry = cfg.mean_rev_z_entry
        self._z_exit = cfg.mean_rev_z_exit
        self._symbol = cfg.symbol

    def name(self) -> str:
        return "MeanReversion"

    def generate(self, algo) -> Signal:
        sig = Signal(symbol=self._symbol)

        sma_indicator = algo._sma
        std_indicator = algo._std
        if not sma_indicator.is_ready or not std_indicator.is_ready:
            return sig

        sma = sma_indicator.current.value
        std = std_indicator.current.value
        if std < 1e-10:
            return sig

        price = algo.securities[algo._symbol].price
        z_score = (price - sma) / std

        if z_score < -self._z_entry:
            sig.type = SignalType.LONG
            sig.strength = max(0.0, min((-z_score - self._z_entry) / self._z_entry, 1.0))
            sig.target_price = sma
            sig.stop_loss = price - std * 0.5

        elif z_score > self._z_entry:
            sig.type = SignalType.SHORT
            sig.strength = max(0.0, min((z_score - self._z_entry) / self._z_entry, 1.0))
            sig.target_price = sma
            sig.stop_loss = price + std * 0.5

        return sig


# ──────────────────── Composite Signal ──────────────────────────


class CompositeSignal(ISignalGenerator):
    """
    Weighted voting of multiple signal generators.
    Requires majority direction agreement + minimum combined strength.
    """

    def __init__(self) -> None:
        self._generators: list[tuple[ISignalGenerator, float]] = []

    def add(self, generator: ISignalGenerator, weight: float) -> None:
        self._generators.append((generator, weight))

    def name(self) -> str:
        return "Composite"

    def generate(self, algo) -> Signal:
        result = Signal()
        if not self._generators:
            return result

        total_weight = 0.0
        weighted_strength = 0.0
        long_votes = 0
        short_votes = 0
        best_target = 0.0
        best_sl = 0.0

        for gen, w in self._generators:
            s = gen.generate(algo)
            if s.type == SignalType.LONG:
                long_votes += 1
                weighted_strength += s.strength * w
            elif s.type == SignalType.SHORT:
                short_votes += 1
                weighted_strength -= s.strength * w
            total_weight += w

            if s.type != SignalType.FLAT and best_target == 0.0:
                best_target = s.target_price
                best_sl = s.stop_loss

        if total_weight == 0.0:
            return result

        weighted_strength /= total_weight

        # Majority rule + minimum strength threshold
        if long_votes > short_votes and weighted_strength > 0.1:
            result.type = SignalType.LONG
            result.strength = max(0.0, min(weighted_strength, 1.0))
            result.target_price = best_target
            result.stop_loss = best_sl

        elif short_votes > long_votes and weighted_strength < -0.1:
            result.type = SignalType.SHORT
            result.strength = max(0.0, min(-weighted_strength, 1.0))
            result.target_price = best_target
            result.stop_loss = best_sl

        return result


def build_composite(cfg: StrategyConfig) -> CompositeSignal:
    """Factory: create the default composite with all three sub-signals."""
    composite = CompositeSignal()
    composite.add(VwapSignal(cfg), cfg.vwap_weight)
    composite.add(MomentumSignal(cfg), cfg.momentum_weight)
    composite.add(MeanReversionSignal(cfg), cfg.mean_rev_weight)
    return composite
