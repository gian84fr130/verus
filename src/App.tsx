import React, { useCallback, useEffect, useMemo, useState } from 'react';
import {
  ArrowDownLeft,
  ArrowUpRight,
  Check,
  Copy,
  Download,
  Eye,
  EyeOff,
  FolderDown,
  KeyRound,
  LayoutDashboard,
  RefreshCw,
  Send,
  Terminal,
  Wrench,
} from 'lucide-react';

type SectionId = 'overview' | 'import' | 'send' | 'console' | 'portable';

interface RpcSettings {
  url: string;
  user: string;
  password: string;
}

interface BlockchainInfo {
  chain?: string;
  blocks?: number;
  headers?: number;
  verificationprogress?: number;
}

interface WalletInfo {
  balance?: number;
  unconfirmed_balance?: number;
  immature_balance?: number;
  txcount?: number;
}

interface TxItem {
  txid: string;
  address?: string;
  category: string;
  amount: number;
  confirmations: number;
  time?: number;
}

interface AddressItem {
  address: string;
  account?: string;
  amount: number;
}

interface ConsoleEntry {
  id: number;
  command: string;
  output: string;
  isError: boolean;
  timestamp: string;
}

function generateSecureToken(length: number): string {
  const chars = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789';
  const bytes = new Uint8Array(length);
  window.crypto.getRandomValues(bytes);
  let out = '';
  for (let i = 0; i < length; i += 1) {
    out += chars[bytes[i] % chars.length];
  }
  return out;
}

function formatVrsc(val: number | undefined): string {
  if (val === undefined || Number.isNaN(val)) return '—';
  return val.toLocaleString('it-IT', {
    minimumFractionDigits: 2,
    maximumFractionDigits: 8,
  });
}

function formatDate(unixSec?: number): string {
  if (!unixSec) return '—';
  return new Date(unixSec * 1000).toLocaleString('it-IT', {
    day: '2-digit',
    month: '2-digit',
    year: 'numeric',
    hour: '2-digit',
    minute: '2-digit',
  });
}

function parseCliInput(raw: string): { method: string; params: unknown[] } {
  const tokens: { text: string; quoted: boolean }[] = [];
  let i = 0;
  while (i < raw.length) {
    while (i < raw.length && /\s/.test(raw[i])) i += 1;
    if (i >= raw.length) break;

    if (raw[i] === '"' || raw[i] === "'") {
      const q = raw[i];
      i += 1;
      let buf = '';
      let closed = false;
      while (i < raw.length) {
        const ch = raw[i];
        i += 1;
        if (ch === q) {
          closed = true;
          break;
        }
        if (ch === '\\' && i < raw.length) {
          buf += raw[i];
          i += 1;
        } else {
          buf += ch;
        }
      }
      if (!closed) throw new Error('Virgolette non chiuse nel comando.');
      tokens.push({ text: buf, quoted: true });
    } else {
      let buf = '';
      let depth = 0;
      let inStr = false;
      while (i < raw.length) {
        const ch = raw[i];
        if (inStr) {
          buf += ch;
          if (ch === '\\' && i + 1 < raw.length) {
            buf += raw[i + 1];
            i += 2;
            continue;
          }
          if (ch === '"') inStr = false;
          i += 1;
          continue;
        }
        if (ch === '"') {
          inStr = true;
          buf += ch;
          i += 1;
          continue;
        }
        if (ch === '{' || ch === '[') depth += 1;
        else if (ch === '}' || ch === ']') depth -= 1;
        else if (/\s/.test(ch) && depth <= 0) break;
        buf += ch;
        i += 1;
      }
      tokens.push({ text: buf, quoted: false });
    }
  }

  if (tokens.length === 0) throw new Error('Inserisci un comando RPC.');
  const method = tokens[0].text;
  const params = tokens.slice(1).map((tok) => {
    if (tok.quoted) {
      if (tok.text.startsWith('{') || tok.text.startsWith('[')) {
        try {
          return JSON.parse(tok.text);
        } catch {
          return tok.text;
        }
      }
      return tok.text;
    }
    if (tok.text === 'true') return true;
    if (tok.text === 'false') return false;
    if (tok.text === 'null') return null;
    if (tok.text.startsWith('{') || tok.text.startsWith('[')) {
      try {
        return JSON.parse(tok.text);
      } catch {
        return tok.text;
      }
    }
    const num = Number(tok.text);
    if (tok.text !== '' && Number.isFinite(num)) return num;
    return tok.text;
  });

  return { method, params };
}

function downloadTextFile(filename: string, content: string) {
  const blob = new Blob([content], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const link = document.createElement('a');
  link.href = url;
  link.download = filename;
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
  URL.revokeObjectURL(url);
}

export default function App() {
  const [section, setSection] = useState<SectionId>('overview');

  // RPC connection settings
  const [rpc, setRpc] = useState<RpcSettings>(() => {
    try {
      const saved = localStorage.getItem('verus_rpc_settings');
      if (saved) return JSON.parse(saved) as RpcSettings;
    } catch {
      // ignore storage errors
    }
    return {
      url: 'http://127.0.0.1:27486',
      user: '',
      password: '',
    };
  });

  const [showConnectPanel, setShowConnectPanel] = useState(false);
  const [connected, setConnected] = useState(false);
  const [loadingNode, setLoadingNode] = useState(false);
  const [connectionError, setConnectionError] = useState<string | null>(null);
  const [blockchain, setBlockchain] = useState<BlockchainInfo | null>(null);
  const [wallet, setWallet] = useState<WalletInfo | null>(null);
  const [connectionsCount, setConnectionsCount] = useState<number | null>(null);
  const [transactions, setTransactions] = useState<TxItem[]>([]);
  const [addresses, setAddresses] = useState<AddressItem[]>([]);

  // Overview filter & copy feedback
  const [txFilter, setTxFilter] = useState('');
  const [copiedId, setCopiedId] = useState<string | null>(null);
  const [rescanBusy, setRescanBusy] = useState(false);
  const [rescanNotice, setRescanNotice] = useState<string | null>(null);

  // Import privkey form
  const [wifKey, setWifKey] = useState('');
  const [showWif, setShowWif] = useState(false);
  const [importLabel, setImportLabel] = useState('');
  const [importRescan, setImportRescan] = useState(true);
  const [importBusy, setImportBusy] = useState(false);
  const [importFeedback, setImportFeedback] = useState<{ ok: boolean; text: string } | null>(null);

  // Send VRSC form
  const [sendTo, setSendTo] = useState('');
  const [sendAmount, setSendAmount] = useState('');
  const [sendComment, setSendComment] = useState('');
  const [subtractFee, setSubtractFee] = useState(false);
  const [confirmSend, setConfirmSend] = useState(false);
  const [sendBusy, setSendBusy] = useState(false);
  const [sendFeedback, setSendFeedback] = useState<{ ok: boolean; text: string } | null>(null);

  // Console RPC
  const [consoleInput, setConsoleInput] = useState('');
  const [consoleBusy, setConsoleBusy] = useState(false);
  const [consoleLog, setConsoleLog] = useState<ConsoleEntry[]>([]);

  // Portable config generator
  const [confUser, setConfUser] = useState(() => `verus_${generateSecureToken(8)}`);
  const [confPass, setConfPass] = useState(() => generateSecureToken(28));
  const [confPort, setConfPort] = useState('27486');
  const [confTxIndex, setConfTxIndex] = useState(false);
  const [confPortableDir, setConfPortableDir] = useState(true);

  // Unified operation progress bar
  const [opProgress, setOpProgress] = useState<{
    label: string;
    percent?: number;
    status: 'running' | 'done' | 'error';
  } | null>(null);

  useEffect(() => {
    try {
      localStorage.setItem('verus_rpc_settings', JSON.stringify(rpc));
    } catch {
      // ignore
    }
  }, [rpc]);

  const handleCopy = useCallback(async (text: string, id: string) => {
    try {
      await navigator.clipboard.writeText(text);
      setCopiedId(id);
      window.setTimeout(() => setCopiedId((prev) => (prev === id ? null : prev)), 1800);
    } catch {
      // ignore clipboard errors
    }
  }, []);

  const callRpc = useCallback(
    async (method: string, params: unknown[] = []): Promise<unknown> => {
      if (!rpc.url.trim()) {
        throw new Error('Inserisci URL RPC del nodo locale (es. http://127.0.0.1:27486).');
      }
      const headers: Record<string, string> = {
        'Content-Type': 'text/plain',
      };
      if (rpc.user || rpc.password) {
        headers.Authorization = `Basic ${btoa(`${rpc.user}:${rpc.password}`)}`;
      }
      const res = await fetch(rpc.url.trim(), {
        method: 'POST',
        headers,
        body: JSON.stringify({
          jsonrpc: '1.0',
          id: 'verus-web-console',
          method,
          params,
        }),
      });
      if (res.status === 401) {
        throw new Error('Autenticazione RPC rifiutata (verifica rpcuser e rpcpassword).');
      }
      const rawText = await res.text();
      let data: { result?: unknown; error?: { code?: number; message?: string } | null };
      try {
        data = JSON.parse(rawText);
      } catch {
        if (res.status === 500 && rawText.includes('Work queue depth exceeded')) {
          throw new Error(
            'Nodo occupato: coda RPC piena (Work queue depth exceeded). Aggiungi rpcworkqueue=256 e rpcthreads=16 in VRSC.conf oppure attendi il completamento del rescan.',
          );
        }
        throw new Error(`Risposta non JSON (HTTP ${res.status}): ${rawText.slice(0, 160)}`);
      }
      if (data.error) {
        throw new Error(data.error.message || `Errore RPC ${data.error.code ?? ''}`);
      }
      return data.result;
    },
    [rpc],
  );

  const refreshNodeData = useCallback(async () => {
    setLoadingNode(true);
    setConnectionError(null);
    setOpProgress({ label: 'Connessione al nodo e aggiornamento stato in corso...', status: 'running' });
    try {
      const bc = (await callRpc('getblockchaininfo')) as BlockchainInfo;
      setOpProgress({ label: 'Caricamento saldo e storico transazioni...', percent: 55, status: 'running' });
      const [wal, net, txs, addrs] = await Promise.all([
        callRpc('getwalletinfo') as Promise<WalletInfo>,
        callRpc('getnetworkinfo').catch(() => null) as Promise<{ connections?: number } | null>,
        callRpc('listtransactions', ['*', 150, 0, true]) as Promise<TxItem[]>,
        callRpc('listreceivedbyaddress', [0, true, true]).catch(() => []) as Promise<AddressItem[]>,
      ]);
      setBlockchain(bc);
      setWallet(wal);
      setConnectionsCount(net?.connections ?? null);
      setTransactions(Array.isArray(txs) ? [...txs].reverse() : []);
      setAddresses(Array.isArray(addrs) ? addrs : []);
      setConnected(true);
      setShowConnectPanel(false);
      setOpProgress({ label: 'Dati del nodo aggiornati', percent: 100, status: 'done' });
    } catch (err) {
      setConnected(false);
      const msg = err instanceof Error ? err.message : 'Connessione al nodo non riuscita.';
      const readable =
        msg === 'Failed to fetch'
          ? 'Impossibile raggiungere il nodo locale dal browser (verusd fermo o CORS bloccato). Su Windows usa direttamente verus-wallet-gui.exe incluso nel pacchetto portatile.'
          : msg;
      setConnectionError(readable);
      setOpProgress({ label: 'Connessione RPC non riuscita', percent: 100, status: 'error' });
    } finally {
      setLoadingNode(false);
    }
  }, [callRpc]);

  const filteredTransactions = useMemo(() => {
    const q = txFilter.trim().toLowerCase();
    if (!q) return transactions;
    return transactions.filter(
      (t) =>
        (t.address ?? '').toLowerCase().includes(q) ||
        t.txid.toLowerCase().includes(q) ||
        t.category.toLowerCase().includes(q),
    );
  }, [transactions, txFilter]);

  const importCliCommand = useMemo(() => {
    const safeKey = wifKey.trim() || '<CHIAVE_PRIVATA_WIF>';
    const safeLabel = importLabel.trim();
    const prefix = confPortableDir ? 'verus.exe -datadir=.\\data\\VRSC' : 'verus.exe';
    return `${prefix} importprivkey "${safeKey}" "${safeLabel}" ${importRescan ? 'true' : 'false'}`;
  }, [wifKey, importLabel, importRescan, confPortableDir]);

  const sendCliCommand = useMemo(() => {
    const addr = sendTo.trim() || '<INDIRIZZO_DESTINATARIO>';
    const amt = sendAmount.trim() || '0.0';
    const prefix = confPortableDir ? 'verus.exe -datadir=.\\data\\VRSC' : 'verus.exe';
    if (sendComment.trim() || subtractFee) {
      return `${prefix} sendtoaddress "${addr}" ${amt} "${sendComment.trim()}" "" ${subtractFee ? 'true' : 'false'}`;
    }
    return `${prefix} sendtoaddress "${addr}" ${amt}`;
  }, [sendTo, sendAmount, sendComment, subtractFee, confPortableDir]);

  const vrscConfContent = useMemo(() => {
    const lines = [
      'server=1',
      `rpcuser=${confUser.trim() || 'verususer'}`,
      `rpcpassword=${confPass.trim() || 'veruspass'}`,
      `rpcport=${confPort.trim() || '27486'}`,
      'rpcallowip=127.0.0.1',
      'rpcworkqueue=256',
      'rpcthreads=16',
    ];
    if (confTxIndex) lines.push('txindex=1');
    return `${lines.join('\r\n')}\r\n`;
  }, [confUser, confPass, confPort, confTxIndex]);

  const portableBatContent = useMemo(() => {
    return [
      '@echo off',
      'cd /d "%~dp0"',
      'if not exist "data\\VRSC" mkdir "data\\VRSC"',
      'start "" "verus-wallet-gui.exe"',
      '',
    ].join('\r\n');
  }, []);

  const handleImportPrivKey = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!wifKey.trim()) {
      setImportFeedback({ ok: false, text: 'Inserisci una chiave privata WIF.' });
      return;
    }
    setImportBusy(true);
    setImportFeedback(null);
    setOpProgress({
      label: importRescan
        ? 'Importazione chiave WIF e rescan dal blocco 0 in corso...'
        : 'Importazione chiave WIF in corso...',
      status: 'running',
    });
    try {
      await callRpc('importprivkey', [wifKey.trim(), importLabel.trim(), importRescan]);
      const okMsg = importRescan
        ? 'Chiave importata e rescan dal blocco 0 completato.'
        : 'Chiave importata correttamente.';
      setImportFeedback({ ok: true, text: okMsg });
      setWifKey('');
      await refreshNodeData();
      setOpProgress({ label: okMsg, percent: 100, status: 'done' });
    } catch (err) {
      const msg = err instanceof Error ? err.message : 'Errore durante importprivkey.';
      setImportFeedback({ ok: false, text: msg });
      setOpProgress({ label: msg, percent: 100, status: 'error' });
    } finally {
      setImportBusy(false);
    }
  };

  const handleFullRescan = async () => {
    setRescanBusy(true);
    setRescanNotice(null);
    setOpProgress({ label: 'Rescan completo dal blocco 0 in corso...', status: 'running' });
    try {
      await callRpc('rescanfromheight', [0]);
      setRescanNotice('Rescan completo dal blocco 0 completato.');
      await refreshNodeData();
      setOpProgress({ label: 'Rescan completo dal blocco 0 completato', percent: 100, status: 'done' });
    } catch (err) {
      const msg = err instanceof Error ? err.message : 'Errore durante rescanfromheight.';
      setRescanNotice(msg);
      setOpProgress({ label: msg, percent: 100, status: 'error' });
    } finally {
      setRescanBusy(false);
    }
  };

  const handleSendSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    const numeric = Number(sendAmount.replace(',', '.'));
    if (!sendTo.trim() || !Number.isFinite(numeric) || numeric <= 0) {
      setSendFeedback({ ok: false, text: 'Inserisci un indirizzo destinatario e un importo VRSC valido.' });
      return;
    }
    if (!confirmSend) {
      setConfirmSend(true);
      return;
    }
    setSendBusy(true);
    setSendFeedback(null);
    setOpProgress({ label: 'Firma e trasmissione transazione VRSC in corso...', status: 'running' });
    try {
      const txid = await callRpc('sendtoaddress', [
        sendTo.trim(),
        numeric,
        sendComment.trim(),
        '',
        subtractFee,
      ]);
      setSendFeedback({
        ok: true,
        text: `Transazione inviata. TXID: ${String(txid)}`,
      });
      setSendAmount('');
      setSendComment('');
      setConfirmSend(false);
      await refreshNodeData();
      setOpProgress({ label: 'Transazione inviata con successo', percent: 100, status: 'done' });
    } catch (err) {
      const msg = err instanceof Error ? err.message : 'Errore invio transazione.';
      setSendFeedback({ ok: false, text: msg });
      setConfirmSend(false);
      setOpProgress({ label: msg, percent: 100, status: 'error' });
    } finally {
      setSendBusy(false);
    }
  };

  const executeConsoleCommand = async (rawCmd: string) => {
    const trimmed = rawCmd.trim();
    if (!trimmed) return;
    setConsoleBusy(true);
    const ts = new Date().toLocaleTimeString('it-IT');
    setOpProgress({ label: `Esecuzione comando RPC: ${trimmed.split(' ')[0]}...`, status: 'running' });
    try {
      const { method, params } = parseCliInput(trimmed);
      const res = await callRpc(method, params);
      setConsoleLog((prev) => [
        {
          id: Date.now(),
          command: trimmed,
          output: JSON.stringify(res, null, 2),
          isError: false,
          timestamp: ts,
        },
        ...prev,
      ]);
      setConsoleInput('');
      if (['importprivkey', 'sendtoaddress', 'rescanfromheight', 'getnewaddress'].includes(method)) {
        await refreshNodeData();
      }
      setOpProgress({ label: `Comando ${method} completato`, percent: 100, status: 'done' });
    } catch (err) {
      const msg = err instanceof Error ? err.message : 'Errore esecuzione comando RPC.';
      setConsoleLog((prev) => [
        {
          id: Date.now(),
          command: trimmed,
          output: msg,
          isError: true,
          timestamp: ts,
        },
        ...prev,
      ]);
      setOpProgress({ label: msg, percent: 100, status: 'error' });
    } finally {
      setConsoleBusy(false);
    }
  };

  const navItems: { id: SectionId; label: string; icon: React.ReactNode }[] = [
    { id: 'overview', label: 'Panoramica', icon: <LayoutDashboard className="h-4 w-4" /> },
    { id: 'import', label: 'Importa Chiave', icon: <KeyRound className="h-4 w-4" /> },
    { id: 'send', label: 'Invia VRSC', icon: <Send className="h-4 w-4" /> },
    { id: 'console', label: 'Console RPC', icon: <Terminal className="h-4 w-4" /> },
    { id: 'portable', label: 'Pacchetto Windows (.exe)', icon: <Wrench className="h-4 w-4" /> },
  ];

  const sectionLabels: Record<SectionId, string> = {
    overview: 'Panoramica e Transazioni',
    import: 'Importa Chiave (importprivkey)',
    send: 'Invia VRSC',
    console: 'Console RPC',
    portable: 'Pacchetto Portatile Windows (.exe)',
  };

  const syncPct =
    blockchain?.verificationprogress !== undefined
      ? `${(blockchain.verificationprogress * 100).toFixed(2)}%`
      : '—';

  return (
    <div className="min-h-screen flex bg-slate-50 text-slate-900">
      {/* Sidebar */}
      <aside className="hidden md:flex md:w-64 md:flex-col bg-slate-900 text-slate-100 shrink-0 border-r border-slate-800">
        <div className="h-16 px-6 flex items-center border-b border-slate-800">
          <span className="text-base font-bold tracking-tight text-white whitespace-nowrap">
            VerusCoin Console
          </span>
        </div>

        <nav className="flex-1 p-4 space-y-1">
          {navItems.map((item) => {
            const active = section === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setSection(item.id)}
                className={`w-full flex items-center gap-3 px-3 py-2.5 text-sm font-medium rounded-lg transition-colors text-left whitespace-nowrap ${
                  active
                    ? 'bg-blue-600 text-white'
                    : 'text-slate-300 hover:bg-slate-800 hover:text-white'
                }`}
              >
                {item.icon}
                <span className="truncate">{item.label}</span>
              </button>
            );
          })}
        </nav>

        <div className="p-5 border-t border-slate-800 text-xs text-slate-400 space-y-1">
          <div className="font-medium text-slate-200">
            {connected ? `Connesso (${blockchain?.chain ?? 'VRSC'})` : 'Nodo locale non connesso'}
          </div>
          <div className="font-mono truncate">
            {rpc.url || '127.0.0.1:27486'}
          </div>
        </div>
      </aside>

      {/* Main Content */}
      <div className="flex-1 flex flex-col min-w-0">
        {/* Top Bar Contract: Breadcrumb left + single primary action right */}
        <header className="h-16 bg-white border-b border-slate-200 px-6 flex items-center justify-between gap-6 shrink-0">
          <div className="flex items-center gap-2 text-sm text-slate-500 min-w-0">
            <span className="font-medium text-slate-900 whitespace-nowrap">VerusCoin 1.3.0</span>
            <span aria-hidden="true">/</span>
            <span className="truncate">{sectionLabels[section]}</span>
          </div>

          <div className="flex items-center gap-3 shrink-0">
            <button
              type="button"
              onClick={() => setShowConnectPanel((v) => !v)}
              className="px-3 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50 transition-colors whitespace-nowrap shrink-0"
            >
              Configura RPC
            </button>
            <button
              type="button"
              onClick={refreshNodeData}
              disabled={loadingNode}
              className="inline-flex items-center gap-2 px-4 py-2 text-xs font-semibold text-white bg-blue-600 rounded-lg hover:bg-blue-700 disabled:opacity-60 transition-colors whitespace-nowrap shrink-0"
            >
              <RefreshCw className={`h-3.5 w-3.5 ${loadingNode ? 'animate-spin' : ''}`} />
              <span>{connected ? 'Aggiorna Nodo' : 'Connetti al Nodo'}</span>
            </button>
          </div>
        </header>

        {/* Mobile navigation bar */}
        <div className="md:hidden bg-white border-b border-slate-200 px-4 py-2 flex items-center gap-1 overflow-x-auto">
          {navItems.map((item) => (
            <button
              key={item.id}
              type="button"
              onClick={() => setSection(item.id)}
              className={`px-3 py-1.5 text-xs font-medium rounded-md whitespace-nowrap shrink-0 ${
                section === item.id
                  ? 'bg-slate-900 text-white'
                  : 'text-slate-600 hover:bg-slate-100'
              }`}
            >
              {item.label}
            </button>
          ))}
        </div>

        {/* Global Operation Progress Bar */}
        {(opProgress || (connected && blockchain?.verificationprogress !== undefined && blockchain.verificationprogress < 0.9995)) && (
          <div className="bg-white border-b border-slate-200 px-6 py-2.5">
            <div className="max-w-6xl mx-auto flex flex-col sm:flex-row sm:items-center gap-3">
              <div className="flex-1 min-w-0 flex items-center justify-between gap-4 text-xs">
                <span
                  className={`font-medium truncate ${
                    opProgress?.status === 'error'
                      ? 'text-red-700'
                      : opProgress?.status === 'done'
                        ? 'text-green-700'
                        : 'text-slate-700'
                  }`}
                >
                  {opProgress
                    ? opProgress.label
                    : `Sincronizzazione blockchain in corso (${syncPct})`}
                </span>
                <span className="font-mono text-slate-500 shrink-0">
                  {opProgress
                    ? opProgress.percent !== undefined
                      ? `${opProgress.percent}%`
                      : 'In corso'
                    : syncPct}
                </span>
              </div>
              <div className="w-full sm:w-64 h-2 bg-slate-200 rounded-full overflow-hidden shrink-0">
                {opProgress?.status === 'running' && opProgress.percent === undefined ? (
                  <div className="h-full w-2/5 bg-blue-600 rounded-full progress-indeterminate" />
                ) : (
                  <div
                    className={`h-full rounded-full transition-[width] duration-200 ${
                      opProgress?.status === 'error'
                        ? 'bg-red-600'
                        : opProgress?.status === 'done'
                          ? 'bg-green-600'
                          : 'bg-blue-600'
                    }`}
                    style={{
                      width: `${
                        opProgress?.percent ??
                        Math.min(100, Math.round((blockchain?.verificationprogress ?? 0) * 100))
                      }%`,
                    }}
                  />
                )}
              </div>
            </div>
          </div>
        )}

        {/* Optional RPC connection drawer */}
        {showConnectPanel && (
          <div className="bg-white border-b border-slate-200 px-6 py-4">
            <div className="max-w-5xl grid grid-cols-1 sm:grid-cols-4 gap-4 items-end">
              <div>
                <label className="block text-xs font-medium text-slate-700 mb-1">
                  Endpoint RPC locale
                </label>
                <input
                  type="text"
                  value={rpc.url}
                  onChange={(e) => setRpc((prev) => ({ ...prev, url: e.target.value }))}
                  placeholder="http://127.0.0.1:27486"
                  className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                />
              </div>
              <div>
                <label className="block text-xs font-medium text-slate-700 mb-1">
                  rpcuser
                </label>
                <input
                  type="text"
                  value={rpc.user}
                  onChange={(e) => setRpc((prev) => ({ ...prev, user: e.target.value }))}
                  placeholder="verususer"
                  className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                />
              </div>
              <div>
                <label className="block text-xs font-medium text-slate-700 mb-1">
                  rpcpassword
                </label>
                <input
                  type="password"
                  value={rpc.password}
                  onChange={(e) => setRpc((prev) => ({ ...prev, password: e.target.value }))}
                  placeholder="password da VRSC.conf"
                  className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                />
              </div>
              <div className="flex items-center gap-2">
                <button
                  type="button"
                  onClick={refreshNodeData}
                  disabled={loadingNode}
                  className="w-full px-4 py-2 text-sm font-semibold text-white bg-slate-900 rounded-lg hover:bg-slate-800 transition-colors"
                >
                  Verifica Connessione
                </button>
              </div>
            </div>
          </div>
        )}

        <main className="flex-1 p-6 max-w-6xl w-full mx-auto space-y-6">
          {connectionError && (
            <div className="bg-red-50 border border-red-200 rounded-lg px-4 py-3 text-sm text-red-800">
              {connectionError}
            </div>
          )}

          {/* SECTION 1: OVERVIEW */}
          {section === 'overview' && (
            <>
              <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-4 gap-4">
                <div className="bg-white border border-slate-200 rounded-lg p-5">
                  <div className="text-xs font-medium text-slate-500">Saldo Confermato</div>
                  <div className="mt-2 text-2xl font-bold font-mono text-slate-900">
                    {formatVrsc(wallet?.balance)} <span className="text-sm font-semibold text-slate-500">VRSC</span>
                  </div>
                </div>
                <div className="bg-white border border-slate-200 rounded-lg p-5">
                  <div className="text-xs font-medium text-slate-500">In Attesa / Immaturo</div>
                  <div className="mt-2 text-2xl font-bold font-mono text-slate-900">
                    {connected
                      ? `${formatVrsc((wallet?.unconfirmed_balance ?? 0) + (wallet?.immature_balance ?? 0))}`
                      : '—'}
                  </div>
                </div>
                <div className="bg-white border border-slate-200 rounded-lg p-5">
                  <div className="text-xs font-medium text-slate-500">Altezza Blocchi</div>
                  <div className="mt-2 text-2xl font-bold font-mono text-slate-900">
                    {blockchain?.blocks !== undefined ? blockchain.blocks.toLocaleString('it-IT') : '—'}
                  </div>
                  <div className="mt-1 text-xs text-slate-500 font-mono">
                    {blockchain?.headers ? `Header: ${blockchain.headers.toLocaleString('it-IT')} · ${syncPct}` : 'In attesa di connessione'}
                  </div>
                </div>
                <div className="bg-white border border-slate-200 rounded-lg p-5">
                  <div className="text-xs font-medium text-slate-500">Stato Rete</div>
                  <div className="mt-2 text-xl font-bold text-slate-900">
                    {connected ? 'Connesso' : 'Disconnesso'}
                  </div>
                  <div className="mt-1 text-xs text-slate-500">
                    {connected ? `${connectionsCount ?? 0} peer collegati · ${wallet?.txcount ?? 0} tx` : 'Usa verus-wallet-gui.exe su Windows'}
                  </div>
                </div>
              </div>

              <div className="bg-white border border-slate-200 rounded-lg overflow-hidden">
                <div className="px-5 py-4 border-b border-slate-200 flex flex-col sm:flex-row sm:items-center sm:justify-between gap-3">
                  <div>
                    <h2 className="text-base font-semibold text-slate-900">Storico Transazioni</h2>
                    <p className="text-xs text-slate-500 mt-0.5">
                      Include tutte le transazioni storiche degli indirizzi trasparenti importati.
                    </p>
                  </div>
                  <div className="flex items-center gap-2">
                    <input
                      type="text"
                      value={txFilter}
                      onChange={(e) => setTxFilter(e.target.value)}
                      placeholder="Filtra per indirizzo R... o TXID"
                      className="px-3 py-2 text-xs bg-white border border-slate-300 rounded-lg w-56 focus:outline-none focus:ring-2 focus:ring-blue-600"
                    />
                    <button
                      type="button"
                      onClick={handleFullRescan}
                      disabled={!connected || rescanBusy}
                      className="px-3 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50 disabled:opacity-50 whitespace-nowrap"
                    >
                      {rescanBusy ? 'Rescan in corso...' : 'Rescan dal Blocco 0'}
                    </button>
                  </div>
                </div>

                {rescanNotice && (
                  <div className="px-5 py-2.5 bg-slate-50 border-b border-slate-200 text-xs text-slate-700">
                    {rescanNotice}
                  </div>
                )}

                {!connected ? (
                  <div className="p-10 text-center space-y-4">
                    <div className="text-sm font-medium text-slate-900">
                      Nessun nodo VerusCoin locale collegato a questa vista web
                    </div>
                    <p className="text-sm text-slate-500 max-w-xl mx-auto">
                      Per gestire il wallet su Windows senza installazione, avvia <code className="text-slate-800 font-semibold">verus-wallet-gui.exe</code> dal pacchetto compilato su GitHub, oppure configura l&apos;accesso RPC locale qui sopra.
                    </p>
                    <div className="flex items-center justify-center gap-3 pt-1">
                      <button
                        type="button"
                        onClick={() => setSection('portable')}
                        className="px-4 py-2 text-xs font-semibold text-white bg-blue-600 rounded-lg hover:bg-blue-700"
                      >
                        Apri Setup Windows (.exe)
                      </button>
                      <button
                        type="button"
                        onClick={() => setShowConnectPanel(true)}
                        className="px-4 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                      >
                        Configura RPC Locale
                      </button>
                    </div>
                  </div>
                ) : filteredTransactions.length === 0 ? (
                  <div className="p-10 text-center text-sm text-slate-500">
                    Nessuna transazione trovata nel wallet corrente. Se hai importato una chiave pubblica di recente, esegui un rescan completo dal blocco 0.
                  </div>
                ) : (
                  <div className="overflow-x-auto">
                    <table className="w-full text-left border-collapse">
                      <thead>
                        <tr className="border-b border-slate-200 bg-slate-50 text-xs font-semibold text-slate-600">
                          <th className="py-2.5 px-4">Data / Ora</th>
                          <th className="py-2.5 px-4">Tipo</th>
                          <th className="py-2.5 px-4 text-right">Importo (VRSC)</th>
                          <th className="py-2.5 px-4 text-right">Conf.</th>
                          <th className="py-2.5 px-4">Indirizzo</th>
                          <th className="py-2.5 px-4">TXID</th>
                        </tr>
                      </thead>
                      <tbody className="divide-y divide-slate-200 text-xs">
                        {filteredTransactions.map((tx, idx) => {
                          const isReceive = tx.category === 'receive' || tx.category === 'generate';
                          return (
                            <tr key={`${tx.txid}-${idx}`} className="hover:bg-slate-50">
                              <td className="py-2.5 px-4 font-mono text-slate-600 whitespace-nowrap">
                                {formatDate(tx.time)}
                              </td>
                              <td className="py-2.5 px-4 whitespace-nowrap">
                                <span className={`inline-flex items-center gap-1.5 font-medium ${isReceive ? 'text-green-700' : 'text-slate-700'}`}>
                                  {isReceive ? <ArrowDownLeft className="h-3.5 w-3.5" /> : <ArrowUpRight className="h-3.5 w-3.5" />}
                                  <span>{tx.category}</span>
                                </span>
                              </td>
                              <td className={`py-2.5 px-4 text-right font-mono font-semibold whitespace-nowrap ${tx.amount >= 0 ? 'text-green-700' : 'text-slate-900'}`}>
                                {tx.amount > 0 ? `+${formatVrsc(tx.amount)}` : formatVrsc(tx.amount)}
                              </td>
                              <td className="py-2.5 px-4 text-right font-mono text-slate-600">
                                {tx.confirmations}
                              </td>
                              <td className="py-2.5 px-4 font-mono text-slate-700 max-w-[210px] truncate">
                                {tx.address || '—'}
                              </td>
                              <td className="py-2.5 px-4 font-mono text-slate-500">
                                <button
                                  type="button"
                                  onClick={() => handleCopy(tx.txid, `tx-${idx}`)}
                                  className="inline-flex items-center gap-1.5 hover:text-slate-900"
                                  title="Copia TXID"
                                >
                                  <span className="max-w-[140px] truncate">{tx.txid}</span>
                                  {copiedId === `tx-${idx}` ? <Check className="h-3.5 w-3.5 text-green-600" /> : <Copy className="h-3.5 w-3.5" />}
                                </button>
                              </td>
                            </tr>
                          );
                        })}
                      </tbody>
                    </table>
                  </div>
                )}
              </div>
            </>
          )}

          {/* SECTION 2: IMPORT PRIVKEY */}
          {section === 'import' && (
            <div className="grid grid-cols-1 lg:grid-cols-3 gap-6">
              <div className="lg:col-span-2 bg-white border border-slate-200 rounded-lg p-6">
                <h2 className="text-base font-semibold text-slate-900">Importa Chiave Privata (importprivkey)</h2>
                <p className="text-sm text-slate-600 mt-1">
                  Importa la chiave privata WIF di un indirizzo pubblico trasparente (<code className="font-mono text-slate-800">R...</code>). Con la modifica applicata a <code className="font-mono text-slate-800">verusd.exe</code>, il rescan parte sempre dal blocco 0 e resta attivo finché non termina.
                </p>

                <form onSubmit={handleImportPrivKey} className="mt-5 space-y-4">
                  <div>
                    <label className="block text-xs font-medium text-slate-700 mb-1">
                      Chiave Privata WIF
                    </label>
                    <div className="flex items-center gap-2">
                      <input
                        type={showWif ? 'text' : 'password'}
                        value={wifKey}
                        onChange={(e) => setWifKey(e.target.value)}
                        placeholder="Incolla la chiave privata WIF..."
                        className="flex-1 px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                      />
                      <button
                        type="button"
                        onClick={() => setShowWif((v) => !v)}
                        className="p-2 text-slate-600 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                        aria-label={showWif ? 'Nascondi chiave' : 'Mostra chiave'}
                      >
                        {showWif ? <EyeOff className="h-4 w-4" /> : <Eye className="h-4 w-4" />}
                      </button>
                    </div>
                  </div>

                  <div>
                    <label className="block text-xs font-medium text-slate-700 mb-1">
                      Etichetta (opzionale)
                    </label>
                    <input
                      type="text"
                      value={importLabel}
                      onChange={(e) => setImportLabel(e.target.value)}
                      placeholder="es. Wallet Principale"
                      className="w-full px-3 py-2 text-sm bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                    />
                  </div>

                  <label className="flex items-center gap-2.5 text-sm text-slate-700 cursor-pointer">
                    <input
                      type="checkbox"
                      checked={importRescan}
                      onChange={(e) => setImportRescan(e.target.checked)}
                      className="h-4 w-4 rounded border-slate-300 text-blue-600 focus:ring-blue-600"
                    />
                    <span>Esegui rescan completo dal blocco 0 (consigliato per vedere tutto lo storico)</span>
                  </label>

                  <div className="pt-2 flex flex-wrap items-center gap-3">
                    <button
                      type="submit"
                      disabled={!connected || importBusy}
                      className="px-4 py-2.5 text-sm font-semibold text-white bg-blue-600 rounded-lg hover:bg-blue-700 disabled:opacity-50 transition-colors"
                    >
                      {importBusy ? 'Importazione e rescan in corso...' : 'Esegui importprivkey via RPC'}
                    </button>
                    {!connected && (
                      <span className="text-xs text-slate-500">
                        Collega il nodo locale oppure usa il comando generato qui a destra nella GUI Windows.
                      </span>
                    )}
                  </div>

                  {importFeedback && (
                    <div
                      className={`p-3 rounded-lg text-sm border ${
                        importFeedback.ok
                          ? 'bg-green-50 border-green-200 text-green-800'
                          : 'bg-red-50 border-red-200 text-red-800'
                      }`}
                    >
                      {importFeedback.text}
                    </div>
                  )}
                </form>
              </div>

              <div className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
                <h3 className="text-sm font-semibold text-slate-900">Comando Equivalente Console</h3>
                <p className="text-xs text-slate-500">
                  Puoi copiarlo nella scheda <strong>Console RPC</strong> di <code className="font-mono">verus-wallet-gui.exe</code> oppure da terminale Windows.
                </p>
                <pre className="p-3 bg-slate-900 text-slate-100 rounded-lg text-xs font-mono overflow-x-auto whitespace-pre-wrap break-all">
                  {importCliCommand}
                </pre>
                <button
                  type="button"
                  onClick={() => handleCopy(importCliCommand, 'import-cli')}
                  className="w-full inline-flex items-center justify-center gap-2 px-3 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                >
                  {copiedId === 'import-cli' ? <Check className="h-3.5 w-3.5 text-green-600" /> : <Copy className="h-3.5 w-3.5" />}
                  <span>{copiedId === 'import-cli' ? 'Comando copiato' : 'Copia comando'}</span>
                </button>

                {addresses.length > 0 && (
                  <div className="pt-4 border-t border-slate-200 space-y-2">
                    <div className="text-xs font-semibold text-slate-700">Indirizzi nel Wallet ({addresses.length})</div>
                    <div className="space-y-1.5 max-h-48 overflow-y-auto">
                      {addresses.map((a) => (
                        <div key={a.address} className="flex items-center justify-between gap-2 text-xs py-1">
                          <span className="font-mono text-slate-700 truncate">{a.address}</span>
                          <span className="font-mono font-medium text-slate-900 shrink-0">{formatVrsc(a.amount)}</span>
                        </div>
                      ))}
                    </div>
                  </div>
                )}
              </div>
            </div>
          )}

          {/* SECTION 3: SEND VRSC */}
          {section === 'send' && (
            <div className="grid grid-cols-1 lg:grid-cols-3 gap-6">
              <div className="lg:col-span-2 bg-white border border-slate-200 rounded-lg p-6">
                <h2 className="text-base font-semibold text-slate-900">Invia VRSC</h2>
                <p className="text-sm text-slate-600 mt-1">
                  Invia VerusCoin verso un indirizzo trasparente (<code className="font-mono">R...</code>) o VerusID (<code className="font-mono">nome@</code>).
                </p>

                <form onSubmit={handleSendSubmit} className="mt-5 space-y-4">
                  <div>
                    <label className="block text-xs font-medium text-slate-700 mb-1">
                      Indirizzo Destinatario
                    </label>
                    <input
                      type="text"
                      value={sendTo}
                      onChange={(e) => {
                        setSendTo(e.target.value);
                        setConfirmSend(false);
                      }}
                      placeholder="R..."
                      className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                    />
                  </div>

                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-4">
                    <div>
                      <label className="block text-xs font-medium text-slate-700 mb-1">
                        Importo (VRSC)
                      </label>
                      <input
                        type="text"
                        value={sendAmount}
                        onChange={(e) => {
                          setSendAmount(e.target.value);
                          setConfirmSend(false);
                        }}
                        placeholder="0.00"
                        className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                      />
                    </div>
                    <div>
                      <label className="block text-xs font-medium text-slate-700 mb-1">
                        Commento (opzionale)
                      </label>
                      <input
                        type="text"
                        value={sendComment}
                        onChange={(e) => setSendComment(e.target.value)}
                        placeholder="Nota interna"
                        className="w-full px-3 py-2 text-sm bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                      />
                    </div>
                  </div>

                  <label className="flex items-center gap-2.5 text-sm text-slate-700 cursor-pointer">
                    <input
                      type="checkbox"
                      checked={subtractFee}
                      onChange={(e) => setSubtractFee(e.target.checked)}
                      className="h-4 w-4 rounded border-slate-300 text-blue-600 focus:ring-blue-600"
                    />
                    <span>Sottrai la commissione di rete dall&apos;importo inviato</span>
                  </label>

                  {confirmSend && (
                    <div className="p-3 bg-amber-50 border border-amber-200 rounded-lg text-sm text-amber-900">
                      Confermi l&apos;invio di <strong className="font-mono">{sendAmount} VRSC</strong> a{' '}
                      <strong className="font-mono break-all">{sendTo}</strong>? Premi di nuovo il pulsante per inviare.
                    </div>
                  )}

                  <div className="pt-2 flex items-center gap-3">
                    <button
                      type="submit"
                      disabled={!connected || sendBusy}
                      className="px-4 py-2.5 text-sm font-semibold text-white bg-blue-600 rounded-lg hover:bg-blue-700 disabled:opacity-50"
                    >
                      {sendBusy ? 'Invio in corso...' : confirmSend ? 'Conferma Invio Definitivo' : 'Prepara Invio VRSC'}
                    </button>
                    {confirmSend && (
                      <button
                        type="button"
                        onClick={() => setConfirmSend(false)}
                        className="px-3 py-2.5 text-sm font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                      >
                        Annulla
                      </button>
                    )}
                  </div>

                  {sendFeedback && (
                    <div
                      className={`p-3 rounded-lg text-sm border break-all ${
                        sendFeedback.ok
                          ? 'bg-green-50 border-green-200 text-green-800'
                          : 'bg-red-50 border-red-200 text-red-800'
                      }`}
                    >
                      {sendFeedback.text}
                    </div>
                  )}
                </form>
              </div>

              <div className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
                <h3 className="text-sm font-semibold text-slate-900">Comando Equivalente CLI</h3>
                <pre className="p-3 bg-slate-900 text-slate-100 rounded-lg text-xs font-mono overflow-x-auto whitespace-pre-wrap break-all">
                  {sendCliCommand}
                </pre>
                <button
                  type="button"
                  onClick={() => handleCopy(sendCliCommand, 'send-cli')}
                  className="w-full inline-flex items-center justify-center gap-2 px-3 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                >
                  {copiedId === 'send-cli' ? <Check className="h-3.5 w-3.5 text-green-600" /> : <Copy className="h-3.5 w-3.5" />}
                  <span>{copiedId === 'send-cli' ? 'Comando copiato' : 'Copia comando'}</span>
                </button>
              </div>
            </div>
          )}

          {/* SECTION 4: CONSOLE RPC */}
          {section === 'console' && (
            <div className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
              <div className="flex flex-col sm:flex-row sm:items-center sm:justify-between gap-3">
                <div>
                  <h2 className="text-base font-semibold text-slate-900">Console RPC</h2>
                  <p className="text-xs text-slate-500 mt-0.5">
                    Esegui comandi direttamente sul nodo connesso (stessa sintassi di <code className="font-mono">verus-cli</code> e della GUI Windows).
                  </p>
                </div>
                <div className="flex flex-wrap items-center gap-1.5">
                  {[
                    'getblockchaininfo',
                    'getwalletinfo',
                    'listtransactions "*" 20 0 true',
                    'rescanfromheight 0',
                  ].map((preset) => (
                    <button
                      key={preset}
                      type="button"
                      onClick={() => setConsoleInput(preset)}
                      className="px-2.5 py-1.5 text-xs font-mono text-slate-700 bg-slate-100 hover:bg-slate-200 rounded-md transition-colors"
                    >
                      {preset.split(' ')[0]}
                    </button>
                  ))}
                </div>
              </div>

              <form
                onSubmit={(e) => {
                  e.preventDefault();
                  executeConsoleCommand(consoleInput);
                }}
                className="flex items-center gap-2"
              >
                <input
                  type="text"
                  value={consoleInput}
                  onChange={(e) => setConsoleInput(e.target.value)}
                  placeholder='es. importprivkey "chiaveWIF" "etichetta" true'
                  className="flex-1 px-3 py-2.5 text-sm font-mono bg-white border border-slate-300 rounded-lg focus:outline-none focus:ring-2 focus:ring-blue-600"
                />
                <button
                  type="submit"
                  disabled={!connected || consoleBusy}
                  className="px-4 py-2.5 text-sm font-semibold text-white bg-slate-900 rounded-lg hover:bg-slate-800 disabled:opacity-50 whitespace-nowrap"
                >
                  {consoleBusy ? 'Esecuzione...' : 'Esegui'}
                </button>
              </form>

              <div className="bg-slate-950 text-slate-100 rounded-lg p-4 min-h-[300px] max-h-[460px] overflow-y-auto font-mono text-xs space-y-4">
                {consoleLog.length === 0 ? (
                  <div className="text-slate-400">
                    Nessun comando eseguito in questa sessione. Se il nodo non è collegato via browser, esegui gli stessi comandi nella scheda &quot;Console RPC&quot; di verus-wallet-gui.exe.
                  </div>
                ) : (
                  consoleLog.map((entry) => (
                    <div key={entry.id} className="border-b border-slate-800 pb-3 last:border-b-0">
                      <div className="text-slate-400">
                        [{entry.timestamp}] &gt; <span className="text-white">{entry.command}</span>
                      </div>
                      <pre className={`mt-1.5 whitespace-pre-wrap break-all ${entry.isError ? 'text-red-400' : 'text-emerald-300'}`}>
                        {entry.output}
                      </pre>
                    </div>
                  ))
                )}
              </div>
            </div>
          )}

          {/* SECTION 5: PORTABLE WINDOWS EXE */}
          {section === 'portable' && (
            <div className="grid grid-cols-1 lg:grid-cols-2 gap-6">
              <div className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
                <h2 className="text-base font-semibold text-slate-900">
                  Pacchetto Portatile Windows (.exe senza installazione)
                </h2>
                <p className="text-sm text-slate-600">
                  Il workflow GitHub compila automaticamente l&apos;interfaccia grafica Windows nativa insieme al nodo VerusCoin corretto:
                </p>

                <div className="border border-slate-200 rounded-lg divide-y divide-slate-200 text-sm">
                  <div className="p-3 flex items-center justify-between gap-4">
                    <span className="font-mono font-semibold text-slate-900">verus-wallet-gui.exe</span>
                    <span className="text-xs text-slate-600 text-right">Interfaccia grafica Windows portatile (Panoramica, importprivkey, Invia, Console)</span>
                  </div>
                  <div className="p-3 flex items-center justify-between gap-4">
                    <span className="font-mono font-semibold text-slate-900">verusd.exe</span>
                    <span className="text-xs text-slate-600 text-right">Nodo/Daemon con rescan completo dal blocco 0 per importprivkey</span>
                  </div>
                  <div className="p-3 flex items-center justify-between gap-4">
                    <span className="font-mono font-semibold text-slate-900">verus.exe / verus-tx.exe / wallet-utility.exe</span>
                    <span className="text-xs text-slate-600 text-right">Strumenti CLI e utilità wallet portatili</span>
                  </div>
                </div>

                <ol className="list-decimal list-inside space-y-2 text-sm text-slate-700 pt-2">
                  <li>Sincronizza il repository su GitHub e avvia il workflow <strong>Build VerusCoin Windows (.exe)</strong>.</li>
                  <li>Scarica l&apos;artifact <code className="font-mono text-slate-900">veruscoin-1.3.0-win64-exe</code> e decomprimilo in qualsiasi cartella (anche chiavetta USB).</li>
                  <li>Fai doppio click su <code className="font-mono text-slate-900">verus-wallet-gui.exe</code> (nessun installer necessario).</li>
                  <li>Al primo avvio premi <strong>Scarica Parametri Zcash</strong>: subito dopo (e ad ogni apertura successiva) il nodo si avvia in automatico e scarica/aggiorna la blockchain in tempo reale.</li>
                </ol>
              </div>

              <div className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
                <h2 className="text-base font-semibold text-slate-900">Configuratore VRSC.conf</h2>
                <p className="text-xs text-slate-500">
                  La GUI Windows genera questo file automaticamente al primo avvio, ma puoi anche personalizzarlo e scaricarlo qui.
                </p>

                <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                  <div>
                    <label className="block text-xs font-medium text-slate-700 mb-1">rpcuser</label>
                    <input
                      type="text"
                      value={confUser}
                      onChange={(e) => setConfUser(e.target.value)}
                      className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg"
                    />
                  </div>
                  <div>
                    <label className="block text-xs font-medium text-slate-700 mb-1">rpcport</label>
                    <input
                      type="text"
                      value={confPort}
                      onChange={(e) => setConfPort(e.target.value)}
                      className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg"
                    />
                  </div>
                </div>

                <div>
                  <div className="flex items-center justify-between mb-1">
                    <label className="text-xs font-medium text-slate-700">rpcpassword</label>
                    <button
                      type="button"
                      onClick={() => setConfPass(generateSecureToken(28))}
                      className="text-xs font-medium text-blue-600 hover:text-blue-700"
                    >
                      Rigenera password casuale
                    </button>
                  </div>
                  <input
                    type="text"
                    value={confPass}
                    onChange={(e) => setConfPass(e.target.value)}
                    className="w-full px-3 py-2 text-sm font-mono bg-white border border-slate-300 rounded-lg"
                  />
                </div>

                <div className="space-y-2">
                  <label className="flex items-center gap-2 text-sm text-slate-700 cursor-pointer">
                    <input
                      type="checkbox"
                      checked={confPortableDir}
                      onChange={(e) => setConfPortableDir(e.target.checked)}
                      className="h-4 w-4 rounded border-slate-300 text-blue-600"
                    />
                    <span>Usa cartella portatile (.\data\VRSC) nello script .bat</span>
                  </label>
                  <label className="flex items-center gap-2 text-sm text-slate-700 cursor-pointer">
                    <input
                      type="checkbox"
                      checked={confTxIndex}
                      onChange={(e) => setConfTxIndex(e.target.checked)}
                      className="h-4 w-4 rounded border-slate-300 text-blue-600"
                    />
                    <span>Abilita txindex=1 (solo per nodi nuovi)</span>
                  </label>
                </div>

                <pre className="p-3 bg-slate-900 text-slate-100 rounded-lg text-xs font-mono overflow-x-auto">
                  {vrscConfContent}
                </pre>

                <div className="flex flex-wrap items-center gap-3">
                  <button
                    type="button"
                    onClick={() => {
                      setOpProgress({ label: 'Generazione e download VRSC.conf...', percent: 100, status: 'done' });
                      downloadTextFile('VRSC.conf', vrscConfContent);
                    }}
                    className="inline-flex items-center gap-2 px-4 py-2 text-xs font-semibold text-white bg-blue-600 rounded-lg hover:bg-blue-700"
                  >
                    <Download className="h-3.5 w-3.5" />
                    <span>Scarica VRSC.conf</span>
                  </button>
                  <button
                    type="button"
                    onClick={() => {
                      setOpProgress({ label: 'Generazione e download avvia-portatile.bat...', percent: 100, status: 'done' });
                      downloadTextFile('avvia-portatile.bat', portableBatContent);
                    }}
                    className="inline-flex items-center gap-2 px-4 py-2 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded-lg hover:bg-slate-50"
                  >
                    <FolderDown className="h-3.5 w-3.5" />
                    <span>Scarica avvia-portatile.bat</span>
                  </button>
                </div>
              </div>
            </div>
          )}
        </main>
      </div>
    </div>
  );
}
