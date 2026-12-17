import { useEffect } from 'react';
import { Activity, Play, Wifi, WifiOff } from 'lucide-react';
import { useExchangeStore } from './store/useExchangeStore';
import { formatInrFromPaise, formatPriceFromTicks } from './types/exchange';
import { OrderBookLadder } from './components/OrderBookLadder';
import { OrderTicket } from './components/OrderTicket';
import { TradeTape } from './components/TradeTape';
import { OrdersPanel } from './components/OrdersPanel';

export default function App() {
  const connect = useExchangeStore((s) => s.connect);
  const disconnect = useExchangeStore((s) => s.disconnect);
  const connectionState = useExchangeStore((s) => s.connectionState);
  const symbols = useExchangeStore((s) => s.symbols);
  const selectedSymbol = useExchangeStore((s) => s.selectedSymbol);
  const selectSymbol = useExchangeStore((s) => s.selectSymbol);
  const account = useExchangeStore((s) => s.account);
  const seqId = useExchangeStore((s) => s.seqId);
  const stepSimulation = useExchangeStore((s) => s.stepSimulation);

  useEffect(() => {
    connect();
    return () => disconnect();
  }, [connect, disconnect]);

  return (
    <div className="min-h-screen bg-slate-950 text-slate-100 flex flex-col">
      <header className="border-b border-slate-800 bg-slate-900/95 px-4 py-2.5 flex flex-wrap items-center justify-between gap-3">
        <div className="flex items-center gap-4 flex-wrap">
          <div className="flex items-center gap-2">
            <span className="inline-flex h-7 w-7 items-center justify-center rounded bg-sky-500/20 text-sky-400">
              <Activity className="h-4 w-4" aria-hidden="true" />
            </span>
            <div>
              <div className="font-semibold tracking-tight text-sm leading-none">
                MicroExchange
              </div>
              <div className="text-[10px] font-mono text-slate-400 mt-0.5">
                INR · PAISE ENGINE
              </div>
            </div>
          </div>

          <nav aria-label="Symbol Watchlist" className="flex items-center gap-1.5 flex-wrap">
            {symbols.map((sym) => {
              const active = sym.ticker === selectedSymbol;
              const midTicks =
                sym.best_bid_ticks !== null && sym.best_ask_ticks !== null
                  ? Math.round((sym.best_bid_ticks + sym.best_ask_ticks) / 2)
                  : sym.reference_ticks;
              return (
                <button
                  key={sym.ticker}
                  type="button"
                  onClick={() => selectSymbol(sym.ticker)}
                  className={`rounded-md border px-2.5 py-1 text-xs font-mono num-tabular transition-colors ${
                    active
                      ? 'border-sky-500 bg-sky-500/15 text-sky-300'
                      : 'border-slate-800 bg-slate-950/60 text-slate-300 hover:border-slate-700'
                  }`}
                >
                  <span className="font-semibold mr-1.5">{sym.ticker}</span>
                  <span className="text-slate-400">
                    {formatPriceFromTicks(midTicks, sym.tick_size_paise)}
                  </span>
                </button>
              );
            })}
          </nav>
        </div>

        <div className="flex items-center gap-3 font-mono text-xs num-tabular">
          {account && (
            <div className="hidden sm:flex items-center gap-3 rounded border border-slate-800 bg-slate-950 px-3 py-1">
              <span className="text-slate-400">
                Avail:{' '}
                <span className="text-emerald-400">
                  {formatInrFromPaise(account.cash_available_paise)}
                </span>
              </span>
              <span className="text-slate-400">
                Locked:{' '}
                <span className="text-amber-400">
                  {formatInrFromPaise(account.cash_locked_paise)}
                </span>
              </span>
            </div>
          )}

          <button
            type="button"
            onClick={() => void stepSimulation()}
            className="inline-flex items-center gap-1 rounded border border-slate-700 bg-slate-800 px-2.5 py-1 text-[11px] text-slate-200 hover:bg-slate-700"
          >
            <Play className="h-3 w-3" aria-hidden="true" />
            Step Bots
          </button>

          <span
            className={`inline-flex items-center gap-1.5 rounded border px-2 py-1 text-[11px] ${
              connectionState === 'connected'
                ? 'border-emerald-500/40 bg-emerald-500/10 text-emerald-300'
                : 'border-amber-500/40 bg-amber-500/10 text-amber-300'
            }`}
          >
            {connectionState === 'connected' ? (
              <Wifi className="h-3 w-3" aria-hidden="true" />
            ) : (
              <WifiOff className="h-3 w-3" aria-hidden="true" />
            )}
            {connectionState.toUpperCase()} · #{seqId}
          </span>
        </div>
      </header>

      <main className="flex-1 p-3 grid grid-cols-1 lg:grid-cols-12 gap-3 max-w-[1600px] w-full mx-auto">
        <div className="lg:col-span-4">
          <OrderBookLadder />
        </div>
        <div className="lg:col-span-5 flex flex-col gap-3">
          <OrderTicket />
          <OrdersPanel />
        </div>
        <div className="lg:col-span-3">
          <TradeTape />
        </div>
      </main>
    </div>
  );
}
