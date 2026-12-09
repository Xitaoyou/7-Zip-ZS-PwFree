export interface ArchiveEntry {
  index: number;
  name: string;
  fullPath: string;
  ext: string;
  isDir: boolean;
  size: number;
  packedSize: number;
  mtime: string;
  encrypted: boolean;
}

export interface OpenArchiveResult {
  path: string;
  format: string;
  codepage?: string;
  totalEntries: number;
  totalSize: number;
  totalPacked: number;
  encrypted: boolean;
  pwSource?: string;
  entries: ArchiveEntry[];
}

export interface VaultEntry {
  password: string;
  note: string;
}

export interface AssocFormat {
  ext: string;
  associated: boolean;
  common: boolean;
  color: string;
}

export interface ProgressEvent {
  taskId: string;
  phase: string;
  percent: number;
  currentFile: string;
  done: boolean;
  ok?: boolean;
  error?: string;
  outPath?: string;
}

export interface AppSettings {
  theme: 'system' | 'light' | 'dark';
  lang: 'zh-CN' | 'en-US';
  autoUpdate: boolean;
  defaultSmartExtract: boolean;
  defaultToSubfolder: boolean;
  defaultOpenFolder: boolean;
  defaultDeleteAfter: boolean;
  defaultMotw?: boolean;
  clipboardAutoTry?: boolean;
  largePages?: boolean;
  tempDir?: string;
  pwFreeEnabled: boolean;
  pwFreeCloud: boolean;
  pwFreeLocal: boolean;
  pwFreeShowSource: boolean;
  communityUpload: boolean;
  communityCursor?: number;
  communityCachedWords?: number;
  contextMenuIcons: boolean;
  contextMenuCascaded: boolean;
  fastRightClickCompress?: boolean;
  showRecoveryHint?: boolean;
  version: string;
}

type PendingCall = {
  resolve: (val: unknown) => void;
  reject: (err: Error) => void;
};

let seq = 1;
const pending = new Map<number, PendingCall>();
const listeners = new Map<string, Set<(payload: unknown) => void>>();

declare global {
  interface Window {
    chrome?: {
      webview?: {
        postMessage: (msg: unknown) => void;
        addEventListener: (type: string, cb: (e: { data: unknown }) => void) => void;
      };
    };
  }
}

let initialized = false;
function ensureInit() {
  if (initialized) return;
  initialized = true;
  window.chrome?.webview?.addEventListener('message', (ev) => {
    const msg = ev.data as { id?: number; event?: string; ok?: boolean; result?: unknown; error?: string; payload?: unknown };
    if (!msg) return;
    if (typeof msg.id === 'number') {
      const p = pending.get(msg.id);
      if (p) {
        pending.delete(msg.id);
        if (msg.ok) p.resolve(msg.result);
        else p.reject(new Error(msg.error || 'IPC error'));
      }
      return;
    }
    if (msg.event) {
      const set = listeners.get(msg.event);
      if (set) {
        set.forEach((fn) => fn(msg.payload));
      }
    }
  });
}

export function ipcCall<T = unknown>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  ensureInit();
  const id = seq++;
  return new Promise<T>((resolve, reject) => {
    if (!window.chrome?.webview) {
      reject(new Error('WebView2 bridge unavailable'));
      return;
    }
    pending.set(id, { resolve: resolve as (v: unknown) => void, reject });
    window.chrome.webview.postMessage({ id, method, params });
  });
}

export function ipcOn<T = unknown>(event: string, cb: (payload: T) => void): () => void {
  ensureInit();
  let set = listeners.get(event);
  if (!set) {
    set = new Set();
    listeners.set(event, set);
  }
  const wrapped = cb as (payload: unknown) => void;
  set.add(wrapped);
  return () => {
    set?.delete(wrapped);
  };
}
