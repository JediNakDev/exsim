# Data structures and algorithms

The matching engine owns exchange rules. Each instrument uses an order book to store resting orders, price levels, and FIFO links. Both run in C++ without sockets, clocks, or randomness.

## Price ladders

Each side has an array indexed by price tick. A slot points to a price level. Each level stores its total quantity, order count, and a doubly linked list of orders.

This gives direct access to a price level and constant-time FIFO append and unlink. Cached best prices make best bid and ask queries constant time.

A bitmap marks occupied ticks. Summary layers above it mark nonzero 64-bit words, up to a single top word. When a level empties, the book finds the next occupied price by reading at most two words per layer, so a search takes O(log64 P) words however sparse the band is. Each side also keeps the sum of its resting leaves, so that read is constant time.

The tradeoff is memory. Arrays cover the configured price band, including empty ticks. The production engine allows at most 2^24 ticks per instrument side. A narrow band saves memory.

See [price levels](../src/book/price_level.hpp), [order book](../src/book/order_book.hpp), [occupancy bitmap](../src/book/active_bitmap.hpp), and [instrument books](../src/engine/instrument_book.hpp).

## Order lookup and storage

An open-addressing hash map maps order IDs to order pointers. It uses linear probing, a power-of-two table, and backward-shift deletion. The table reserves space for at most 50% load.

Lookup, insertion, and deletion take expected constant time. Collisions can make them linear in the table size. They are not worst-case constant time.

Free-list pools store orders and price levels. The engine allocates them once, at construction, and they never grow. A free slot can be taken or returned in constant time without a heap allocation.

`std::hive` would fit the same need (stable addresses, constant-time erase), but it is C++26 and this project builds as C++23. `ObjectPool` plus intrusive lists gives that with one reserved block and no per-order allocation, and the list links live inside the order so unlinking needs no lookup. Revisit when the toolchains ship `std::hive`; the pool is small enough to replace.

The engine's instrument books share one order pool, one level pool, and one order ID map, each sized by the engine's order limit. Every live level holds at least one live order, so the order limit also bounds levels. Each book only sees and changes the orders resting on its own ladders.

See [hash map](../src/util/flat_hash_map.hpp) and [object pool](../src/util/object_pool.hpp).

## Matching

Continuous trading walks the opposite side from its best price. At each price, it fills the oldest resting order first. It stops when the incoming order is filled or no longer crosses.

The engine adds validation, self-trade prevention, time-in-force rules, and private and public events. It uses the book's passive storage operations so the book does not run a second matching pass. It walks the book's orders by pointer and reduces or removes them in place, with no ID lookup.

A simple aggressive order takes expected O(1 + F + L log64 P) work, where F is the number of resting orders filled and L the price levels it empties. Rules that inspect liquidity or remove other orders add their own traversal work.

Auction planning walks occupied prices in the crossed range. It chooses the largest executable quantity, then the smallest imbalance, then the price closest to the last trade or reference price. A remaining tie uses the lower price. Execution fills FIFO orders at that single auction price.

See [matching engine](../src/engine/matching_engine.cpp).

Measured cost of `MatchingEngine::handle` per command on an Apple M6 (macOS 27.0.1, one continuous-phase instrument, 131,072-order capacity). Event production is included; gateways, sockets and market-data encoding are not.

| Case | Mean ns |
| --- | --- |
| CancelOrder | 20.14 |
| CancelHeavyWorkload | 20.91 |
| NewOrder | 22.29 |
| MixedWorkload | 26.36 |
| SweepWithFills | 35.35 |
| ReplaceOrder | 47.68 |

The CSV percentiles are percentiles of 32-command batch means, not single-command tail latency. The table was measured on 2026-11-17, before #49 gave `EventBuffer` fixed storage. See [results](../benchmark/results/README.md) for the machine, Linux profile and the exact rows.

## Exchange metadata

One preallocated 64-byte record per order holds what the book does not store: session and self-trade attributes, cumulative fills, and list links. A hash map finds an order by session and client order ID.

Intrusive lists track active orders by session and by instrument. This lets disconnect handling visit a session's orders without scanning every slot. Bulk cancellation still takes work proportional to the orders visited.

A hash map finds an instrument by its symbol.

Event buffers are supplied by the caller. Their capacity is checked before commands run. Capacity and price limits bound memory use; they do not make every command constant time. Order storage grows with the order limit only, not with the number of instruments. Each instrument still reserves two price ladders and their bitmaps for its whole price band, so wide bands across many instruments can use substantial RAM.

See [order metadata](../src/engine/order_metadata.hpp) and [engine interface](../src/engine/matching_engine.hpp).

## Operation time complexity

These costs apply after setup. Nothing grows afterwards. Hash-table operations use expected costs; a collision chain can take O(H), where H is the number of slots in that table.

- I: configured instruments.
- P: ticks in one instrument's price band.
- B: bitmap words in that band, ceil(P / 64).
- F: resting orders filled.
- K: orders visited or returned.
- L: price levels visited or returned.

### Order book

| Operation | Expected time | Details |
| --- | --- | --- |
| Find an order by ID | O(1) | Worst case O(H) |
| Read a price level | O(1) | Direct tick lookup |
| Read best bid or ask | O(1) | Cached best ticks |
| Read one side's total resting leaves | O(1) | Stored per-side sum |
| Append or unlink a known order at a level | O(1) | Intrusive FIFO links |
| Take or return a reserved pool slot | O(1) | Free-list head |
| Rest an order | O(1), or O(log64 P) when it opens a level | One hash insertion, pool slot, and FIFO append; a new level sets its bit in up to one word per bitmap layer |
| Reduce a known order | O(1) | Pointer operation; the order keeps its FIFO position |
| Remove a known order | O(1), or O(log64 P) when its level empties | Pointer operation; an empty level clears its bit in up to one word per bitmap layer, and an empty best level searches for the next price |
| Find the next occupied price | O(log64 P) | At most two words per summary layer |

### Matching engine

| Operation | Expected time | Details |
| --- | --- | --- |
| Find an instrument by ID, or read its phase or best price | O(1) | Instrument array lookup |
| Find an instrument by symbol | O(1) | Symbol hash map |
| Find an order by session and client order ID | O(1) | Session-token hash map |
| Find an order by exchange order ID | O(1) | One order ID map shared by every instrument |
| Read live order count | O(1) | Stored counter |
| Read depth into a caller buffer | O(1 + L log64 P) | No result-vector allocation |
| Cancel a session's orders | O(1 + K log64 P) | Visits that session's list |
| Match a simple aggressive order | O(1 + F + L log64 P) | Excludes extra rule-specific traversals |
| Query auction indication | O(1 + L log64 P) when crossed; O(1) otherwise | Walks occupied levels in the crossed range; the uncrossed case reads the stored side totals |

Order lookup by ID and symbol lookup can pay collision-chain costs. Removing an order from the shared ID map can also pay them.

FOK checks, self-trade prevention, auction execution, expiry, and bulk commands can inspect or remove more orders than an ordinary fill. Their cost depends on all orders and prices visited, not just fills produced. Callback and network serialization costs are separate.

## Network history and journals

Market-data recovery uses a bounded retransmission ring. Old messages are overwritten, so recovery only covers retained history. It cannot supply a full book snapshot to a late subscriber.

Optional journaling passes commands and their output digests to a writer through a bounded single-producer, single-consumer queue. It keeps disk writes outside matching.

See [retransmission ring](../src/md/retransmission_ring.hpp) and [journal worker](../src/server/runtime/journal_worker.hpp).

The journal worker uses atomic wait/notify when idle, and shutdown joins it once it has drained the queue. Schema 4 stores the full instrument identity, then 56 to 128 byte records: sequence, payload length, active command fields and output digest. There are no checksums: the journal is a local file of an internal tool, and a cut file is caught by the missing footer. Flush writes a 16-byte checkpoint footer, overwritten by the next append. The reactor computes the output digest for every journaled command, so it mixes the event count, then whole 64-bit fields, with the xxHash64 round (two multiplies each) instead of bytes (eight per field with FNV-1a). Word-wise FNV-1a would be one multiply cheaper, but a top-bit change in two fields cancels out in it.
