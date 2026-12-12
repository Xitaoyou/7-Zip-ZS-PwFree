import { useCallback, useEffect, useRef, useState, type CSSProperties } from 'react'
import {
  Archive, ArrowLeft, CheckCircle2, ChevronDown, ChevronRight, ChevronUp,
  Eye, EyeOff, FolderOpen, KeyRound, Layers, Lock, Minus, Moon, PackagePlus, Plus, Search, Settings,
  ShieldAlert, ShieldCheck, Square, Sun, Trash2, X
} from 'lucide-react'
import {
  ipcCall, ipcOn,
  type AppSettings, type ArchiveEntry, type DragOutResultEvent, type OpenArchiveResult,
  type PostExtractAction, type ProgressEvent, type TaskWaitingInputEvent, type VaultEntry
} from './ipc'
import { VirtualArchiveList, isPreviewableEntry } from './VirtualList'
import { SettingsModal, type SettingsTabKey } from './SettingsModal'
import { OnboardingModal, type OnboardingChoice } from './OnboardingModal'
import { TaskQueuePanel, type QueueTaskItem } from './components/TaskQueuePanel'
import { EncodingBanner } from './components/EncodingBanner'
import { readFlag, readStringArray, writeFlag, writeJson } from './storage'

type ViewMode = 'home' | 'archive' | 'compress' | 'batch'

/** localStorage key holding the persisted fingerprints of the first-run choice. */
const ONBOARDING_KEY = 'unlockzip_onboarding_v1'

/**
 * Image MIME types the preview drawer is allowed to render as a `data:` URL.
 *
 * `readEntryBytes` maps the file extension to a MIME string, and an archive can
 * contain any name it likes, so the server-supplied value must never be trusted
 * verbatim. `image/svg+xml` is deliberately absent: an SVG loaded as a data URL
 * is a document that can carry script, and the CSP cannot restrict a nested SVG
 * document the way it restricts the page.
 */
const SAFE_IMAGE_MIMES = new Set([
  'image/png',
  'image/jpeg',
  'image/gif',
  'image/webp',
  'image/bmp',
  'image/x-icon',
  'image/vnd.microsoft.icon',
])

/**
 * Monotonic id source for IPC task ids.
 *
 * Progress events are correlated by `taskId`. Reusing the fixed strings 'ext',
 * 'cmp', 'tst', 'add', 'del', 'bat' meant a stale event from an earlier run (or a
 * second concurrent run of the same kind) could be attributed to the new one and
 * drive the progress overlay with someone else's numbers.
 */
let taskSeq = 0
function nextTaskId(kind: string): string {
  taskSeq += 1
  return `${kind}-${taskSeq}`
}

const EXPAND_LEVELS = [
  { label: '仅存储 (最快)', value: 0 },
  { label: '极速压缩', value: 1 },
  { label: '快速压缩', value: 3 },
  { label: '标准压缩 (推荐)', value: 5 },
  { label: '极限压缩', value: 9 },
  { label: '膨胀 2x (200%)', value: 1002 },
  { label: '膨胀 5x (500%)', value: 1005 },
  { label: '极限膨胀 (~210x)', value: 1999 },
]

const hasNonAscii = (s: string) => /[^\x00-\x7F]/.test(s)

function formatTotalBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`
  return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`
}

function BrandIcon({ size = 20 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 64 64" fill="none" className="shrink-0">
      <defs>
        <linearGradient id="uz-grad" x1="0" y1="0" x2="64" y2="64" gradientUnits="userSpaceOnUse">
          <stop stopColor="#0066FF" />
          <stop offset="1" stopColor="#00C6FF" />
        </linearGradient>
      </defs>
      <circle cx="32" cy="32" r="31" fill="url(#uz-grad)" />
      <path
        d="M23 30V22a9 9 0 0 1 18 0v2.5"
        stroke="white"
        strokeWidth="5"
        strokeLinecap="round"
      />
      <rect x="17" y="29" width="30" height="22" rx="5.5" fill="white" />
      <circle cx="32" cy="38.5" r="3" fill="#0072F5" />
      <rect x="30.5" y="39" width="3" height="6.5" rx="1.2" fill="#0072F5" />
    </svg>
  )
}

export default function App() {
  const [view, setView] = useState<ViewMode>('home')
  const [showSettings, setShowSettings] = useState(false)
  const [settingsTab, setSettingsTab] = useState<SettingsTabKey>('general')
  const [settingsToolPath, setSettingsToolPath] = useState('')
  const [failedArcPath, setFailedArcPath] = useState('')
  const [showArcTip, setShowArcTip] = useState<boolean>(() => !readFlag('unlockzip_tip_archive_v1'))
  const [theme, setTheme] = useState<'system' | 'light' | 'dark'>('system')
  const [isDark, setIsDark] = useState(false)
  const [dragActive, setDragActive] = useState(false)

  // Command Palette (Ctrl+K) & First-Run Onboarding (FTUE)
  const [showCmdPalette, setShowCmdPalette] = useState(false)
  const [cmdQuery, setCmdQuery] = useState('')
  const [cmdIndex, setCmdIndex] = useState(0)
  const [clipSuggestion, setClipSuggestion] = useState<string | null>(null)

  /**
   * Onboarding gate.
   *
   * `settingsLoaded` is set once `settings.get` has resolved (successfully or
   * not). `onboardingDone` starts as `null` meaning "not read yet" so the modal
   * cannot flash before the settings are known; it is then read from
   * localStorage because the native settings API has no such field.
   */
  const [settingsLoaded, setSettingsLoaded] = useState(false)
  const [onboardingDone, setOnboardingDone] = useState<boolean | null>(null)

  // Archive Explorer state
  const [arcInfo, setArcInfo] = useState<OpenArchiveResult | null>(null)
  const [arcDir, setArcDir] = useState('')
  const [search, setSearch] = useState('')
  const [entries, setEntries] = useState<ArchiveEntry[]>([])
  const [needPwPath, setNeedPwPath] = useState<string | null>(null)
  const [extractPwPrompt, setExtractPwPrompt] = useState<{ pickDir: boolean } | null>(null)
  const [pwInput, setPwInput] = useState('')
  const [showPw, setShowPw] = useState(false)
  const [pwDropOpen, setPwDropOpen] = useState<'open' | 'compress' | 'extract' | null>(null)
  const [showRecoveryHint, setShowRecoveryHint] = useState(true)
  const [toastMsg, setToastMsg] = useState<string | null>(null)
  const [unlockBusy, setUnlockBusy] = useState<'cloud' | 'local' | null>(null)
  const [unlockMsg, setUnlockMsg] = useState('')
  const [savePwToVault, setSavePwToVault] = useState(true)
  const [communityUploadEnabled, setCommunityUploadEnabled] = useState(false)
  const [skipContribute, setSkipContribute] = useState(false)
  const [showPwModalAdv, setShowPwModalAdv] = useState(false)
  const [conflictModal, setConflictModal] = useState<{
    title: string
    existTitle: string
    existName: string
    existMeta: string
    newTitle: string
    newName: string
    newMeta: string
    overwriteLabel: string
    renameLabel?: string
    onOverwrite: () => void
    onRename?: () => void
  } | null>(null)
  const [vaultEntries, setVaultEntries] = useState<VaultEntry[]>([])
  const [arcCodepage, setArcCodepage] = useState<string>('auto')
  const [arcErr, setArcErr] = useState('')
  const [selectedItems, setSelectedItems] = useState<Set<string>>(new Set())

  // Built-in preview drawer & Defender scan state
  const [previewItem, setPreviewItem] = useState<ArchiveEntry | null>(null)
  const [previewData, setPreviewData] = useState<{ kind: 'image' | 'text'; mime?: string; base64?: string; text?: string; size?: number; truncated?: boolean } | null>(null)
  const [previewLoading, setPreviewLoading] = useState(false)
  const [previewErr, setPreviewErr] = useState('')
  const [previewWidth, setPreviewWidth] = useState(340)
  /**
   * Drawer resize drag. The listeners live in an effect keyed on `resizing` so
   * that unmounting the drawer mid-drag (or unmounting the whole app) removes
   * them; the previous inline pair only cleaned up on the matching mouseup and
   * leaked a mousemove handler that kept resizing a drawer that no longer existed.
   */
  const [resizing, setResizing] = useState(false)
  const [imgZoom, setImgZoom] = useState(1)
  const [imgRotate, setImgRotate] = useState(0)
  const [textEncoding, setTextEncoding] = useState<'auto' | 'utf8' | 'gbk' | 'sjis'>('auto')
  const [scanMsg, setScanMsg] = useState<{ clean: boolean; text: string } | null>(null)
  const [scanning, setScanning] = useState(false)

  // Multi-Tab Workspace + Context Menu + Properties Modal
  const [openTabs, setOpenTabs] = useState<{ path: string; name: string; encrypted: boolean; pw: string; cp: string }[]>([])
  const [ctxMenu, setCtxMenu] = useState<{ item: ArchiveEntry; x: number; y: number } | null>(null)
  const [propsModal, setPropsModal] = useState<ArchiveEntry | null>(null)
  const searchInputRef = useRef<HTMLInputElement>(null)

  // Batch multi-archive extract state
  const [batchArchives, setBatchArchives] = useState<string[]>([])

  // Extract options
  const [smartExtract, setSmartExtract] = useState(true)
  const [toSubfolder, setToSubfolder] = useState(true)
  const [openFolder, setOpenFolder] = useState(true)
  const [deleteAfterExt, setDeleteAfterExt] = useState(false)
  const [extAdvanced, setExtAdvanced] = useState(false)
  const [extOverwrite, setExtOverwrite] = useState<'ask' | 'overwrite' | 'skip' | 'rename'>('ask')
  const [extPathMode, setExtPathMode] = useState<'full' | 'none'>('full')
  const [extMotw, setExtMotw] = useState(true)

  // Compress Workbench state
  const [compInputs, setCompInputs] = useState<string[]>([])
  const [compOutPath, setCompOutPath] = useState('')
  const [compFormat, setCompFormat] = useState<string>('zip')
  const [compLevel, setCompLevel] = useState<number>(5)
  const [compPw, setCompPw] = useState('')
  const [compEncryptNames, setCompEncryptNames] = useState(false)
  const [compDeleteAfter, setCompDeleteAfter] = useState(false)
  const [compAdvanced, setCompAdvanced] = useState(false)
  const [compMethod, setCompMethod] = useState<string>('auto')
  const [compThreads, setCompThreads] = useState<number>(0)
  const [compSolid, setCompSolid] = useState<'auto' | 'on' | 'off'>('auto')
  const [compVolumeSize, setCompVolumeSize] = useState<string>('')
  const [compDictSize, setCompDictSize] = useState<string>('auto')
  const [compWordSize, setCompWordSize] = useState<string>('auto')
  const [compEncMethod, setCompEncMethod] = useState<string>('AES256')
  const [compSfx, setCompSfx] = useState(false)
  const [compUpdateMode, setCompUpdateMode] = useState<'add' | 'update' | 'sync'>('add')
  const [compExtraParams, setCompExtraParams] = useState('')

  // Progress overlay & unified background task queue
  const [progress, setProgress] = useState<ProgressEvent | null>(null)
  const [recentPaths, setRecentPaths] = useState<string[]>(() => readStringArray('unlockzip_recent'))
  const [queueTasks, setQueueTasks] = useState<QueueTaskItem[]>([])
  const [showQueue, setShowQueue] = useState(false)
  const [queueMode, setQueueMode] = useState<'parallel' | 'sequential'>('sequential')
  const [postAction, setPostAction] = useState<PostExtractAction>('openFolder')
  const [encodingBannerDismissed, setEncodingBannerDismissed] = useState(false)
  const [dragOutFallback, setDragOutFallback] = useState<{ error: string; entryPaths: string[] } | null>(null)
  const postActionRef = useRef<PostExtractAction>('openFolder')
  useEffect(() => { postActionRef.current = postAction }, [postAction])
  /**
   * Set when the user dismisses a running progress overlay. There is no RPC to
   * cancel a task (only `archive.cancelOpen`, which aborts a pending unlock), so
   * "cancel" means "stop showing me this": later progress events for the same
   * task are suppressed until the task reports `done`.
   */
  const [progressDismissed, setProgressDismissed] = useState(false)

  /**
   * Request-generation guards.
   *
   * Every async open/preview/query bumps its counter and captures the new value;
   * a reply whose captured value is no longer current is dropped. Without this,
   * opening archive B while A was still loading let A's (slower) reply overwrite
   * B's freshly rendered listing, and a stale `archive.query` could repopulate a
   * directory the user had already navigated away from.
   */
  const openSeqRef = useRef(0)
  const previewSeqRef = useRef(0)
  const querySeqRef = useRef(0)
  const progressDismissedRef = useRef(false)

  useEffect(() => {
    progressDismissedRef.current = progressDismissed
  }, [progressDismissed])

  const applyThemeClass = useCallback((t: 'system' | 'light' | 'dark') => {
    setTheme(t)
    const dark =
      t === 'dark' ||
      (t === 'system' && window.matchMedia('(prefers-color-scheme: dark)').matches)
    setIsDark(dark)
    document.documentElement.classList.toggle('dark', dark)
    ipcCall('window.setTheme', { theme: t }).catch(() => {})
  }, [])

  const applySettings = useCallback((s: AppSettings) => {
    applyThemeClass(s.theme)
    setSmartExtract(s.defaultSmartExtract)
    setToSubfolder(s.defaultToSubfolder)
    setOpenFolder(s.defaultOpenFolder)
    setDeleteAfterExt(s.defaultDeleteAfter)
    setExtMotw(s.defaultMotw !== false)
    setCommunityUploadEnabled(!!s.communityUpload)
    setShowRecoveryHint(s.showRecoveryHint !== false)
  }, [applyThemeClass])

  /**
   * Persist the first-run choice and apply it.
   *
   * The native side gates the cloud provider on its own `OnboardingCompleted`
   * flag (`CanUseCloud()` requires it), so the flag has to be written here or
   * choosing "cloud" would leave cloud decryption permanently inert. The local
   * flag is still kept as a fallback for host builds that predate the field.
   */
  const finishOnboarding = useCallback(async (choice: OnboardingChoice) => {
    writeFlag(ONBOARDING_KEY, true)
    setOnboardingDone(true)
    const next: Record<string, unknown> = {
      onboardingCompleted: true,
      pwFreeEnabled: true,
      pwFreeCloud: choice.cloud,
      communityUpload: choice.cloud && choice.upload,
    }
    try {
      await ipcCall('settings.set', next)
      setCommunityUploadEnabled(choice.cloud && choice.upload)
    } catch (e: unknown) {
      setToastMsg(e instanceof Error ? `保存引导设置失败：${e.message}` : '保存引导设置失败')
    }
  }, [])

  const loadVault = useCallback(() => {
    ipcCall<{ entries: VaultEntry[] }>('vault.list')
      .then((r) => setVaultEntries(r.entries || []))
      .catch((e: unknown) => {
        // An unreadable vault is not fatal (the password box still works), but
        // silently pretending it is empty hid a broken encrypted store.
        setVaultEntries([])
        setToastMsg(e instanceof Error ? `读取常用密码本失败：${e.message}` : '读取常用密码本失败')
      })
  }, [])

  const openArchive = useCallback(async (path: string, password = '', codepage = 'auto', saveToVault = false, optOutContrib = false) => {
    const gen = ++openSeqRef.current
    setArcErr('')
    setFailedArcPath('')
    setNeedPwPath(null)
    setExtractPwPrompt(null)
    setEncodingBannerDismissed(false)
    setDragOutFallback(null)
    setPwDropOpen(null)
    setUnlockBusy(null)
    setUnlockMsg('')
    if (!password) setPwInput('')
    try {
      const res = await ipcCall<OpenArchiveResult & { needPassword?: boolean }>('archive.open', {
        path,
        password,
        codepage,
        saveToVault,
        skipContribute: optOutContrib,
      }, { timeoutMs: 0 })
      // A newer open superseded this one while it was in flight.
      if (gen !== openSeqRef.current) return
      if (res.needPassword) {
        setClipSuggestion(null)
        setNeedPwPath(path)
        setView('archive')
        loadVault()
        return
      }
      const openedPath = res.path || path
      setArcInfo(res)
      setArcCodepage(res.codepage || codepage || 'auto')
      setArcDir('')
      setSearch('')
      setSelectedItems(new Set())
      setPreviewItem(null)
      setPreviewData(null)
      setScanMsg(null)
      setView('archive')
      setOpenTabs((prev) => {
        const name = openedPath.split(/[\\/]/).pop() || openedPath
        const tab = { path: openedPath, name, encrypted: !!res.encrypted, pw: password, cp: res.codepage || codepage || 'auto' }
        const filtered = prev.filter((t) => t.path !== openedPath)
        return [tab, ...filtered].slice(0, 5)
      })
      setRecentPaths((prev) => {
        const next = [res.path || path, ...prev.filter((x) => x !== (res.path || path))].slice(0, 4)
        writeJson('unlockzip_recent', next)
        return next
      })
    } catch (e) {
      if (gen !== openSeqRef.current) return
      setArcErr(e instanceof Error ? e.message : '无法打开压缩包')
      setFailedArcPath(path)
    }
  }, [loadVault])

  const startCompressFromPaths = useCallback((paths: string[]) => {
    const uniq = Array.from(new Set(paths.filter(Boolean)))
    setCompInputs(uniq)
    if (uniq.length > 0) {
      const first = uniq[0]
      const dot = first.lastIndexOf('.')
      const slash = Math.max(first.lastIndexOf('\\'), first.lastIndexOf('/'))
      const base = dot > slash ? first.slice(0, dot) : first
      setCompOutPath(`${base}.${compFormat}`)
    } else {
      setCompOutPath('')
    }
    setView('compress')
    loadVault()
  }, [compFormat, loadVault])

  const appendCompressPaths = useCallback((newPaths: string[]) => {
    const valid = newPaths.filter(Boolean)
    if (!valid.length) return
    setCompInputs((prev) => {
      const merged = Array.from(new Set([...prev, ...valid]))
      setCompOutPath((curOut) => {
        if (curOut.trim()) return curOut
        const first = merged[0]
        const dot = first.lastIndexOf('.')
        const slash = Math.max(first.lastIndexOf('\\'), first.lastIndexOf('/'))
        const base = dot > slash ? first.slice(0, dot) : first
        return `${base}.${compFormat}`
      })
      return merged
    })
  }, [compFormat])

  const handleIncomingPaths = useCallback(async (paths: string[]) => {
    if (!paths?.length) return
    try {
      const info = await ipcCall<{ isArchive: boolean; allArchives?: boolean; firstPath: string }>('shell.inspectPaths', { paths })
      if (info.isArchive && info.firstPath) {
        await openArchive(info.firstPath)
      } else if (info.allArchives && paths.length > 1) {
        setBatchArchives(paths)
        setView('batch')
      } else {
        startCompressFromPaths(paths)
      }
    } catch {
      startCompressFromPaths(paths)
    }
  }, [openArchive, startCompressFromPaths])

  const dispatchLaunch = useCallback(async (mode: string, paths: string[]) => {
    if (!paths.length) return
    if (mode === 'compress') {
      startCompressFromPaths(paths)
    } else if (mode === 'recover') {
      setSettingsToolPath(paths[0])
      setSettingsTab('tools')
      setShowSettings(true)
    } else if (mode === 'extract-to') {
      const pick = await ipcCall<{ path: string | null }>('dialog.selectFolder').catch(
        (e: unknown) => ({ path: null as string | null, error: e })
      )
      if (pick.path) {
        try {
          await ipcCall('archive.batchExtract', {
            taskId: nextTaskId('extto'),
            paths,
            outDir: pick.path,
            toSubfolder: paths.length > 1,
            deleteAfter: false,
            openFolder: true,
            motw: true,
          }, { timeoutMs: 0 })
        } catch (e: unknown) {
          // The task runs asynchronously and reports through task.progress, so a
          // rejection here means the request never even started. Swallowing it
          // left the user staring at an unchanged window after a shell drop.
          setToastMsg(e instanceof Error ? `解压到文件夹失败：${e.message}` : '解压到文件夹失败')
        }
      } else {
        handleIncomingPaths(paths)
      }
    } else {
      handleIncomingPaths(paths)
    }
  }, [handleIncomingPaths, startCompressFromPaths])

  useEffect(() => {
    ipcCall<AppSettings>('settings.get')
      .then((s) => {
        applySettings(s)
        // The native host owns the authoritative flag now (its `CanUseCloud()`
        // requires `OnboardingCompleted` before it will touch the network). The
        // local flag remains the fallback for builds that predate the field.
        setOnboardingDone(s.onboardingCompleted ?? readFlag(ONBOARDING_KEY))
      })
      .catch(() => {
        // A failed read must not wedge the app behind an onboarding modal forever;
        // fall back to the stored flag.
        setOnboardingDone(readFlag(ONBOARDING_KEY))
      })
      .finally(() => setSettingsLoaded(true))
    const offProg = ipcOn<ProgressEvent>('task.progress', (ev) => {
      // Sync unified background task queue regardless of whether the modal overlay was dismissed
      setQueueTasks((prev) => {
        const idx = prev.findIndex((t) => t.taskId === ev.taskId)
        const nextStatus: QueueTaskItem['status'] = ev.done
          ? (ev.ok === false ? 'error' : 'done')
          : 'running'
        if (idx === -1) {
          return [{
            taskId: ev.taskId,
            title: ev.phase || '归档任务',
            archiveName: ev.currentFile || ev.phase || '归档任务',
            phase: ev.phase,
            percent: ev.percent,
            currentFile: ev.currentFile,
            status: nextStatus,
            outPath: ev.outPath,
            writtenFiles: ev.writtenFiles,
            error: ev.error,
            createdAt: Date.now(),
          }, ...prev].slice(0, 50)
        }
        const updated = [...prev]
        updated[idx] = {
          ...updated[idx],
          phase: ev.phase || updated[idx].phase,
          percent: ev.percent,
          currentFile: ev.currentFile || updated[idx].currentFile,
          status: nextStatus,
          outPath: ev.outPath || updated[idx].outPath,
          writtenFiles: ev.writtenFiles?.length ? ev.writtenFiles : updated[idx].writtenFiles,
          error: ev.error || updated[idx].error,
        }
        return updated
      })

      if (ev.done && ev.ok !== false && ev.postAction === 'closeWindow') {
        ipcCall('window.close').catch(() => {})
      }

      // A task the user dismissed keeps running on the native side, but its
      // events stop driving a modal they chose to close.
      if (progressDismissedRef.current && !ev.done) return
      if (ev.done) setProgressDismissed(false)
      setProgress(ev)
    })
    const offWaiting = ipcOn<TaskWaitingInputEvent>('task.waitingInput', (ev) => {
      if (!ev?.taskId) return
      setQueueTasks((prev) => {
        const idx = prev.findIndex((t) => t.taskId === ev.taskId)
        if (idx === -1) {
          return [{
            taskId: ev.taskId,
            title: ev.archiveName || '后台任务',
            archiveName: ev.archiveName || '后台任务',
            phase: 'waiting',
            percent: 0,
            currentFile: '',
            status: 'waiting_input' as const,
            waitingReason: ev.reason,
            createdAt: Date.now(),
          }, ...prev].slice(0, 50)
        }
        const updated = [...prev]
        updated[idx] = { ...updated[idx], status: 'waiting_input', waitingReason: ev.reason }
        return updated
      })
    })
    const offDragOut = ipcOn<DragOutResultEvent>('dragOut.result', (ev) => {
      if (!ev || ev.ok) return
      setDragOutFallback({
        error: ev.error || '虚拟拖出解压失败，可改用「解压选中项」完成提取',
        entryPaths: ev.entryPaths || [],
      })
    })
    const offDelegated = ipcOn<{ phase?: string }>('task.delegated', (ev) => {
      setProgress(null)
      setProgressDismissed(false)
      const label = ev?.phase === 'compress' ? '已交由原生 7zG 高速压缩' : ev?.phase === 'edit' ? '已交由原生 7zG 更新压缩包' : '已交由原生 7zG 高速解压'
      setToastMsg(label)
      setTimeout(() => setToastMsg((cur) => (cur === label ? null : cur)), 2400)
    })
    const offLaunch = ipcOn<{ mode?: string; paths?: string[] }>('app.launchRequest', (req) => {
      if (req?.paths?.length) dispatchLaunch(req.mode || 'auto', req.paths)
    })
    ipcCall<{ mode?: string; paths?: string[] }>('app.takeInitialLaunch')
      .then((r) => {
        const paths = r?.paths || []
        const mode = r?.mode || 'auto'
        if (paths.length > 0) dispatchLaunch(mode, paths)
      })
      .catch((e: unknown) => {
        // Only the very first launch is affected; still worth surfacing instead of
        // silently ignoring "double-clicked a .7z and nothing happened".
        setToastMsg(e instanceof Error ? `读取启动参数失败：${e.message}` : '读取启动参数失败')
      })
    return () => {
      offProg()
      offWaiting()
      offDragOut()
      offDelegated()
      offLaunch()
    }
  }, [applySettings, dispatchLaunch])

  // Silent background unlock & in-archive edit refresh listeners
  useEffect(() => {
    const offUnlocked = ipcOn<{ path: string; password: string; pwSource: string }>('archive.unlocked', (ev) => {
      if (!ev?.path || !ev?.password) return
      if (needPwPath && needPwPath === ev.path) {
        openArchive(ev.path, ev.password, arcCodepage, false, true)
      } else if (arcInfo && arcInfo.path === ev.path) {
        setPwInput(ev.password)
        setArcInfo((prev) => (prev && prev.path === ev.path ? { ...prev, pwSource: ev.pwSource || 'clipboard' } : prev))
      }
    })
    const offEdited = ipcOn<{ ok: boolean }>('archive.edited', () => {
      if (arcInfo) openArchive(arcInfo.path, pwInput, arcCodepage, false, true)
    })
    return () => {
      offUnlocked()
      offEdited()
    }
  }, [needPwPath, arcInfo, arcCodepage, pwInput, openArchive])

  useEffect(() => {
    const offDrop = ipcOn<{ paths: string[] }>('app.filesDropped', (p) => {
      setDragActive(false)
      if (!p?.paths?.length) return
      if (view === 'compress') {
        appendCompressPaths(p.paths)
      } else {
        handleIncomingPaths(p.paths)
      }
    })
    return () => {
      offDrop()
    }
  }, [view, appendCompressPaths, handleIncomingPaths])

  // Follow OS theme changes when set to 'system'
  useEffect(() => {
    if (theme !== 'system') return
    const mq = window.matchMedia('(prefers-color-scheme: dark)')
    const onChange = () => applyThemeClass('system')
    mq.addEventListener('change', onChange)
    return () => mq.removeEventListener('change', onChange)
  }, [theme, applyThemeClass])

  // Preview drawer resize drag (see `resizing`).
  useEffect(() => {
    if (!resizing) return
    const onMove = (mv: MouseEvent) => {
      // The drawer is anchored to the right edge, so dragging left widens it.
      const fromRight = window.innerWidth - mv.clientX
      setPreviewWidth(Math.max(240, Math.min(640, fromRight)))
    }
    const onUp = () => setResizing(false)
    window.addEventListener('mousemove', onMove)
    window.addEventListener('mouseup', onUp)
    return () => {
      window.removeEventListener('mousemove', onMove)
      window.removeEventListener('mouseup', onUp)
    }
  }, [resizing])

  // Global keyboard shortcuts (Ctrl+K command palette, Esc closes overlays, Backspace goes up a folder)
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName
      const inField = tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT'
      // The first-run consent gate is modal: no shortcut may reach past it.
      const onboardingOpen = settingsLoaded && onboardingDone === false
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') {
        if (onboardingOpen) return
        e.preventDefault()
        setCmdQuery('')
        setCmdIndex(0)
        setShowCmdPalette((prev) => !prev)
        return
      }
      if (e.key === 'Escape') {
        // Innermost overlay first; every branch returns so one Escape closes
        // exactly one layer.
        if (showCmdPalette) setShowCmdPalette(false)
        else if (ctxMenu) setCtxMenu(null)
        else if (propsModal) setPropsModal(null)
        else if (conflictModal) setConflictModal(null)
        else if (showSettings) setShowSettings(false)
        else if (extractPwPrompt) setExtractPwPrompt(null)
        else if (progress) {
          // Running tasks keep going natively; this only dismisses the window.
          setProgress(null)
          setProgressDismissed(true)
        }
      } else if (e.key === 'Backspace' && !inField) {
        // Backspace must not navigate the archive behind an open dialog.
        const overlayOpen =
          showCmdPalette || showSettings || !!extractPwPrompt || !!propsModal ||
          !!conflictModal || !!ctxMenu || !!progress || onboardingOpen
        if (!overlayOpen && view === 'archive' && !search && arcDir) {
          e.preventDefault()
          const parts = arcDir.split('/').filter(Boolean)
          parts.pop()
          setArcDir(parts.join('/'))
        }
      }
    }
    window.addEventListener('keydown', onKey)
    return () => window.removeEventListener('keydown', onKey)
  }, [showCmdPalette, showSettings, extractPwPrompt, progress, view, search, arcDir, ctxMenu, propsModal, conflictModal, settingsLoaded, onboardingDone])

  /**
   * Re-query the current directory / filter.
   *
   * Debounced because the search box is wired straight to `search`: every
   * keystroke used to fire a full `archive.query` with `limit: 50000`, and a slow
   * early reply could land after a later one and repopulate the list with stale
   * results. The generation guard drops any reply that is no longer current.
   */
  useEffect(() => {
    if (view !== 'archive' || !arcInfo) return
    const gen = ++querySeqRef.current
    const timer = window.setTimeout(() => {
      ipcCall<{ items: ArchiveEntry[] }>(
        'archive.query',
        { dir: arcDir, search, offset: 0, limit: 50000 },
        { timeoutMs: 20_000 }
      )
        .then((r) => {
          if (gen !== querySeqRef.current) return
          setEntries(r.items || [])
        })
        .catch(() => {
          if (gen !== querySeqRef.current) return
          // A failed query must not leave the previous directory's rows on screen
          // pretending to be the new folder's contents.
          setEntries([])
        })
    }, 150)
    return () => window.clearTimeout(timer)
  }, [view, arcInfo, arcDir, search])

  const toggleLightDark = () => {
    const next: 'light' | 'dark' = isDark ? 'light' : 'dark'
    applyThemeClass(next)
    ipcCall('settings.set', { theme: next }).catch(() => {})
  }

  const runExtractNow = async (pickDir: boolean, explicitPw?: string, onlySelected = false) => {
    if (!arcInfo) return
    let outDir = ''
    if (pickDir) {
      const res = await ipcCall<{ path: string | null }>('dialog.selectFolder')
      if (!res.path) return
      outDir = res.path
    } else {
      const slash = Math.max(arcInfo.path.lastIndexOf('\\'), arcInfo.path.lastIndexOf('/'))
      outDir = slash >= 0 ? arcInfo.path.slice(0, slash + 1) : '.'
    }
    const taskId = nextTaskId('ext')
    const arcName = arcInfo.path.split(/[\\/]/).pop() || arcInfo.path
    const effectivePostAction: PostExtractAction = postAction === 'openFolder'
      ? (openFolder ? 'openFolder' : 'none')
      : postAction
    setQueueTasks((prev) => [{
      taskId,
      title: onlySelected ? '解压选中项' : '解压压缩包',
      archiveName: arcName,
      phase: 'extract',
      percent: 0,
      currentFile: '准备解压...',
      status: 'running' as const,
      outPath: outDir,
      createdAt: Date.now(),
    }, ...prev].slice(0, 50))
    await ipcCall('archive.extract', {
      taskId,
      outDir,
      smartExtract,
      toSubfolder,
      deleteAfter: onlySelected ? false : deleteAfterExt,
      openFolder: effectivePostAction === 'openFolder',
      postAction: effectivePostAction,
      password: explicitPw !== undefined ? explicitPw : pwInput,
      saveToVault: explicitPw !== undefined ? savePwToVault : false,
      skipContribute,
      selectedPaths: onlySelected ? Array.from(selectedItems) : [],
      overwriteMode: extOverwrite,
      pathMode: extPathMode,
      motw: extMotw,
    })
  }

  const runSmartUnlock = async (mode: 'cloud' | 'local', arcPath: string, onFound: (pw: string) => void) => {
    if (unlockBusy === mode) {
      await ipcCall('archive.cancelOpen').catch(() => {})
      setUnlockBusy(null)
      setUnlockMsg('已停止智能解密')
      return
    }
    if (unlockBusy) {
      await ipcCall('archive.cancelOpen').catch(() => {})
    }
    setUnlockBusy(mode)
    setUnlockMsg(mode === 'cloud' ? '正在查询云端匿名密码库...' : '正在运行本地高频字典破解（再点一次可停止）...')
    try {
      const rpc = mode === 'cloud' ? 'archive.unlockCloud' : 'archive.unlockLocal'
      const r = await ipcCall<{ found: boolean; password: string; elapsedMs: number }>(rpc, { path: arcPath })
      setUnlockBusy(null)
      if (r.found && r.password) {
        setUnlockMsg('')
        onFound(r.password)
      } else {
        setUnlockMsg(
          mode === 'cloud'
            ? `云库暂未收录（${r.elapsedMs}ms），可试试本地破解`
            : `本地高频字典未命中（${r.elapsedMs}ms），可试试密码恢复`,
        )
      }
    } catch {
      setUnlockBusy(null)
      setUnlockMsg('解密调用失败')
    }
  }

  const triggerExtract = async (pickDir: boolean, onlySelected = false) => {
    if (!arcInfo) return
    if (arcInfo.encrypted && !arcInfo.pwSource && !pwInput) {
      try {
        const clip = await ipcCall<{ found: boolean; password?: string }>('archive.tryClipboard')
        if (clip.found && clip.password) {
          setPwInput(clip.password)
          setArcInfo((prev) => (prev ? { ...prev, pwSource: 'clipboard' } : prev))
          await runExtractNow(pickDir, clip.password, onlySelected)
          return
        }
      } catch { /* ignore */ }
      loadVault()
      setShowPwModalAdv(false)
      setClipSuggestion(null)
      setExtractPwPrompt({ pickDir })
      return
    }
    await runExtractNow(pickDir, undefined, onlySelected)
  }

  const runCompressNow = async (outPath: string, overwriteExisting: boolean) => {
    if (!compInputs.length || !outPath) return
    const taskId = nextTaskId('cmp')
    setProgressDismissed(false)
    if (compLevel >= 1002) {
      setProgress({ taskId, phase: 'compress', percent: 0, currentFile: '正在膨胀生成...', done: false })
    }
    await ipcCall('compress.start', {
      taskId,
      inputs: compInputs,
      outPath,
      format: compFormat,
      level: compLevel,
      password: compPw,
      encryptNames: compEncryptNames,
      deleteAfter: compDeleteAfter,
      method: compMethod,
      threads: compThreads,
      solid: compSolid,
      volumeSize: compVolumeSize.trim(),
      skipContribute,
      dictSize: compDictSize,
      wordSize: compWordSize,
      encMethod: compEncMethod,
      sfx: compSfx,
      updateMode: compUpdateMode,
      extraParams: compExtraParams.trim(),
      overwriteExisting,
    })
  }

  const triggerCompress = async () => {
    if (!compInputs.length || !compOutPath) return
    if (compUpdateMode === 'add') {
      try {
        const chk = await ipcCall<{ exists: boolean; suggestedPath: string; existingSize: number }>('compress.checkConflict', {
          path: compOutPath,
          volumeSize: compVolumeSize.trim(),
        })
        if (chk.exists) {
          const existLeaf = compOutPath.split(/[\\/]/).pop() || compOutPath
          const renLeaf = chk.suggestedPath.split(/[\\/]/).pop() || chk.suggestedPath
          setConflictModal({
            title: '目标压缩包已存在，如何处理？',
            existTitle: '已有压缩包',
            existName: existLeaf,
            existMeta: `大小：${formatTotalBytes(chk.existingSize || 0)}`,
            newTitle: '建议自动重命名',
            newName: renLeaf,
            newMeta: '保留原有压缩包不覆盖',
            overwriteLabel: '覆盖重建',
            renameLabel: '自动重命名 (2)',
            onOverwrite: () => {
              setConflictModal(null)
              runCompressNow(compOutPath, true)
            },
            onRename: () => {
              setConflictModal(null)
              setCompOutPath(chk.suggestedPath)
              runCompressNow(chk.suggestedPath, false)
            },
          })
          return
        }
      } catch { /* ignore */ }
    }
    await runCompressNow(compOutPath, false)
  }

  const isWritableArc = !!arcInfo && ['zip', '7z', 'tar', 'wim'].includes(arcInfo.format.toLowerCase())

  const toggleSelectItem = (fullPath: string) => {
    setSelectedItems((prev) => {
      const next = new Set(prev)
      if (next.has(fullPath)) next.delete(fullPath)
      else next.add(fullPath)
      return next
    })
  }

  /**
   * Load one entry into the preview drawer.
   *
   * Guarded by a generation counter: clicking quickly through files (or changing
   * the text encoding) issues overlapping `archive.readEntryBytes` calls, and
   * without the guard a large file's slow reply could overwrite the small file
   * the user had since opened.
   */
  const openQuickPreview = useCallback(async (item: ArchiveEntry, encOverride?: 'auto' | 'utf8' | 'gbk' | 'sjis') => {
    const enc = encOverride || textEncoding
    const gen = ++previewSeqRef.current
    setPreviewItem(item)
    if (!encOverride) {
      setImgZoom(1)
      setImgRotate(0)
    }
    setPreviewData(null)
    setPreviewErr('')
    setPreviewLoading(true)
    try {
      const res = await ipcCall<{ kind: 'image' | 'text'; mime?: string; base64?: string; text?: string; size?: number; truncated?: boolean }>(
        'archive.readEntryBytes',
        { fullPath: item.fullPath, encoding: enc },
        { timeoutMs: 20_000 }
      )
      if (gen !== previewSeqRef.current) return
      // Never hand an unvetted MIME string to a data: URL. Anything that is not on
      // the bitmap allowlist is shown as an error rather than rendered.
      if (res.kind === 'image') {
        const mime = (res.mime || '').toLowerCase()
        if (!SAFE_IMAGE_MIMES.has(mime)) {
          setPreviewData(null)
          setPreviewErr(`出于安全考虑，不预览该类型（${mime || '未知类型'}）。`)
          return
        }
      }
      setPreviewData(res)
    } catch (e) {
      if (gen !== previewSeqRef.current) return
      setPreviewErr(e instanceof Error ? e.message : '无法预览此文件')
    } finally {
      if (gen === previewSeqRef.current) setPreviewLoading(false)
    }
  }, [textEncoding])

  const runDefenderScan = async () => {
    if (!arcInfo || scanning) return
    setScanning(true)
    setScanMsg(null)
    try {
      const r = await ipcCall<{ ok: boolean; clean: boolean; output: string }>('tools.defenderScan', { path: arcInfo.path })
      setScanMsg({
        clean: r.clean,
        text: r.clean ? 'Windows Defender 扫描安全，未发现威胁' : 'Windows Defender 检测到潜在威胁，请谨慎解压！',
      })
    } catch (e) {
      setScanMsg({ clean: false, text: e instanceof Error ? e.message : '安全扫描调用失败' })
    } finally {
      setScanning(false)
    }
  }

  const crumbs = arcDir ? arcDir.split('/').filter(Boolean) : []

  return (
    <div
      onDragOver={(e) => { e.preventDefault(); setDragActive(true) }}
      onDragLeave={(e) => {
        if (e.currentTarget === e.target) setDragActive(false)
      }}
      onDrop={(e) => {
        e.preventDefault()
        setDragActive(false)
        const files = Array.from(e.dataTransfer?.files || [])
        const wv = (window as unknown as {
          chrome?: { webview?: { postMessageWithAdditionalObjects?: (msg: unknown, objs: unknown[]) => void } }
        }).chrome?.webview
        if (files.length > 0 && wv?.postMessageWithAdditionalObjects) {
          wv.postMessageWithAdditionalObjects({ type: 'drop' }, files)
        }
      }}
      className="flex h-full w-full flex-col overflow-hidden bg-[#F7F8FA] text-neutral-900 dark:bg-[#141417] dark:text-neutral-100"
    >
      {/* Ultra-minimal 44px Titlebar */}
      <header
        onMouseDown={(e) => {
          if ((e.target as HTMLElement).closest('button,input')) return
          ipcCall('window.drag').catch(() => {})
        }}
        onDoubleClick={(e) => {
          if ((e.target as HTMLElement).closest('button,input')) return
          ipcCall('window.maximize').catch(() => {})
        }}
        className="flex h-11 shrink-0 select-none items-center justify-between gap-3 px-4"
      >
        <div className="flex min-w-0 flex-1 items-center gap-2.5">
          {view !== 'home' ? (
            <button
              onClick={() => {
                setView('home')
                setArcInfo(null)
                setNeedPwPath(null)
                setExtractPwPrompt(null)
                setPwInput('')
              }}
              className="flex h-7 w-7 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/[0.05] hover:text-neutral-900 dark:text-neutral-400 dark:hover:bg-white/[0.08] dark:hover:text-white"
              title="返回首页"
            >
              <ArrowLeft className="h-4 w-4" />
            </button>
          ) : (
            <BrandIcon size={20} />
          )}

          {view === 'archive' && arcInfo ? (
            <div className="flex min-w-0 items-center gap-1 text-xs">
              <button
                onClick={() => setArcDir('')}
                className="max-w-48 truncate rounded-md px-1.5 py-1 font-medium hover:bg-black/[0.05] dark:hover:bg-white/[0.08]"
              >
                {arcInfo.path.split(/[\\/]/).pop()}
              </button>
              {crumbs.map((c, idx) => (
                <span key={idx} className="flex items-center gap-0.5 text-neutral-400">
                  <ChevronRight className="h-3 w-3" />
                  <button
                    onClick={() => setArcDir(crumbs.slice(0, idx + 1).join('/'))}
                    className="max-w-28 truncate rounded-md px-1.5 py-1 text-neutral-700 hover:bg-black/[0.05] dark:text-neutral-300 dark:hover:bg-white/[0.08]"
                  >
                    {c}
                  </button>
                </span>
              ))}
            </div>
          ) : (
            <span className="text-[13px] font-semibold tracking-tight text-neutral-800 dark:text-neutral-200">
              UnlockZip
            </span>
          )}
        </div>

        {view === 'archive' && arcInfo && (
          <div className="relative w-40 sm:w-56">
            <Search className="pointer-events-none absolute left-2.5 top-2 h-3.5 w-3.5 text-neutral-400" />
            <input
              value={search}
              onChange={(e) => setSearch(e.target.value)}
              placeholder="搜索文件..."
              className="w-full rounded-lg border border-black/[0.07] bg-white py-1 pl-8 pr-6 text-xs outline-none transition focus:border-blue-500 dark:border-white/[0.08] dark:bg-neutral-900"
            />
            {search && (
              <button
                onClick={() => setSearch('')}
                className="absolute right-1.5 top-1.5 rounded p-0.5 text-neutral-400 hover:text-neutral-700 dark:hover:text-neutral-200"
              >
                <X className="h-3 w-3" />
              </button>
            )}
          </div>
        )}

        <div className="flex shrink-0 items-center gap-0.5">
          <button
            onClick={() => { setCmdQuery(''); setShowCmdPalette(true) }}
            title="全局命令面板 (Ctrl+K)"
            className="mr-1 hidden items-center gap-1 rounded-lg border border-black/[0.08] bg-black/[0.03] px-2 py-1 text-[10px] font-medium text-neutral-500 transition hover:border-blue-500/40 hover:text-blue-600 sm:inline-flex dark:border-white/[0.09] dark:bg-white/[0.04] dark:text-neutral-400 dark:hover:text-blue-400"
          >
            <Search className="h-3 w-3" />
            <span>命令</span>
            <kbd className="rounded bg-black/[0.06] px-1 py-0.2 font-mono text-[9px] dark:bg-white/[0.08]">Ctrl+K</kbd>
          </button>
          <button
            onClick={() => setShowQueue(true)}
            title="后台任务队列"
            className="relative mr-0.5 flex h-7 items-center gap-1 rounded-lg px-2 text-neutral-500 transition hover:bg-black/[0.05] hover:text-neutral-900 dark:text-neutral-400 dark:hover:bg-white/[0.08] dark:hover:text-white"
          >
            <Layers className="h-3.5 w-3.5" />
            {(() => {
              const active = queueTasks.filter((t) => t.status === 'running' || t.status === 'queued' || t.status === 'waiting_input')
              const hasWaiting = active.some((t) => t.status === 'waiting_input')
              if (!active.length) return null
              return (
                <span className={`rounded-full px-1.5 py-0.2 text-[10px] font-semibold ${
                  hasWaiting
                    ? 'bg-amber-500/20 text-amber-600 dark:text-amber-400'
                    : 'bg-blue-500/15 text-blue-600 dark:text-blue-400'
                }`}>
                  {active.length}
                </span>
              )
            })()}
          </button>
          <button
            onClick={toggleLightDark}
            title={isDark ? '切换到浅色模式' : '切换到深色模式'}
            className="flex h-7 w-7 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/[0.05] dark:text-neutral-400 dark:hover:bg-white/[0.08]"
          >
            {isDark ? <Sun className="h-3.5 w-3.5" /> : <Moon className="h-3.5 w-3.5" />}
          </button>
          <button
            onClick={() => { setSettingsTab('general'); setShowSettings(true) }}
            title="设置中心"
            className="flex h-7 w-7 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/[0.05] dark:text-neutral-400 dark:hover:bg-white/[0.08]"
          >
            <Settings className="h-3.5 w-3.5" />
          </button>
          <div className="mx-1 h-3.5 w-px bg-black/[0.08] dark:bg-white/[0.1]" />
          <button
            onClick={() => ipcCall('window.minimize').catch(() => {})}
            title="最小化"
            className="flex h-7 w-8 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/[0.05] dark:text-neutral-400 dark:hover:bg-white/[0.08]"
          >
            <Minus className="h-3.5 w-3.5" />
          </button>
          <button
            onClick={() => ipcCall('window.maximize').catch(() => {})}
            title="最大化 / 还原"
            className="flex h-7 w-8 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/[0.05] dark:text-neutral-400 dark:hover:bg-white/[0.08]"
          >
            <Square className="h-3 w-3" />
          </button>
          <button
            onClick={() => ipcCall('window.close').catch(() => {})}
            title="关闭"
            className="flex h-7 w-8 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-red-500 hover:text-white dark:text-neutral-400"
          >
            <X className="h-3.5 w-3.5" />
          </button>
        </div>
      </header>

      {/* ULTRA-CLEAN RESPONSIVE HOME WORKBENCH */}
      {view === 'home' && (
        <main className="flex min-h-0 flex-1 flex-col items-center justify-center overflow-y-auto px-6 py-6 sm:px-10">
          <div
            className={`relative flex w-full max-w-2xl flex-1 max-h-[420px] min-h-[260px] flex-col items-center justify-center overflow-hidden rounded-3xl px-8 py-10 text-center transition-all ${
              dragActive
                ? 'scale-[1.01] bg-blue-500/[0.07] ring-2 ring-blue-500/50'
                : 'bg-white shadow-[0_2px_12px_rgba(0,0,0,0.03)] ring-1 ring-black/[0.06] dark:bg-[#1B1B20] dark:shadow-none dark:ring-white/[0.07]'
            }`}
          >
            {/* Subtle ambient glow */}
            <div className="pointer-events-none absolute -top-24 h-48 w-72 rounded-full bg-blue-500/[0.07] blur-3xl dark:bg-blue-500/[0.12]" />

            <BrandIcon size={58} />
            <h1 className="mt-5 text-[17px] font-semibold tracking-tight sm:text-[19px]">
              拖入文件压缩，或拖入压缩包打开
            </h1>
            <p className="mt-1.5 text-xs text-neutral-400 dark:text-neutral-500">
              ZIP · 7Z · RAR · ZSTD · 自动解密 · 支持多包批量解压 · 膨胀压缩
            </p>
            {arcErr && (
              <div className="mt-2.5 flex flex-wrap items-center justify-center gap-2 text-xs font-medium text-red-500">
                <span>{arcErr}</span>
                {failedArcPath && /\.zip$/i.test(failedArcPath) && (
                  <button
                    onClick={() => {
                      setSettingsToolPath(failedArcPath)
                      setSettingsTab('tools')
                      setShowSettings(true)
                    }}
                    className="rounded-lg bg-amber-500/15 px-2.5 py-0.5 text-[11px] font-medium text-amber-700 transition hover:bg-amber-500/25 dark:text-amber-300"
                  >
                    压缩包损坏？尝试一键修复 →
                  </button>
                )}
              </div>
            )}

            <div className="mt-7 flex flex-wrap items-center justify-center gap-3">
              <button
                onClick={async () => {
                  const res = await ipcCall<{ path: string | null }>('dialog.openArchive')
                  if (res.path) openArchive(res.path)
                }}
                className="inline-flex items-center gap-2 rounded-xl bg-blue-600 px-5 py-2.5 text-[13px] font-medium text-white shadow-xs transition hover:bg-blue-700 active:scale-[0.98]"
              >
                <FolderOpen className="h-4 w-4" />
                打开压缩包
              </button>
              <button
                onClick={() => startCompressFromPaths([])}
                className="inline-flex items-center gap-2 rounded-xl bg-black/[0.045] px-5 py-2.5 text-[13px] font-medium text-neutral-700 transition hover:bg-black/[0.08] active:scale-[0.98] dark:bg-white/[0.07] dark:text-neutral-200 dark:hover:bg-white/[0.12]"
              >
                <PackagePlus className="h-4 w-4" />
                新建压缩包
              </button>
            </div>
          </div>

          {/* Subtle discoverability bar for advanced tools */}
          <div className="mt-4 flex w-full max-w-2xl flex-wrap items-center justify-center gap-1.5 text-[11px] text-neutral-500 dark:text-neutral-400">
            <button
              onClick={() => { setSettingsToolPath(''); setSettingsTab('tools'); setShowSettings(true) }}
              className="rounded-full bg-black/[0.035] px-2.5 py-1 transition hover:bg-blue-500/10 hover:text-blue-600 dark:bg-white/[0.05] dark:hover:text-blue-400"
            >
              忘记密码恢复
            </button>
            <button
              onClick={() => { setSettingsToolPath(''); setSettingsTab('tools'); setShowSettings(true) }}
              className="rounded-full bg-black/[0.035] px-2.5 py-1 transition hover:bg-blue-500/10 hover:text-blue-600 dark:bg-white/[0.05] dark:hover:text-blue-400"
            >
              损坏 ZIP 修复
            </button>
            <button
              onClick={() => { setSettingsToolPath(''); setSettingsTab('tools'); setShowSettings(true) }}
              className="rounded-full bg-black/[0.035] px-2.5 py-1 transition hover:bg-blue-500/10 hover:text-blue-600 dark:bg-white/[0.05] dark:hover:text-blue-400"
            >
              哈希校验
            </button>
            <button
              onClick={() => { setSettingsToolPath(''); setSettingsTab('context'); setShowSettings(true) }}
              className="rounded-full bg-black/[0.035] px-2.5 py-1 transition hover:bg-blue-500/10 hover:text-blue-600 dark:bg-white/[0.05] dark:hover:text-blue-400"
            >
              Win11 一级右键
            </button>
          </div>

          {recentPaths.length > 0 && (
            <div className="mt-6 flex w-full max-w-2xl flex-wrap items-center justify-center gap-2">
              {recentPaths.map((p) => (
                <button
                  key={p}
                  onClick={() => openArchive(p)}
                  title={p}
                  className="inline-flex max-w-56 items-center gap-1.5 rounded-full bg-white px-3 py-1.5 text-xs text-neutral-600 ring-1 ring-black/[0.06] transition hover:text-blue-600 hover:ring-blue-500/35 dark:bg-[#1B1B20] dark:text-neutral-400 dark:ring-white/[0.08] dark:hover:text-blue-400"
                >
                  <Archive className="h-3 w-3 shrink-0 opacity-60" />
                  <span className="truncate">{p.split(/[\\/]/).pop()}</span>
                </button>
              ))}
            </div>
          )}
        </main>
      )}

      {/* ARCHIVE EXPLORER */}
      {view === 'archive' && (
        <main className="flex min-h-0 flex-1 flex-col border-t border-black/[0.05] bg-white dark:border-white/[0.06] dark:bg-[#1A1A1F]">
          {needPwPath ? (
            <div className="flex flex-1 flex-col items-center justify-center p-6">
              <div className="w-full max-w-md rounded-2xl bg-[#F7F8FA] p-6 ring-1 ring-black/[0.07] dark:bg-neutral-900 dark:ring-white/[0.08]">
                <div className="flex items-start justify-between gap-2">
                  <div className="min-w-0">
                    <div className="flex items-center gap-2 text-sm font-semibold">
                      <KeyRound className="h-4 w-4 text-amber-500" />
                      输入解压密码
                    </div>
                    <div className="mt-0.5 truncate pl-6 text-[11px] text-neutral-400">
                      {needPwPath.split(/[\\/]/).pop()}
                    </div>
                  </div>
                </div>
                <div className="relative mt-3">
                  <div className="relative flex items-center">
                    <input
                      type="text"
                      autoComplete="off"
                      autoFocus
                      value={pwInput}
                      onChange={(e) => setPwInput(e.target.value)}
                      onKeyDown={(e) => e.key === 'Enter' && openArchive(needPwPath, pwInput, arcCodepage, savePwToVault, skipContribute)}
                      placeholder="支持中文/英文密码..."
                      style={showPw ? undefined : ({ WebkitTextSecurity: 'disc' } as CSSProperties)}
                      className="w-full rounded-xl border border-black/[0.1] bg-white py-2 pl-3 pr-16 text-sm outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                    />
                    <div className="absolute right-1.5 flex items-center gap-0.5">
                      <button
                        type="button"
                        onClick={() => setShowPw(!showPw)}
                        title={showPw ? '隐藏密码' : '显示密码'}
                        className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:text-neutral-700 dark:hover:text-neutral-200"
                      >
                        {showPw ? <EyeOff className="h-3.5 w-3.5" /> : <Eye className="h-3.5 w-3.5" />}
                      </button>
                      <button
                        type="button"
                        onClick={() => { loadVault(); setPwDropOpen(pwDropOpen === 'open' ? null : 'open') }}
                        title="从个人密码本选择"
                        className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:bg-black/[0.06] hover:text-blue-600 dark:hover:bg-white/[0.08]"
                      >
                        <ChevronDown className="h-3.5 w-3.5" />
                      </button>
                    </div>
                  </div>
                  {pwDropOpen === 'open' && (
                    <div className="absolute left-0 right-0 top-full z-20 mt-1 max-h-44 overflow-y-auto rounded-xl border border-black/10 bg-white p-1 shadow-xl dark:border-white/10 dark:bg-neutral-800">
                      {vaultEntries.length === 0 ? (
                        <div className="px-2.5 py-2 text-[11px] text-neutral-400">个人密码本为空</div>
                      ) : (
                        vaultEntries.map((v, vi) => (
                          <button
                            key={`${vi}:${v.password}`}
                            type="button"
                            onClick={() => { setPwDropOpen(null); openArchive(needPwPath, v.password, arcCodepage, false, skipContribute) }}
                            className="flex w-full items-center justify-between gap-2 rounded-lg px-2.5 py-1.5 text-left text-xs hover:bg-blue-600 hover:text-white"
                          >
                            <span className="truncate font-medium">{v.note || v.password}</span>
                            {v.note && <span className="shrink-0 text-[10px] opacity-60">••••</span>}
                          </button>
                        ))
                      )}
                      <button
                        type="button"
                        onClick={() => { setPwDropOpen(null); setSettingsTab('vault'); setShowSettings(true) }}
                        className="mt-0.5 flex w-full items-center justify-center rounded-lg border-t border-black/[0.06] px-2.5 py-1.5 text-[11px] text-blue-600 hover:bg-blue-500/10 dark:border-white/[0.08] dark:text-blue-400"
                      >
                        管理个人密码本…
                      </button>
                    </div>
                  )}
                </div>
                {clipSuggestion && (
                  <button
                    type="button"
                    onClick={() => openArchive(needPwPath, clipSuggestion, arcCodepage, savePwToVault, skipContribute)}
                    className="mt-2 inline-flex max-w-full items-center gap-1.5 rounded-lg bg-blue-500/12 px-2.5 py-1 text-[11px] font-medium text-blue-600 hover:bg-blue-500/20 dark:text-blue-400"
                  >
                    <span className="truncate">粘贴剪贴板「{clipSuggestion}」</span>
                  </button>
                )}
                <div className="mt-3 space-y-1.5">
                  <div className="pt-1">
                    <div className="mb-2 text-[10px] text-neutral-400">
                      不知道密码？按速度由快到慢尝试智能解锁
                    </div>
                    <div className="grid grid-cols-3 gap-2">
                      <button
                        type="button"
                        onClick={() => runSmartUnlock('cloud', needPwPath, (pw) => openArchive(needPwPath, pw, arcCodepage, savePwToVault, true))}
                        className={`rounded-xl border px-2 py-2 text-center transition ${
                          unlockBusy === 'cloud'
                            ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                            : 'border-black/[0.08] bg-white hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800'
                        }`}
                      >
                        <div className="text-xs font-semibold">{unlockBusy === 'cloud' ? '查询中...' : '云端解密'}</div>
                        <div className="mt-0.5 text-[10px] text-neutral-400">~0.2 秒</div>
                      </button>
                      <button
                        type="button"
                        onClick={() => runSmartUnlock('local', needPwPath, (pw) => openArchive(needPwPath, pw, arcCodepage, savePwToVault, skipContribute))}
                        className={`rounded-xl border px-2 py-2 text-center transition ${
                          unlockBusy === 'local'
                            ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                            : 'border-black/[0.08] bg-white hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800'
                        }`}
                      >
                        <div className="text-xs font-semibold">{unlockBusy === 'local' ? '停止破解' : '本地破解'}</div>
                        <div className="mt-0.5 text-[10px] text-neutral-400">{unlockBusy === 'local' ? '点击中止' : '高频字典'}</div>
                      </button>
                      {showRecoveryHint && (
                        <button
                          type="button"
                          onClick={() => {
                            setSettingsToolPath(needPwPath)
                            setSettingsTab('tools')
                            setShowSettings(true)
                          }}
                          className="rounded-xl border border-black/[0.08] bg-white px-2 py-2 text-center transition hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800"
                        >
                          <div className="text-xs font-semibold">密码恢复</div>
                          <div className="mt-0.5 text-[10px] text-neutral-400">掩码/自定义</div>
                        </button>
                      )}
                    </div>
                    {unlockMsg && (
                      <div className="mt-2 rounded-lg bg-black/[0.04] px-2.5 py-1.5 text-[11px] text-neutral-600 dark:bg-white/[0.06] dark:text-neutral-300">
                        {unlockMsg}
                      </div>
                    )}
                  </div>
                  <div className="pt-2">
                    <button
                      type="button"
                      onClick={() => setShowPwModalAdv(!showPwModalAdv)}
                      className="inline-flex items-center gap-1 text-[11px] text-neutral-400 hover:text-neutral-600 dark:hover:text-neutral-300"
                    >
                      高级
                      {showPwModalAdv ? <ChevronUp className="h-3 w-3" /> : <ChevronDown className="h-3 w-3" />}
                    </button>
                    {showPwModalAdv && (
                      <div className="mt-1.5 space-y-1.5 rounded-xl bg-black/[0.03] px-3 py-2 dark:bg-white/[0.04]">
                        <label className="flex cursor-pointer items-center gap-1.5 text-xs text-neutral-500">
                          <input type="checkbox" checked={savePwToVault} onChange={(e) => setSavePwToVault(e.target.checked)} className="accent-blue-600" />
                          记住到常用密码本
                        </label>
                        {communityUploadEnabled && (
                          <label className="flex cursor-pointer items-center gap-1.5 text-xs text-neutral-500">
                            <input type="checkbox" checked={skipContribute} onChange={(e) => setSkipContribute(e.target.checked)} className="accent-blue-600" />
                            本次不贡献到云端密码本
                          </label>
                        )}
                      </div>
                    )}
                  </div>
                </div>
                <div className="mt-4 flex justify-end gap-2">
                  <button
                    onClick={() => { ipcCall('archive.cancelOpen').catch(() => {}); setUnlockBusy(null); setNeedPwPath(null); setView('home') }}
                    className="rounded-lg px-3 py-1.5 text-xs text-neutral-500 hover:bg-black/[0.05]"
                  >
                    取消
                  </button>
                  <button
                    onClick={() => openArchive(needPwPath, pwInput, arcCodepage, savePwToVault, skipContribute)}
                    className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                  >
                    确认解锁
                  </button>
                </div>
              </div>
            </div>
          ) : arcInfo ? (
            <>
              {openTabs.length > 0 && (
                <div className="flex items-center gap-1 overflow-x-auto border-b border-black/[0.05] bg-black/[0.02] px-4 py-1.5 dark:border-white/[0.06] dark:bg-white/[0.02]">
                  {openTabs.map((t) => {
                    const active = t.path === arcInfo.path
                    return (
                      <div
                        key={t.path}
                        onClick={() => { if (!active) openArchive(t.path, t.pw, t.cp, false, true) }}
                        className={`group flex max-w-[180px] cursor-pointer items-center gap-1.5 rounded-lg px-2.5 py-1 text-[11px] transition ${
                          active
                            ? 'bg-white font-medium text-neutral-900 shadow-xs ring-1 ring-black/[0.06] dark:bg-neutral-800 dark:text-neutral-100 dark:ring-white/[0.1]'
                            : 'text-neutral-500 hover:bg-black/[0.04] dark:text-neutral-400 dark:hover:bg-white/[0.06]'
                        }`}
                      >
                        <Archive className="h-3 w-3 shrink-0 text-blue-500" />
                        <span className="truncate">{t.name}</span>
                        {t.encrypted && <Lock className="h-2.5 w-2.5 shrink-0 text-amber-500" />}
                        <button
                          type="button"
                          onClick={(e) => {
                            e.stopPropagation()
                            const rem = openTabs.filter((x) => x.path !== t.path)
                            setOpenTabs(rem)
                            if (active) {
                              if (rem.length > 0) openArchive(rem[0].path, rem[0].pw, rem[0].cp, false, true)
                              else { setArcInfo(null); setView('home') }
                            }
                          }}
                          className="ml-0.5 rounded p-0.5 opacity-60 hover:bg-black/10 hover:opacity-100 dark:hover:bg-white/15"
                        >
                          <X className="h-2.5 w-2.5" />
                        </button>
                      </div>
                    )
                  })}
                  {openTabs.length < 5 && (
                    <button
                      type="button"
                      onClick={async () => {
                        const r = await ipcCall<{ paths: string[] }>('dialog.openFiles')
                        if (r.paths?.[0]) openArchive(r.paths[0])
                      }}
                      title="打开另一个压缩包标签"
                      className="rounded-md p-1 text-neutral-400 hover:bg-black/[0.05] hover:text-neutral-700 dark:hover:bg-white/[0.08]"
                    >
                      <Plus className="h-3.5 w-3.5" />
                    </button>
                  )}
                </div>
              )}
              <div className="flex flex-wrap items-center justify-between gap-2 border-b border-black/[0.05] px-5 py-2.5 dark:border-white/[0.06]">
                <div className="flex items-center gap-2">
                  <button
                    onClick={() => triggerExtract(false)}
                    className="rounded-lg bg-blue-600 px-3.5 py-1.5 text-xs font-medium text-white transition hover:bg-blue-700 active:scale-[0.98]"
                  >
                    一键解压
                  </button>
                  <button
                    onClick={() => triggerExtract(true)}
                    className="rounded-lg bg-black/[0.045] px-3 py-1.5 text-xs font-medium text-neutral-700 transition hover:bg-black/[0.08] dark:bg-white/[0.07] dark:text-neutral-200 dark:hover:bg-white/[0.12]"
                  >
                    解压到...
                  </button>
                  <button
                    onClick={() => {
                      const taskId = nextTaskId('tst')
                      setProgressDismissed(false)
                      setProgress({ taskId, phase: 'test', percent: 0, currentFile: '校验中...', done: false })
                      ipcCall('archive.test', { taskId }).catch((e: unknown) => {
                        setProgress(null)
                        setToastMsg(e instanceof Error ? e.message : '测试失败')
                      })
                    }}
                    className="rounded-lg px-2.5 py-1.5 text-xs text-neutral-500 transition hover:bg-black/[0.04] hover:text-neutral-800 dark:text-neutral-400 dark:hover:bg-white/[0.07]"
                  >
                    测试
                  </button>
                  {isWritableArc && (
                    <button
                      onClick={async () => {
                        const res = await ipcCall<{ paths: string[] }>('dialog.openFiles')
                        if (!res.paths?.length) return
                        try {
                          const chk = await ipcCall<{ hasConflict: boolean; conflicts: string[] }>('archive.checkAddConflict', { paths: res.paths })
                          if (chk.hasConflict && chk.conflicts.length > 0) {
                            setConflictModal({
                              title: '压缩包内已存在同名文件，是否覆盖？',
                              existTitle: '包内已有文件',
                              existName: chk.conflicts[0] + (chk.conflicts.length > 1 ? ` 等 ${chk.conflicts.length} 项` : ''),
                              existMeta: '继续添加将替换压缩包内原有文件',
                              newTitle: '待添加文件',
                              newName: res.paths[0].split(/[\\/]/).pop() || res.paths[0],
                              newMeta: `共选择 ${res.paths.length} 项`,
                              overwriteLabel: '覆盖包内文件',
                              onOverwrite: () => {
                                setConflictModal(null)
                                ipcCall('archive.addFiles', { taskId: nextTaskId('add'), paths: res.paths })
                              },
                            })
                            return
                          }
                        } catch { /* ignore */ }
                        await ipcCall('archive.addFiles', { taskId: nextTaskId('add'), paths: res.paths })
                      }}
                      className="inline-flex items-center gap-1 rounded-lg px-2.5 py-1.5 text-xs text-neutral-500 transition hover:bg-black/[0.04] hover:text-neutral-800 dark:text-neutral-400 dark:hover:bg-white/[0.07]"
                    >
                      <Plus className="h-3.5 w-3.5" />
                      添加
                    </button>
                  )}
                </div>

                <div className="flex flex-wrap items-center gap-3 text-xs text-neutral-500 dark:text-neutral-400">
                  {arcInfo.format.toLowerCase() === 'zip' && (
                    <select
                      value={arcCodepage}
                      onChange={(e) => {
                        const cp = e.target.value
                        setArcCodepage(cp)
                        openArchive(arcInfo.path, pwInput, cp, false)
                      }}
                      title="ZIP 文件名编码纠偏"
                      className="rounded-lg border border-black/[0.08] bg-transparent px-2 py-1 text-[11px] outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-900"
                    >
                      <option value="auto">自动编码</option>
                      <option value="utf8">UTF-8</option>
                      <option value="936">简体 GBK</option>
                      <option value="932">日文 Shift-JIS</option>
                      <option value="950">繁体 Big5</option>
                    </select>
                  )}
                  <label className="flex cursor-pointer items-center gap-1.5" title="单目录直接展开，多文件自动建同名文件夹">
                    <input type="checkbox" checked={smartExtract} onChange={(e) => setSmartExtract(e.target.checked)} className="accent-blue-600" />
                    智能解压
                  </label>
                  <label className="flex cursor-pointer items-center gap-1.5">
                    <input type="checkbox" checked={openFolder} onChange={(e) => setOpenFolder(e.target.checked)} className="accent-blue-600" />
                    打开目录
                  </label>
                  <label className="flex cursor-pointer items-center gap-1.5" title="解压成功后将原包安全移入 Windows 回收站，随时可还原">
                    <input type="checkbox" checked={deleteAfterExt} onChange={(e) => setDeleteAfterExt(e.target.checked)} className="accent-blue-600" />
                    移入回收站
                  </label>
                  <button
                    onClick={() => setExtAdvanced(!extAdvanced)}
                    title="展开覆盖策略、路径模式、MOTW 与 Windows Defender 扫描"
                    className="inline-flex items-center gap-1 rounded-lg px-2 py-1 text-[11px] hover:bg-black/[0.04] hover:text-blue-600 dark:hover:bg-white/[0.07]"
                  >
                    <span>高级</span>
                    <span className="hidden text-[10px] text-neutral-400 lg:inline">· 扫描/MOTW</span>
                    {extAdvanced ? <ChevronUp className="h-3 w-3" /> : <ChevronDown className="h-3 w-3" />}
                  </button>
                  {arcInfo.pwSource && (
                    <span
                      title={`密码来源: ${arcInfo.pwSource}`}
                      className="inline-flex items-center gap-1 rounded-full bg-emerald-500/12 px-2.5 py-0.5 text-[11px] font-medium text-emerald-600 dark:text-emerald-400"
                    >
                      <ShieldCheck className="h-3 w-3" />
                      {arcInfo.pwSource === 'vault' ? '密码本解锁' : arcInfo.pwSource === 'comment' ? '注释自动解锁' : arcInfo.pwSource === 'community' ? '自有云库解锁' : arcInfo.pwSource === 'clipboard' ? '剪贴板自动解锁' : '已自动解锁'}
                    </span>
                  )}
                </div>
              </div>

              {/* Contextual selection bar (only visible when >=1 item selected) */}
              {selectedItems.size > 0 && (
                <div className="flex items-center justify-between border-b border-blue-500/15 bg-blue-500/[0.06] px-5 py-1.5 text-xs">
                  <span className="font-medium text-blue-700 dark:text-blue-300">已选中 {selectedItems.size} 项</span>
                  <div className="flex items-center gap-2">
                    <button
                      onClick={() => triggerExtract(true, true)}
                      className="rounded-md bg-blue-600 px-2.5 py-1 text-[11px] font-medium text-white hover:bg-blue-700"
                    >
                      解压选中项...
                    </button>
                    {isWritableArc && (
                      <button
                        onClick={async () => {
                          await ipcCall('archive.deleteItems', { taskId: nextTaskId('del'), paths: Array.from(selectedItems) })
                        }}
                        className="inline-flex items-center gap-1 rounded-md bg-red-500/15 px-2.5 py-1 text-[11px] font-medium text-red-600 hover:bg-red-500/25 dark:text-red-400"
                      >
                        <Trash2 className="h-3 w-3" />
                        删除
                      </button>
                    )}
                    <button
                      onClick={() => setSelectedItems(new Set())}
                      className="px-2 py-1 text-[11px] text-neutral-500 hover:text-neutral-800 dark:hover:text-neutral-200"
                    >
                      取消
                    </button>
                  </div>
                </div>
              )}

              {/* Collapsible Extract Advanced Bar (hidden by default) */}
              {extAdvanced && (
                <div className="flex flex-wrap items-center gap-4 border-b border-black/[0.05] bg-neutral-50/80 px-5 py-2 text-xs text-neutral-600 dark:border-white/[0.06] dark:bg-neutral-900/60 dark:text-neutral-300">
                  <label className="flex items-center gap-1.5">
                    <span className="text-[11px] text-neutral-400">覆盖策略</span>
                    <select
                      value={extOverwrite}
                      onChange={(e) => setExtOverwrite(e.target.value as 'ask' | 'overwrite' | 'skip' | 'rename')}
                      className="rounded-md border border-black/10 bg-white px-2 py-0.5 text-[11px] dark:border-white/10 dark:bg-neutral-800"
                    >
                      <option value="ask">每次询问（推荐）</option>
                      <option value="overwrite">全部覆盖</option>
                      <option value="skip">跳过已有</option>
                      <option value="rename">自动重命名</option>
                    </select>
                  </label>
                  <label className="flex items-center gap-1.5">
                    <span className="text-[11px] text-neutral-400">路径模式</span>
                    <select
                      value={extPathMode}
                      onChange={(e) => setExtPathMode(e.target.value as 'full' | 'none')}
                      className="rounded-md border border-black/10 bg-white px-2 py-0.5 text-[11px] dark:border-white/10 dark:bg-neutral-800"
                    >
                      <option value="full">保持目录结构</option>
                      <option value="none">平铺无路径</option>
                    </select>
                  </label>
                  <label className="flex cursor-pointer items-center gap-1.5">
                    <input type="checkbox" checked={extMotw} onChange={(e) => setExtMotw(e.target.checked)} className="accent-blue-600" />
                    传递下载安全标记 (MOTW)
                  </label>
                  <button
                    disabled={scanning}
                    onClick={runDefenderScan}
                    className="ml-auto inline-flex items-center gap-1 rounded-md border border-black/10 bg-white px-2.5 py-0.5 text-[11px] font-medium hover:border-blue-500 hover:text-blue-600 disabled:opacity-50 dark:border-white/10 dark:bg-neutral-800"
                  >
                    <ShieldAlert className="h-3 w-3" />
                    {scanning ? '扫描中...' : 'Defender 安全扫描'}
                  </button>
                </div>
              )}

              {showArcTip && (
                <div className="flex items-center justify-between gap-2 border-b border-blue-500/15 bg-blue-500/[0.05] px-5 py-1.5 text-[11px] text-blue-700 dark:text-blue-300">
                  <span>
                    小技巧：单击图片/文本可右侧即时预览 · 悬停右侧手柄可直接拖出解压 · 点「高级」可一键 Defender 安全扫描
                  </span>
                  <button
                    onClick={() => { writeFlag('unlockzip_tip_archive_v1', true); setShowArcTip(false) }}
                    className="shrink-0 rounded-md px-2 py-0.5 font-medium hover:bg-blue-500/15"
                  >
                    知道了
                  </button>
                </div>
              )}

              {arcInfo.showEncodingBanner && !encodingBannerDismissed && (
                <EncodingBanner
                  detectedEncoding={arcInfo.detectedEncoding}
                  confidence={arcInfo.encodingConfidence}
                  currentCodepage={arcCodepage}
                  onSelectCodepage={(cp) => {
                    setArcCodepage(cp)
                    setEncodingBannerDismissed(true)
                    openArchive(arcInfo.path, pwInput, cp, false)
                  }}
                  onDismiss={() => setEncodingBannerDismissed(true)}
                />
              )}

              {dragOutFallback && (
                <div className="flex items-center justify-between gap-2 border-b border-amber-500/20 bg-amber-500/[0.08] px-5 py-1.5 text-xs text-amber-800 dark:text-amber-200">
                  <span>{dragOutFallback.error}</span>
                  <div className="flex items-center gap-2">
                    <button
                      type="button"
                      onClick={() => {
                        if (dragOutFallback.entryPaths.length > 0) {
                          setSelectedItems(new Set(dragOutFallback.entryPaths))
                        }
                        setDragOutFallback(null)
                        triggerExtract(true, true)
                      }}
                      className="rounded-md bg-blue-600 px-2.5 py-0.5 text-[11px] font-medium text-white hover:bg-blue-700"
                    >
                      改用解压选中项...
                    </button>
                    <button
                      type="button"
                      onClick={() => setDragOutFallback(null)}
                      className="opacity-70 hover:opacity-100"
                    >
                      <X className="h-3.5 w-3.5" />
                    </button>
                  </div>
                </div>
              )}

              {scanMsg && (
                <div className={`flex items-center justify-between border-b px-5 py-1.5 text-xs ${
                  scanMsg.clean
                    ? 'border-emerald-500/20 bg-emerald-500/10 text-emerald-700 dark:text-emerald-300'
                    : 'border-red-500/20 bg-red-500/10 text-red-600 dark:text-red-400'
                }`}>
                  <span>{scanMsg.text}</span>
                  <button onClick={() => setScanMsg(null)} className="opacity-70 hover:opacity-100"><X className="h-3.5 w-3.5" /></button>
                </div>
              )}

              <div className="flex min-h-0 flex-1">
                {entries.length === 0 && search ? (
                  <div className="flex flex-1 flex-col items-center justify-center gap-2 text-xs text-neutral-400">
                    <span>未找到包含 “{search}” 的文件</span>
                    <button
                      onClick={() => setSearch('')}
                      className="rounded-lg bg-black/[0.05] px-3 py-1 text-neutral-600 hover:bg-black/[0.09] dark:bg-white/[0.08] dark:text-neutral-300"
                    >
                      清空搜索
                    </button>
                  </div>
                ) : (
                <VirtualArchiveList
                  items={entries}
                  canGoUp={!search && arcDir !== ''}
                  selected={selectedItems}
                  activePreviewPath={previewItem?.fullPath}
                  keyboardSuspended={
                    showSettings ||
                    showCmdPalette ||
                    !!extractPwPrompt ||
                    !!propsModal ||
                    !!conflictModal ||
                    !!ctxMenu ||
                    !!progress ||
                    (settingsLoaded && onboardingDone === false)
                  }
                  onSelectChange={setSelectedItems}
                  onGoUp={() => {
                    const parts = arcDir.split('/').filter(Boolean)
                    parts.pop()
                    setArcDir(parts.join('/'))
                    setSelectedItems(new Set())
                    setPreviewItem(null)
                  }}
                  onOpenDir={(p) => { setSearch(''); setArcDir(p); setSelectedItems(new Set()); setPreviewItem(null) }}
                  onPreviewFile={(fullPath) => {
                    // Opens the entry in the OS default handler; a failure here is
                    // the only signal the user gets that nothing will appear.
                    ipcCall('archive.preview', { fullPath }).catch((e: unknown) => {
                      setArcErr(e instanceof Error ? `打开文件失败：${e.message}` : '打开文件失败')
                    })
                  }}
                  onQuickPreview={openQuickPreview}
                  onDragOut={(dragPaths) => {
                    ipcCall('archive.dragOut', { paths: dragPaths, baseDir: arcDir }).catch((e) => {
                      setArcErr(e instanceof Error ? e.message : '拖出失败')
                    })
                  }}
                  onRowContextMenu={(item, x, y) => setCtxMenu({ item, x, y })}
                  onDeleteSelected={() => {
                    if (isWritableArc && selectedItems.size > 0) {
                      ipcCall('archive.deleteItems', { taskId: nextTaskId('del'), paths: Array.from(selectedItems) })
                    }
                  }}
                  onFocusSearch={() => searchInputRef.current?.focus()}
                />
                )}

                {/* Built-in Resizable Fast Preview Drawer */}
                {previewItem && (
                  <>
                    <div
                      onMouseDown={(e) => {
                        e.preventDefault()
                        setResizing(true)
                      }}
                      title="左右拖动调节预览宽度"
                      className="w-1 shrink-0 cursor-col-resize bg-black/[0.05] transition-colors hover:bg-blue-500/60 dark:bg-white/[0.06]"
                    />
                    <aside
                      style={{ width: previewWidth }}
                      className="flex shrink-0 flex-col bg-[#FAFAFC] dark:bg-[#16161A]"
                    >
                      <div className="flex h-9 shrink-0 items-center justify-between border-b border-black/[0.06] px-3 text-xs dark:border-white/[0.07]">
                        <span className="truncate font-medium">{previewItem.name}</span>
                        <div className="flex shrink-0 items-center gap-1">
                          {previewData?.kind === 'image' && (
                            <>
                              <button
                                onClick={() => setImgZoom((z) => Math.max(0.25, +(z - 0.25).toFixed(2)))}
                                className="rounded px-1.5 py-0.5 text-[11px] hover:bg-black/5 dark:hover:bg-white/10"
                                title="缩小"
                              >-</button>
                              <button
                                onClick={() => setImgZoom(1)}
                                className="rounded px-1 py-0.5 text-[10px] text-neutral-400 hover:bg-black/5 dark:hover:bg-white/10"
                                title="重置缩放"
                              >{Math.round(imgZoom * 100)}%</button>
                              <button
                                onClick={() => setImgZoom((z) => Math.min(4, +(z + 0.25).toFixed(2)))}
                                className="rounded px-1.5 py-0.5 text-[11px] hover:bg-black/5 dark:hover:bg-white/10"
                                title="放大"
                              >+</button>
                              <button
                                onClick={() => setImgRotate((r) => (r + 90) % 360)}
                                className="rounded px-1.5 py-0.5 text-[11px] hover:bg-black/5 dark:hover:bg-white/10"
                                title="旋转 90°"
                              >↻</button>
                            </>
                          )}
                          {previewData?.kind === 'text' && (
                            <select
                              value={textEncoding}
                              onChange={(e) => {
                                const enc = e.target.value as 'auto' | 'utf8' | 'gbk' | 'sjis'
                                setTextEncoding(enc)
                                openQuickPreview(previewItem, enc)
                              }}
                              title="切换文本编码"
                              className="rounded border border-black/10 bg-white px-1 py-0.5 text-[10px] dark:border-white/10 dark:bg-neutral-800"
                            >
                              <option value="auto">自动</option>
                              <option value="utf8">UTF-8</option>
                              <option value="gbk">GBK</option>
                              <option value="sjis">Shift-JIS</option>
                            </select>
                          )}
                          {(() => {
                            const prevList = entries.filter(isPreviewableEntry)
                            const idx = prevList.findIndex((x) => x.fullPath === previewItem.fullPath)
                            return prevList.length > 1 ? (
                              <>
                                <button
                                  disabled={idx <= 0}
                                  onClick={() => idx > 0 && openQuickPreview(prevList[idx - 1])}
                                  className="rounded px-1.5 py-0.5 text-[11px] hover:bg-black/5 disabled:opacity-30 dark:hover:bg-white/10"
                                  title="上一个"
                                >↑</button>
                                <button
                                  disabled={idx < 0 || idx >= prevList.length - 1}
                                  onClick={() => idx >= 0 && idx < prevList.length - 1 && openQuickPreview(prevList[idx + 1])}
                                  className="rounded px-1.5 py-0.5 text-[11px] hover:bg-black/5 disabled:opacity-30 dark:hover:bg-white/10"
                                  title="下一个"
                                >↓</button>
                              </>
                            ) : null
                          })()}
                          <button
                            onClick={() => { setPreviewItem(null); setPreviewData(null) }}
                            className="rounded p-1 text-neutral-400 hover:bg-black/5 hover:text-neutral-700 dark:hover:bg-white/10"
                          >
                            <X className="h-3.5 w-3.5" />
                          </button>
                        </div>
                      </div>
                      <div
                        onWheel={(e) => {
                          // Zoom only with Ctrl held, and only then swallow the event.
                          // Previously any wheel movement zoomed (so plain scrolling a
                          // zoomed image was impossible) and nothing was cancelled, so
                          // the drawer scrolled at the same time as it zoomed.
                          if (previewData?.kind !== 'image' || !e.ctrlKey) return
                          e.preventDefault()
                          setImgZoom((z) =>
                            Math.max(0.25, Math.min(4, +(z + (e.deltaY < 0 ? 0.15 : -0.15)).toFixed(2)))
                          )
                        }}
                        className="flex-1 overflow-auto p-3"
                      >
                        {previewLoading ? (
                          <div className="space-y-2 py-6">
                            <div className="h-3 w-3/4 animate-pulse rounded bg-black/[0.06] dark:bg-white/[0.08]" />
                            <div className="h-3 w-1/2 animate-pulse rounded bg-black/[0.06] dark:bg-white/[0.08]" />
                            <div className="h-24 w-full animate-pulse rounded-lg bg-black/[0.04] dark:bg-white/[0.05]" />
                          </div>
                        ) : previewErr ? (
                          <div className="py-8 text-center text-xs text-red-500">{previewErr}</div>
                        ) : previewData?.kind === 'image' && previewData.base64 ? (
                          (() => {
                            // Second line of defence: openQuickPreview already
                            // rejects non-allowlisted MIME types, but the guard lives
                            // here too so no future caller can bypass it and hand an
                            // SVG document to the <img> sink.
                            const mime = (previewData.mime || '').toLowerCase()
                            if (!SAFE_IMAGE_MIMES.has(mime)) {
                              return (
                                <div className="py-8 text-center text-xs text-neutral-400">
                                  出于安全考虑，不预览该类型（{mime || '未知类型'}）。
                                </div>
                              )
                            }
                            return (
                              <div className="flex min-h-full items-center justify-center overflow-auto">
                                <img
                                  src={`data:${mime};base64,${previewData.base64}`}
                                  alt={previewItem.name}
                                  style={{ transform: `scale(${imgZoom}) rotate(${imgRotate}deg)`, transition: 'transform 120ms ease' }}
                                  className="max-h-[65vh] max-w-full rounded-lg object-contain shadow-xs"
                                />
                              </div>
                            )
                          })()
                        ) : previewData?.kind === 'text' ? (
                          <pre className="whitespace-pre-wrap break-all font-mono text-[11px] leading-relaxed text-neutral-700 dark:text-neutral-300">
                            {previewData.text}
                            {previewData.truncated ? '\n\n... (已截断，双击文件使用外部编辑器查看全文)' : ''}
                          </pre>
                        ) : null}
                      </div>
                    </aside>
                  </>
                )}
              </div>

              <footer className="flex h-7 shrink-0 items-center justify-between border-t border-black/[0.05] px-5 text-[11px] text-neutral-400 dark:border-white/[0.06] dark:text-neutral-500">
                <span>
                  {arcInfo.totalEntries} 项 · {arcInfo.format || 'Archive'} · {formatTotalBytes(arcInfo.totalSize)}
                </span>
                <span>{entries.length} 项显示 · 双击文件预览</span>
              </footer>
            </>
          ) : null}
        </main>
      )}

      {/* BATCH MULTI-ARCHIVE EXTRACT VIEW */}
      {view === 'batch' && (
        <main className="flex min-h-0 flex-1 flex-col items-center overflow-y-auto px-6 py-6">
          <div className="my-auto w-full max-w-lg rounded-2xl bg-white p-6 shadow-[0_2px_12px_rgba(0,0,0,0.03)] ring-1 ring-black/[0.06] dark:bg-[#1B1B20] dark:shadow-none dark:ring-white/[0.08]">
            <h2 className="text-[15px] font-semibold">批量解压 · {batchArchives.length} 个压缩包</h2>
            <p className="mt-1 text-xs text-neutral-400">将自动调用 PwFree 解密并分别解压到各自同名文件夹</p>

            <div className="mt-4 max-h-48 space-y-1.5 overflow-y-auto rounded-xl bg-black/[0.025] p-2.5 dark:bg-white/[0.03]">
              {batchArchives.map((p) => (
                <div key={p} className="flex items-center gap-2 truncate text-xs text-neutral-700 dark:text-neutral-300">
                  <Archive className="h-3.5 w-3.5 shrink-0 text-blue-500" />
                  <span className="truncate">{p.split(/[\\/]/).pop()}</span>
                </div>
              ))}
            </div>

            <div className="mt-4 flex flex-wrap items-center gap-4 text-xs text-neutral-500 dark:text-neutral-400">
              <label className="flex cursor-pointer items-center gap-1.5">
                <input type="checkbox" checked={toSubfolder} onChange={(e) => setToSubfolder(e.target.checked)} className="accent-blue-600" />
                分别建同名文件夹
              </label>
              <label className="flex cursor-pointer items-center gap-1.5">
                <input type="checkbox" checked={openFolder} onChange={(e) => setOpenFolder(e.target.checked)} className="accent-blue-600" />
                完成后打开目录
              </label>
              <label className="flex cursor-pointer items-center gap-1.5" title="安全移入 Windows 回收站，随时可还原">
                <input type="checkbox" checked={deleteAfterExt} onChange={(e) => setDeleteAfterExt(e.target.checked)} className="accent-blue-600" />
                解压后移入回收站
              </label>
            </div>

            <div className="mt-5 flex gap-2.5">
              <button
                onClick={async () => {
                  await ipcCall('archive.batchExtract', {
                    taskId: nextTaskId('bat'),
                    paths: batchArchives,
                    outDir: '',
                    toSubfolder,
                    deleteAfter: deleteAfterExt,
                    openFolder,
                    motw: extMotw,
                  })
                }}
                className="flex-1 rounded-xl bg-blue-600 py-2.5 text-[13px] font-medium text-white transition hover:bg-blue-700"
              >
                一键批量解压全部
              </button>
              <button
                onClick={() => startCompressFromPaths(batchArchives)}
                className="rounded-xl bg-black/[0.05] px-4 py-2.5 text-xs font-medium text-neutral-600 hover:bg-black/[0.09] dark:bg-white/[0.07] dark:text-neutral-300"
              >
                改为打包
              </button>
            </div>
          </div>
        </main>
      )}

      {/* CLEAN COMPRESS WORKBENCH WITH FULL ADVANCED OPTIONS */}
      {view === 'compress' && (
        <main className="flex min-h-0 flex-1 flex-col items-center overflow-y-auto px-6 py-6">
          <div className="my-auto w-full max-w-xl rounded-2xl bg-white p-6 shadow-[0_2px_12px_rgba(0,0,0,0.03)] ring-1 ring-black/[0.06] dark:bg-[#1B1B20] dark:shadow-none dark:ring-white/[0.08]">
            <div className="flex items-center justify-between gap-2">
              <h2 className="text-[15px] font-semibold">
                新建压缩包
                {compInputs.length > 0 && (
                  <span className="ml-2 text-xs font-normal text-neutral-400">已选 {compInputs.length} 项</span>
                )}
              </h2>
              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  onClick={async () => {
                    const res = await ipcCall<{ paths: string[] }>('dialog.openFiles')
                    if (res.paths?.length) appendCompressPaths(res.paths)
                  }}
                  className="inline-flex items-center gap-1 rounded-lg bg-black/[0.05] px-2.5 py-1 text-[11px] font-medium text-neutral-700 transition hover:bg-blue-500/12 hover:text-blue-600 dark:bg-white/[0.07] dark:text-neutral-200 dark:hover:text-blue-400"
                >
                  <Plus className="h-3 w-3" />
                  添加文件
                </button>
                <button
                  type="button"
                  onClick={async () => {
                    const res = await ipcCall<{ paths: string[] }>('dialog.openFolders')
                    if (res.paths?.length) appendCompressPaths(res.paths)
                  }}
                  className="inline-flex items-center gap-1 rounded-lg bg-black/[0.05] px-2.5 py-1 text-[11px] font-medium text-neutral-700 transition hover:bg-blue-500/12 hover:text-blue-600 dark:bg-white/[0.07] dark:text-neutral-200 dark:hover:text-blue-400"
                >
                  <FolderOpen className="h-3 w-3" />
                  添加文件夹
                </button>
              </div>
            </div>

            {/* Selected files & folders list (supports mixed drag-and-drop append) */}
            <div className="mt-3 max-h-28 overflow-y-auto rounded-xl border border-black/[0.06] bg-black/[0.02] p-2 dark:border-white/[0.07] dark:bg-white/[0.03]">
              {compInputs.length === 0 ? (
                <div className="py-3 text-center text-[11px] text-neutral-400">
                  点击上方「添加文件 / 添加文件夹」，或直接拖入任意文件与文件夹（支持混合追加）
                </div>
              ) : (
                <div className="space-y-1">
                  {compInputs.map((p) => (
                    <div key={p} title={p} className="flex items-center justify-between gap-2 rounded-lg px-2 py-1 text-xs hover:bg-black/[0.04] dark:hover:bg-white/[0.05]">
                      <span className="min-w-0 flex-1 truncate text-neutral-700 dark:text-neutral-200">
                        {p.split(/[\\/]/).pop() || p}
                      </span>
                      <button
                        type="button"
                        onClick={() => setCompInputs((prev) => prev.filter((x) => x !== p))}
                        title="移除"
                        className="shrink-0 rounded p-0.5 text-neutral-400 hover:bg-red-500/10 hover:text-red-500"
                      >
                        <X className="h-3 w-3" />
                      </button>
                    </div>
                  ))}
                </div>
              )}
            </div>

            {/* Scenario-based 1-click compression presets */}
            <div className="mt-3.5 grid grid-cols-3 gap-2">
              {[
                { id: 'fast', label: '极速打包', sub: '7Z · ZSTD 极快', fmt: '7z', lv: 1, method: 'ZSTD', solid: 'off' as const },
                { id: 'compat', label: '通用兼容', sub: 'ZIP · 标准', fmt: 'zip', lv: 5, method: 'Deflate', solid: 'auto' as const },
                { id: 'ultra', label: '最小体积', sub: '7Z · 极限', fmt: '7z', lv: 9, method: 'LZMA2', solid: 'on' as const },
              ].map((pr) => (
                <button
                  key={pr.id}
                  type="button"
                  onClick={() => {
                    setCompFormat(pr.fmt)
                    setCompLevel(pr.lv)
                    setCompMethod(pr.method)
                    setCompSolid(pr.solid)
                    setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar|zst|lz4|lz5|br|xz|gz|bz2|wim|exe)$/i, `.${pr.fmt}`))
                  }}
                  className={`rounded-xl border px-2.5 py-1.5 text-left transition ${
                    compFormat === pr.fmt && compLevel === pr.lv
                      ? 'border-blue-500/60 bg-blue-500/[0.08]'
                      : 'border-black/[0.07] hover:bg-black/[0.03] dark:border-white/[0.08] dark:hover:bg-white/[0.04]'
                  }`}
                >
                  <div className="text-xs font-medium">{pr.label}</div>
                  <div className="text-[10px] text-neutral-400">{pr.sub}</div>
                </button>
              ))}
            </div>

            <div className="mt-5 space-y-4">
              <div>
                <label className="mb-1.5 block text-xs text-neutral-500 dark:text-neutral-400">保存到</label>
                <div className="relative flex items-center">
                  <input
                    value={compOutPath}
                    onChange={(e) => setCompOutPath(e.target.value)}
                    placeholder="选择或输入压缩包保存路径..."
                    className="w-full rounded-xl border border-black/[0.09] bg-transparent py-2 pl-3 pr-9 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1]"
                  />
                  <button
                    type="button"
                    title="选择保存目录"
                    onClick={async () => {
                      const res = await ipcCall<{ path: string | null }>('dialog.selectFolder')
                      if (!res.path) return
                      const dir = res.path.replace(/[\\/]+$/, '')
                      const curName = compOutPath.trim().split(/[\\/]/).pop() || `archive.${compFormat}`
                      setCompOutPath(`${dir}\\${curName}`)
                    }}
                    className="absolute right-1.5 flex h-7 w-7 items-center justify-center rounded-lg text-neutral-400 transition hover:bg-black/[0.06] hover:text-blue-600 dark:hover:bg-white/[0.08] dark:hover:text-blue-400"
                  >
                    <FolderOpen className="h-3.5 w-3.5" />
                  </button>
                </div>
              </div>

              <div className="grid grid-cols-2 gap-3">
                <div>
                  <label className="mb-1.5 block text-xs text-neutral-500 dark:text-neutral-400">格式</label>
                  <div className="grid grid-cols-3 gap-1 rounded-xl bg-black/[0.04] p-1 dark:bg-white/[0.06]">
                    {(['zip', '7z', 'tar'] as const).map((fmt) => (
                      <button
                        key={fmt}
                        onClick={() => {
                          setCompFormat(fmt)
                          setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar)$/i, `.${fmt}`))
                        }}
                        className={`rounded-lg py-1 text-xs font-medium uppercase transition ${
                          compFormat === fmt
                            ? 'bg-white text-blue-600 shadow-2xs dark:bg-neutral-800 dark:text-blue-400'
                            : 'text-neutral-500 hover:text-neutral-800 dark:hover:text-neutral-200'
                        }`}
                      >
                        {fmt}
                      </button>
                    ))}
                  </div>
                </div>

                <div>
                  <label className="mb-1.5 block text-xs text-neutral-500 dark:text-neutral-400">等级 / 膨胀</label>
                  <select
                    value={compLevel}
                    onChange={(e) => {
                      const lv = Number(e.target.value)
                      setCompLevel(lv)
                      if (lv >= 1002 && compFormat !== 'zip') {
                        setCompFormat('zip')
                        setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar)$/i, '.zip'))
                      }
                    }}
                    className="w-full rounded-xl border border-black/[0.09] bg-white px-2.5 py-2 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                  >
                    {EXPAND_LEVELS.map((lv) => (
                      <option key={lv.value} value={lv.value}>{lv.label}</option>
                    ))}
                  </select>
                </div>
              </div>

              <div>
                <label className="mb-1.5 block text-xs text-neutral-500 dark:text-neutral-400">密码（可选，支持中文）</label>
                <div className="relative">
                  <div className="relative flex items-center">
                    <input
                      type="text"
                      autoComplete="off"
                      disabled={compFormat === 'tar'}
                      value={compFormat === 'tar' ? '' : compPw}
                      onChange={(e) => setCompPw(e.target.value)}
                      placeholder={compFormat === 'tar' ? 'TAR 格式不支持密码加密' : (compFormat === '7z' ? '留空不加密，支持中英文密码' : '留空不加密，ZIP 仅支持英文/数字密码')}
                      style={showPw ? undefined : ({ WebkitTextSecurity: 'disc' } as CSSProperties)}
                      className="w-full rounded-xl border border-black/[0.09] bg-transparent py-2 pl-3 pr-16 text-xs outline-none focus:border-blue-500 disabled:cursor-not-allowed disabled:opacity-50 dark:border-white/[0.1]"
                    />
                    <div className="absolute right-1.5 flex items-center gap-0.5">
                      <button
                        type="button"
                        onClick={() => setShowPw(!showPw)}
                        title={showPw ? '隐藏密码' : '显示密码'}
                        className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:text-neutral-700 dark:hover:text-neutral-200"
                      >
                        {showPw ? <EyeOff className="h-3.5 w-3.5" /> : <Eye className="h-3.5 w-3.5" />}
                      </button>
                      <button
                        type="button"
                        onClick={() => { loadVault(); setPwDropOpen(pwDropOpen === 'compress' ? null : 'compress') }}
                        title="从个人密码本选择"
                        className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:bg-black/[0.06] hover:text-blue-600 dark:hover:bg-white/[0.08]"
                      >
                        <ChevronDown className="h-3.5 w-3.5" />
                      </button>
                    </div>
                  </div>
                  {compFormat === 'zip' && hasNonAscii(compPw) && (
                    <div className="mt-1.5 flex items-center justify-between gap-2 rounded-lg bg-amber-500/10 px-2.5 py-1.5 text-[11px] text-amber-700 dark:text-amber-300">
                      <span>ZIP 格式仅支持英文/数字密码，中文密码请切换为 7Z</span>
                      <button
                        type="button"
                        onClick={() => {
                          setCompFormat('7z')
                          setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar|zst|zstd|lz4|lz5|br|xz|gz|bz2|wim|exe)$/i, '.7z'))
                        }}
                        className="shrink-0 rounded-md bg-amber-600 px-2 py-0.5 text-[10px] font-medium text-white hover:bg-amber-700"
                      >
                        切换为 7Z
                      </button>
                    </div>
                  )}
                  {pwDropOpen === 'compress' && (
                    <div className="absolute left-0 right-0 top-full z-20 mt-1 max-h-40 overflow-y-auto rounded-xl border border-black/10 bg-white p-1 shadow-xl dark:border-white/10 dark:bg-neutral-800">
                      {vaultEntries.length === 0 ? (
                        <div className="px-2.5 py-2 text-[11px] text-neutral-400">个人密码本为空</div>
                      ) : (
                        vaultEntries.map((v, vi) => (
                          <button
                            key={`${vi}:${v.password}`}
                            type="button"
                            onClick={() => { setCompPw(v.password); setPwDropOpen(null) }}
                            className="flex w-full items-center justify-between gap-2 rounded-lg px-2.5 py-1.5 text-left text-xs hover:bg-blue-600 hover:text-white"
                          >
                            <span className="truncate font-medium">{v.note || v.password}</span>
                            {v.note && <span className="shrink-0 text-[10px] opacity-60">••••</span>}
                          </button>
                        ))
                      )}
                      <button
                        type="button"
                        onClick={() => { setPwDropOpen(null); setSettingsTab('vault'); setShowSettings(true) }}
                        className="mt-0.5 flex w-full items-center justify-center rounded-lg border-t border-black/[0.06] px-2.5 py-1.5 text-[11px] text-blue-600 hover:bg-blue-500/10 dark:border-white/[0.08] dark:text-blue-400"
                      >
                        管理个人密码本…
                      </button>
                    </div>
                  )}
                </div>
              </div>

              <div className="flex items-center justify-between pt-0.5 text-xs">
                <label className="flex cursor-pointer items-center gap-1.5 text-neutral-600 dark:text-neutral-400">
                  <input type="checkbox" checked={compDeleteAfter} onChange={(e) => setCompDeleteAfter(e.target.checked)} className="accent-blue-600" />
                  压缩后删除源文件
                </label>
                <button
                  onClick={() => setCompAdvanced(!compAdvanced)}
                  className="inline-flex items-center gap-1 font-medium text-neutral-500 transition hover:text-blue-600 dark:text-neutral-400 dark:hover:text-blue-400"
                >
                  <span>高级选项</span>
                  <span className="text-[10px] font-normal text-neutral-400">含膨胀 · 分卷 · 加密文件名 · SFX</span>
                  {compAdvanced ? <ChevronUp className="h-3.5 w-3.5" /> : <ChevronDown className="h-3.5 w-3.5" />}
                </button>
              </div>

              {compAdvanced && (
                <div className="space-y-3 rounded-xl bg-black/[0.03] p-3.5 text-xs dark:bg-white/[0.04]">
                  <div className="grid grid-cols-2 gap-3">
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">更多 ZS 格式</label>
                      <select
                        value={compFormat}
                        onChange={(e) => {
                          const fmt = e.target.value
                          setCompFormat(fmt)
                          setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar|zst|lz4|lz5|br|xz|gz|bz2|wim|exe)$/i, `.${fmt}`))
                        }}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="zip">ZIP</option>
                        <option value="7z">7Z</option>
                        <option value="tar">TAR</option>
                        <option value="zstd">Zstandard (.zstd)</option>
                        <option value="lz4">LZ4 (.lz4)</option>
                        <option value="lz5">LZ5 (.lz5)</option>
                        <option value="br">Brotli (.br)</option>
                        <option value="xz">XZ (.xz)</option>
                        <option value="gz">GZip (.gz)</option>
                        <option value="bz2">BZip2 (.bz2)</option>
                        <option value="wim">WIM (.wim)</option>
                      </select>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">压缩算法</label>
                      <select
                        value={compMethod}
                        onChange={(e) => setCompMethod(e.target.value)}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="auto">自动（推荐）</option>
                        <option value="LZMA2">LZMA2</option>
                        <option value="ZSTD">Zstandard (ZSTD)</option>
                        <option value="LZ4">LZ4</option>
                        <option value="LZ5">LZ5</option>
                        <option value="Lizard">Lizard</option>
                        <option value="Brotli">Brotli</option>
                        <option value="Deflate">Deflate</option>
                        <option value="Deflate64">Deflate64</option>
                        <option value="BZip2">BZip2</option>
                        <option value="PPMd">PPMd</option>
                        <option value="Copy">仅存储 (Copy)</option>
                      </select>
                    </div>
                  </div>

                  <div className="grid grid-cols-3 gap-2.5">
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">字典大小</label>
                      <select
                        value={compDictSize}
                        onChange={(e) => setCompDictSize(e.target.value)}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="auto">自动</option>
                        <option value="16m">16 MB</option>
                        <option value="32m">32 MB</option>
                        <option value="64m">64 MB</option>
                        <option value="128m">128 MB</option>
                        <option value="256m">256 MB</option>
                        <option value="512m">512 MB</option>
                        <option value="1g">1 GB</option>
                      </select>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">字长</label>
                      <select
                        value={compWordSize}
                        onChange={(e) => setCompWordSize(e.target.value)}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="auto">自动</option>
                        <option value="16">16</option>
                        <option value="32">32</option>
                        <option value="64">64</option>
                        <option value="128">128</option>
                        <option value="256">256</option>
                      </select>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">CPU 线程</label>
                      <select
                        value={compThreads}
                        onChange={(e) => setCompThreads(Number(e.target.value))}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value={0}>自动</option>
                        <option value={1}>1 线程</option>
                        <option value={2}>2 线程</option>
                        <option value={4}>4 线程</option>
                        <option value={8}>8 线程</option>
                        <option value={16}>16 线程</option>
                      </select>
                    </div>
                  </div>

                  <div className="grid grid-cols-3 gap-2.5">
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">分卷大小</label>
                      <input
                        value={compVolumeSize}
                        onChange={(e) => setCompVolumeSize(e.target.value)}
                        placeholder="如 100M / 4G"
                        list="vol-presets"
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      />
                      <datalist id="vol-presets">
                        <option value="100M" />
                        <option value="700M" />
                        <option value="1G" />
                        <option value="4G" />
                      </datalist>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">加密算法 (ZIP)</label>
                      <select
                        disabled={compFormat !== 'zip'}
                        value={compEncMethod}
                        onChange={(e) => setCompEncMethod(e.target.value)}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 disabled:opacity-40 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="AES256">AES-256</option>
                        <option value="ZipCrypto">ZipCrypto</option>
                      </select>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">更新模式</label>
                      <select
                        value={compUpdateMode}
                        onChange={(e) => setCompUpdateMode(e.target.value as 'add' | 'update' | 'sync')}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="add">添加并替换</option>
                        <option value="update">仅更新</option>
                        <option value="sync">同步文件</option>
                      </select>
                    </div>
                  </div>

                  <div className="grid grid-cols-2 gap-3">
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">固实模式（7z）</label>
                      <select
                        disabled={compFormat !== '7z'}
                        value={compSolid}
                        onChange={(e) => setCompSolid(e.target.value as 'auto' | 'on' | 'off')}
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 disabled:opacity-40 dark:border-white/[0.1] dark:bg-neutral-800"
                      >
                        <option value="auto">自动</option>
                        <option value="on">开启固实</option>
                        <option value="off">关闭固实</option>
                      </select>
                    </div>
                    <div>
                      <label className="mb-1 block text-[11px] text-neutral-500 dark:text-neutral-400">自定义参数</label>
                      <input
                        value={compExtraParams}
                        onChange={(e) => setCompExtraParams(e.target.value)}
                        placeholder="如 lc=4 lp=0"
                        className="w-full rounded-lg border border-black/[0.09] bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/[0.1] dark:bg-neutral-800"
                      />
                    </div>
                  </div>

                  <div className="flex flex-wrap items-center gap-4 pt-0.5">
                    <label
                      title="文件头加密：隐藏压缩包内文件名和目录结构，打开压缩包时即要求输入密码（仅 7z 支持）"
                      className={`flex cursor-pointer items-center gap-1.5 ${compFormat !== '7z' ? 'opacity-40' : 'text-neutral-600 dark:text-neutral-300'}`}
                    >
                      <input
                        type="checkbox"
                        disabled={compFormat !== '7z'}
                        checked={compEncryptNames}
                        onChange={(e) => setCompEncryptNames(e.target.checked)}
                        className="accent-blue-600"
                      />
                      加密文件名 / 文件头 (7z)
                      <span className="inline-flex h-3.5 w-3.5 items-center justify-center rounded-full border border-current/30 text-[9px] opacity-65">?</span>
                    </label>
                    <label className={`flex cursor-pointer items-center gap-1.5 ${compFormat !== '7z' ? 'opacity-40' : 'text-neutral-600 dark:text-neutral-300'}`}>
                      <input
                        type="checkbox"
                        disabled={compFormat !== '7z'}
                        checked={compSfx}
                        onChange={(e) => {
                          const on = e.target.checked
                          setCompSfx(on)
                          setCompOutPath((prev) => on
                            ? prev.replace(/\.7z$/i, '.exe')
                            : prev.replace(/\.exe$/i, '.7z'))
                        }}
                        className="accent-blue-600"
                      />
                      自解压包 (SFX)
                    </label>
                    {communityUploadEnabled && (
                      <label className="flex cursor-pointer items-center gap-1.5 text-neutral-600 dark:text-neutral-300">
                        <input
                          type="checkbox"
                          checked={skipContribute}
                          onChange={(e) => setSkipContribute(e.target.checked)}
                          className="accent-blue-600"
                        />
                        本次不贡献到云端密码本
                      </label>
                    )}
                  </div>
                </div>
              )}

              <button
                disabled={compInputs.length === 0 || !compOutPath.trim() || (compFormat === 'zip' && hasNonAscii(compPw))}
                onClick={triggerCompress}
                className="w-full rounded-xl bg-blue-600 py-2.5 text-[13px] font-medium text-white transition hover:bg-blue-700 active:scale-[0.99] disabled:opacity-45"
              >
                {compLevel >= 1002 ? '生成膨胀压缩包' : '开始压缩（原生 7zG 多线程）'}
              </button>
            </div>
          </div>
        </main>
      )}

      {/* IN-APP RIGHT-CLICK CONTEXT MENU */}
      {ctxMenu && (
        <div
          onClick={() => setCtxMenu(null)}
          onContextMenu={(e) => { e.preventDefault(); setCtxMenu(null) }}
          className="fixed inset-0 z-50"
        >
          <div
            style={{ left: Math.min(ctxMenu.x, window.innerWidth - 200), top: Math.min(ctxMenu.y, window.innerHeight - 260) }}
            onClick={(e) => e.stopPropagation()}
            className="fixed w-48 rounded-xl border border-black/[0.08] bg-white/95 p-1.5 text-xs shadow-2xl backdrop-blur-md dark:border-white/[0.12] dark:bg-neutral-900/95"
          >
            <button
              type="button"
              onClick={() => { setCtxMenu(null); triggerExtract(false, true) }}
              className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
            >
              解压选中到当前目录
            </button>
            <button
              type="button"
              onClick={() => { setCtxMenu(null); triggerExtract(true, true) }}
              className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
            >
              解压到指定文件夹…
            </button>
            {!ctxMenu.item.isDir && (
              <button
                type="button"
                onClick={() => {
                  const it = ctxMenu.item
                  setCtxMenu(null)
                  if (isPreviewableEntry(it)) openQuickPreview(it)
                  else ipcCall('archive.preview', { fullPath: it.fullPath }).catch((e: unknown) => {
                    setArcErr(e instanceof Error ? `打开文件失败：${e.message}` : '打开文件失败')
                  })
                }}
                className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
              >
                预览 / 打开
              </button>
            )}
            <div className="my-1 border-t border-black/[0.06] dark:border-white/[0.08]" />
            <button
              type="button"
              onClick={() => {
                navigator.clipboard?.writeText(ctxMenu.item.name)
                setCtxMenu(null)
                setToastMsg('已复制文件名')
                setTimeout(() => setToastMsg((cur) => (cur === '已复制文件名' ? null : cur)), 2000)
              }}
              className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
            >
              复制文件名
            </button>
            <button
              type="button"
              onClick={() => {
                navigator.clipboard?.writeText(ctxMenu.item.fullPath)
                setCtxMenu(null)
                setToastMsg('已复制包内路径')
                setTimeout(() => setToastMsg((cur) => (cur === '已复制包内路径' ? null : cur)), 2000)
              }}
              className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
            >
              复制完整路径
            </button>
            {isWritableArc && (
              <button
                type="button"
                onClick={() => {
                  setCtxMenu(null)
                  ipcCall('archive.deleteItems', { taskId: nextTaskId('del'), paths: Array.from(selectedItems) })
                }}
                className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left text-red-500 hover:bg-red-500 hover:text-white"
              >
                从压缩包删除
              </button>
            )}
            <div className="my-1 border-t border-black/[0.06] dark:border-white/[0.08]" />
            <button
              type="button"
              onClick={() => { const it = ctxMenu.item; setCtxMenu(null); setPropsModal(it) }}
              className="flex w-full items-center rounded-lg px-2.5 py-1.5 text-left hover:bg-blue-600 hover:text-white"
            >
              属性
            </button>
          </div>
        </div>
      )}

      {/* ENTRY PROPERTIES MODAL */}
      {propsModal && (
        <div
          onClick={(e) => { if (e.target === e.currentTarget) setPropsModal(null) }}
          className="fixed inset-0 z-50 flex items-center justify-center bg-black/30 p-4 backdrop-blur-xs"
        >
          <div className="w-full max-w-sm rounded-2xl bg-white p-5 shadow-2xl ring-1 ring-black/[0.08] dark:bg-neutral-900 dark:ring-white/[0.1]">
            <div className="text-sm font-semibold">{propsModal.name}</div>
            <div className="mt-3 space-y-1.5 text-xs text-neutral-600 dark:text-neutral-300">
              <div className="flex justify-between gap-2"><span className="text-neutral-400">包内路径</span><span className="truncate">{propsModal.fullPath}</span></div>
              <div className="flex justify-between gap-2"><span className="text-neutral-400">类型</span><span>{propsModal.isDir ? '文件夹' : (propsModal.ext || '文件')}</span></div>
              <div className="flex justify-between gap-2"><span className="text-neutral-400">原始大小</span><span>{propsModal.isDir ? '—' : formatTotalBytes(propsModal.size)}</span></div>
              <div className="flex justify-between gap-2"><span className="text-neutral-400">压缩后大小</span><span>{propsModal.isDir ? '—' : formatTotalBytes(propsModal.packedSize)}</span></div>
              <div className="flex justify-between gap-2"><span className="text-neutral-400">修改时间</span><span>{propsModal.mtime || '—'}</span></div>
              <div className="flex justify-between gap-2"><span className="text-neutral-400">加密状态</span><span>{propsModal.encrypted ? '已加密' : '未加密'}</span></div>
            </div>
            <div className="mt-4 flex justify-end">
              <button onClick={() => setPropsModal(null)} className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700">确定</button>
            </div>
          </div>
        </div>
      )}

      {/* UNIFIED CONFLICT / OVERWRITE MODAL (shared across compress, expand, SFX, volume & in-archive add) */}
      {conflictModal && (
        <div
          onClick={(e) => { if (e.target === e.currentTarget) setConflictModal(null) }}
          className="fixed inset-0 z-50 flex items-center justify-center bg-black/30 p-4 backdrop-blur-xs"
        >
          <div className="w-full max-w-lg rounded-2xl bg-white p-5 shadow-2xl ring-1 ring-black/[0.08] dark:bg-neutral-900 dark:ring-white/[0.1]">
            <div className="text-sm font-semibold">{conflictModal.title}</div>
            <div className="mt-4 grid grid-cols-2 gap-3">
              <div className="rounded-xl border border-black/[0.08] bg-neutral-50 p-3 dark:border-white/[0.08] dark:bg-neutral-800/60">
                <div className="text-[11px] font-semibold text-neutral-400">{conflictModal.existTitle}</div>
                <div className="mt-1 truncate text-xs font-semibold">{conflictModal.existName}</div>
                <div className="mt-1 text-[11px] text-neutral-500">{conflictModal.existMeta}</div>
              </div>
              <div className="rounded-xl border border-blue-500/40 bg-blue-500/[0.04] p-3">
                <div className="text-[11px] font-semibold text-blue-600 dark:text-blue-400">{conflictModal.newTitle}</div>
                <div className="mt-1 truncate text-xs font-semibold">{conflictModal.newName}</div>
                <div className="mt-1 text-[11px] text-neutral-500">{conflictModal.newMeta}</div>
              </div>
            </div>
            <div className="mt-4 flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setConflictModal(null)}
                className="rounded-lg px-3 py-1.5 text-xs text-neutral-500 hover:bg-black/[0.05] dark:hover:bg-white/[0.08]"
              >
                取消
              </button>
              <button
                type="button"
                onClick={conflictModal.onOverwrite}
                className={`rounded-lg px-3.5 py-1.5 text-xs font-medium ${
                  conflictModal.onRename
                    ? 'border border-black/[0.1] hover:bg-black/[0.04] dark:border-white/[0.12] dark:hover:bg-white/[0.06]'
                    : 'bg-blue-600 text-white hover:bg-blue-700'
                }`}
              >
                {conflictModal.overwriteLabel}
              </button>
              {conflictModal.onRename && conflictModal.renameLabel && (
                <button
                  type="button"
                  onClick={conflictModal.onRename}
                  className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                >
                  {conflictModal.renameLabel}
                </button>
              )}
            </div>
          </div>
        </div>
      )}

      {/* PASSWORD MODAL FOR ENCRYPTED NON-HEADER ARCHIVES (E.G. ZIP) */}
      {extractPwPrompt && (
        <div
          onClick={(e) => { if (e.target === e.currentTarget) { ipcCall('archive.cancelOpen').catch(() => {}); setUnlockBusy(null); setExtractPwPrompt(null) } }}
          className="fixed inset-0 z-50 flex items-center justify-center bg-black/30 p-4 backdrop-blur-xs"
        >
          <div className="w-full max-w-md rounded-2xl bg-white p-5 shadow-2xl ring-1 ring-black/[0.08] dark:bg-neutral-900 dark:ring-white/[0.1]">
            <div className="flex items-center gap-2 text-sm font-semibold">
              <KeyRound className="h-4 w-4 text-amber-500" />
              此压缩包已加密
            </div>
            <p className="mt-0.5 truncate pl-6 text-xs text-neutral-400">{arcInfo?.path.split(/[\\/]/).pop()}</p>
            <div className="relative mt-3">
              <div className="relative flex items-center">
                <input
                  type="text"
                  autoComplete="off"
                  autoFocus
                  value={pwInput}
                  onChange={(e) => setPwInput(e.target.value)}
                  onKeyDown={(e) => {
                    if (e.key === 'Enter') {
                      const pick = extractPwPrompt.pickDir
                      setExtractPwPrompt(null)
                      runExtractNow(pick, pwInput)
                    }
                  }}
                  placeholder="输入密码（支持中文）..."
                  style={showPw ? undefined : ({ WebkitTextSecurity: 'disc' } as CSSProperties)}
                  className="w-full rounded-xl border border-black/[0.1] bg-transparent py-2 pl-3 pr-16 text-sm outline-none focus:border-blue-500 dark:border-white/[0.12]"
                />
                <div className="absolute right-1.5 flex items-center gap-0.5">
                  <button
                    type="button"
                    onClick={() => setShowPw(!showPw)}
                    title={showPw ? '隐藏密码' : '显示密码'}
                    className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:text-neutral-700 dark:hover:text-neutral-200"
                  >
                    {showPw ? <EyeOff className="h-3.5 w-3.5" /> : <Eye className="h-3.5 w-3.5" />}
                  </button>
                  <button
                    type="button"
                    onClick={() => { loadVault(); setPwDropOpen(pwDropOpen === 'extract' ? null : 'extract') }}
                    title="从个人密码本选择"
                    className="flex h-6 w-6 items-center justify-center rounded-md text-neutral-400 hover:bg-black/[0.06] hover:text-blue-600 dark:hover:bg-white/[0.08]"
                  >
                    <ChevronDown className="h-3.5 w-3.5" />
                  </button>
                </div>
              </div>
              {pwDropOpen === 'extract' && (
                <div className="absolute left-0 right-0 top-full z-20 mt-1 max-h-44 overflow-y-auto rounded-xl border border-black/10 bg-white p-1 shadow-xl dark:border-white/10 dark:bg-neutral-800">
                  {vaultEntries.length === 0 ? (
                    <div className="px-2.5 py-2 text-[11px] text-neutral-400">个人密码本为空</div>
                  ) : (
                    vaultEntries.map((v, vi) => (
                      <button
                        key={`${vi}:${v.password}`}
                        type="button"
                        onClick={() => {
                          const pick = extractPwPrompt.pickDir
                          setPwDropOpen(null)
                          setPwInput(v.password)
                          setExtractPwPrompt(null)
                          runExtractNow(pick, v.password)
                        }}
                        className="flex w-full items-center justify-between gap-2 rounded-lg px-2.5 py-1.5 text-left text-xs hover:bg-blue-600 hover:text-white"
                      >
                        <span className="truncate font-medium">{v.note || v.password}</span>
                        {v.note && <span className="shrink-0 text-[10px] opacity-60">••••</span>}
                      </button>
                    ))
                  )}
                  <button
                    type="button"
                    onClick={() => { setPwDropOpen(null); setExtractPwPrompt(null); setSettingsTab('vault'); setShowSettings(true) }}
                    className="mt-0.5 flex w-full items-center justify-center rounded-lg border-t border-black/[0.06] px-2.5 py-1.5 text-[11px] text-blue-600 hover:bg-blue-500/10 dark:border-white/[0.08] dark:text-blue-400"
                  >
                    管理个人密码本…
                  </button>
                </div>
              )}
            </div>
            {clipSuggestion && (
              <button
                type="button"
                onClick={() => {
                  const pick = extractPwPrompt.pickDir
                  setPwInput(clipSuggestion)
                  setExtractPwPrompt(null)
                  runExtractNow(pick, clipSuggestion)
                }}
                className="mt-2 inline-flex max-w-full items-center gap-1.5 rounded-lg bg-blue-500/12 px-2.5 py-1 text-[11px] font-medium text-blue-600 hover:bg-blue-500/20 dark:text-blue-400"
              >
                <span className="truncate">粘贴剪贴板「{clipSuggestion}」</span>
              </button>
            )}
            <div className="mt-3 space-y-1.5">
              {arcInfo?.path && (
                <div className="pt-1">
                  <div className="mb-2 text-[10px] text-neutral-400">
                    不知道密码？按速度由快到慢尝试智能解锁
                  </div>
                  <div className="grid grid-cols-3 gap-2">
                    <button
                      type="button"
                      onClick={() => runSmartUnlock('cloud', arcInfo.path, (pw) => {
                        const pick = extractPwPrompt.pickDir
                        setPwInput(pw)
                        setExtractPwPrompt(null)
                        runExtractNow(pick, pw)
                      })}
                      className={`rounded-xl border px-2 py-2 text-center transition ${
                        unlockBusy === 'cloud'
                          ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                          : 'border-black/[0.08] bg-neutral-50 hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800'
                      }`}
                    >
                      <div className="text-xs font-semibold">{unlockBusy === 'cloud' ? '查询中...' : '云端解密'}</div>
                      <div className="mt-0.5 text-[10px] text-neutral-400">~0.2 秒</div>
                    </button>
                    <button
                      type="button"
                      onClick={() => runSmartUnlock('local', arcInfo.path, (pw) => {
                        const pick = extractPwPrompt.pickDir
                        setPwInput(pw)
                        setExtractPwPrompt(null)
                        runExtractNow(pick, pw)
                      })}
                      className={`rounded-xl border px-2 py-2 text-center transition ${
                        unlockBusy === 'local'
                          ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                          : 'border-black/[0.08] bg-neutral-50 hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800'
                      }`}
                    >
                      <div className="text-xs font-semibold">{unlockBusy === 'local' ? '停止破解' : '本地破解'}</div>
                      <div className="mt-0.5 text-[10px] text-neutral-400">{unlockBusy === 'local' ? '点击中止' : '高频字典'}</div>
                    </button>
                    {showRecoveryHint && (
                      <button
                        type="button"
                        onClick={() => {
                          setExtractPwPrompt(null)
                          setSettingsToolPath(arcInfo.path)
                          setSettingsTab('tools')
                          setShowSettings(true)
                        }}
                        className="rounded-xl border border-black/[0.08] bg-neutral-50 px-2 py-2 text-center transition hover:border-blue-500/50 dark:border-white/[0.08] dark:bg-neutral-800"
                      >
                        <div className="text-xs font-semibold">密码恢复</div>
                        <div className="mt-0.5 text-[10px] text-neutral-400">掩码/自定义</div>
                      </button>
                    )}
                  </div>
                  {unlockMsg && (
                    <div className="mt-2 rounded-lg bg-black/[0.04] px-2.5 py-1.5 text-[11px] text-neutral-600 dark:bg-white/[0.06] dark:text-neutral-300">
                      {unlockMsg}
                    </div>
                  )}
                </div>
              )}
              <div className="pt-2">
                <button
                  type="button"
                  onClick={() => setShowPwModalAdv(!showPwModalAdv)}
                  className="inline-flex items-center gap-1 text-[11px] text-neutral-400 hover:text-neutral-600 dark:hover:text-neutral-300"
                >
                  高级
                  {showPwModalAdv ? <ChevronUp className="h-3 w-3" /> : <ChevronDown className="h-3 w-3" />}
                </button>
                {showPwModalAdv && (
                  <div className="mt-1.5 space-y-1.5 rounded-xl bg-black/[0.03] px-3 py-2 dark:bg-white/[0.04]">
                    <label className="flex cursor-pointer items-center gap-1.5 text-xs text-neutral-500">
                      <input type="checkbox" checked={savePwToVault} onChange={(e) => setSavePwToVault(e.target.checked)} className="accent-blue-600" />
                      记住到常用密码本
                    </label>
                    {communityUploadEnabled && (
                      <label className="flex cursor-pointer items-center gap-1.5 text-xs text-neutral-500">
                        <input type="checkbox" checked={skipContribute} onChange={(e) => setSkipContribute(e.target.checked)} className="accent-blue-600" />
                        本次不贡献到云端密码本
                      </label>
                    )}
                  </div>
                )}
              </div>
            </div>
            <div className="mt-4 flex justify-end gap-2">
              <button
                onClick={() => { ipcCall('archive.cancelOpen').catch(() => {}); setUnlockBusy(null); setExtractPwPrompt(null) }}
                className="rounded-lg px-3 py-1.5 text-xs text-neutral-500 hover:bg-black/[0.05] dark:hover:bg-white/[0.08]"
              >
                取消
              </button>
              <button
                onClick={() => {
                  const pick = extractPwPrompt.pickDir
                  setExtractPwPrompt(null)
                  runExtractNow(pick, pwInput)
                }}
                className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
              >
                确认解压
              </button>
            </div>
          </div>
        </div>
      )}

      {/* SUBTLE NON-INTRUSIVE DELEGATED TOAST */}
      {toastMsg && (
        <div className="pointer-events-none fixed bottom-5 right-5 z-40 rounded-xl bg-neutral-900/90 px-3.5 py-2 text-xs font-medium text-white shadow-lg backdrop-blur-xs dark:bg-white/90 dark:text-neutral-900">
          {toastMsg}
        </div>
      )}

      {/* CLEAN PROGRESS MODAL (Evihcra & Integrity Test) */}
      {progress && (
        <div className="fixed inset-0 z-40 flex items-center justify-center bg-black/25 p-4 backdrop-blur-xs">
          <div className="w-full max-w-sm rounded-2xl bg-white p-5 shadow-xl ring-1 ring-black/[0.08] dark:bg-neutral-900 dark:ring-white/[0.1]">
            <div className="flex items-center justify-between text-sm font-medium">
              <span>
                {progress.done
                  ? progress.ok ? '已完成' : '操作失败'
                  : progress.phase === 'extract' ? '正在解压' : progress.phase === 'test' ? '正在校验' : '正在处理'}
              </span>
              <span className="text-xs text-blue-600 tabular-nums">{progress.percent}%</span>
            </div>
            <div className="mt-3 h-1.5 w-full overflow-hidden rounded-full bg-black/[0.06] dark:bg-white/[0.08]">
              <div
                className={`h-full transition-all duration-150 ${progress.done && !progress.ok ? 'bg-red-500' : 'bg-blue-600'}`}
                style={{ width: `${progress.percent}%` }}
              />
            </div>
            <p className="mt-2 truncate text-xs text-neutral-400">
              {progress.done ? (progress.ok ? progress.outPath || '全部完成' : progress.error) : progress.currentFile}
            </p>
            <div className="mt-4 flex items-center justify-end gap-2">
              {!progress.done && (
                <>
                  <span className="mr-auto text-[11px] leading-tight text-neutral-400">
                    解压/压缩在后台继续运行，关闭此窗口不会中断任务。
                  </span>
                  <button
                    onClick={() => {
                      // Purely client-side dismissal. There is no cancel-by-taskId RPC
                      // (only archive.cancelOpen, which aborts a pending unlock), so
                      // the honest affordance is to hide the panel and let the task run.
                      setProgress(null)
                      setProgressDismissed(true)
                    }}
                    className="rounded-lg bg-black/[0.04] px-3 py-1.5 text-xs font-medium hover:bg-black/[0.08] dark:bg-white/[0.08] dark:hover:bg-white/[0.12]"
                  >
                    隐藏进度
                  </button>
                </>
              )}
              {progress.done && (
                <>
                  {progress.ok && progress.outPath && (
                    <button
                      onClick={() => ipcCall('shell.openPath', { path: progress.outPath }).catch(() => {})}
                      className="inline-flex items-center gap-1 rounded-lg bg-black/[0.04] px-3 py-1.5 text-xs font-medium hover:bg-black/[0.08] dark:bg-white/[0.08]"
                    >
                      <CheckCircle2 className="h-3.5 w-3.5 text-emerald-500" />
                      打开位置
                    </button>
                  )}
                  <button
                    onClick={() => {
                      const wasEditOk = progress.phase === 'edit' && progress.ok
                      setProgress(null)
                      if (wasEditOk && arcInfo) openArchive(arcInfo.path, pwInput, arcCodepage, false)
                    }}
                    className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                  >
                    关闭
                  </button>
                </>
              )}
            </div>
          </div>
        </div>
      )}

      {/* COMMAND PALETTE (Ctrl+K) */}
      {showCmdPalette && (() => {
        const actions = [
          { label: '打开压缩包...', kw: 'open archive', run: async () => { const r = await ipcCall<{ path: string | null }>('dialog.openArchive'); if (r.path) openArchive(r.path) } },
          { label: '新建压缩包（添加文件 / 文件夹）...', kw: 'new compress folder', run: () => startCompressFromPaths([]) },
          { label: isDark ? '切换到浅色主题' : '切换到深色主题', kw: 'theme dark light', run: () => toggleLightDark() },
          { label: '文件关联与彩色分格式图标', kw: 'assoc default icon', run: () => { setSettingsTab('assoc'); setShowSettings(true) } },
          { label: '管理常用密码本', kw: 'vault password', run: () => { setSettingsTab('vault'); setShowSettings(true) } },
          { label: 'Win11 一级右键菜单设置', kw: 'win11 context menu', run: () => { setSettingsTab('context'); setShowSettings(true) } },
          { label: '计算文件校验和 / 密码恢复 / 损坏 ZIP 修复', kw: 'hash checksum recover repair benchmark', run: () => { setSettingsTab('tools'); setShowSettings(true) } },
          { label: '打开设置中心', kw: 'settings', run: () => { setSettingsTab('general'); setShowSettings(true) } },
          {
            // The onboarding modal tells the user this page is reachable again
            // later; without this entry that promise was a dead end.
            label: '重新选择云解密 / 本地模式',
            kw: 'onboarding cloud local privacy first run',
            run: () => setOnboardingDone(false),
          },
          ...recentPaths.map((p) => ({
            label: `最近：${p.split(/[\\/]/).pop()}`,
            kw: p.toLowerCase(),
            run: () => openArchive(p),
          })),
        ]
        const q = cmdQuery.trim().toLowerCase()
        const filtered = q ? actions.filter((a) => a.label.toLowerCase().includes(q) || a.kw.includes(q)) : actions
        // Clamp on read: the query can shrink the list under a held-over index.
        const active = filtered.length ? Math.min(cmdIndex, filtered.length - 1) : -1
        const runAt = (i: number) => {
          const action = filtered[i]
          if (!action) return
          setShowCmdPalette(false)
          action.run()
        }
        return (
          <div
            onClick={(e) => { if (e.target === e.currentTarget) setShowCmdPalette(false) }}
            className="fixed inset-0 z-50 flex items-start justify-center bg-black/30 px-4 pt-20 backdrop-blur-xs"
          >
            <div className="w-full max-w-md overflow-hidden rounded-2xl bg-white shadow-2xl ring-1 ring-black/10 dark:bg-neutral-900 dark:ring-white/10">
              <div className="flex items-center gap-2 border-b border-black/[0.06] px-4 py-3 dark:border-white/[0.08]">
                <Search className="h-4 w-4 text-neutral-400" />
                <input
                  autoFocus
                  value={cmdQuery}
                  onChange={(e) => {
                    setCmdQuery(e.target.value)
                    setCmdIndex(0)
                  }}
                  onKeyDown={(e) => {
                    // Arrow keys move the highlight, Enter runs the highlighted row,
                    // so pressing Down twice no longer silently runs the first item.
                    if (e.key === 'ArrowDown') {
                      e.preventDefault()
                      if (filtered.length) setCmdIndex((i) => (i + 1) % filtered.length)
                    } else if (e.key === 'ArrowUp') {
                      e.preventDefault()
                      if (filtered.length) setCmdIndex((i) => (i - 1 + filtered.length) % filtered.length)
                    } else if (e.key === 'Enter') {
                      e.preventDefault()
                      runAt(active)
                    }
                  }}
                  placeholder="输入命令或搜索最近压缩包... (↑↓ 选择 · Enter 执行 · Esc 关闭)"
                  className="w-full bg-transparent text-sm outline-none"
                />
              </div>
              <div className="max-h-72 overflow-y-auto p-1.5">
                {filtered.length === 0 ? (
                  <div className="py-8 text-center text-xs text-neutral-400">没有匹配的命令</div>
                ) : (
                  filtered.map((a, idx) => (
                    <button
                      key={`${idx}:${a.label}`}
                      onClick={() => runAt(idx)}
                      onMouseEnter={() => setCmdIndex(idx)}
                      className={`flex w-full items-center justify-between rounded-xl px-3 py-2 text-left text-xs transition ${
                        idx === active
                          ? 'bg-blue-600 text-white'
                          : 'text-neutral-700 hover:bg-blue-600/10 dark:text-neutral-200 dark:hover:bg-white/10'
                      }`}
                    >
                      <span className="truncate">{a.label}</span>
                    </button>
                  ))
                )}
              </div>
            </div>
          </div>
        )
      })()}

      {/* First-run consent: the cloud-decrypt decision is asked once, honestly. */}
      {settingsLoaded && onboardingDone === false && (
        <OnboardingModal onChoose={finishOnboarding} />
      )}

      <TaskQueuePanel
        open={showQueue}
        tasks={queueTasks}
        queueMode={queueMode}
        postAction={postAction}
        onClose={() => setShowQueue(false)}
        onQueueModeChange={setQueueMode}
        onPostActionChange={(act) => {
          setPostAction(act)
          setOpenFolder(act === 'openFolder')
        }}
        onCancelTask={(taskId) => {
          ipcCall('task.cancel', { taskId }).catch(() => {})
          setQueueTasks((prev) =>
            prev.map((t) => (t.taskId === taskId ? { ...t, status: 'cancelled' } : t))
          )
        }}
        onOpenOutput={(p) => { ipcCall('shell.openPath', { path: p }).catch(() => {}) }}
        onClearFinished={() => {
          setQueueTasks((prev) => prev.filter((t) => t.status === 'running' || t.status === 'queued' || t.status === 'waiting_input'))
        }}
      />

      {showSettings && (
        <SettingsModal
          initialTab={settingsTab}
          initialToolPath={settingsToolPath}
          onClose={() => { setShowSettings(false); setSettingsToolPath('') }}
          onSettingsChanged={applySettings}
        />
      )}
    </div>
  )
}
