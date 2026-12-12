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

export type PostExtractAction = 'none' | 'openFolder' | 'closeWindow' | 'sleep' | 'shutdown';

export interface OpenArchiveResult {
  path: string;
  format: string;
  codepage?: string;
  detectedEncoding?: string;
  encodingConfidence?: number;
  showEncodingBanner?: boolean;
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

export interface Win11MenuStatus {
  registered: boolean;
  available: boolean;
  activeChannel?: 'sparse' | 'classic' | 'none';
  classicRegistered?: boolean;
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
  writtenFiles?: string[];
  postAction?: PostExtractAction;
}

export interface TaskWaitingInputEvent {
  taskId: string;
  archiveName: string;
  reason: string;
}

export interface DragOutResultEvent {
  ok: boolean;
  error?: string;
  entryPaths?: string[];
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
  /**
   * Native contract field (settings.get / settings.set round-trip it when the
   * host build supports it). Older hosts omit it, which is why it is optional.
   * The UI treats `undefined` as "onboarding state unknown" and falls back to
   * the persisted local flag instead of showing the modal spuriously.
   */
  onboardingCompleted?: boolean;
  version: string;
}

/** Options accepted by {@link ipcCall}. */
export interface IpcCallOptions {
  /**
   * Milliseconds to wait for the host reply.
   * Defaults to {@link DEFAULT_IPC_TIMEOUT_MS}; pass `0` to wait forever.
   */
  timeoutMs?: number;
}

export const DEFAULT_IPC_TIMEOUT_MS = 30_000;

type PendingCall = {
  method: string;
  resolve: (val: unknown) => void;
  reject: (err: Error) => void;
  timer: ReturnType<typeof setTimeout> | null;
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

function isPlainObject(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

/** Shape of a message coming back from the native host. */
type InboundMessage = {
  id?: unknown;
  event?: unknown;
  ok?: unknown;
  result?: unknown;
  error?: unknown;
  payload?: unknown;
};

let initialized = false;
function ensureInit() {
  if (initialized) return;
  initialized = true;
  window.chrome?.webview?.addEventListener('message', (ev) => {
    const raw = ev?.data;
    // Anything that is not a plain object is not part of the protocol.
    if (!isPlainObject(raw)) return;
    const msg = raw as InboundMessage;

    if (typeof msg.id === 'number' && Number.isFinite(msg.id)) {
      const call = pending.get(msg.id);
      // Unknown or already-settled id (e.g. it timed out): drop silently.
      if (!call) return;
      pending.delete(msg.id);
      if (call.timer !== null) clearTimeout(call.timer);
      if (msg.ok === true) {
        call.resolve(msg.result);
      } else {
        const detail = typeof msg.error === 'string' && msg.error.length > 0 ? msg.error : 'IPC error';
        call.reject(new Error(`${detail} (${call.method})`));
      }
      return;
    }

    if (typeof msg.event === 'string') {
      const set = listeners.get(msg.event);
      if (!set) return;
      // Iterate a copy: a listener that unsubscribes itself must not mutate the
      // set while it is being traversed.
      for (const fn of Array.from(set)) {
        try {
          fn(msg.payload);
        } catch (err) {
          // One broken listener must not stop delivery to the others.
          console.error(`ipcOn("${msg.event}") listener failed`, err);
        }
      }
    }
  });
}

/**
 * Invoke a native RPC method.
 *
 * A reply that never arrives must not leak the entry in {@link pending} or
 * leave the caller hanging forever, so every call is bounded by `timeoutMs`
 * (default 30s, `0` disables). Long-running host operations that can legally
 * exceed the default — archive.open with cloud + dictionary unlocking, for
 * example — must pass an explicit value.
 */
export function ipcCall<T = unknown>(
  method: string,
  params: Record<string, unknown> = {},
  options: IpcCallOptions = {},
): Promise<T> {
  ensureInit();
  const requested = options.timeoutMs;
  const timeoutMs =
    typeof requested === 'number' && Number.isFinite(requested) && requested >= 0
      ? requested
      : DEFAULT_IPC_TIMEOUT_MS;
  const id = seq++;

  return new Promise<T>((resolve, reject) => {
    const bridge = window.chrome?.webview;
    if (!bridge) {
      reject(new Error('WebView2 bridge unavailable'));
      return;
    }

    let timer: ReturnType<typeof setTimeout> | null = null;
    if (timeoutMs > 0) {
      timer = setTimeout(() => {
        // Only settle if this call is still outstanding.
        if (!pending.has(id)) return;
        pending.delete(id);
        reject(new Error(`IPC timeout after ${timeoutMs}ms (${method})`));
      }, timeoutMs);
    }

    pending.set(id, { method, resolve: resolve as (v: unknown) => void, reject, timer });

    try {
      bridge.postMessage({ id, method, params });
    } catch (err) {
      // postMessage is expected to be side-effect free; if it throws the reply
      // can never arrive, so settle now instead of waiting for the timeout.
      pending.delete(id);
      if (timer !== null) clearTimeout(timer);
      reject(err instanceof Error ? err : new Error(String(err)));
    }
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
