#pragma once

#include "types.hpp"

#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace ob {

struct Trade {
  Timestamp ts = 0;
  OrderId taker_order_id = 0;
  OrderId maker_order_id = 0;
  Side taker_side = Side::Buy;
  Price price_micros = 0;
  Qty qty = 0;
};

class OrderBook {
 public:
  struct LevelSnapshot {
    Price price_micros = 0;
    Qty total_qty = 0;
    std::size_t order_count = 0;
  };

  std::vector<Trade> add_limit(Timestamp ts, OrderId id, Side side, Price price_micros, Qty qty);
  std::vector<Trade> add_market(Timestamp ts, OrderId id, Side side, Qty qty);
  bool cancel(OrderId id);

  BestQuote best_quote() const;
  std::optional<Price> mid_price_micros() const;
  L1Depth l1_depth() const;
  std::vector<LevelSnapshot> top_levels(Side side, std::size_t depth) const;

  std::size_t order_count() const { return order_index_.size(); }
  std::size_t level_count(Side side) const;

 private:
  struct Order {
    OrderId id = 0;
    Timestamp ts = 0;
    Qty qty = 0;
  };

  struct Level {
    Qty total_qty = 0;
    std::list<Order> fifo;
  };

  using BidBook = std::map<Price, Level, std::greater<Price>>;
  using AskBook = std::map<Price, Level, std::less<Price>>;

  struct OrderRef {
    Side side = Side::Buy;
    Price price_micros = 0;
    std::list<Order>::iterator it;
  };

  BidBook bids_;
  AskBook asks_;
  std::unordered_map<OrderId, OrderRef> order_index_;

  std::vector<Trade> match_aggressive(Timestamp ts, OrderId taker_id, Side taker_side,
                                     std::optional<Price> limit_price_micros, Qty& remaining_qty);
  void add_passive(Timestamp ts, OrderId id, Side side, Price price_micros, Qty qty);
};

}  // namespace ob
