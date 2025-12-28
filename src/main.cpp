#include "analytics.hpp"
#include "engine.hpp"
#include "types.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ob {

static std::string require_arg(int& i, int argc, char** argv) {
  if (i + 1 >= argc) throw std::runtime_error("missing value for argument");
  return std::string(argv[++i]);
}

static void usage() {
  std::cout
      << "ob - order book simulator and microstructure analytics\n\n"
      << "Commands:\n"
      << "  ob generate --out events.csv [--n 200000] [--seed 42] [--start-price 100.00] [--tick 0.01]\n"
      << "  ob validate --events events.csv --out report.txt [--max-bad-lines 50]\n"
      << "  ob simulate --events events.csv --trades trades.csv --snapshots snapshots.csv [--snapshot-every 100] [--depth-levels 5]\n"
      << "  ob analyze --trades trades.csv --snapshots snapshots.csv --out analysis.txt [--out-csv analysis.csv]\n";
}

}  // namespace ob

int main(int argc, char** argv) {
  try {
    if (argc < 2) {
      ob::usage();
      return 1;
    }

    std::string cmd = argv[1];

    if (cmd == "generate") {
      std::string out;
      std::size_t n = 200000;
      std::uint64_t seed = 42;
      ob::Price start_price = ob::parse_price_micros("100.00");
      ob::Price tick = ob::parse_price_micros("0.01");

      for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--out") {
          out = ob::require_arg(i, argc, argv);
        } else if (a == "--n") {
          n = static_cast<std::size_t>(std::stoull(ob::require_arg(i, argc, argv)));
        } else if (a == "--seed") {
          seed = static_cast<std::uint64_t>(std::stoull(ob::require_arg(i, argc, argv)));
        } else if (a == "--start-price") {
          start_price = ob::parse_price_micros(ob::require_arg(i, argc, argv));
        } else if (a == "--tick") {
          tick = ob::parse_price_micros(ob::require_arg(i, argc, argv));
        } else if (a == "--help") {
          ob::usage();
          return 0;
        } else {
          throw std::runtime_error("unknown argument");
        }
      }

      if (out.empty()) throw std::runtime_error("--out required");
      ob::generate_synthetic_events(out, n, seed, start_price, tick);
      std::cout << "generated: " << out << "\n";
      return 0;
    }

    if (cmd == "simulate") {
      std::string events;
      std::string trades;
      std::string snaps;
      ob::SimConfig cfg;
      cfg.snapshot_every = 100;
      cfg.depth_levels = 5;

      for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--events") {
          events = ob::require_arg(i, argc, argv);
        } else if (a == "--trades") {
          trades = ob::require_arg(i, argc, argv);
        } else if (a == "--snapshots") {
          snaps = ob::require_arg(i, argc, argv);
        } else if (a == "--snapshot-every") {
          cfg.snapshot_every = static_cast<std::size_t>(std::stoull(ob::require_arg(i, argc, argv)));
        } else if (a == "--depth-levels") {
          cfg.depth_levels = static_cast<std::size_t>(std::stoull(ob::require_arg(i, argc, argv)));
        } else if (a == "--help") {
          ob::usage();
          return 0;
        } else {
          throw std::runtime_error("unknown argument");
        }
      }

      if (events.empty() || trades.empty() || snaps.empty()) throw std::runtime_error("missing required path");
      auto stats = ob::run_simulation(events, trades, snaps, cfg);
      std::cout << "events: " << stats.events << "\n";
      std::cout << "trades: " << stats.trades << "\n";
      std::cout << "cancels_ok: " << stats.cancels_ok << "\n";
      std::cout << "cancels_miss: " << stats.cancels_miss << "\n";
      return 0;
    }

    if (cmd == "validate") {
      std::string events;
      std::string out;
      std::size_t max_bad = 50;

      for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--events") {
          events = ob::require_arg(i, argc, argv);
        } else if (a == "--out") {
          out = ob::require_arg(i, argc, argv);
        } else if (a == "--max-bad-lines") {
          max_bad = static_cast<std::size_t>(std::stoull(ob::require_arg(i, argc, argv)));
        } else if (a == "--help") {
          ob::usage();
          return 0;
        } else {
          throw std::runtime_error("unknown argument");
        }
      }

      if (events.empty() || out.empty()) throw std::runtime_error("missing required path");
      auto st = ob::validate_events(events, out, max_bad);
      std::cout << "report: " << out << "\n";
      std::cout << "lines: " << st.lines << "\n";
      std::cout << "ok: " << st.ok << "\n";
      std::cout << "bad: " << st.bad << "\n";
      return st.bad == 0 ? 0 : 3;
    }

    if (cmd == "analyze") {
      std::string trades;
      std::string snaps;
      std::string out;
      std::string out_csv;
      ob::AnalysisConfig cfg;

      for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--trades") {
          trades = ob::require_arg(i, argc, argv);
        } else if (a == "--snapshots") {
          snaps = ob::require_arg(i, argc, argv);
        } else if (a == "--out") {
          out = ob::require_arg(i, argc, argv);
        } else if (a == "--out-csv") {
          out_csv = ob::require_arg(i, argc, argv);
        } else if (a == "--help") {
          ob::usage();
          return 0;
        } else {
          throw std::runtime_error("unknown argument");
        }
      }

      if (trades.empty() || snaps.empty() || out.empty()) throw std::runtime_error("missing required path");
      cfg.out_csv_path = out_csv;
      ob::run_analysis(trades, snaps, out, cfg);
      std::cout << "analysis written: " << out << "\n";
      if (!out_csv.empty()) std::cout << "analysis csv written: " << out_csv << "\n";
      return 0;
    }

    if (cmd == "--help" || cmd == "-h") {
      ob::usage();
      return 0;
    }

    throw std::runtime_error("unknown command");
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }
}
