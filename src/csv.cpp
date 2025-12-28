#include "csv.hpp"

namespace ob {

CsvReader::CsvReader(std::istream& is) : is_(is) {}

static std::string_view trim(std::string_view s) {
  auto is_space = [](unsigned char c) { return c == ' ' || c == '\t'; };
  while (!s.empty() && is_space(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && is_space(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

static void split_csv_line(std::string& line, std::vector<std::string_view>& out) {
  out.clear();

  std::size_t start = 0;
  for (std::size_t i = 0; i <= line.size(); ++i) {
    if (i == line.size() || line[i] == ',') {
      out.push_back(trim(std::string_view(line.data() + start, i - start)));
      start = i + 1;
    }
  }
}

bool CsvReader::read_row(CsvRowView& out) {
  while (std::getline(is_, line_)) {
    if (!line_.empty() && line_.back() == '\r') line_.pop_back();
    if (trim(line_).empty()) continue;
    if (line_.size() >= 1 && trim(line_).front() == '#') continue;
    out.buffer = line_;
    split_csv_line(out.buffer, out.fields);
    return true;
  }
  return false;
}

std::string csv_escape(std::string_view s) {
  bool need_quotes = false;
  for (char c : s) {
    if (c == ',' || c == '"' || c == '\n' || c == '\r') {
      need_quotes = true;
      break;
    }
  }
  if (!need_quotes) return std::string(s);

  std::string out;
  out.reserve(s.size() + 2);
  out.push_back('"');
  for (char c : s) {
    if (c == '"') out.push_back('"');
    out.push_back(c);
  }
  out.push_back('"');
  return out;
}

}  // namespace ob
