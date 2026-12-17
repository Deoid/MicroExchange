import { create } from 'zustand';
import type {
  AccountSnapshot,
  OrderBookSnapshot,
  OrderType,
  Side,
  SymbolInfo,
  TradeItem,
} from '../types/exchange';

type ConnState = 'connecting' | 'connected' | 'disconnected';

interface ExchangeStore {
  connectionState: ConnState;
  seqId: number;
  selectedSymbol: string;
  symbols: SymbolInfo[];
  book: OrderBookSnapshot | null;
  trades: TradeItem[];
  account: AccountSnapshot | null;
  prefillPriceTicks: number | null;
  orderStatusMsg: string | null;
  orderErrorMsg: string | null;

  connect: () => void;
  disconnect: () => void;
  selectSymbol: (ticker: string) => void;
  setPrefillPriceTicks: (ticks: number | null) => void;
  refreshRest: () => Promise<void>;
  submitOrder: (params: {
    side: Side;
    orderType: OrderType;
    priceTicks: number;
    qty: number;
  }) => Promise<void>;
  cancelOrder: (symbol: string, orderId: number) => Promise<void>;
  stepSimulation: () => Promise<void>;
}

const API_BASE =
  (import.meta.env.VITE_API_URL as string | undefined) ?? '';

function buildWsUrl(): string {
  const configured = import.meta.env.VITE_WS_URL as string | undefined;
  if (configured && configured.length > 0) {
    return configured;
  }
  const proto = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  return `${proto}//${window.location.host}/ws/v1`;
}

let wsInstance: WebSocket | null = null;
let reconnectTimer: number | null = null;
let reconnectAttempt = 0;

export const useExchangeStore = create<ExchangeStore>((set, get) => ({
  connectionState: 'disconnected',
  seqId: 0,
  selectedSymbol: 'KITE',
  symbols: [],
  book: null,
  trades: [],
  account: null,
  prefillPriceTicks: null,
  orderStatusMsg: null,
  orderErrorMsg: null,

  setPrefillPriceTicks: (ticks) => set({ prefillPriceTicks: ticks }),

  selectSymbol: (ticker) => {
    set({ selectedSymbol: ticker, prefillPriceTicks: null });
    void get().refreshRest();
  },

  refreshRest: async () => {
    const sym = get().selectedSymbol;
    try {
      const [symRes, bookRes, tradesRes, accRes] = await Promise.all([
        fetch(`${API_BASE}/api/v1/symbols`),
        fetch(`${API_BASE}/api/v1/book?symbol=${encodeURIComponent(sym)}&depth=15`),
        fetch(`${API_BASE}/api/v1/trades?symbol=${encodeURIComponent(sym)}&limit=40`),
        fetch(`${API_BASE}/api/v1/account?account_id=1`),
      ]);
      if (!symRes.ok || !bookRes.ok || !tradesRes.ok || !accRes.ok) {
        return;
      }
      const [symData, bookData, tradesData, accData] = await Promise.all([
        symRes.json() as Promise<{ symbols: SymbolInfo[] }>,
        bookRes.json() as Promise<OrderBookSnapshot>,
        tradesRes.json() as Promise<{ trades: TradeItem[] }>,
        accRes.json() as Promise<AccountSnapshot>,
      ]);
      set({
        symbols: symData.symbols ?? [],
        book: bookData,
        trades: tradesData.trades ?? [],
        account: accData,
        seqId: bookData.seq_id ?? get().seqId,
      });
    } catch {
      // Gateway offline; WS reconnect loop handles recovery
    }
  },

  connect: () => {
    if (wsInstance && (wsInstance.readyState === WebSocket.OPEN || wsInstance.readyState === WebSocket.CONNECTING)) {
      return;
    }
    set({ connectionState: 'connecting' });
    void get().refreshRest();

    try {
      const ws = new WebSocket(buildWsUrl());
      wsInstance = ws;

      ws.onopen = () => {
        reconnectAttempt = 0;
        set({ connectionState: 'connected' });
        ws.send(JSON.stringify({ op: 'snapshot', symbol: get().selectedSymbol }));
      };

      ws.onmessage = (evt) => {
        try {
          const msg = JSON.parse(String(evt.data)) as {
            type?: string;
            seq_id?: number;
            symbols?: { symbols?: SymbolInfo[] };
            book?: OrderBookSnapshot;
            trades?: { trades?: TradeItem[] };
            account?: AccountSnapshot;
          };
          if (msg.type === 'snapshot') {
            set({
              seqId: msg.seq_id ?? 0,
              symbols: msg.symbols?.symbols ?? [],
              book: msg.book ?? null,
              trades: msg.trades?.trades ?? [],
              account: msg.account ?? null,
            });
          } else if (msg.type === 'tick' || msg.type === 'events') {
            if (typeof msg.seq_id === 'number') {
              set({ seqId: msg.seq_id });
            }
            void get().refreshRest();
          }
        } catch {
          // Ignore malformed frame
        }
      };

      ws.onclose = () => {
        wsInstance = null;
        set({ connectionState: 'disconnected' });
        if (reconnectTimer !== null) {
          window.clearTimeout(reconnectTimer);
        }
        const delayMs = Math.min(8000, 400 * Math.pow(2, reconnectAttempt));
        reconnectAttempt += 1;
        reconnectTimer = window.setTimeout(() => {
          get().connect();
        }, delayMs);
      };

      ws.onerror = () => {
        ws.close();
      };
    } catch {
      set({ connectionState: 'disconnected' });
    }
  },

  disconnect: () => {
    if (reconnectTimer !== null) {
      window.clearTimeout(reconnectTimer);
      reconnectTimer = null;
    }
    if (wsInstance) {
      wsInstance.close();
      wsInstance = null;
    }
    set({ connectionState: 'disconnected' });
  },

  submitOrder: async ({ side, orderType, priceTicks, qty }) => {
    const sym = get().selectedSymbol;
    set({ orderStatusMsg: null, orderErrorMsg: null });
    try {
      const res = await fetch(`${API_BASE}/api/v1/orders`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          account_id: 1,
          symbol: sym,
          side,
          order_type: orderType,
          price_ticks: orderType === 'MARKET' ? 0 : priceTicks,
          qty,
          client_order_id: Date.now(),
        }),
      });
      const data = (await res.json()) as {
        ok?: boolean;
        order_id?: number;
        seq_id?: number;
        reject_reason?: string;
        error?: string;
      };
      if (!data.ok) {
        set({
          orderErrorMsg: data.error ?? data.reject_reason ?? 'Order rejected',
        });
      } else {
        set({
          orderStatusMsg: `Order #${data.order_id} accepted (seq ${data.seq_id})`,
        });
      }
      await get().refreshRest();
    } catch {
      set({ orderErrorMsg: 'Failed to reach gateway' });
    }
  },

  cancelOrder: async (symbol, orderId) => {
    set({ orderStatusMsg: null, orderErrorMsg: null });
    try {
      const res = await fetch(`${API_BASE}/api/v1/orders/cancel`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          account_id: 1,
          symbol,
          order_id: orderId,
        }),
      });
      const data = (await res.json()) as { ok?: boolean; error?: string };
      if (!data.ok) {
        set({ orderErrorMsg: data.error ?? 'Cancel rejected' });
      } else {
        set({ orderStatusMsg: `Canceled order #${orderId}` });
      }
      await get().refreshRest();
    } catch {
      set({ orderErrorMsg: 'Failed to cancel order' });
    }
  },

  stepSimulation: async () => {
    try {
      await fetch(`${API_BASE}/api/v1/sim/step`, { method: 'POST' });
      await get().refreshRest();
    } catch {
      // ignore
    }
  },
}));
