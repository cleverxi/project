#include "engine.hpp"

#include "csv.hpp"
#include "types.hpp"

#include <cctype>
#include <cstdint>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <unordered_set>

namespace ob {

static std::string opt_price(Price p) { return format_price_micros(p); }

static std::string opt_price(const std::optional<Price>& p) { return p ? format_price_micros(*p) : ""; }

static std::string opt_mid(const std::optional<Price>& bid, const std::optional<Price>& ask) {
  if (!bid || !ask) return "";
  Price mid = (*bid + *ask) / 2;
  return format_price_micros(mid);
}

static std::string opt_microprice(const std::optional<Price>& bid, const std::optional<Price>& ask, const L1Depth& d) {
  if (!bid || !ask) return "";
  if (d.bid_qty <= 0 || d.ask_qty <= 0) return "";
  long double num = static_cast<long double>(*ask) * static_cast<long double>(d.bid_qty) +
                    static_cast<long double>(*bid) * static_cast<long double>(d.ask_qty);
  long double den = static_cast<long double>(d.bid_qty) + static_cast<long double>(d.ask_qty);
  auto mp = static_cast<Price>(num / den);
  return format_price_micros(mp);
}

static std::string opt_spread(const std::optional<Price>& bid, const std::optional<Price>& ask) {
  if (!bid || !ask) return "";
  return format_price_micros(*ask - *bid);
}

static void write_snapshot_header(std::ostream& os, std::size_t depth_levels) {
  os << "ts,best_bid,best_ask,mid,spread,l1_bid_qty,l1_ask_qty,l1_bid_orders,l1_ask_orders,imbalance_l1,microprice,"
        "total_orders,bid_levels,ask_levels";

  for (std::size_t i = 1; i <= depth_levels; ++i) {
    os << ",bid_px_" << i << ",bid_qty_" << i << ",bid_orders_" << i;
  }
  for (std::size_t i = 1; i <= depth_levels; ++i) {
    os << ",ask_px_" << i << ",ask_qty_" << i << ",ask_orders_" << i;
  }
  os << "\n";
}

SimStats run_simulation(const std::string& events_csv_path, const std::string& trades_csv_path,
                        const std::string& snapshots_csv_path, const SimConfig& cfg) {
  std::ifstream fin(events_csv_path);
  if (!fin) throw std::runtime_error("failed to open events csv");

  std::ofstream ftr(trades_csv_path);
  if (!ftr) throw std::runtime_error("failed to open trades csv");

  std::ofstream fsn(snapshots_csv_path);
  if (!fsn) throw std::runtime_error("failed to open snapshots csv");

  ftr << "ts,taker_order_id,maker_order_id,taker_side,price,qty\n";
  write_snapshot_header(fsn, cfg.depth_levels);

  CsvReader reader(fin);
  CsvRowView row;
  bool first_row = true;

  OrderBook book;
  SimStats stats;

  std::size_t snapshot_counter = 0;

  while (reader.read_row(row)) {
    if (first_row) {
      first_row = false;
      if (!row.fields.empty() && row.fields[0] == "ts") continue;
    }
    if (row.fields.size() < 3) throw std::runtime_error("bad events row");

    Timestamp ts = static_cast<Timestamp>(parse_qty(row.fields[0]));
    std::string_view type = row.fields[1];
    OrderId oid = static_cast<OrderId>(parse_qty(row.fields[2]));

    if (type == "CXL") {
      bool ok = book.cancel(oid);
      if (ok)
        ++stats.cancels_ok;
      else
        ++stats.cancels_miss;
      ++stats.events;
    } else if (type == "LMT") {
      if (row.fields.size() < 6) throw std::runtime_error("bad LMT row");
      Side side = parse_side(row.fields[3]);
      Price price = parse_price_micros(row.fields[4]);
      Qty qty = parse_qty(row.fields[5]);
      auto trades = book.add_limit(ts, oid, side, price, qty);
      for (const auto& t : trades) {
        ftr << t.ts << "," << t.taker_order_id << "," << t.maker_order_id << "," << format_side(t.taker_side) << ","
            << opt_price(t.price_micros) << "," << t.qty << "\n";
      }
      stats.trades += trades.size();
      ++stats.events;
    } else if (type == "MKT") {
      if (row.fields.size() < 5) throw std::runtime_error("bad MKT row");
      Side side = parse_side(row.fields[3]);
      Qty qty = parse_qty(row.fields[4]);
      auto trades = book.add_market(ts, oid, side, qty);
      for (const auto& t : trades) {
        ftr << t.ts << "," << t.taker_order_id << "," << t.maker_order_id << "," << format_side(t.taker_side) << ","
            << opt_price(t.price_micros) << "," << t.qty << "\n";
      }
      stats.trades += trades.size();
      ++stats.events;
    } else {
      throw std::runtime_error("unknown event type");
    }

    ++snapshot_counter;
    if (cfg.snapshot_every != 0 && snapshot_counter % cfg.snapshot_every == 0) {
      auto q = book.best_quote();
      auto d = book.l1_depth();
      auto bid_lvls = book.top_levels(Side::Buy, cfg.depth_levels);
      auto ask_lvls = book.top_levels(Side::Sell, cfg.depth_levels);

      std::size_t l1_bid_orders = bid_lvls.empty() ? 0 : bid_lvls[0].order_count;
      std::size_t l1_ask_orders = ask_lvls.empty() ? 0 : ask_lvls[0].order_count;

      double imb = 0.0;
      if (d.bid_qty + d.ask_qty > 0) imb = static_cast<double>(d.bid_qty - d.ask_qty) / static_cast<double>(d.bid_qty + d.ask_qty);

      fsn << ts << "," << opt_price(q.best_bid) << "," << opt_price(q.best_ask) << "," << opt_mid(q.best_bid, q.best_ask)
          << "," << opt_spread(q.best_bid, q.best_ask) << "," << d.bid_qty << "," << d.ask_qty << "," << l1_bid_orders << ","
          << l1_ask_orders << "," << imb << "," << opt_microprice(q.best_bid, q.best_ask, d) << "," << book.order_count() << ","
          << book.level_count(Side::Buy) << "," << book.level_count(Side::Sell);

      for (std::size_t i = 0; i < cfg.depth_levels; ++i) {
        if (i < bid_lvls.size()) {
          fsn << "," << format_price_micros(bid_lvls[i].price_micros) << "," << bid_lvls[i].total_qty << "," << bid_lvls[i].order_count;
        } else {
          fsn << ",,,";
        }
      }
      for (std::size_t i = 0; i < cfg.depth_levels; ++i) {
        if (i < ask_lvls.size()) {
          fsn << "," << format_price_micros(ask_lvls[i].price_micros) << "," << ask_lvls[i].total_qty << "," << ask_lvls[i].order_count;
        } else {
          fsn << ",,,";
        }
      }
      fsn << "\n";
    }
  }

  return stats;
}

void generate_synthetic_events(const std::string& out_csv_path, std::size_t n, std::uint64_t seed,
                               Price start_price_micros, Price tick_size_micros) {
  std::ofstream fout(out_csv_path);
  if (!fout) throw std::runtime_error("failed to open output csv");

  std::mt19937_64 rng(seed);
  std::uniform_int_distribution<int> side_dist(0, 1);
  std::uniform_int_distribution<int> kind_dist(0, 99);
  std::uniform_int_distribution<int> qty_dist(1, 50);
  std::uniform_int_distribution<int> passive_offset_dist(0, 30);
  std::bernoulli_distribution cancel_dist(0.08);

  fout << "ts,type,order_id,side,price,qty\n";

  Price ref = start_price_micros;
  OrderId next_id = 1;
  std::vector<OrderId> live_ids;
  live_ids.reserve(n / 3);

  for (std::size_t i = 0; i < n; ++i) {
    Timestamp ts = static_cast<Timestamp>(i);

    bool do_cancel = !live_ids.empty() && cancel_dist(rng);
    if (do_cancel) {
      std::uniform_int_distribution<std::size_t> pick(0, live_ids.size() - 1);
      std::size_t idx = pick(rng);
      OrderId id = live_ids[idx];
      live_ids[idx] = live_ids.back();
      live_ids.pop_back();
      fout << ts << ",CXL," << id << ",,,\n";
      continue;
    }

    Side side = side_dist(rng) == 0 ? Side::Buy : Side::Sell;
    int k = kind_dist(rng);
    Qty qty = qty_dist(rng);

    if (k < 20) {
      fout << ts << ",MKT," << next_id << "," << format_side(side) << ",," << qty << "\n";
      ++next_id;
      continue;
    }

    int offset_ticks = passive_offset_dist(rng);
    Price px = ref + (side == Side::Buy ? -offset_ticks : offset_ticks) * tick_size_micros;
    if (px <= 0) px = tick_size_micros;

    fout << ts << ",LMT," << next_id << "," << format_side(side) << "," << format_price_micros(px) << "," << qty << "\n";
    live_ids.push_back(next_id);
    ++next_id;

    if (k % 10 == 0) {
      int step = (side_dist(rng) == 0 ? -1 : 1);
      ref = std::max<Price>(tick_size_micros, ref + step * tick_size_micros);
    }
  }
}

static std::string_view trim(std::string_view s) {
  auto is_space = [](unsigned char c) { return c == ' ' || c == '\t'; };
  while (!s.empty() && is_space(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && is_space(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

static bool is_header_row(const CsvRowView& row) {
  return !row.fields.empty() && trim(row.fields[0]) == "ts";
}

ValidateStats validate_events(const std::string& events_csv_path, const std::string& out_report_path,
                              std::size_t max_bad_lines) {
  std::ifstream fin(events_csv_path);
  if (!fin) throw std::runtime_error("failed to open events csv");
  std::ofstream fout(out_report_path);
  if (!fout) throw std::runtime_error("failed to open validation report");

  CsvReader reader(fin);
  CsvRowView row;
  ValidateStats st;

  bool first_row = true;
  Timestamp prev_ts = std::numeric_limits<Timestamp>::min();

  std::unordered_set<OrderId> live_orders;
  live_orders.reserve(1 << 16);

  std::size_t bad_printed = 0;

  fout << "OrderBook Lab - Events Validation Report\n";
  fout << "file: " << events_csv_path << "\n\n";

  while (reader.read_row(row)) {
    if (first_row) {
      first_row = false;
      if (is_header_row(row)) continue;
    }

    ++st.lines;
    if (row.fields.size() < 3) {
      ++st.bad;
      if (bad_printed < max_bad_lines) {
        fout << "[BAD] line=" << st.lines << " reason=too_few_fields raw=" << row.buffer << "\n";
        ++bad_printed;
      }
      continue;
    }

    bool ok = true;
    std::string reason;

    Timestamp ts = 0;
    OrderId oid = 0;
    try {
      ts = static_cast<Timestamp>(parse_qty(row.fields[0]));
      oid = static_cast<OrderId>(parse_qty(row.fields[2]));
    } catch (...) {
      ok = false;
      reason = "bad_ts_or_order_id";
    }

    std::string_view type = trim(row.fields[1]);
    if (type == "LMT")
      ++st.lmt;
    else if (type == "MKT")
      ++st.mkt;
    else if (type == "CXL")
      ++st.cxl;
    else
      ++st.unknown;

    if (ok && ts < prev_ts) {
      ok = false;
      ++st.ts_non_monotonic;
      reason = "ts_non_monotonic";
    }
    if (ok) prev_ts = ts;

    if (type == "LMT") {
      if (row.fields.size() < 6) {
        ok = false;
        reason = "lmt_missing_fields";
      } else {
        if (trim(row.fields[3]).empty()) {
          ok = false;
          ++st.side_missing;
          reason = "side_missing";
        }
        if (ok && trim(row.fields[4]).empty()) {
          ok = false;
          ++st.price_missing;
          reason = "price_missing";
        }
        if (ok) {
          try {
            (void)parse_side(row.fields[3]);
            (void)parse_price_micros(row.fields[4]);
          } catch (...) {
            ok = false;
            reason = "bad_side_or_price";
          }
        }
        if (ok) {
          Qty qty = 0;
          try {
            qty = parse_qty(row.fields[5]);
          } catch (...) {
            ok = false;
            reason = "bad_qty";
          }
          if (ok && qty <= 0) {
            ok = false;
            ++st.qty_non_positive;
            reason = "qty_non_positive";
          }
        }
      }

      if (ok) {
        if (live_orders.contains(oid)) {
          ok = false;
          ++st.duplicate_order_id;
          reason = "duplicate_order_id";
        } else {
          live_orders.insert(oid);
        }
      }
    } else if (type == "MKT") {
      if (row.fields.size() < 5) {
        ok = false;
        reason = "mkt_missing_fields";
      } else {
        if (trim(row.fields[3]).empty()) {
          ok = false;
          ++st.side_missing;
          reason = "side_missing";
        }
        if (ok) {
          try {
            (void)parse_side(row.fields[3]);
          } catch (...) {
            ok = false;
            reason = "bad_side";
          }
        }
        if (ok) {
          Qty qty = 0;
          try {
            qty = parse_qty(row.fields[4]);
          } catch (...) {
            ok = false;
            reason = "bad_qty";
          }
          if (ok && qty <= 0) {
            ok = false;
            ++st.qty_non_positive;
            reason = "qty_non_positive";
          }
        }
      }

      if (ok) {
        if (live_orders.contains(oid)) {
          ok = false;
          ++st.duplicate_order_id;
          reason = "duplicate_order_id";
        }
      }
    } else if (type == "CXL") {
      if (ok) {
        auto it = live_orders.find(oid);
        if (it == live_orders.end()) {
          ok = false;
          ++st.cancel_missing;
          reason = "cancel_missing";
        } else {
          live_orders.erase(it);
        }
      }
    } else {
      ok = false;
      reason = "unknown_type";
    }

    if (ok) {
      ++st.ok;
    } else {
      ++st.bad;
      if (bad_printed < max_bad_lines) {
        fout << "[BAD] line=" << st.lines << " reason=" << reason << " raw=" << row.buffer << "\n";
        ++bad_printed;
      }
    }
  }

  fout << "\nSummary\n";
  fout << "lines: " << st.lines << "\n";
  fout << "ok: " << st.ok << "\n";
  fout << "bad: " << st.bad << "\n";
  fout << "type_lmt: " << st.lmt << "\n";
  fout << "type_mkt: " << st.mkt << "\n";
  fout << "type_cxl: " << st.cxl << "\n";
  fout << "type_unknown: " << st.unknown << "\n";
  fout << "ts_non_monotonic: " << st.ts_non_monotonic << "\n";
  fout << "qty_non_positive: " << st.qty_non_positive << "\n";
  fout << "price_missing: " << st.price_missing << "\n";
  fout << "side_missing: " << st.side_missing << "\n";
  fout << "duplicate_order_id: " << st.duplicate_order_id << "\n";
  fout << "cancel_missing: " << st.cancel_missing << "\n";
  fout << "open_orders_end: " << live_orders.size() << "\n";

  return st;
}

}  // namespace ob
