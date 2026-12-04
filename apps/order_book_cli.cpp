#include <fstream>
#include <iostream>
#include "order_book.hpp"
#include "itch_decoder.hpp"

namespace {

    void print(const book::BookUpdate& book_update) {

        std::string buy_or_ask = book_update.is_buy ? "Buy" : "Ask";

        std::cout << "Symbol index of a newly applied message: " << (int) book_update.symbol_index << "\n";
        std::cout << "Is it a Buy or Ask:                      " << buy_or_ask               << "\n";
        std::cout << "The best price in the book:              " << book_update.best_price   << "\n";
        std::cout << "The biggest shares in the book:          " << book_update.best_shares  << "\n";
        std::cout << "Sequence number:                         " << book_update.seq_num      << "\n";

    }

}

int main(int argc, char* argv[]) {

    book::OrderBook order_book{};

    auto callback = [&](const book::BookUpdate& incoming_book_update) {
        print(incoming_book_update);
    };

    order_book.set_callback(callback);

    // decode each message and apply it immediately; nothing is buffered.
    auto apply = [&](const itch::DecodedMessage& message) { order_book.apply(message); };

    if (argc > 1) {

        std::ifstream f(argv[1], std::ios::binary);

        if (!f) {
            std::cerr << "order_book_cli: cannot open " << argv[1] << "\n";
            return 1;
        }

        itch::decode_each(f, apply);

    }

    else { // if no file argument is given.

        itch::decode_each(std::cin, apply);

    }

    // print statistics.
    const book::Stats stats = order_book.report_stats();
    std::cout << "invalid_price_decrement:       " << stats.invalid_price_decrement       << "\n";
    std::cout << "invalid_reduction:             " << stats.invalid_reduction             << "\n";
    std::cout << "locate_capacity_exceeded:      " << stats.locate_capacity_exceeded      << "\n";
    std::cout << "order_table_insert_failed:     " << stats.order_table_insert_failed     << "\n";
    std::cout << "unknown_order_ref:             " << stats.unknown_order_ref             << "\n";
    std::cout << "price_level_capacity_exceeded: " << stats.price_level_capacity_exceeded << "\n";
    std::cout << "malformed_message:             " << stats.malformed_message             << "\n";

    return 0;

}