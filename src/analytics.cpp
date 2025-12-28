#include "analytics.hpp"

#include "csv.hpp"
#include "types.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace ob {

struct RunningStats {
  std::size_t n = 0;
  long double mean = 0.0L;
  long double m2 = 0.0L;
  long double min = std::numeric_limits<long double>::infinity();
  long double max = -std::numeric_limits<long double>::infinity();

  void push(long double x) {
    ++n;
    long double delta = x - mean;
    mean += delta / static_cast<long double>(n);
    long double delta2 = x - mean;
    m2 += delta * delta2;
    if (x < min) min = x;
    if (x > max) max = x;
  }

  long double variance() const { return (n > 1) ? (m2 / static_cast<long double>(n - 1)) : 0.0L; }
  long double stddev() const { return std::sqrt(variance()); }
};

struct RunningCov {
  std::size_t n = 0;
  long double mean_x = 0.0L;
  long double mean_y = 0.0L;
  long double c = 0.0L;
  long double m2x = 0.0L;
  long double m2y = 0.0L;

  void push(long double x, long double y) {
    ++n;
    long double dx = x - mean_x;
    mean_x += dx / static_cast<long double>(n);
    long double dy = y - mean_y;
    mean_y += dy / static_cast<long double>(n);
    c += dx * (y - mean_y);
    m2x += dx * (x - mean_x);
    m2y += dy * (y - mean_y);
  }

  long double corr() const {
    if (n < 2) return 0.0L;
    long double vx = m2x / static_cast<long double>(n - 1);
    long double vy = m2y / static_cast<long double>(n - 1);
    if (vx <= 0.0L || vy <= 0.0L) return 0.0L;
    long double cov = c / static_cast<long double>(n - 1);
    return cov / (std::sqrt(vx) * std::sqrt(vy));
  }
};

struct Histogram {
  long double min_x = 0.0L;
  long double max_x = 1.0L;
  std::size_t bins = 10;
  std::vector<std::uint64_t> counts;

  Histogram(long double minv, long double maxv, std::size_t b) : min_x(minv), max_x(maxv), bins(b), counts(b, 0) {}

  void push(long double x) {
    if (!(x >= min_x && x <= max_x) || bins == 0) return;
    long double t = (x - min_x) / (max_x - min_x);
    std::size_t idx = static_cast<std::size_t>(t * static_cast<long double>(bins));
    if (idx >= bins) idx = bins - 1;
    ++counts[idx];
  }

  std::uint64_t total() const {
    std::uint64_t s = 0;
    for (auto c : counts) s += c;
    return s;
  }

  long double approx_quantile(long double q) const {
    if (bins == 0) return std::numeric_limits<long double>::quiet_NaN();
    if (q <= 0.0L) return min_x;
    if (q >= 1.0L) return max_x;
    std::uint64_t tot = total();
    if (tot == 0) return std::numeric_limits<long double>::quiet_NaN();
    std::uint64_t target = static_cast<std::uint64_t>(std::ceil(q * static_cast<long double>(tot)));
    std::uint64_t acc = 0;
    for (std::size_t i = 0; i < bins; ++i) {
      acc += counts[i];
      if (acc >= target) {
        long double left = min_x + (max_x - min_x) * (static_cast<long double>(i) / static_cast<long double>(bins));
        long double right = min_x + (max_x - min_x) * (static_cast<long double>(i + 1) / static_cast<long double>(bins));
        return (left + right) / 2.0L;
      }
    }
    return max_x;
  }
};

static double to_double_price(std::string_view s) {
  if (s.empty()) return std::numeric_limits<double>::quiet_NaN();
  auto p = parse_price_micros(s);
  return static_cast<double>(p) / 1'000'000.0;
}

static double safe_log_return(double prev, double cur) {
  if (!std::isfinite(prev) || !std::isfinite(cur) || prev <= 0.0 || cur <= 0.0) return 0.0;
  return std::log(cur / prev);
}

void run_analysis(const std::string& trades_csv_path, const std::string& snapshots_csv_path, const std::string& out_path,
                  const AnalysisConfig& cfg) {
  std::ifstream ftr(trades_csv_path);
  if (!ftr) throw std::runtime_error("failed to open trades csv");
  std::ifstream fsn(snapshots_csv_path);
  if (!fsn) throw std::runtime_error("failed to open snapshots csv");
  std::ofstream fout(out_path);
  if (!fout) throw std::runtime_error("failed to open analysis output");

  std::ofstream fout_csv;
  if (!cfg.out_csv_path.empty()) {
    fout_csv.open(cfg.out_csv_path);
    if (!fout_csv) throw std::runtime_error("failed to open analysis csv output");
    fout_csv << "key,value\n";
  }

  CsvReader rtr(ftr);
  CsvReader rsn(fsn);
  CsvRowView row;

  bool first = true;
  std::size_t trade_count = 0;
  double total_qty = 0.0;
  double notional = 0.0;
  double buy_qty = 0.0;
  double sell_qty = 0.0;

  RunningStats trade_qty_stats;
  Histogram trade_qty_hist(0.0L, 200.0L, 40);
  Histogram trade_px_hist(0.0L, 500.0L, 50);

  while (rtr.read_row(row)) {
    if (first) {
      first = false;
      if (!row.fields.empty() && row.fields[0] == "ts") continue;
    }
    if (cfg.max_lines != 0 && trade_count >= cfg.max_lines) break;
    if (row.fields.size() < 6) throw std::runtime_error("bad trades row");

    std::string_view taker_side = row.fields[3];
    double price = to_double_price(row.fields[4]);
    double qty = static_cast<double>(parse_qty(row.fields[5]));
    ++trade_count;
    total_qty += qty;
    notional += qty * price;
    trade_qty_stats.push(qty);
    trade_qty_hist.push(qty);
    if (std::isfinite(price)) trade_px_hist.push(price);
    if (taker_side == "B")
      buy_qty += qty;
    else
      sell_qty += qty;
  }

  bool sn_first = true;
  std::size_t snap_count = 0;
  double prev_mid = std::numeric_limits<double>::quiet_NaN();
  RunningStats ret_stats;
  RunningStats spread_stats;
  Histogram spread_hist(0.0L, 1.0L, 100);
  long double sum_r2 = 0.0L;

  long double ofi_sum = 0.0L;
  RunningStats ofi_stats;
  std::optional<long double> last_ofi;

  double prev_bid = std::numeric_limits<double>::quiet_NaN();
  double prev_ask = std::numeric_limits<double>::quiet_NaN();
  double prev_bid_sz = 0.0;
  double prev_ask_sz = 0.0;

  std::optional<long double> prev_ret;
  RunningCov ret_autocov;
  RunningCov ofi_ret_corr;

  long double depth5_bid_sum = 0.0L;
  long double depth5_ask_sum = 0.0L;
  std::size_t depth5_n = 0;

  while (rsn.read_row(row)) {
    if (sn_first) {
      sn_first = false;
      if (!row.fields.empty() && row.fields[0] == "ts") continue;
    }
    if (cfg.max_lines != 0 && snap_count >= cfg.max_lines) break;
    if (row.fields.size() < 8) throw std::runtime_error("bad snapshots row");

    bool extended = row.fields.size() >= 14;
    double bid = to_double_price(row.fields[1]);
    double ask = to_double_price(row.fields[2]);
    double mid = to_double_price(row.fields[3]);
    double spr = to_double_price(row.fields[4]);
    double bid_sz = static_cast<double>(parse_qty(row.fields[5]));
    double ask_sz = static_cast<double>(parse_qty(row.fields[6]));

    if (std::isfinite(spr)) {
      spread_stats.push(spr);
      spread_hist.push(spr);
    }

    std::optional<long double> step_ret;
    if (std::isfinite(prev_mid) && std::isfinite(mid)) {
      double r = safe_log_return(prev_mid, mid);
      sum_r2 += static_cast<long double>(r) * static_cast<long double>(r);
      ret_stats.push(r);
      if (prev_ret) ret_autocov.push(*prev_ret, r);
      prev_ret = r;
      step_ret = static_cast<long double>(r);
    }
    prev_mid = mid;

    std::optional<long double> step_ofi;
    if (std::isfinite(prev_bid) && std::isfinite(prev_ask) && std::isfinite(bid) && std::isfinite(ask)) {
      long double ofi = 0.0L;
      if (bid > prev_bid)
        ofi += static_cast<long double>(bid_sz);
      else if (bid < prev_bid)
        ofi -= static_cast<long double>(prev_bid_sz);
      else
        ofi += static_cast<long double>(bid_sz - prev_bid_sz);

      if (ask < prev_ask)
        ofi -= static_cast<long double>(ask_sz);
      else if (ask > prev_ask)
        ofi += static_cast<long double>(prev_ask_sz);
      else
        ofi -= static_cast<long double>(ask_sz - prev_ask_sz);

      ofi_sum += ofi;
      ofi_stats.push(ofi);
      last_ofi = ofi;
      step_ofi = ofi;
    }

    if (step_ret && step_ofi) ofi_ret_corr.push(*step_ofi, *step_ret);

    if (extended) {
      std::size_t base = 14;
      std::size_t depth = 0;
      if (row.fields.size() >= base && (row.fields.size() - base) % 6 == 0) {
        depth = (row.fields.size() - base) / 6;
      }

      long double bid_sum = 0.0L;
      long double ask_sum = 0.0L;
      std::size_t k = std::min<std::size_t>(5, depth);
      for (std::size_t i = 0; i < k; ++i) {
        std::size_t bi = base + i * 3;
        std::size_t ai = base + depth * 3 + i * 3;
        if (bi + 1 < row.fields.size() && !row.fields[bi + 1].empty()) bid_sum += static_cast<long double>(parse_qty(row.fields[bi + 1]));
        if (ai + 1 < row.fields.size() && !row.fields[ai + 1].empty()) ask_sum += static_cast<long double>(parse_qty(row.fields[ai + 1]));
      }
      depth5_bid_sum += bid_sum;
      depth5_ask_sum += ask_sum;
      ++depth5_n;
    }

    prev_bid = bid;
    prev_ask = ask;
    prev_bid_sz = bid_sz;
    prev_ask_sz = ask_sz;

    ++snap_count;
  }

  double vwap = (total_qty > 0.0) ? (notional / total_qty) : 0.0;
  double rv = std::sqrt(static_cast<double>(sum_r2));
  double mean_spread = (spread_stats.n > 0) ? static_cast<double>(spread_stats.mean) : 0.0;
  double imbalance = (buy_qty + sell_qty > 0.0) ? ((buy_qty - sell_qty) / (buy_qty + sell_qty)) : 0.0;

  fout << "OrderBook Lab Analysis Summary\n";
  fout << "trades: " << trade_count << "\n";
  fout << "total_qty: " << total_qty << "\n";
  fout << "vwap: " << vwap << "\n";
  fout << "taker_imbalance: " << imbalance << "\n";
  fout << "snapshots: " << snap_count << "\n";
  fout << "mean_spread: " << mean_spread << "\n";
  fout << "spread_std: " << static_cast<double>(spread_stats.stddev()) << "\n";
  if (spread_stats.n > 0) {
    fout << "spread_min: " << static_cast<double>(spread_stats.min) << "\n";
    fout << "spread_max: " << static_cast<double>(spread_stats.max) << "\n";
    fout << "spread_p50_approx: " << static_cast<double>(spread_hist.approx_quantile(0.50L)) << "\n";
    fout << "spread_p90_approx: " << static_cast<double>(spread_hist.approx_quantile(0.90L)) << "\n";
    fout << "spread_p99_approx: " << static_cast<double>(spread_hist.approx_quantile(0.99L)) << "\n";
  }
  fout << "realized_vol(log_return_rms): " << rv << "\n";
  fout << "return_mean: " << static_cast<double>(ret_stats.mean) << "\n";
  fout << "return_std: " << static_cast<double>(ret_stats.stddev()) << "\n";
  fout << "return_autocorr_lag1: " << static_cast<double>(ret_autocov.corr()) << "\n";
  fout << "ofi_sum_l1: " << static_cast<double>(ofi_sum) << "\n";
  fout << "ofi_mean_l1: " << static_cast<double>(ofi_stats.mean) << "\n";
  fout << "ofi_std_l1: " << static_cast<double>(ofi_stats.stddev()) << "\n";
  fout << "ofi_return_corr: " << static_cast<double>(ofi_ret_corr.corr()) << "\n";
  if (last_ofi) fout << "last_ofi_l1: " << static_cast<double>(*last_ofi) << "\n";
  if (depth5_n > 0) {
    long double b = depth5_bid_sum / static_cast<long double>(depth5_n);
    long double a = depth5_ask_sum / static_cast<long double>(depth5_n);
    long double press = (b + a > 0.0L) ? ((b - a) / (b + a)) : 0.0L;
    fout << "avg_depth5_bid_qty: " << static_cast<double>(b) << "\n";
    fout << "avg_depth5_ask_qty: " << static_cast<double>(a) << "\n";
    fout << "avg_depth5_pressure: " << static_cast<double>(press) << "\n";
  }

  fout << "trade_qty_mean: " << static_cast<double>(trade_qty_stats.mean) << "\n";
  fout << "trade_qty_std: " << static_cast<double>(trade_qty_stats.stddev()) << "\n";
  if (trade_qty_stats.n > 0) {
    fout << "trade_qty_p50_approx: " << static_cast<double>(trade_qty_hist.approx_quantile(0.50L)) << "\n";
    fout << "trade_qty_p90_approx: " << static_cast<double>(trade_qty_hist.approx_quantile(0.90L)) << "\n";
    fout << "trade_qty_p99_approx: " << static_cast<double>(trade_qty_hist.approx_quantile(0.99L)) << "\n";
  }

  if (fout_csv) {
    fout_csv << std::fixed << std::setprecision(10);
    fout_csv << "trades," << trade_count << "\n";
    fout_csv << "total_qty," << total_qty << "\n";
    fout_csv << "vwap," << vwap << "\n";
    fout_csv << "taker_imbalance," << imbalance << "\n";
    fout_csv << "snapshots," << snap_count << "\n";
    fout_csv << "mean_spread," << mean_spread << "\n";
    fout_csv << "spread_std," << static_cast<double>(spread_stats.stddev()) << "\n";
    fout_csv << "realized_vol," << rv << "\n";
    fout_csv << "return_autocorr_lag1," << static_cast<double>(ret_autocov.corr()) << "\n";
    fout_csv << "ofi_sum_l1," << static_cast<double>(ofi_sum) << "\n";
    fout_csv << "ofi_mean_l1," << static_cast<double>(ofi_stats.mean) << "\n";
    fout_csv << "ofi_std_l1," << static_cast<double>(ofi_stats.stddev()) << "\n";
    fout_csv << "ofi_return_corr," << static_cast<double>(ofi_ret_corr.corr()) << "\n";
    if (depth5_n > 0) {
      long double b = depth5_bid_sum / static_cast<long double>(depth5_n);
      long double a = depth5_ask_sum / static_cast<long double>(depth5_n);
      long double press = (b + a > 0.0L) ? ((b - a) / (b + a)) : 0.0L;
      fout_csv << "avg_depth5_bid_qty," << static_cast<double>(b) << "\n";
      fout_csv << "avg_depth5_ask_qty," << static_cast<double>(a) << "\n";
      fout_csv << "avg_depth5_pressure," << static_cast<double>(press) << "\n";
    }
    fout_csv << "trade_qty_mean," << static_cast<double>(trade_qty_stats.mean) << "\n";
    fout_csv << "trade_qty_std," << static_cast<double>(trade_qty_stats.stddev()) << "\n";
    fout_csv << "spread_p50_approx," << static_cast<double>(spread_hist.approx_quantile(0.50L)) << "\n";
    fout_csv << "spread_p90_approx," << static_cast<double>(spread_hist.approx_quantile(0.90L)) << "\n";
    fout_csv << "spread_p99_approx," << static_cast<double>(spread_hist.approx_quantile(0.99L)) << "\n";
    fout_csv << "trade_qty_p50_approx," << static_cast<double>(trade_qty_hist.approx_quantile(0.50L)) << "\n";
    fout_csv << "trade_qty_p90_approx," << static_cast<double>(trade_qty_hist.approx_quantile(0.90L)) << "\n";
    fout_csv << "trade_qty_p99_approx," << static_cast<double>(trade_qty_hist.approx_quantile(0.99L)) << "\n";
  }
}

}  // namespace ob
