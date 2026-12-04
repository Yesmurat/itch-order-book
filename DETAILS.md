# Details

Design notes, test inventory, and measurement methodology behind the [README](README.md).

## Status

| Component | Tests |
|---|---|
| ITCH decoder, table-driven (`src/itch_decoder.hpp`) | `tests/test_itch_decoder.cpp` - 20 |
| Order table - open-addressing hash, backward-shift deletion (`src/order_table.hpp`) | `tests/test_order_table.cpp` - 10 |
| Price book - sorted bounded array (`src/price_book.hpp`) | `tests/test_price_book.cpp` - 9 |
| Order book engine, all 9 message types (`src/order_book.hpp`) | `tests/test_order_book.cpp` - 12 |
| Book inspection CLI (`apps/order_book_cli.cpp`) | - |
| Decoder inspection CLI (`apps/itch_model_cli.cpp`) | - |
| Throughput and `apply()` latency instrumentation (`apps/order_book_latency.cpp`) | - |
| Test-stream generator (`scripts/generate_stream.py`) | seven error counters read zero across 50,000 messages |
| Real-data filter (`scripts/filter_stream.py`) | seven error counters read zero across 6,845,476 real messages - see Real data |

In scope: the 9 ITCH 5.0 message types needed to build a book - System Event, Stock Directory, Add Order, Add Order with MPID, Order Executed, Order Executed With Price, Order Cancel, Order Delete, Order Replace.

Out of scope: all other message types, and the transport layer. The decoder consumes bare `[2-byte length][ITCH message]` blocks, the framing Nasdaq's historical sample files use - so MoldUDP64 packet handling, gap detection, retransmission requests and A/B feed arbitration are not here.

## Design

ITCH is order-by-order: after an Add, every later message (`E`/`C`/`X`/`D`/`U`) identifies its order by reference number alone and never repeats price, side or symbol. Rebuilding a price ladder therefore needs per-order state, so the book is two structures:

- **`OrderTable`** - open-addressing hash with linear probing, `order_ref -> {symbol_index, is_buy, shares, price}`. The L3 state, so a message carrying only `order_ref=4471822, shares=50` can be resolved to a price level. Deletion is backward-shift: later entries in the probe chain move back into the gap, so no tombstones accumulate. Tombstones did, in an earlier version: a real day's ~3M deletes left 3 empty slots out of 262,144, and `apply()` slowed ~300x.
- **`PriceBook`** - sorted bounded array of `{price, aggregate_shares}`, best first, one per side per symbol. The L2 view, derived from L3. Never tracks which order contributed which shares.

The decoder is stateless: each `DecodedMessage` depends only on its own bytes. All state lives in `OrderBook`.

`OrderBook::apply()` is the single entry point: resolve `stock_locate` to a dense symbol index, dispatch on type, update whichever structure the message affects, fire a `BookUpdate`. Messages the decoder flagged as unknown-type, length-mismatched or truncated are rejected before dispatch and counted, so corrupt input never reaches the book.

`stock_locate` is an arbitrary per-session `uint16_t`, so it cannot index `books_` directly. `scan_locates()` assigns symbol indexes `0..7` first-come-first-served, the first time a locate appears in an `R`, `A` or `F`; `locates_[i]` and `books_[i]` are parallel arrays. A ninth distinct locate is rejected and counted as `locate_capacity_exceeded`. The mapping is session-specific: the same ticker can get a different index on another day.

`BookUpdate` carries the symbol index, the side, that side's best price and shares (`best_price` is 0 when the side is empty), and the `seq_num` of the triggering message. It fires after **every** successful mutation, not only when the best price moves: an Add deep in the book still fires, reporting the unchanged top. It is a "something changed, here is the current top" notification, not a top-of-book *change* feed.

`report_stats()` returns seven counters: `locate_capacity_exceeded`, `order_table_insert_failed`, `unknown_order_ref`, `invalid_reduction`, `invalid_price_decrement`, `price_level_capacity_exceeded`, `malformed_message`.

Fixed capacities, by design: **8 symbols**, **8,192 price levels per side**, **262,144 order slots** (inserts refused past 90%). Sized from the real-data peaks below: 4,227 levels on one side and 105,072 live orders, neither of which the earlier 512 / 65,536 could hold. The order table's 8 MiB lives on the heap, so an `OrderBook` can still be a local variable.

## Limitations

- **A book builder, not a matching engine.** It replays the feed; it never crosses orders or generates fills.
- **No price-time priority within a level.** `PriceBook` collapses each level to `{price, aggregate_shares}`, so FIFO queue position is lost. Normal for a book builder, fatal for a matching engine.
- **A price level's share total is `uint32_t` and wraps past ~4.29B shares.** Not reachable with realistic order sizes. A wrapped level makes later decrements fail; those are counted, and the order table is left unchanged.
- **Stock tickers are discarded.** The book keys off `stock_locate`, so a ladder cannot be traced back to a company.
- No Trade (`P`), cross/auction (`Q`) or halt/LULD/MWCB handling. Single-threaded.

## Build and test

```bash
cmake -B build && cmake --build build
ctest --test-dir build              # 51 tests across 4 suites
```

C++17, no external dependencies. Python 3 is used only by `scripts/generate_stream.py` and `scripts/filter_stream.py`, standard library only.

Layout: library headers in `src/`, command-line tools in `apps/`, Python scripts in `scripts/`, tests in `tests/`. Generated streams go to `data/`, which is gitignored.

The build defaults to Release (`-O3 -DNDEBUG`). The 331 test checks use `CHECK()` from `tests/check.hpp` rather than `assert()`, so they stay live under `NDEBUG`.

CI (`.github/workflows/ci.yml`) runs two jobs on every push: a Release build with `ctest` plus a replay of the synthetic stream that fails if any error counter is non-zero, and a `RelWithDebInfo` build with `ctest` under AddressSanitizer and UndefinedBehaviorSanitizer.

## Streams

No `.bin` files are in the repo; `generate_stream.py` writes them to `data/`, creating it if missing.

```bash
python3 scripts/generate_stream.py sample     # data/sample_stream.bin (4 messages)
python3 scripts/generate_stream.py large      # data/large_stream.bin  (50,000 messages)
./build/order_book_cli data/large_stream.bin | tail -8
```

`order_book_cli` prints a `BookUpdate` per successful mutation, then the seven counters that all should be zero on a well-formed stream, which is the real check that the input exercised book-building rather than error paths.

`itch_model_cli` is the decoder-level counterpart: one line per message with every decoded field and the three error flags, so a framing bug localises to a `seq_num` instead of an aggregate count.

The large stream is driven by a seeded RNG against a live-order pool: the generator mirrors `OrderTable` in its own `order_ref -> (locate, side, shares, price)` dict, so every Cancel, Delete and Replace names an order actually resting on the book. That is what makes the zero-counter check meaningful because a stateless generator would emit mostly dead references and score `unknown_order_ref` on nearly everything.

Prices come from a narrow band per side, so bids never cross asks and levels are revisited rather than created once each. After a 500-message warm-up of pure Adds, branch weights are 40/25/20/15 for Add/Cancel/Delete/Replace, but the realised mix is `A 40.9% / X 20.4% / D 23.9% / U 14.8%`. A partial cancel needs two round lots to leave something behind, so 100-share orders get a Delete instead.

## Real data

`scripts/filter_stream.py` cuts a Nasdaq ITCH 5.0 day file down to what the book replays: 8 symbols and the 9 supported types. Tested on Nasdaq's sample day `12302019.NASDAQ_ITCH50.gz` (30 Dec 2019), not in the repo:

```bash
gunzip -c 12302019.NASDAQ_ITCH50.gz | python3 scripts/filter_stream.py     # -> data/real_stream.bin; -o - for stdout
./build/order_book_cli data/real_stream.bin | tail -7
```

Default symbols: AAPL, MSFT, NVDA, AMD, INTC, MU, QCOM, AVGO. Output: 6,845,476 messages, 207 MB.

| Type | Count |
|---|---|
| `A` Add | 3,152,208 |
| `D` Delete | 3,002,212 |
| `U` Replace | 381,003 |
| `E` Executed | 211,195 |
| `X` Cancel | 83,027 |
| `F` Add with MPID | 12,433 |
| `C` Executed with price | 3,384 |
| `R` / `S` | 8 / 6 |

All seven error counters read zero after the full replay. Peaks: 105,072 live orders (40% of the order table's slots) and 4,227 price levels on one side (52% of a `PriceBook`). Decode + apply over all 6.8M messages takes 1.7-2.3 s, and `apply()`'s time per block of 500,000 messages stays flat from first to last. `order_book_cli` takes ~5 s, mostly printing 29M lines, in 13 MB of memory.

## Latency

To measure latency run the following:
```bash
./build/order_book_latency data/large_stream.bin
```

Two passes over the file, each with a fresh book. The first streams `decode_each()` into `apply()` with no per-message timers and reports end-to-end throughput. The second times `apply()` alone: `steady_clock` is read immediately before `apply()` and again inside the callback, and the sample is stored after `apply()` returns, so storing it never lands inside a timed interval.

Decoding used to build a `std::vector<DecodedMessage>` of the whole file first. At 600 bytes per message that was ~4.1 GB and 9.3 s for the real day, ~5x the book's own time. Streaming each message straight into `apply()` brought `order_book_cli`'s peak memory from 4.9 GB to 13 MB, with byte-identical output.

End to end, decode + apply, Release build:

| | real day (6,845,476 msgs) | synthetic (50,000 msgs) |
| --- | --- | --- |
| total | 1.66 - 2.27 s | 9 - 17 ms |
| throughput | 3.0 - 4.1M msg/s | 2.9 - 5.8M msg/s |

`apply()` alone, eight runs on the real file, 6,845,462 samples each (every message but the 14 `R`/`S`), and twelve on the synthetic stream, 49,992 samples each:

|     | real day (8 symbols)  | synthetic (`data/large_stream.bin`) |
| --- | ---                   | ---                            |
| p50 | 119 - 184 ns          | 76 - 261 ns                    |
| p90 | 369 - 466 ns          | 184 - 521 ns                   |
| p99 | 749 - 922 ns          | 325 - 1422 ns                  |
| min | 32 ns                 | 32 - 33 ns                     |
| max | 1.3 - 10.9 ms         | 37 - 407 us                    |

`min` is the measurement floor, not a result: an empty `now() -> now()` interval costs 43 ns at the median here (32 ns min), so timer overhead is ~25-35% of the real-day p50. Resolving operations this short properly would mean timing batches, not single calls. Treat the median as ~120-185 ns per book update. The synthetic runs spread widely because each is only 50,000 samples, ~10 ms of work. The real day's p90/p99 run higher than the synthetic stream's. It peaks at 4,227 levels per side against the synthetic 10, so a new level shifts far more of the sorted array, and at 105,072 live orders against 8,501.

`max` looks like preemption rather than the book: in three 6.8M-sample real runs, 1-8 samples exceeded 500 us and 27-75 exceeded 100 us (at most 0.001%). Not verified; the book's worst operation, shifting a full 8,192-level ladder (64 KiB), should take microseconds. Untuned development machine under WSL, not a pinned core.

Against an Adds-only stream of the same length (an earlier measurement: `-O2`, 512-level / 65,536-order capacities, decode-all-first tool):

```
mixed      p50 130-250 ns    p90 170-360 ns    p99 360-620 ns
Adds-only  p50  60- 70 ns    p90 180-300 ns    p99 380-540 ns
```

Mixed costs ~2x more at the median (~2.6x once the 22 ns overhead is subtracted from both): `X`/`D`/`U` each do an `OrderTable::find` that Adds skip, the table sits at ~15% load so probes are longer, and `U` is the heaviest path - find, decrement, erase, insert, increment. But the tails are indistinguishable, because every first Add at a new price must insert into the sorted array and shift everything above it. Mixed raises the typical cost; Adds-only raises the worst cost.
