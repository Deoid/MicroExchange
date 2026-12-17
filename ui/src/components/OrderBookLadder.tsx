import { useExchangeStore } from '../store/useExchangeStore';
import { formatInrFromPaise, formatPriceFromTicks } from '../types/exchange';

export function OrderBookLadder() {
  const book = useExchangeStore((s) => s.book);
  const setPrefillPriceTicks = useExchangeStore((s) => s.setPrefillPriceTicks);

  if (!book) {
    return (
      <section className="rounded-lg border border-slate-800 bg-slate-900/70 p-4 h-full flex flex-col">
        <div className="flex items-center justify-between mb-3">
          <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-400">
            Order Book (L2)
          </h2>
        </div>
        <div className="flex-1 grid place-items-center text-xs text-slate-500 font-mono">
          Waiting for market data snapshot...
        </div>
      </section>
    );
  }

  const tickPaise = book.tick_size_paise || 5;
  const asksDesc = [...book.asks].slice(0, 12).reverse();
  const bids = book.bids.slice(0, 12);

  let askCum = 0;
  const askCumMap = new Map<number, number>();
  for (const lvl of book.asks.slice(0, 12)) {
    askCum += lvl.qty;
    askCumMap.set(lvl.price_ticks, askCum);
  }

  let bidCum = 0;
  const bidCumMap = new Map<number, number>();
  for (const lvl of bids) {
    bidCum += lvl.qty;
    bidCumMap.set(lvl.price_ticks, bidCum);
  }

  const maxDepth = Math.max(1, askCum, bidCum);
  const bestAsk = book.asks[0]?.price_ticks ?? null;
  const bestBid = book.bids[0]?.price_ticks ?? null;
  const spreadTicks = bestAsk !== null && bestBid !== null ? bestAsk - bestBid : null;

  return (
    <section
      aria-label="Order Book Depth"
      className="rounded-lg border border-slate-800 bg-slate-900/70 flex flex-col overflow-hidden"
    >
      <div className="px-3 py-2.5 border-b border-slate-800 flex items-center justify-between">
        <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-300">
          Order Book · {book.symbol}
        </h2>
        <span className="font-mono text-[11px] text-slate-400 num-tabular">
          SEQ #{book.seq_id}
        </span>
      </div>

      <div className="grid grid-cols-3 px-3 py-1.5 text-[11px] font-medium text-slate-500 border-b border-slate-800/70">
        <span>Price (INR)</span>
        <span className="text-right">Qty</span>
        <span className="text-right">Orders</span>
      </div>

      <div className="flex-1 divide-y divide-slate-800/30 font-mono text-xs num-tabular">
        {asksDesc.length === 0 ? (
          <div className="px-3 py-3 text-center text-[11px] text-slate-600">No asks</div>
        ) : (
          asksDesc.map((lvl) => {
            const cum = askCumMap.get(lvl.price_ticks) ?? lvl.qty;
            const pct = Math.min(100, Math.round((cum / maxDepth) * 100));
            return (
              <button
                key={`ask-${lvl.price_ticks}`}
                type="button"
                onClick={() => setPrefillPriceTicks(lvl.price_ticks)}
                className="relative w-full grid grid-cols-3 px-3 py-1 text-left hover:bg-slate-800/60 transition-colors"
              >
                <span
                  className="pointer-events-none absolute inset-y-0 right-0 bg-rose-500/12"
                  style={{ width: `${pct}%` }}
                />
                <span className="relative text-rose-400">
                  {formatPriceFromTicks(lvl.price_ticks, tickPaise)}
                </span>
                <span className="relative text-right text-slate-200">{lvl.qty}</span>
                <span className="relative text-right text-slate-400">{lvl.orders}</span>
              </button>
            );
          })
        )}

        <div className="px-3 py-1.5 bg-slate-950/70 flex items-center justify-between text-[11px] text-slate-400 border-y border-slate-800">
          <span>Spread</span>
          <span className="font-mono text-slate-200">
            {spreadTicks !== null
              ? `${formatInrFromPaise(spreadTicks * tickPaise)} (${spreadTicks} ticks)`
              : '—'}
          </span>
        </div>

        {bids.length === 0 ? (
          <div className="px-3 py-3 text-center text-[11px] text-slate-600">No bids</div>
        ) : (
          bids.map((lvl) => {
            const cum = bidCumMap.get(lvl.price_ticks) ?? lvl.qty;
            const pct = Math.min(100, Math.round((cum / maxDepth) * 100));
            return (
              <button
                key={`bid-${lvl.price_ticks}`}
                type="button"
                onClick={() => setPrefillPriceTicks(lvl.price_ticks)}
                className="relative w-full grid grid-cols-3 px-3 py-1 text-left hover:bg-slate-800/60 transition-colors"
              >
                <span
                  className="pointer-events-none absolute inset-y-0 right-0 bg-emerald-500/12"
                  style={{ width: `${pct}%` }}
                />
                <span className="relative text-emerald-400">
                  {formatPriceFromTicks(lvl.price_ticks, tickPaise)}
                </span>
                <span className="relative text-right text-slate-200">{lvl.qty}</span>
                <span className="relative text-right text-slate-400">{lvl.orders}</span>
              </button>
            );
          })
        )}
      </div>
    </section>
  );
}
