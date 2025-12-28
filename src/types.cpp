#include "types.hpp"

#include <charconv>
#include <cmath>
#include <stdexcept>

namespace ob {

static std::int64_t parse_int64(std::string_view s) {
  std::int64_t v = 0;
  auto first = s.data();
  auto last = s.data() + s.size();
  auto res = std::from_chars(first, last, v);
  if (res.ec != std::errc{} || res.ptr != last) {
    throw std::runtime_error("invalid integer");
  }
  return v;
}

Qty parse_qty(std::string_view s) { return parse_int64(s); }

Side parse_side(std::string_view s) {
  if (s == "B" || s == "BUY" || s == "Buy" || s == "buy") return Side::Buy;
  if (s == "S" || s == "SELL" || s == "Sell" || s == "sell") return Side::Sell;
  throw std::runtime_error("invalid side");
}

std::string format_side(Side s) { return (s == Side::Buy) ? "B" : "S"; }

Price parse_price_micros(std::string_view s) {
  if (s.empty()) throw std::runtime_error("empty price");

  bool neg = false;
  if (s.front() == '-') {
    neg = true;
    s.remove_prefix(1);
  }
  if (s.empty()) throw std::runtime_error("invalid price");

  std::string_view int_part = s;
  std::string_view frac_part;
  auto dot = s.find('.');
  if (dot != std::string_view::npos) {
    int_part = s.substr(0, dot);
    frac_part = s.substr(dot + 1);
  }

  std::int64_t i = 0;
  if (!int_part.empty()) i = parse_int64(int_part);

  std::int64_t frac = 0;
  if (!frac_part.empty()) {
    if (frac_part.size() > 6) frac_part = frac_part.substr(0, 6);
    std::string tmp(frac_part);
    while (tmp.size() < 6) tmp.push_back('0');
    frac = parse_int64(tmp);
  }

  std::int64_t micros = i * 1'000'000 + frac;
  return neg ? -micros : micros;
}

std::string format_price_micros(Price p) {
  bool neg = p < 0;
  std::int64_t v = neg ? -p : p;
  std::int64_t i = v / 1'000'000;
  std::int64_t frac = v % 1'000'000;

  std::string out = (neg ? "-" : "");
  out += std::to_string(i);
  out.push_back('.');

  std::string f = std::to_string(frac);
  while (f.size() < 6) f.insert(f.begin(), '0');
  while (!f.empty() && f.back() == '0') f.pop_back();
  if (f.empty()) f = "0";
  out += f;
  return out;
}

}  // namespace ob

