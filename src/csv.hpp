#pragma once

#include <cstddef>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ob {

struct CsvRowView {
  std::string buffer;
  std::vector<std::string_view> fields;
};

class CsvReader {
 public:
  explicit CsvReader(std::istream& is);

  bool read_row(CsvRowView& out);

 private:
  std::istream& is_;
  std::string line_;
};

std::string csv_escape(std::string_view s);

}  // namespace ob

