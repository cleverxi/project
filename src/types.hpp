#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace ob {

using Timestamp = std::int64_t;
using OrderId = std::uint64_t;
using Qty = std::int64_t;
using Price = std::int64_t;

enum class Side : std::uint8_t { Buy = 0, Sell = 1 };

struct BestQuote {
  std::optional<Price> best_bid;
  std::optional<Price> best_ask;
};

struct L1Depth {
  Qty bid_qty = 0;
  Qty ask_qty = 0;
};

Price parse_price_micros(std::string_view s);
std::string format_price_micros(Price p);

Qty parse_qty(std::string_view s);

Side parse_side(std::string_view s);
std::string format_side(Side s);

}  // namespace ob

