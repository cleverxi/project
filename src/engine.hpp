#pragma once

#include "order_book.hpp"

#include <iosfwd>
#include <optional>
#include <string>

namespace ob {

struct SimConfig {
  std::size_t snapshot_every = 1;
  std::size_t depth_levels = 5;
};

struct SimStats {
  std::size_t events = 0;
  std::size_t trades = 0;
  std::size_t cancels_ok = 0;
  std::size_t cancels_miss = 0;
};

struct ValidateStats {
  std::size_t lines = 0;
  std::size_t ok = 0;
  std::size_t bad = 0;
  std::size_t lmt = 0;
  std::size_t mkt = 0;
  std::size_t cxl = 0;
  std::size_t unknown = 0;
  std::size_t ts_non_monotonic = 0;
  std::size_t qty_non_positive = 0;
  std::size_t price_missing = 0;
  std::size_t side_missing = 0;
  std::size_t duplicate_order_id = 0;
  std::size_t cancel_missing = 0;
};

SimStats run_simulation(const std::string& events_csv_path, const std::string& trades_csv_path,
                        const std::string& snapshots_csv_path, const SimConfig& cfg);

void generate_synthetic_events(const std::string& out_csv_path, std::size_t n, std::uint64_t seed,
                               Price start_price_micros, Price tick_size_micros);

ValidateStats validate_events(const std::string& events_csv_path, const std::string& out_report_path,
                              std::size_t max_bad_lines = 50);

}  // namespace ob
