#include "order_book.hpp"
#include "itch_decoder.hpp"
#include <fstream>
#include <iostream>
#include <chrono>
#include <vector>
#include <algorithm>

std::chrono::nanoseconds percentile_value (const std::vector<std::chrono::nanoseconds>& nanosecond_durations, double percentile) { // the helper assumes the vector is sorted, non-empty, and that percentile is between 0 and 100.

    size_t n                 = nanosecond_durations.size();
    size_t percentile_index  = (percentile / (double)100) * (n - 1);

    return nanosecond_durations[percentile_index];

}

// Two passes over the file, each with a fresh book:
//   1. end to end: decode_each() + apply() with no per-message timers -> throughput.
//   2. apply() alone, timed per message -> latency percentiles.
int main(int argc, char* argv[]) {

    if (argc != 2) {
        std::cerr << "usage: order_book_latency <stream.bin>\n"; // reads the file twice, so no stdin.
        return 1;
    }

    using clock = std::chrono::steady_clock;

    // Pass 1: end to end.
    {
        std::ifstream f(argv[1], std::ios::binary);

        if (!f) {
            std::cerr << "order_book_latency: cannot open " << argv[1] << "\n";
            return 1;
        }

        book::OrderBook order_book{};
        size_t message_count = 0;

        auto start = clock::now();

        itch::decode_each(f, [&](const itch::DecodedMessage& message) {
            order_book.apply(message);
            message_count++;
        });

        double seconds = std::chrono::duration<double>(clock::now() - start).count();

        std::cout << "end to end:   " << message_count << " messages in " << seconds << " s ("
                  << (seconds > 0 ? message_count / seconds / 1e6 : 0) << "M msg/s, decode + apply)\n";
    }

    // Pass 2: apply() latency.
    std::ifstream f(argv[1], std::ios::binary);

    book::OrderBook order_book{};

    clock::time_point start_time;
    clock::time_point end_time;
    bool fired = false;

    std::vector<std::chrono::nanoseconds> nanosecond_durations;

    // The callback only reads the clock; the sample is stored after apply() returns,
    // so vector growth never lands inside a timed interval.
    order_book.set_callback([&](const book::BookUpdate&) {
        end_time = clock::now();
        fired = true;
    });

    itch::decode_each(f, [&](const itch::DecodedMessage& message) {

        fired = false;
        start_time = clock::now();
        order_book.apply(message);

        if (fired) {
            nanosecond_durations.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end_time - start_time));
        }

    });

    // sort nanosecond_durations
    std::sort(nanosecond_durations.begin(), nanosecond_durations.end());

    if (nanosecond_durations.size() != 0) {
        std::cout << "p50:          " << percentile_value(nanosecond_durations, 50).count()            << "ns\n";
        std::cout << "p90:          " << percentile_value(nanosecond_durations, 90).count()            << "ns\n";
        std::cout << "p99:          " << percentile_value(nanosecond_durations, 99).count()            << "ns\n";
        std::cout << "min:          " << nanosecond_durations[0].count()                               << "ns\n";
        std::cout << "max:          " << nanosecond_durations[nanosecond_durations.size() - 1].count() << "ns\n";
        std::cout << "sample count: " << nanosecond_durations.size()                                   << "\n"  ;
    }

    else {
        std::cout << "no samples are present.\n";
    }
    
    return 0;

}
