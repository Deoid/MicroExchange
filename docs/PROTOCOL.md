# MicroExchange Protocol Specification (`v1`)

> **Version:** `1`  
> **Monetary Units:** All INR cash values in **integer paise** (`1 INR = 100 paise`). All order prices in **integer ticks** (`price_paise = price_ticks * tick_size_paise`).

---

## 1. Internal Binary Wire Format (Gateway <-> Engine)

Fixed-layout little-endian frames (`include/microexchange/proto/wire.hpp`), zero JSON on the internal hot path.

| Offset | Size | Field | Description |
|---:|---:|---|---|
| 0 | 2 | `magic` | `0x4D58` (`"MX"`) |
| 2 | 2 | `version` | `1` |
| 4 | 2 | `msg_type` | `1 = OrderCommand`, `2 = EngineEvent` |
| 6 | 2 | `payload_len` | `65` (`OrderCommand`) or `81` (`EngineEvent`) |
| 8 | `payload_len` | `payload` | Fixed-offset little-endian struct fields |

Any frame failing magic, version, length, or enum range validation is rejected fail-closed.

---

## 2. Public REST API (`v1`, JSON Edge)

### `GET /api/v1/health`
Returns node status and last processed `seq_id`.

### `GET /api/v1/symbols`
Lists registered instruments (`symbol_id`, `ticker`, `tick_size_paise`, `lot_size`, `best_bid_ticks`, `best_ask_ticks`, `state`).

### `GET /api/v1/book?symbol=KITE&depth=20`
Returns L2 order book snapshot (`bids`, `asks`, `seq_id`, `tick_size_paise`).

### `GET /api/v1/trades?symbol=KITE&limit=50`
Returns recent trades (`seq_id`, `price_ticks`, `qty`, `side`, `timestamp_ns`).

### `GET /api/v1/account?account_id=1`
Returns integer `cash_available_paise`, `cash_locked_paise`, and positions (`shares_available`, `shares_locked`, `realized_pnl_paise`).

### `POST /api/v1/orders`
Submits a new order (`account_id`, `symbol`, `side` `"BUY"|"SELL"`, `order_type` `"LIMIT"|"MARKET"`, `price_ticks`, `qty`, `client_order_id`).
Returns `seq_id`, `order_id`, `status` (`"ACCEPTED"` / `"REJECTED"`), `reject_reason`, and any immediate `events`.

### `POST /api/v1/orders/cancel`
Cancels an open order (`account_id`, `symbol`, `order_id`).

---

## 3. Public WebSocket Stream (`/ws/v1`)

Clients connect to `/ws/v1` to receive sequenced JSON frames:
- `snapshot`: initial L2 books, recent trades, and account state with `seq_id`.
- `events`: real-time `OrderAccepted`, `OrderRejected`, `Trade`, `OrderCanceled`, and updated L2 depth for affected symbol (`seq_id` monotonic).
- Inbound client messages (`new_order`, `cancel_order`) mirror the REST order schema and return sequenced execution reports.

---

## 4. Reject Reason Codes

| Code | Name | Meaning |
|---:|---|---|
| 0 | `None` | Accepted |
| 1 | `InvalidQty` | Quantity <= 0 |
| 2 | `InvalidPrice` | Limit price <= 0 or unsupported order type |
| 3 | `InvalidTickSize` | Price not aligned to symbol tick |
| 4 | `InvalidLotSize` | Quantity not a multiple of lot size |
| 5 | `UnknownSymbol` | Unregistered symbol |
| 6 | `UnknownOrder` | Order ID not open or wrong account |
| 7 | `DuplicateOrderId` | Duplicate active order ID |
| 8 | `MarketHalted` | Symbol halted |
| 9 | `MarketClosed` | Symbol closed or pre-open |
| 11 | `InsufficientBalance` | Insufficient available cash paise |
| 12 | `InsufficientPosition` | Insufficient available shares |
| 22 | `BookCapacityExceeded` | Preallocated slab pool full |
