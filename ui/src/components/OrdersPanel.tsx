import { useExchangeStore } from '../store/useExchangeStore';
import { formatPriceFromTicks } from '../types/exchange';

export function OrdersPanel() {
  const account = useExchangeStore((s) => s.account);
  const symbols = useExchangeStore((s) => s.symbols);
  const cancelOrder = useExchangeStore((s) => s.cancelOrder);

  const orders = account?.orders ?? [];
  const positions = account?.positions ?? [];

  const getTickSize = (ticker: string) =>
    symbols.find((s) => s.ticker === ticker)?.tick_size_paise ?? 5;

  return (
    <section
      aria-label="Account Orders and Positions"
      className="rounded-lg border border-slate-800 bg-slate-900/70 flex flex-col overflow-hidden"
    >
      <div className="px-3 py-2.5 border-b border-slate-800 flex flex-wrap items-center justify-between gap-2">
        <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-300">
          Orders · Account #1
        </h2>
        <div className="flex flex-wrap gap-2 font-mono text-[11px] text-slate-400 num-tabular">
          {positions.map((p) => (
            <span
              key={p.symbol}
              className="rounded border border-slate-800 bg-slate-950 px-2 py-0.5"
            >
              {p.symbol}: <span className="text-slate-200">{p.shares_available}</span>
              {p.shares_locked > 0 ? ` (+${p.shares_locked} locked)` : ''}
            </span>
          ))}
        </div>
      </div>

      <div className="overflow-x-auto">
        <table className="w-full text-left text-xs font-mono num-tabular">
          <thead className="text-[11px] text-slate-500 border-b border-slate-800/80 font-sans">
            <tr>
              <th className="px-3 py-2 font-medium">ID</th>
              <th className="px-3 py-2 font-medium">Symbol</th>
              <th className="px-3 py-2 font-medium">Side</th>
              <th className="px-3 py-2 font-medium text-right">Price</th>
              <th className="px-3 py-2 font-medium text-right">Fill / Qty</th>
              <th className="px-3 py-2 font-medium">Status</th>
              <th className="px-3 py-2 font-medium text-right">Action</th>
            </tr>
          </thead>
          <tbody className="divide-y divide-slate-800/40">
            {orders.length === 0 ? (
              <tr>
                <td colSpan={7} className="px-3 py-6 text-center text-slate-500 font-sans">
                  No orders submitted from Account #1 yet.
                </td>
              </tr>
            ) : (
              orders.map((ord) => {
                const canCancel = ord.status === 'OPEN' || ord.status === 'PARTIAL';
                return (
                  <tr key={ord.order_id} className="hover:bg-slate-800/40">
                    <td className="px-3 py-1.5 text-slate-400">#{ord.order_id}</td>
                    <td className="px-3 py-1.5 text-slate-200 font-semibold">{ord.symbol}</td>
                    <td
                      className={`px-3 py-1.5 ${
                        ord.side === 'BUY' ? 'text-emerald-400' : 'text-rose-400'
                      }`}
                    >
                      {ord.side} {ord.order_type}
                    </td>
                    <td className="px-3 py-1.5 text-right text-slate-200">
                      {ord.order_type === 'MARKET'
                        ? 'MKT'
                        : formatPriceFromTicks(ord.price_ticks, getTickSize(ord.symbol))}
                    </td>
                    <td className="px-3 py-1.5 text-right text-slate-300">
                      {ord.filled_qty} / {ord.orig_qty}
                    </td>
                    <td className="px-3 py-1.5">
                      <span className="rounded bg-slate-800 px-1.5 py-0.5 text-[10px] text-slate-200">
                        {ord.status}
                      </span>
                    </td>
                    <td className="px-3 py-1.5 text-right">
                      {canCancel ? (
                        <button
                          type="button"
                          onClick={() => void cancelOrder(ord.symbol, ord.order_id)}
                          className="rounded border border-rose-500/40 px-2 py-0.5 text-[11px] text-rose-300 hover:bg-rose-500/15"
                        >
                          Cancel
                        </button>
                      ) : (
                        <span className="text-slate-600">—</span>
                      )}
                    </td>
                  </tr>
                );
              })
            )}
          </tbody>
        </table>
      </div>
    </section>
  );
}
