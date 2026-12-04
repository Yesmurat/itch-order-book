# Nasdaq ITCH 5.0 Feed Parser and Limit Order Book

A C++17 feed handler that decodes Nasdaq TotalView ITCH 5.0 messages and rebuilds a live limit order book from them. No external dependencies.

## Results

Replayed a full real trading day: Nasdaq's 30 Dec 2019 feed, filtered to 8 symbols (AAPL, MSFT, NVDA, AMD, INTC, MU, QCOM, AVGO).

| | |
|---|---|
| Messages replayed | 6,845,476, with **zero errors** |
| End to end, decode + book | 1.7-2.3 s for the day (~3-4M messages/s), 13 MB peak memory |
| Book update latency | p50 ~120-185 ns, p99 ~0.75-0.9 us |
| Tests | 51 tests across 4 suites |

Single-threaded, Release build, measured on an untuned development machine. Methodology and caveats: [DETAILS.md](DETAILS.md#latency).

## How it works

```
  [2-byte length][ITCH message] blocks
    -> src/itch_decoder.hpp    decode_each()  bytes -> DecodedMessage, one at a time
    -> src/order_book.hpp      apply()        dispatch on message type
         +-- src/order_table.hpp    order_ref -> {symbol, side, shares, price}
         +-- src/price_book.hpp     sorted {price, aggregate_shares}, best first
         v
       BookUpdate callback
```

After an Add, ITCH identifies an order only by its reference number; price, side and symbol are never repeated. So the book keeps two structures:

- **`OrderTable`**: an open-addressing hash table from order reference to order details. It uses backward-shift deletion: an earlier tombstone version slowed ~300x on real data as deleted slots piled up.
- **`PriceBook`**: one sorted array of price levels per side per symbol, best price first.

Messages are decoded and applied one at a time, so memory stays flat however long the feed. Malformed messages are rejected and counted before they reach the book. Capacities are fixed and sized from the real day's peaks (105,072 live orders, 4,227 price levels on one side).

## Scope

Handles the 9 message types needed to build a book. Not included: trades, auctions, trading halts, and the MoldUDP64 network layer (packet sequencing, gap recovery). It replays a feed; it is not a matching engine. Full list: [DETAILS.md](DETAILS.md#limitations).

## Build and run

```bash
cmake -B build && cmake --build build    # Release by default
ctest --test-dir build

python3 scripts/generate_stream.py large                     # -> data/large_stream.bin
./build/order_book_cli data/large_stream.bin | tail -7       # error counters, all 0
./build/order_book_latency data/large_stream.bin             # throughput + latency percentiles
```

CI builds and tests every push, plus a second run under AddressSanitizer and UndefinedBehaviorSanitizer. To replay real data, see [DETAILS.md](DETAILS.md#real-data).
