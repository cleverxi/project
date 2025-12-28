#include "order_book.hpp"
#include "types.hpp"
#include "engine.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>

static int failures = 0;

static void check(bool ok, const char* expr, int line) {
  if (ok) return;
  ++failures;
  std::cerr << "check failed at line " << line << ": " << expr << "\n";
}

#define CHECK(x) check((x), #x, __LINE__)

int main() {
  using namespace ob;

  {
    CHECK(parse_price_micros("1") == 1'000'000);
    CHECK(parse_price_micros("1.0") == 1'000'000);
    CHECK(parse_price_micros("1.000001") == 1'000'001);
    CHECK(parse_price_micros("0.01") == 10'000);
    CHECK(format_price_micros(parse_price_micros("123.4500")) == "123.45");
  }

  {
    OrderBook book;
    auto t0 = book.add_limit(1, 1, Side::Sell, parse_price_micros("100.00"), 10);
    CHECK(t0.empty());
    CHECK(book.order_count() == 1);

    auto t1 = book.add_limit(2, 2, Side::Buy, parse_price_micros("100.00"), 4);
    CHECK(t1.size() == 1);
    CHECK(t1[0].qty == 4);
    CHECK(t1[0].maker_order_id == 1);
    CHECK(book.order_count() == 1);

    auto q = book.best_quote();
    CHECK(!q.best_bid.has_value());
    CHECK(q.best_ask.has_value());
    CHECK(*q.best_ask == parse_price_micros("100.00"));
  }

  {
    OrderBook book;
    book.add_limit(1, 1, Side::Sell, parse_price_micros("101.00"), 5);
    book.add_limit(2, 2, Side::Sell, parse_price_micros("101.00"), 6);
    auto t = book.add_market(3, 3, Side::Buy, 8);
    CHECK(t.size() == 2);
    CHECK(t[0].maker_order_id == 1);
    CHECK(t[0].qty == 5);
    CHECK(t[1].maker_order_id == 2);
    CHECK(t[1].qty == 3);
    CHECK(book.order_count() == 1);
  }

  {
    OrderBook book;
    book.add_limit(1, 1, Side::Buy, parse_price_micros("99.50"), 10);
    CHECK(book.cancel(1));
    CHECK(book.order_count() == 0);
    CHECK(!book.cancel(1));
  }

  {
    OrderBook book;
    book.add_limit(1, 1, Side::Buy, parse_price_micros("100.00"), 4);
    book.add_limit(2, 2, Side::Buy, parse_price_micros("100.00"), 6);
    book.add_limit(3, 3, Side::Buy, parse_price_micros("99.99"), 10);
    book.add_limit(4, 4, Side::Sell, parse_price_micros("100.01"), 3);
    book.add_limit(5, 5, Side::Sell, parse_price_micros("100.02"), 7);

    auto bids = book.top_levels(Side::Buy, 5);
    CHECK(bids.size() == 2);
    CHECK(bids[0].price_micros == parse_price_micros("100.00"));
    CHECK(bids[0].total_qty == 10);
    CHECK(bids[0].order_count == 2);
    CHECK(bids[1].price_micros == parse_price_micros("99.99"));
    CHECK(bids[1].total_qty == 10);
    CHECK(bids[1].order_count == 1);

    auto asks = book.top_levels(Side::Sell, 5);
    CHECK(asks.size() == 2);
    CHECK(asks[0].price_micros == parse_price_micros("100.01"));
    CHECK(asks[0].total_qty == 3);

    auto mid = book.mid_price_micros();
    CHECK(mid.has_value());
    CHECK(*mid == parse_price_micros("100.005"));
    CHECK(book.level_count(Side::Buy) == 2);
    CHECK(book.level_count(Side::Sell) == 2);
  }

  {
    const char* events_path = "tmp_events.csv";
    const char* report_path = "tmp_report.txt";

    {
      std::ofstream f(events_path);
      f << "ts,type,order_id,side,price,qty\n";
      f << "0,LMT,1,B,100.00,10\n";
      f << "1,LMT,2,S,100.01,5\n";
      f << "2,CXL,1,,,\n";
      f << "3,MKT,3,B,,7\n";
    }

    auto st = validate_events(events_path, report_path, 10);
    CHECK(st.bad == 0);
    CHECK(st.ok == st.lines);

    {
      std::ifstream r(report_path);
      CHECK(static_cast<bool>(r));
    }
  }

  {
    const char* events_path = "tmp_events_bad.csv";
    const char* report_path = "tmp_report_bad.txt";

    {
      std::ofstream f(events_path);
      f << "ts,type,order_id,side,price,qty\n";
      f << "0,LMT,1,B,100.00,10\n";
      f << "0,LMT,1,S,100.01,5\n";
      f << "2,CXL,999,,,\n";
      f << "1,MKT,2,B,,-3\n";
      f << "3,XXX,3,B,100.00,1\n";
    }

    auto st = validate_events(events_path, report_path, 10);
    CHECK(st.bad > 0);
    CHECK(st.duplicate_order_id > 0);
    CHECK(st.cancel_missing > 0);
    CHECK(st.qty_non_positive > 0);
    CHECK(st.unknown > 0);
    CHECK(st.ts_non_monotonic > 0);
  }

  if (failures == 0) {
    std::cout << "all tests passed\n";
    return 0;
  }
  return 1;
}
