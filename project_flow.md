# Project Flow

**Author:** Yesmurat Sagyndyk
**Date:** September 8th, 2026

> This file explains how the project works as an IO system: what inputs it takes, what outputs it emits, and how it determines the outputs based on the inputs.

## What "book" means in this project

An order book is the standard term for the live record of everyone's outstanding buy and sell orders for one stock, organized by price. Imagine a two-column ladder: bids (buy orders) on one side sorted best-price-first, asks (sell orders) on the other, also best-first. That's literally what an exchange maintains internally, and it's exactly what a feed like ITCH lets you reconstruct on the receiving end by replaying every add/cancel/execute/delete event.

> **"Book"** = "the current state of supply and demand for one stock."

## What "table" means in this project

`OrderTable` isn't part of the book itself — it's plumbing the book-building logic depends on. It's a plain lookup: `order_ref -> {symbol, side, shares, price}`. Nothing more. The reason it has to exist: ITCH messages like Cancel/Delete/Executed only carry an order reference number — never the price or side again — so something has to remember "order 4471822 was a buy of 200 shares at $30.50" from when it was first added, so that a later "cancel order 4471822" message can figure out which price level to reduce.

> **"Table"** here just means "lookup," in the database sense; it's not something a trader would ever look at directly.

## Vocabulary

The two sections above cover "book" and "table" in depth. Here's the rest of the language this project uses, roughly in order from the wire to the book:

| Term | What it means here |
|---|---|
| **Message** | One event from the feed — a transient fact ("order 500 was added"). Decoded into a `DecodedMessage`, handed to `apply()`, then discarded. Nothing about the message itself is kept afterward. |
| **Order** | A standing limit order that persists across *many* messages. One `A`/`F` message creates it; later `E`/`C`/`X`/`D`/`U` messages reference it until it's gone. A message is an event; an order is the thing events happen *to*. |
| **Order reference number** (`order_ref`) | The day-unique ID naming one order. After the Add, every later message about that order carries *only* this — never the price, side, or symbol again. That's the whole reason `OrderTable` has to exist. |
| **Stock** | A traded security — the ticker itself, like `AAPL`. On the wire it's an 8-byte ASCII field. |
| **Symbol** | Used interchangeably with "stock" in this project. |
| **`stock_locate`** | NASDAQ's numeric shorthand for a stock within one session. An arbitrary `uint16_t` carried in the common header of *every* message, so a message can name its stock in 2 bytes instead of 8. |
| **Symbol index** | *Our* number, not NASDAQ's: a slot `0..7` in `books_`. `scan_locates()` assigns these first-come-first-served, because a `stock_locate` can be any value and can't be used directly as an index into an 8-element array. |
| **Bid / Ask** | Buy orders / sell orders. The best bid is the *highest* price; the best ask is the *lowest*. That's why `is_better()` flips its comparison depending on `is_buy_`. |
| **Price level** | All orders resting at one price on one side, collapsed into a single `{price, aggregate_shares}` row. |
| **`SymbolBook`** | One stock's pair of ladders: a bid `PriceBook` and an ask `PriceBook`. `OrderBook` holds 8 of them, one per symbol index. |
| **`BookUpdate`** | What the callback reports after a change: symbol index, side, the new best price and shares on that side, and the `seq_num` of the message that caused it. |

The two distinctions worth holding onto: **message vs. order** (an event vs. the thing events happen to), and **`stock_locate` vs. symbol index** (NASDAQ's arbitrary number vs. our array slot). The IBM and Apple examples below show both in motion.

## What each file does

| File | Role |
|---|---|
| `src/itch_decoder.hpp` | The decoder. Takes raw ITCH bytes and turns them into a `DecodedMessage` struct: message type, order reference, price, shares, etc. A pure translation layer — bytes in, one structured C++ object out. Stateless: decoding one message has no memory of any other message. Knows nothing about "the book" at all. |
| `order_table.hpp` | The lookup table. One table that turns `order_ref` into an actual `Order`, used so that reference-only messages can recover what they need. |
| `price_book.hpp` | The actual "book" in the visual sense. One instance holds a sorted list of `{price, aggregate_shares}` for one side (bids or asks) of one stock — the thing a trader would actually look at: the price ladder. |
| `order_book.hpp` | The orchestrator that connects the other three together. Holds 8 `SymbolBook`s (one per stock, each just a pair of `PriceBook`s — bids and asks), the one shared `OrderTable`, and the `stock_locate -> symbol index` resolver. Its single public method, `apply()`, is the entry point: hand it one `DecodedMessage`, and it figures out, based on message type, what needs to happen to the `OrderTable` and/or the right `PriceBook`. |

## How data actually flows through it all

```
raw ITCH bytes
    → src/itch_decoder.hpp: decode_each() → one DecodedMessage at a time
        → order_book.hpp: OrderBook::apply(DecodedMessage)
            → looks up/updates order_table_ (OrderTable)
            → calls increment()/decrement() on the right PriceBook
                → fires a BookUpdate through the callback, if something changed
```

## A concrete example: two orders at the same price (IBM)

Let's make it as concrete as possible — actual data, actual tables, no abstractions. Say we're tracking IBM (`symbol_index = 0`), and four messages arrive in this order: Add #500, Add #600, Cancel #500, Delete #600.

**Message 1 — Add order #500: buy, 200 shares @ $30**

| `order_table_` (order_ref → data) | |
|---|---|
| 500 | symbol=0, buy, shares=200, price=30 |

| `books_[0].bids` (price → aggregate) | |
|---|---|
| $30 | 200 |

**Message 2 — Add order #600: buy, 150 shares @ $30 (same price, a different order)**

| `order_table_` | |
|---|---|
| 500 | symbol=0, buy, shares=200, price=30 |
| 600 | symbol=0, buy, shares=150, price=30 |

| `books_[0].bids` | |
|---|---|
| $30 | **350** |

This is the key moment: `order_table_` gained a *second row* — it still knows #500 and #600 are two distinct orders. But `books_[0].bids` didn't gain a second row — it just added 150 to the *same* $30 entry, because `PriceBook` never distinguishes who a share belongs to. If you only looked at `PriceBook`, you'd have no way to tell that 350 is actually "200 from one order, 150 from another" — and it doesn't need to, because nothing about a price ladder requires that.

**Message 3 — Cancel #500: reduce by 50 shares**

This message says only `order_ref=500, cancelled_shares=50` — no price, no symbol. `OrderBook` looks up `500` in `order_table_`, learns it's `symbol=0, price=30`, and acts on *only* that:

| `order_table_` | |
|---|---|
| 500 | symbol=0, buy, **shares=150**, price=30 |
| 600 | symbol=0, buy, shares=150, price=30 (untouched) |

| `books_[0].bids` | |
|---|---|
| $30 | **300** (350 − 50) |

Notice `#600`'s row in `order_table_` didn't move at all — the Cancel only touched `#500`'s row. But in `PriceBook`, there's no way to say "subtract this 50 specifically from #500's portion" — there's only one $30 entry, shared by both orders, and it just goes from 350 to 300.

**Message 4 — Delete #600: remove entirely**

Look up `600` → `symbol=0, price=30, shares=150` → decrement `$30` by the *full* 150, then erase `600`'s row:

| `order_table_` | |
|---|---|
| 500 | symbol=0, buy, shares=150, price=30 |
| 600 | *(erased)* |

| `books_[0].bids` | |
|---|---|
| $30 | **150** (300 − 150) |

Final state correctly shows exactly what's left: order #500's 150 shares, and nothing else — even though two different orders passed through that same price level over time.

## A second example: Add order for Apple shares

Say a new Add Order message arrives, this time for Apple: buy, 170 shares @ $30. IBM was already the first distinct symbol seen in this session (registered as `symbol_index = 0` in the example above), so Apple — being the second distinct symbol the feed has ever mentioned — gets assigned `symbol_index = 1` by `scan_locates()`.

**Add order #700: buy, 170 shares @ $30 (Apple)**

| `order_table_` | |
|---|---|
| 700 | symbol=1, buy, shares=170, price=30 |

| `books_[1].bids` | |
|---|---|
| $30 | 170 |

`order_table_` gets a new row, keyed by `order_ref = 700` — that's the key a later Cancel/Execute/Delete message for this same order would use to find it again. `books_[1].bids` gets a brand-new entry at $30, since this is the first order ever seen on Apple's bid side.

One nuance worth calling out: `symbol_index = 1` isn't inherent to Apple — it's just whatever slot `scan_locates()` happened to assign the first time Apple's `stock_locate` showed up. It's arbitrary and session-specific, not a fixed mapping — which is exactly why that resolution step has to happen at all, rather than just using `stock_locate` directly as an array index.

So the relationship in one line: `order_table_` is one row per live order (it can tell #500 and #600 apart, forever, until each is erased); `PriceBook` is one row per price (it only ever sees combined totals, never individual orders). Every message either updates a specific order's row in `order_table_`, or a specific price's row in `PriceBook`, or — as you saw in almost every case you just wrote — both, because the message tells you about one order, but the effect you care about (what the price ladder shows) lives in the other structure. `OrderBook::apply()` is just the code that knows, for each message type, which of those two updates (or both) it needs to perform.

## Where the order book actually lives in the code

A naming trap worth clearing up, because it's the usual source of confusion: **the `OrderBook` class is not the order book.** It's the engine. The actual book is one member inside it.

| Name | What it is |
|---|---|
| `OrderBook` (the class) | The engine — owns the book, the order table, the locates, the counters, and `apply()`. |
| `books_` (the member) | **The order book itself** — 8 stocks × 2 sides × up to 512 price levels. |

So when someone says "the order book," they mean `books_`. Everything else in that class exists to keep `books_` correct.

### The nesting, concretely

```
OrderBook  (the class — the whole engine)
│
├── books_          std::array<SymbolBook, 8>      ← THE ORDER BOOK
│     │
│     └── books_[0]  SymbolBook  (one stock)
│           ├── bids  PriceBook  is_buy_=true   → levels_ sorted HIGH→low
│           │     └── levels_[0] = {29.99, 250}   ← best bid
│           │         levels_[1] = {29.98, 900}
│           │         levels_[2] = {29.97, 100}
│           └── asks  PriceBook  is_buy_=false  → levels_ sorted LOW→high
│                 └── levels_[0] = {30.00, 300}   ← best ask
│                     levels_[1] = {30.01, 800}
│
├── order_table_    OrderTable        ← plumbing, not the book
├── locates_        array<uint16_t,8> ← which stock each slot is
└── callback_, counters, apply()
```

### "Sorted by price" means two different directions

`levels_` is sorted **best-first**, so the direction flips depending on the side:

```cpp
bool is_better(uint32_t a, uint32_t b) const {
    if (is_buy_) return (a > b);   // bids: higher is better  → descending
    else         return (a < b);   // asks: lower  is better  → ascending
}
```

There is no single global sort order. The invariant is: **`data()[0]` is always the best price on that side**, whichever side it is. That's why `BookUpdate` can just read `side_book.data()[0]` without caring whether it's looking at bids or asks.

### `books_` and `locates_` share an index

They are parallel arrays. The same subscript means "the same stock" in both:

```
locates_[3] == 1234      ← NASDAQ calls this stock #1234
books_[3]                ← and this is its pair of ladders
```

That is the entire job of `scan_locates()`: turn NASDAQ's arbitrary `stock_locate` into the slot where that stock's two ladders live.

### The whole book vs. the notification

One last distinction, since `BookUpdate` reports only a single price:

| | What it holds |
|---|---|
| `PriceBook` | the **whole ladder** — up to 512 levels per side |
| `BookUpdate` | a one-line notice that the **top** of that ladder changed |

The callback is a top-of-book feed. The book behind it is much larger.
