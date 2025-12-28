#include "order_book.hpp"

#include <algorithm>
#include <stdexcept>

namespace ob {

static void erase_level_if_empty(auto& book, typename std::decay_t<decltype(book)>::iterator it) {
  if (it->second.fifo.empty()) book.erase(it);
}

std::vector<Trade> OrderBook::add_limit(Timestamp ts, OrderId id, Side side, Price price_micros, Qty qty) {
  if (qty <= 0) throw std::runtime_error("qty must be positive");
  if (order_index_.contains(id)) throw std::runtime_error("duplicate order id");

  Qty remaining = qty;
  auto trades = match_aggressive(ts, id, side, price_micros, remaining);
  if (remaining > 0) add_passive(ts, id, side, price_micros, remaining);
  return trades;
}

std::vector<Trade> OrderBook::add_market(Timestamp ts, OrderId id, Side side, Qty qty) {
  if (qty <= 0) throw std::runtime_error("qty must be positive");
  if (order_index_.contains(id)) throw std::runtime_error("duplicate order id");

  Qty remaining = qty;
  return match_aggressive(ts, id, side, std::nullopt, remaining);
}

bool OrderBook::cancel(OrderId id) {
  auto it = order_index_.find(id);
  if (it == order_index_.end()) return false;

  const auto side = it->second.side;
  const auto price = it->second.price_micros;
  const auto order_it = it->second.it;
  const Qty qty = order_it->qty;

  if (side == Side::Buy) {
    auto lvl_it = bids_.find(price);
    if (lvl_it == bids_.end()) return false;
    lvl_it->second.total_qty -= qty;
    lvl_it->second.fifo.erase(order_it);
    erase_level_if_empty(bids_, lvl_it);
  } else {
    auto lvl_it = asks_.find(price);
    if (lvl_it == asks_.end()) return false;
    lvl_it->second.total_qty -= qty;
    lvl_it->second.fifo.erase(order_it);
    erase_level_if_empty(asks_, lvl_it);
  }

  order_index_.erase(it);
  return true;
}

BestQuote OrderBook::best_quote() const {
  BestQuote q;
  if (!bids_.empty()) q.best_bid = bids_.begin()->first;
  if (!asks_.empty()) q.best_ask = asks_.begin()->first;
  return q;
}

std::optional<Price> OrderBook::mid_price_micros() const {
  auto q = best_quote();
  if (!q.best_bid || !q.best_ask) return std::nullopt;
  return (*q.best_bid + *q.best_ask) / 2;
}

L1Depth OrderBook::l1_depth() const {
  L1Depth d;
  if (!bids_.empty()) d.bid_qty = bids_.begin()->second.total_qty;
  if (!asks_.empty()) d.ask_qty = asks_.begin()->second.total_qty;
  return d;
}

std::vector<OrderBook::LevelSnapshot> OrderBook::top_levels(Side side, std::size_t depth) const {
  std::vector<LevelSnapshot> out;
  out.reserve(depth);

  if (depth == 0) return out;

  if (side == Side::Buy) {
    for (auto it = bids_.begin(); it != bids_.end() && out.size() < depth; ++it) {
      out.push_back(LevelSnapshot{
          .price_micros = it->first,
          .total_qty = it->second.total_qty,
          .order_count = it->second.fifo.size(),
      });
    }
    return out;
  }

  for (auto it = asks_.begin(); it != asks_.end() && out.size() < depth; ++it) {
    out.push_back(LevelSnapshot{
        .price_micros = it->first,
        .total_qty = it->second.total_qty,
        .order_count = it->second.fifo.size(),
    });
  }
  return out;
}

std::size_t OrderBook::level_count(Side side) const {
  return (side == Side::Buy) ? bids_.size() : asks_.size();
}

void OrderBook::add_passive(Timestamp ts, OrderId id, Side side, Price price_micros, Qty qty) {
  Order o{.id = id, .ts = ts, .qty = qty};

  if (side == Side::Buy) {
    auto& lvl = bids_[price_micros];
    lvl.total_qty += qty;
    lvl.fifo.push_back(o);
    auto it = std::prev(lvl.fifo.end());
    order_index_.emplace(id, OrderRef{.side = side, .price_micros = price_micros, .it = it});
    return;
  }

  auto& lvl = asks_[price_micros];
  lvl.total_qty += qty;
  lvl.fifo.push_back(o);
  auto it = std::prev(lvl.fifo.end());
  order_index_.emplace(id, OrderRef{.side = side, .price_micros = price_micros, .it = it});
}

std::vector<Trade> OrderBook::match_aggressive(Timestamp ts, OrderId taker_id, Side taker_side,
                                               std::optional<Price> limit_price_micros, Qty& remaining_qty) {
  std::vector<Trade> trades;
  if (remaining_qty <= 0) return trades;

  if (taker_side == Side::Buy) {
    while (remaining_qty > 0 && !asks_.empty()) {
      auto best_it = asks_.begin();
      Price px = best_it->first;
      if (limit_price_micros.has_value() && px > *limit_price_micros) break;

      auto& lvl = best_it->second;
      while (remaining_qty > 0 && !lvl.fifo.empty()) {
        auto maker_it = lvl.fifo.begin();
        Qty exec = std::min(remaining_qty, maker_it->qty);

        trades.push_back(Trade{
            .ts = ts,
            .taker_order_id = taker_id,
            .maker_order_id = maker_it->id,
            .taker_side = taker_side,
            .price_micros = px,
            .qty = exec,
        });

        remaining_qty -= exec;
        maker_it->qty -= exec;
        lvl.total_qty -= exec;

        if (maker_it->qty == 0) {
          order_index_.erase(maker_it->id);
          lvl.fifo.erase(maker_it);
        }
      }
      erase_level_if_empty(asks_, best_it);
    }
    return trades;
  }

  while (remaining_qty > 0 && !bids_.empty()) {
    auto best_it = bids_.begin();
    Price px = best_it->first;
    if (limit_price_micros.has_value() && px < *limit_price_micros) break;

    auto& lvl = best_it->second;
    while (remaining_qty > 0 && !lvl.fifo.empty()) {
      auto maker_it = lvl.fifo.begin();
      Qty exec = std::min(remaining_qty, maker_it->qty);

      trades.push_back(Trade{
          .ts = ts,
          .taker_order_id = taker_id,
          .maker_order_id = maker_it->id,
          .taker_side = taker_side,
          .price_micros = px,
          .qty = exec,
      });

      remaining_qty -= exec;
      maker_it->qty -= exec;
      lvl.total_qty -= exec;

      if (maker_it->qty == 0) {
        order_index_.erase(maker_it->id);
        lvl.fifo.erase(maker_it);
      }
    }
    erase_level_if_empty(bids_, best_it);
  }
  return trades;
}

}  // namespace ob
