#include "intraday/order_manager.h"
#include <stdexcept>
#include <cmath>

namespace intraday {

OrderManager::OrderManager() {
    // Initialize with empty state
}

OrderId OrderManager::submit(const std::string& symbol, Side side,
                              OrderType type, Price price, Volume quantity) {
    auto now = std::chrono::system_clock::now();

    Order order{
        next_id_++,
        symbol,
        side,
        type,
        price,
        quantity,
        0,                   // filled_quantity
        OrderStatus::Pending,
        now,
        now
    };

    orders_[order.id] = order;
    return order.id;
}

bool OrderManager::cancel(OrderId id) {
    auto it = orders_.find(id);
    if (it == orders_.end()) return false;

    if (it->second.status == OrderStatus::Filled ||
        it->second.status == OrderStatus::Cancelled) {
        return false;
    }

    it->second.status = OrderStatus::Cancelled;
    it->second.updated_at = std::chrono::system_clock::now();
    return true;
}

Fill OrderManager::simulate_fill(OrderId id, Price fill_price, Volume fill_quantity) {
    auto it = orders_.find(id);
    if (it == orders_.end()) {
        throw std::runtime_error("Order not found: " + std::to_string(id));
    }

    auto& order = it->second;
    Volume remaining = order.quantity - order.filled_quantity;
    Volume actual_fill = std::min(fill_quantity, remaining);

    order.filled_quantity += actual_fill;
    auto now = std::chrono::system_clock::now();
    order.updated_at = now;

    if (order.filled_quantity >= order.quantity) {
        order.status = OrderStatus::Filled;
    } else {
        order.status = OrderStatus::PartiallyFilled;
    }

    Fill fill{id, fill_price, actual_fill, now};
    fills_.push_back(fill);

    // Update position
    update_position(order.symbol, order.side, fill_price, actual_fill);

    return fill;
}

std::optional<Order> OrderManager::get_order(OrderId id) const {
    auto it = orders_.find(id);
    if (it == orders_.end()) return std::nullopt;
    return it->second;
}

std::vector<Order> OrderManager::open_orders() const {
    std::vector<Order> result;
    for (const auto& [id, order] : orders_) {
        if (order.status == OrderStatus::Pending ||
            order.status == OrderStatus::PartiallyFilled) {
            result.push_back(order);
        }
    }
    return result;
}

const Position& OrderManager::position(const std::string& symbol) const {
    static Position empty{};
    auto it = positions_.find(symbol);
    if (it == positions_.end()) return empty;
    return it->second;
}

void OrderManager::mark_to_market(const std::string& symbol, Price current_price) {
    auto it = positions_.find(symbol);
    if (it == positions_.end()) return;

    auto& pos = it->second;
    if (pos.quantity != 0) {
        pos.unrealized_pnl = static_cast<double>(pos.quantity) *
                             (current_price - pos.avg_entry_price);
    } else {
        pos.unrealized_pnl = 0.0;
    }
}

double OrderManager::total_realized_pnl() const {
    double total = 0.0;
    for (const auto& [sym, pos] : positions_) {
        total += pos.realized_pnl;
    }
    return total;
}

void OrderManager::update_position(const std::string& symbol, Side side,
                                    Price price, Volume quantity) {
    auto& pos = positions_[symbol];
    pos.symbol = symbol;

    Volume signed_qty = (side == Side::Buy) ?
                        static_cast<Volume>(quantity) :
                        -static_cast<Volume>(quantity);

    if (pos.quantity == 0) {
        // New position
        pos.avg_entry_price = price;
        pos.quantity = signed_qty;
    } else if ((pos.quantity > 0 && side == Side::Buy) ||
               (pos.quantity < 0 && side == Side::Sell)) {
        // Adding to position
        double total_cost = pos.avg_entry_price * std::abs(static_cast<double>(pos.quantity))
                          + price * static_cast<double>(quantity);
        pos.quantity += signed_qty;
        pos.avg_entry_price = total_cost / std::abs(static_cast<double>(pos.quantity));
    } else {
        // Reducing or flipping position
        Volume close_qty = std::min(std::abs(pos.quantity), static_cast<Volume>(quantity));
        double pnl_per_unit = (side == Side::Sell) ?
                              (price - pos.avg_entry_price) :
                              (pos.avg_entry_price - price);
        pos.realized_pnl += pnl_per_unit * static_cast<double>(close_qty);

        pos.quantity += signed_qty;
        if (pos.quantity != 0 && ((signed_qty > 0 && pos.quantity > 0 && signed_qty > std::abs(pos.quantity - signed_qty)) ||
                                   (signed_qty < 0 && pos.quantity < 0 && std::abs(signed_qty) > std::abs(pos.quantity - signed_qty)))) {
            // Position flipped
            pos.avg_entry_price = price;
        }
    }
}

} // namespace intraday
