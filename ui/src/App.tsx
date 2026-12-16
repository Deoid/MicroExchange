import { Activity, ShieldCheck } from 'lucide-react';

export default function App() {
  return (
    <div className="min-h-screen bg-slate-950 text-slate-100 flex flex-col">
      <header className="h-12 border-b border-slate-800 bg-slate-900/90 px-4 flex items-center justify-between">
        <div className="flex items-center gap-3">
          <span className="inline-flex h-6 w-6 items-center justify-center rounded bg-sky-500/20 text-sky-400">
            <Activity className="h-4 w-4" aria-hidden="true" />
          </span>
          <span className="font-semibold tracking-tight text-sm">
            MicroExchange
          </span>
          <span className="rounded border border-slate-700 bg-slate-800 px-2 py-0.5 font-mono text-[11px] text-slate-300">
            INR / PAISE CORE
          </span>
        </div>

        <div className="flex items-center gap-3 text-xs text-slate-400 font-mono num-tabular">
          <span className="inline-flex items-center gap-1.5 text-emerald-400">
            <ShieldCheck className="h-3.5 w-3.5" aria-hidden="true" />
            PHASE 0 SCAFFOLD
          </span>
        </div>
      </header>

      <main className="flex-1 p-6 grid place-items-center">
        <section className="max-w-lg w-full rounded-lg border border-slate-800 bg-slate-900/70 p-6 space-y-3">
          <h1 className="text-base font-semibold text-slate-100">
            Terminal Workspace Ready
          </h1>
          <p className="text-sm text-slate-400 leading-relaxed">
            React, TypeScript, Tailwind CSS, Zustand, and TradingView
            lightweight-charts are configured. Live WebSocket order book,
            execution ticket, and WAL replay controls connect in Phase 1+.
          </p>
        </section>
      </main>
    </div>
  );
}
