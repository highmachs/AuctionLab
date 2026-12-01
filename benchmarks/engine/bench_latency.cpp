#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/matching/matcher.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"

using namespace auctionlab;

namespace {

Order make_bench_order(OrderId id, Side side, PriceTicks px, Quantity qty) {
    Order o;
    o.order_id = id;
    o.participant_id = static_cast<ParticipantId>(id % 200 + 1);
    o.instrument_id = 1001;
    o.arrival_sequence = id;
    o.timestamp_ns = static_cast<TimestampNs>(id * 1000);
    o.side = side;
    o.type = OrderType::LIMIT;
    o.limit_price_ticks = px;
    o.original_quantity = qty;
    o.remaining_quantity = qty;
    o.original_sequence = id;
    o.original_timestamp_ns = o.timestamp_ns;
    return o;
}

void print_percentiles(const char* name, std::vector<double>& ns_samples) {
    std::sort(ns_samples.begin(), ns_samples.end());
    auto pct = [&](double p) {
        size_t idx = static_cast<size_t>(p * static_cast<double>(ns_samples.size() - 1));
        return ns_samples[idx];
    };
    std::cout << std::left << std::setw(22) << name
              << " p50=" << std::setw(7) << std::fixed << std::setprecision(0) << pct(0.50) << "ns"
              << " p90=" << std::setw(7) << pct(0.90) << "ns"
              << " p99=" << std::setw(7) << pct(0.99) << "ns"
              << " p99.9=" << std::setw(7) << pct(0.999) << "ns"
              << " max=" << std::setw(8) << ns_samples.back() << "ns\n";
}

}  // namespace

int main() {
    constexpr size_t N = 50000;
    OrderBook book(1001);
    std::vector<double> insert_ns(N);
    std::vector<double> cancel_ns(N);

    for (size_t i = 0; i < N; ++i) {
        Side s = (i % 2 == 0) ? Side::BUY : Side::SELL;
        PriceTicks px = 30000 + static_cast<PriceTicks>((i % 41) - 20);
        auto ord = make_bench_order(i + 1, s, px, 10);
        auto t0 = std::chrono::steady_clock::now();
        book.insert_order(std::move(ord));
        auto t1 = std::chrono::steady_clock::now();
        insert_ns[i] = std::chrono::duration<double, std::nano>(t1 - t0).count();
    }

    for (size_t i = 0; i < N; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        book.cancel_order(i + 1);
        auto t1 = std::chrono::steady_clock::now();
        cancel_ns[i] = std::chrono::duration<double, std::nano>(t1 - t0).count();
    }

    std::cout << "=== AuctionLab Latency Distribution (N=" << N << ") ===\n";
    print_percentiles("OrderBook::insert", insert_ns);
    print_percentiles("OrderBook::cancel", cancel_ns);
    return 0;
}
