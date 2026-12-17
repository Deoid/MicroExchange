export type Side = 'BUY' | 'SELL';
export type OrderType = 'LIMIT' | 'MARKET';

export interface SymbolInfo {
  symbol_id: number;
  ticker: string;
  tick_size_paise: number;
  lot_size: number;
  reference_ticks: number;
  best_bid_ticks: number | null;
  best_ask_ticks: number | null;
  state: string;
}

export interface BookLevel {
  price_ticks: number;
  price_paise: number;
  qty: number;
  orders: number;
}

export interface OrderBookSnapshot {
  symbol: string;
  symbol_id: number;
  tick_size_paise: number;
  seq_id: number;
  bids: BookLevel[];
  asks: BookLevel[];
}

export interface TradeItem {
  seq_id: number;
  symbol: string;
  side: Side;
  price_ticks: number;
  price_paise: number;
  qty: number;
  timestamp_ns: number;
}

export interface PositionItem {
  symbol_id: number;
  symbol: string;
  shares_available: number;
  shares_locked: number;
  realized_pnl_paise: number;
}

export interface OrderItem {
  order_id: number;
  client_order_id: number;
  symbol: string;
  side: Side;
  order_type: OrderType;
  price_ticks: number;
  orig_qty: number;
  filled_qty: number;
  leaves_qty: number;
  status: string;
  seq_id: number;
}

export interface AccountSnapshot {
  account_id: number;
  cash_available_paise: number;
  cash_locked_paise: number;
  positions: PositionItem[];
  orders: OrderItem[];
}

export function formatInrFromPaise(paise: number): string {
  const neg = paise < 0;
  const abs = Math.abs(Math.trunc(paise));
  const rupees = Math.floor(abs / 100);
  const rem = abs % 100;
  const formattedRupees = rupees.toLocaleString('en-IN');
  const paddedRem = rem.toString().padStart(2, '0');
  return `${neg ? '-' : ''}₹${formattedRupees}.${paddedRem}`;
}

export function formatPriceFromTicks(ticks: number, tickSizePaise: number): string {
  return formatInrFromPaise(ticks * tickSizePaise);
}
