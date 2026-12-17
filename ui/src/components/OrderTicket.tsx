import { FormEvent, useEffect, useState } from 'react';
import { useExchangeStore } from '../store/useExchangeStore';
import { formatInrFromPaise, type OrderType, type Side } from '../types/exchange';

export function OrderTicket() {
  const selectedSymbol = useExchangeStore((s) => s.selectedSymbol);
  const symbols = useExchangeStore((s) => s.symbols);
  const account = useExchangeStore((s) => s.account);
  const prefillPriceTicks = useExchangeStore((s) => s.prefillPriceTicks);
  const orderStatusMsg = useExchangeStore((s) => s.orderStatusMsg);
  const orderErrorMsg = useExchangeStore((s) => s.orderErrorMsg);
  const submitOrder = useExchangeStore((s) => s.submitOrder);

  const symInfo = symbols.find((s) => s.ticker === selectedSymbol);
  const tickPaise = symInfo?.tick_size_paise ?? 5;

  const [side, setSide] = useState<Side>('BUY');
  const [orderType, setOrderType] = useState<OrderType>('LIMIT');
  const [priceTicks, setPriceTicks] = useState<string>('25000');
  const [qty, setQty] = useState<string>('10');
  const [submitting, setSubmitting] = useState(false);

  useEffect(() => {
    if (prefillPriceTicks !== null) {
      setPriceTicks(String(prefillPriceTicks));
    } else if (symInfo) {
      const ref = symInfo.best_ask_ticks ?? symInfo.best_bid_ticks ?? symInfo.reference_ticks;
      setPriceTicks(String(ref));
    }
  }, [prefillPriceTicks, symInfo]);

  const parsedTicks = Number.parseInt(priceTicks, 10);
  const parsedQty = Number.parseInt(qty, 10);
  const validQty = Number.isFinite(parsedQty) && parsedQty > 0;
  const validPrice = orderType === 'MARKET' || (Number.isFinite(parsedTicks) && parsedTicks > 0);
  const estNotionalPaise =
    validQty && Number.isFinite(parsedTicks) && parsedTicks > 0
      ? parsedTicks * tickPaise * parsedQty
      : 0;

  const pos = account?.positions.find((p) => p.symbol === selectedSymbol);

  const handleSubmit = async (e: FormEvent) => {
    e.preventDefault();
    if (!validQty || !validPrice || submitting) return;
    setSubmitting(true);
    await submitOrder({
      side,
      orderType,
      priceTicks: orderType === 'MARKET' ? 0 : parsedTicks,
      qty: parsedQty,
    });
    setSubmitting(false);
  };

  return (
    <section
      aria-label="Order Ticket"
      className="rounded-lg border border-slate-800 bg-slate-900/70 p-4 space-y-3"
    >
      <div className="flex items-center justify-between">
        <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-300">
          Order Ticket · {selectedSymbol}
        </h2>
        <span className="font-mono text-[11px] text-slate-400">
          1 tick = {formatInrFromPaise(tickPaise)}
        </span>
      </div>

      <div className="grid grid-cols-2 rounded-md bg-slate-950 p-1 border border-slate-800">
        <button
          type="button"
          onClick={() => setSide('BUY')}
          className={`py-1.5 text-xs font-semibold rounded transition-colors ${
            side === 'BUY'
              ? 'bg-emerald-600 text-white'
              : 'text-slate-400 hover:text-slate-200'
          }`}
        >
          BUY
        </button>
        <button
          type="button"
          onClick={() => setSide('SELL')}
          className={`py-1.5 text-xs font-semibold rounded transition-colors ${
            side === 'SELL'
              ? 'bg-rose-600 text-white'
              : 'text-slate-400 hover:text-slate-200'
          }`}
        >
          SELL
        </button>
      </div>

      <form onSubmit={handleSubmit} className="space-y-3">
        <div className="grid grid-cols-2 gap-2">
          {(['LIMIT', 'MARKET'] as const).map((t) => (
            <button
              key={t}
              type="button"
              onClick={() => setOrderType(t)}
              className={`py-1 text-xs font-medium rounded border transition-colors ${
                orderType === t
                  ? 'border-sky-500 bg-sky-500/15 text-sky-300'
                  : 'border-slate-800 bg-slate-950/60 text-slate-400 hover:text-slate-200'
              }`}
            >
              {t}
            </button>
          ))}
        </div>

        <div className="grid grid-cols-2 gap-3">
          <label className="block space-y-1">
            <span className="text-[11px] text-slate-400">
              Price (ticks){' '}
              {orderType === 'LIMIT' && Number.isFinite(parsedTicks) && parsedTicks > 0 && (
                <span className="font-mono text-slate-300">
                  · {formatInrFromPaise(parsedTicks * tickPaise)}
                </span>
              )}
            </span>
            <input
              type="number"
              min={1}
              disabled={orderType === 'MARKET'}
              value={orderType === 'MARKET' ? '' : priceTicks}
              placeholder={orderType === 'MARKET' ? 'Market' : ''}
              onChange={(e) => setPriceTicks(e.target.value)}
              className="w-full rounded border border-slate-700 bg-slate-950 px-2.5 py-1.5 font-mono text-xs text-slate-100 disabled:opacity-50 focus:border-sky-500 focus:outline-none"
            />
          </label>

          <label className="block space-y-1">
            <span className="text-[11px] text-slate-400">Quantity</span>
            <input
              type="number"
              min={1}
              value={qty}
              onChange={(e) => setQty(e.target.value)}
              className="w-full rounded border border-slate-700 bg-slate-950 px-2.5 py-1.5 font-mono text-xs text-slate-100 focus:border-sky-500 focus:outline-none"
            />
          </label>
        </div>

        <div className="rounded border border-slate-800 bg-slate-950/60 px-3 py-2 text-[11px] space-y-1 font-mono num-tabular">
          <div className="flex justify-between text-slate-400">
            <span>Est. Value</span>
            <span className="text-slate-200">
              {orderType === 'MARKET' ? 'Collar Protected' : formatInrFromPaise(estNotionalPaise)}
            </span>
          </div>
          <div className="flex justify-between text-slate-400">
            <span>{side === 'BUY' ? 'Avail. Cash' : `Avail. ${selectedSymbol}`}</span>
            <span className="text-slate-200">
              {side === 'BUY'
                ? account
                  ? formatInrFromPaise(account.cash_available_paise)
                  : '—'
                : `${pos?.shares_available ?? 0} sh`}
            </span>
          </div>
        </div>

        {orderErrorMsg && (
          <div className="rounded border border-rose-500/40 bg-rose-500/10 px-2.5 py-1.5 text-xs text-rose-300">
            {orderErrorMsg}
          </div>
        )}
        {orderStatusMsg && (
          <div className="rounded border border-emerald-500/40 bg-emerald-500/10 px-2.5 py-1.5 text-xs text-emerald-300 font-mono">
            {orderStatusMsg}
          </div>
        )}

        <button
          type="submit"
          disabled={!validQty || !validPrice || submitting}
          className={`w-full py-2 rounded text-xs font-semibold tracking-wide transition-colors disabled:opacity-50 ${
            side === 'BUY'
              ? 'bg-emerald-600 hover:bg-emerald-500 text-white'
              : 'bg-rose-600 hover:bg-rose-500 text-white'
          }`}
        >
          {submitting ? 'Submitting...' : `${side} ${selectedSymbol}`}
        </button>
      </form>
    </section>
  );
}
