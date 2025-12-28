#pragma once

#include "types.hpp"

#include <string>

namespace ob {

struct AnalysisConfig {
  std::size_t max_lines = 0;
  std::string out_csv_path;
};

void run_analysis(const std::string& trades_csv_path, const std::string& snapshots_csv_path, const std::string& out_path,
                  const AnalysisConfig& cfg);

}  // namespace ob
