#include "order_table.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

void test_insert_and_find() {

    uint64_t order_ref = 12345; // just pick a value.
    book::Order order{0, true, 100, 1234500}; // symbol_index, is_buy, shares, price.

    book::OrderTable table; // object of class OrderTable.

    auto result = table.insert(order_ref, order);
    assert(result == book::OrderTable::InsertResult::Ok);

    book::Order* found = table.find(order_ref);
    assert(found != nullptr);
    assert(found->symbol_index == order.symbol_index);
    assert(found->is_buy       == order.is_buy);
    assert(found->shares       == order.shares);
    assert(found->price        == order.price);

}

void test_find_missing() {

    uint64_t order_ref = 12345;
    book::OrderTable table;

    auto not_found = table.find(order_ref);
    assert(not_found == nullptr);

}

void test_erase() {

    uint64_t order_ref = 12345;
    book::Order order {0, true, 100, 1234500};

    book::OrderTable table;

    auto result = table.insert(order_ref, order);
    assert(result == book::OrderTable::InsertResult::Ok);

    bool is_erased = table.erase(order_ref);
    assert(is_erased == true);

    book::Order* not_found = table.find(order_ref);
    assert(not_found == nullptr);

}

void test_erase_missing() {

    book::OrderTable table;
    uint64_t order_ref = 12345;

    bool is_erased = table.erase(order_ref);
    assert(is_erased == false);

}

void test_already_exists() {

    uint64_t order_ref = 12345;
    book::Order order1 {0, true, 100, 1234500};
    book::Order order2 {1, false, 150, 2345600};

    book::OrderTable table;

    auto result1 = table.insert(order_ref, order1);
    assert(result1 == book::OrderTable::InsertResult::Ok);

    auto result2 = table.insert(order_ref, order2);
    assert(result2 == book::OrderTable::InsertResult::AlreadyExists);

    book::Order* order1_found = table.find(order_ref);
    assert(order1_found != nullptr);
    assert(order1_found->is_buy == order1.is_buy);
    assert(order1_found->price == order1.price);
    assert(order1_found->shares == order1.shares);
    assert(order1_found->symbol_index == order1.symbol_index);

}

size_t local_hash(uint64_t order_ref) {

    uint64_t h = order_ref;

    h ^= (h >> 30);
    h *= 0xbf58476d1ce4e5b9;
    h ^= (h >> 27);
    h *= 0x94d049bb133111eb;
    h ^= (h >> 31);

    return static_cast<size_t>(h);

}

void test_collision() {

    const int SIZE = 1000;

    // declare key-value pairs.
    std::unordered_map<size_t, uint64_t> pairs{};

    uint64_t collided_key1, collided_key2;
    bool found_collision = false;

    // populate key-value pairs.
    for (uint64_t key = 1; key < SIZE; key++) {

        size_t home = local_hash(key) & (book::OrderTable::CAPACITY - 1);

        if (pairs.count(home)) {

            // home is already claimed by pairs[home] -> collision,
            // paired with the current key. Stop here.
            collided_key1 = pairs[home];
            collided_key2 = key;
            found_collision = true;
            break;

        }

        else {
            pairs[home] = key;
        }

    }

    assert(found_collision);

    book::OrderTable table;
    book::Order order1 {0, true, 100, 1234500};
    book::Order order2 {1, false, 150, 2345600};
    
    auto result1 = table.insert(collided_key1, order1);
    assert(result1 == book::OrderTable::InsertResult::Ok);
    
    auto result2 = table.insert(collided_key2, order2);
    assert(result2 == book::OrderTable::InsertResult::Ok);

    book::Order* found1 = table.find(collided_key1);
    assert(found1 != nullptr);
    assert(found1->symbol_index == order1.symbol_index);
    assert(found1->is_buy == order1.is_buy);
    assert(found1->shares == order1.shares);
    assert(found1->price == order1.price);

    book::Order* found2 = table.find(collided_key2);
    assert(found2 != nullptr);
    assert(found2->symbol_index == order2.symbol_index);
    assert(found2->is_buy == order2.is_buy);
    assert(found2->shares == order2.shares);
    assert(found2->price == order2.price);
}

void test_capacity_full() {

    book::OrderTable table;
    book::Order order {0, true, 100, 1234500};

    size_t threshold = static_cast<size_t>(std::ceil(0.9 * book::OrderTable::CAPACITY)); // insert() accepts while count_ < 0.9 * CAPACITY

    for (size_t order_ref = 1; order_ref <= threshold; order_ref++) {

        auto result = table.insert(order_ref, order);
        assert(result == book::OrderTable::InsertResult::Ok);

    } // populate the table up to 90% of its stated capacity.

    // insert one more key -> should return full.
    auto result1 = table.insert( (uint64_t)(threshold+1), order );
    assert(result1 == book::OrderTable::InsertResult::Full);

    auto result2 = table.insert( (uint64_t)(threshold+2), order );
    assert(result2 == book::OrderTable::InsertResult::Full);
    
}

void test_sustained_reuse() {

    uint64_t loop_count_max = 10 * book::OrderTable::CAPACITY;
    book::OrderTable table;
    book::Order order {0, true, 100, 1234500};

    for (uint64_t order_ref = 1; order_ref <= loop_count_max; order_ref++) {

        auto is_inserted = table.insert(order_ref, order);
        assert(is_inserted == book::OrderTable::InsertResult::Ok);

        book::Order* found1 = table.find(order_ref);
        assert(found1 != nullptr);
        assert(found1->is_buy == order.is_buy);
        assert(found1->price == order.price);
        assert(found1->shares == order.shares);
        assert(found1->symbol_index == order.symbol_index);

        bool erased = table.erase(order_ref);
        assert(erased == true);

        book::Order* found2 = table.find(order_ref);
        assert(found2 == nullptr);

    }

}

void test_erase_shifts_chain_across_wraparound() {

    // Three keys sharing the last slot as home: their chain wraps to slots 0 and 1.
    const size_t last = book::OrderTable::CAPACITY - 1;
    std::vector<uint64_t> keys;

    for (uint64_t key = 1; keys.size() < 3; key++) {
        if ((local_hash(key) & (book::OrderTable::CAPACITY - 1)) == last) {
            keys.push_back(key);
        }
    }

    book::OrderTable table;

    for (size_t k = 0; k < keys.size(); k++) {
        auto result = table.insert(keys[k], book::Order{0, true, (uint32_t)(k + 1), 100});
        assert(result == book::OrderTable::InsertResult::Ok);
    }

    // erasing the head must shift the other two back, keeping both findable.
    assert(table.erase(keys[0]) == true);
    assert(table.find(keys[0]) == nullptr);

    for (size_t k = 1; k < keys.size(); k++) {
        book::Order* found = table.find(keys[k]);
        assert(found != nullptr);
        assert(found->shares == k + 1);
    }

    // erasing the middle one leaves the tail findable.
    assert(table.erase(keys[1]) == true);
    book::Order* tail = table.find(keys[2]);
    assert(tail != nullptr);
    assert(tail->shares == 3);

}

static book::Order order_for(uint64_t order_ref) { // contents derived from the key, so find() can be checked

    return book::Order{ (uint8_t)(order_ref % 8), (order_ref & 1) == 0,
                        (uint32_t)(order_ref % 1000 + 1), (uint32_t)(order_ref % 100000) };

}

void test_real_feed_churn() {

    // Mirrors book/real_stream.bin (8 symbols, 30 Dec 2019): ~3.2M adds, ~3.0M deletes,
    // live orders steady near 89k (~1/3 of CAPACITY), order refs rising with gaps.
    // With tombstones, empty slots fell to 3 by 5.5M messages and probes degraded ~300x.

    const size_t   LIVE  = book::OrderTable::CAPACITY / 3;
    const uint64_t STEPS = 8 * book::OrderTable::CAPACITY;

    book::OrderTable      table;
    std::vector<uint64_t> live;
    live.reserve(LIVE + 1);

    uint64_t rng       = 0x9e3779b97f4a7c15; // fixed seed: deterministic
    uint64_t order_ref = 0;

    auto next = [&rng]() {
        rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; // xorshift64
        return rng;
    };

    auto verify_live = [&]() {
        for (uint64_t ref : live) {
            book::Order* found = table.find(ref);
            assert(found != nullptr);
            assert(found->shares == order_for(ref).shares);
            assert(found->price  == order_for(ref).price);
        }
    };

    for (uint64_t step = 0; step < STEPS; step++) {

        order_ref += 1 + next() % 64;

        auto inserted = table.insert(order_ref, order_for(order_ref));
        assert(inserted == book::OrderTable::InsertResult::Ok);
        live.push_back(order_ref);

        if (live.size() > LIVE) { // steady state: one delete per add, random victim

            size_t   victim_idx = next() % live.size();
            uint64_t victim     = live[victim_idx];

            assert(table.erase(victim) == true);
            assert(table.find(victim) == nullptr);

            live[victim_idx] = live.back();
            live.pop_back();

        }

        if (step % book::OrderTable::CAPACITY == 0) {
            verify_live();
        }

    }

    verify_live();

}

int main () {

    test_insert_and_find();
    test_find_missing();
    test_erase();
    test_erase_missing();
    test_already_exists();
    test_collision();
    test_capacity_full();
    test_sustained_reuse();
    test_erase_shifts_chain_across_wraparound();
    test_real_feed_churn();

    puts("all Order Table tests passed.\n");
    return 0;
}