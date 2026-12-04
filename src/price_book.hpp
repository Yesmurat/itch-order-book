#pragma once
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>

namespace book {

    struct PriceLevel {
        uint32_t price;
        uint32_t aggregate_shares;
    };

    class PriceBook {

        public:
            static constexpr size_t CAPACITY = 8192;

            enum class UpdateResult {Ok, Full, NotFound, InvalidDecrement};

            PriceBook(bool is_buy_side) : is_buy_{is_buy_side} {}

            UpdateResult increment(uint32_t price, uint32_t shares) {

                // Same half-open search as decrement(); on a miss, lo is the insertion point.
                size_t lo = 0;
                size_t hi = count_;

                while (lo < hi) {

                    size_t mid = lo + (hi - lo) / 2;

                    if (levels_[mid].price == price) { // Target found at mid.
                        levels_[mid].aggregate_shares += shares;
                        return UpdateResult::Ok;
                    }

                    else if (is_better(levels_[mid].price, price)) {
                        lo = mid + 1;
                    }

                    else {
                        hi = mid;
                    }

                }

                // not found.
                if (count_ == CAPACITY) {
                    return UpdateResult::Full;
                }

                // shift everything from lo right by one, then place the new level.
                std::copy_backward(levels_.begin() + lo, levels_.begin() + count_, levels_.begin() + count_ + 1);
                levels_[lo] = {price, shares};

                count_++;
                return UpdateResult::Ok;

            }

            UpdateResult decrement(uint32_t price, uint32_t shares) {

                // Half-open binary search over [lo, hi): unsigned, so no index can go negative.
                size_t lo = 0;
                size_t hi = count_;

                while (lo < hi) {

                    size_t mid = lo + (hi - lo) / 2;

                    if (levels_[mid].price == price) { // Target found at mid.

                        // if shares to subtract is bigger than aggregate shares -> report InvalidDecrement.
                        if (shares > levels_[mid].aggregate_shares) {
                            return UpdateResult::InvalidDecrement;
                        }

                        levels_[mid].aggregate_shares -= shares;

                        if (levels_[mid].aggregate_shares == 0) {

                            // remove this level: shift everything after it left by one.
                            std::copy(levels_.begin() + mid + 1, levels_.begin() + count_, levels_.begin() + mid);

                            count_--;

                        }

                        return UpdateResult::Ok;

                    }

                    else if (is_better(levels_[mid].price, price)) {
                        lo = mid + 1;
                    }

                    else {
                        hi = mid;
                    }

                }

                // not found.
                // something asked to remove from a price this PriceBook was never tracking.
                return UpdateResult::NotFound;

            }

            size_t count() const {
                return count_;
            }

            const PriceLevel* data() const {
                return levels_.data(); // return the pointer to the array.
            }

        private:
            size_t count_ = 0; // how many of slots are actually in use; everything from count_ onward is stale/unused.
            const bool is_buy_;
            std::array<PriceLevel, CAPACITY> levels_{};

            bool is_better(uint32_t a, uint32_t b) const {

                if (is_buy_) {
                    return (a > b);
                }

                else {
                    return (a < b);
                }

            }

    };

}
