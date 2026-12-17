import { useExchangeStore } from '../store/useExchangeStore';
import { formatInrFromPaise } from '../types/exchange';

export function TradeTape() {
  const trades = useExchangeStore((s) => s.trades);
  const selectedSymbol = useExchangeStore((s) => s.selectedSymbol);

  return (
    <section
      aria-label="Live Trade Tape"
      className="rounded-lg border border-slate-800 bg-slate-900/70 flex flex-col overflow-hidden"
    >
      <div className="px-3 py-2.5 border-b border-slate-800 flex items-center justify-between">
        <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-300">
          Trade Tape · {selectedSymbol}
        </h2>
        <span className="font-mono text-[11px] text-slate-500 num-tabular">
          {trades.length} prints
        </span>
      </div>

      <div className="grid grid-cols-4 px-3 py-1.5 text-[11px] font-medium text-slate-500 border-b border-slate-800/70">
        <span>Price</span>
        <span className="text-right">Qty</span>
        <span className="text-center">Side</span>
        <span className="text-right">Seq</span>
      </div>

      <div className="flex-1 overflow-y-auto max-h-[520px] divide-y divide-slate-800/30 font-mono text-xs num-tabular">
        {trades.length === 0 ? (
          <div className="px-3 py-6 text-center text-xs text-slate-500">
            No trades yet for {selectedSymbol}
          </div>
        ) : (
          trades.map((tr, idx) => (
            <div
              key={`${tr.seq_id}-${idx}`}
              className="grid grid-cols-4 px-3 py-1.5 items-center hover:bg-slate-800/40"
            >
              <span className={tr.side === 'BUY' ? 'text-emerald-400' : 'text-rose-400'}>
                {formatInrFromPaise(tr.price_paise)}
              </span>
              <span className="text-right text-slate-200">{tr.qty}</span>
              <span className="text-center">
                <span
                  className={`inline-block rounded px-1.5 py-0.5 text-[10px] ${
                    tr.side === 'BUY'
                      ? 'bg-emerald-500/15 text-emerald-300'
                      : 'bg-rose-500/15 text-rose-300'
                  }`}
                >
                  {tr.side}
                </span>
              </span>
              <span className="text-right text-slate-500">#{tr.seq_id}</span>
            </div>
          ))
        )}
      </div>
    </section>
  );
}
