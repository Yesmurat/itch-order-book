#pragma once
#include <cstddef>
#include <vector>
#include <cstdint>

namespace book {

    struct Order
    {
        uint8_t  symbol_index; // 0-7, resolved from stock_locate at Add time
        bool     is_buy;
        uint32_t shares;       // remaining live shares
        uint32_t price;        // raw ITCH integer, 4 implied decimals
    };

    class OrderTable {

        public:
            static constexpr size_t CAPACITY = 262144;

            enum class InsertResult { Ok, Full, AlreadyExists };

            InsertResult insert(uint64_t order_ref, const Order& order) {

                if (count_ >= 0.9 * CAPACITY) {
                    return InsertResult::Full;
                }

                size_t idx = probe(order_ref);

                if (slots_[idx].occupied && slots_[idx].order_ref == order_ref) {
                    return InsertResult::AlreadyExists;
                }

                else {

                    slots_[idx] = {
                        .occupied = true,
                        .order_ref = order_ref,
                        .order = order
                    };

                    count_++;
                    return InsertResult::Ok;

                }

            }

            Order* find(uint64_t order_ref) { // nullptr if not found

                size_t idx = probe(order_ref);

                if (slots_[idx].occupied && slots_[idx].order_ref == order_ref) {
                    return &slots_[idx].order;
                }

                else {
                    return nullptr;
                }
                
            }

            bool erase(uint64_t order_ref) { // true if found and removed

                size_t gap = probe(order_ref);

                if (!slots_[gap].occupied || slots_[gap].order_ref != order_ref) {
                    return false;
                }

                // Backward-shift deletion: pull later chain members into the gap,
                // so no tombstones are left behind to lengthen future probes.
                size_t j = gap;

                while (true) {

                    j = (j + 1) & (CAPACITY - 1);

                    if (!slots_[j].occupied) {
                        break; // end of chain
                    }

                    size_t h = home(slots_[j].order_ref);

                    // slots_[j] must stay if its home lies cyclically in (gap, j]:
                    // moving it to gap would put it before its home.
                    bool must_stay = (gap <= j) ? (gap < h && h <= j)
                                                : (gap < h || h <= j);

                    if (!must_stay) {
                        slots_[gap] = slots_[j];
                        gap = j;
                    }

                }

                slots_[gap] = Slot{};

                count_--;
                return true;

            }

        private:
            struct Slot {
                bool     occupied  = false;
                uint64_t order_ref = 0;
                Order    order{}; // The {} is a default member initializer.
            };

            static size_t hash(uint64_t order_ref) {

                uint64_t h = order_ref;
                h ^= (h >> 30);
                h *= 0xbf58476d1ce4e5b9;
                h ^= (h >> 27);
                h *= 0x94d049bb133111eb;
                h ^= (h >> 31);
                return static_cast<size_t>(h);
            }

            static size_t home(uint64_t order_ref) { // the slot a key's probe starts at
                return hash(order_ref) & (CAPACITY - 1);
            }
            
            std::vector<Slot> slots_ = std::vector<Slot>(CAPACITY); // heap: 8 MiB would overflow the stack
            size_t count_ = 0;
            
            size_t probe(uint64_t order_ref) const { // slot holding order_ref, else the empty slot ending its chain

                size_t i = home(order_ref);

                for (size_t steps = 0 ; steps < CAPACITY; steps++, i = ((i + 1) & (CAPACITY - 1)) ) {

                    if (!slots_[i].occupied || slots_[i].order_ref == order_ref) {
                        return i;
                    }

                }

                return 0; // unreachable: insert()'s 90% cap always leaves an empty slot
            }

    };

} // namespace book