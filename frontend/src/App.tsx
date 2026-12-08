import { useCallback, useEffect, useState } from 'react'
import {
  Archive, ArrowLeft, CheckCircle2, ChevronDown, ChevronRight, ChevronUp,
  FolderOpen, KeyRound, Minus, Moon, PackagePlus, Search, Settings,
  ShieldCheck, Sparkles, Square, Sun, UploadCloud, X, Zap
} from 'lucide-react'
import {
  ipcCall, ipcOn,
  type ArchiveEntry, type OpenArchiveResult, type ProgressEvent
} from './ipc'
import { VirtualArchiveList } from './VirtualList'
import { SettingsModal } from './SettingsModal'

type ViewMode = 'home' | 'archive' | 'compress'

const EXPAND_LEVELS = [
  { label: '仅存储 (0x)', value: 0, desc: '不压缩，极速打包' },
  { label: '标准压缩', value: 5, desc: '体积与速度均衡' },
  { label: '极限压缩', value: 9, desc: '最小体积' },
  { label: '膨胀 2x', value: 1002, desc: 'Evihcra 约 200% 体积' },
  { label: '膨胀 3x', value: 1003, desc: 'Evihcra 约 300% 体积' },
  { label: '膨胀 5x', value: 1005, desc: 'Evihcra 约 500% 体积' },
  { label: '膨胀 10x', value: 1010, desc: 'Evihcra 约 1000% 体积' },
  { label: '极限膨胀', value: 1999, desc: '最大膨胀 (~210x)' },
]

export default function App() {
  const [view, setView] = useState<ViewMode>('home')
  const [showSettings, setShowSettings] = useState(false)
  const [theme, setTheme] = useState<'system' | 'light' | 'dark'>('system')

  // Archive Explorer state
  const [arcInfo, setArcInfo] = useState<OpenArchiveResult | null>(null)
  const [arcDir, setArcDir] = useState('')
  const [search, setSearch] = useState('')
  const [entries, setEntries] = useState<ArchiveEntry[]>([])
  const [needPwPath, setNeedPwPath] = useState<string | null>(null)
  const [pwInput, setPwInput] = useState('')
  const [arcErr, setArcErr] = useState('')

  // Extract options popover
  const [toSubfolder, setToSubfolder] = useState(true)
  const [openFolder, setOpenFolder] = useState(true)
  const [deleteAfterExt, setDeleteAfterExt] = useState(false)

  // Compress Workbench state
  const [compInputs, setCompInputs] = useState<string[]>([])
  const [compOutPath, setCompOutPath] = useState('')
  const [compFormat, setCompFormat] = useState<'zip' | '7z' | 'tar'>('zip')
  const [compLevel, setCompLevel] = useState<number>(5)
  const [compPw, setCompPw] = useState('')
  const [compEncryptNames, setCompEncryptNames] = useState(false)
  const [compDeleteAfter, setCompDeleteAfter] = useState(false)
  const [compAdvanced, setCompAdvanced] = useState(false)

  // Progress overlay
  const [progress, setProgress] = useState<ProgressEvent | null>(null)
  const [recentPaths, setRecentPaths] = useState<string[]>(() => {
    try {
      return JSON.parse(localStorage.getItem('unlockzip_recent') || '[]')
    } catch {
      return []
    }
  })

  const applyThemeClass = useCallback((t: 'system' | 'light' | 'dark') => {
    setTheme(t)
    const root = document.documentElement
    if (t === 'dark') root.classList.add('dark')
    else if (t === 'light') root.classList.remove('dark')
    else {
      if (window.matchMedia('(prefers-color-scheme: dark)').matches) root.classList.add('dark')
      else root.classList.remove('dark')
    }
  }, [])

  const openArchive = useCallback(async (path: string, password = '') => {
    setArcErr('')
    setNeedPwPath(null)
    try {
      const res = await ipcCall<OpenArchiveResult & { needPassword?: boolean }>('archive.open', { path, password })
      if (res.needPassword) {
        setNeedPwPath(path)
        setView('archive')
        return
      }
      setArcInfo(res)
      setArcDir('')
      setSearch('')
      setView('archive')
      setRecentPaths((prev) => {
        const next = [path, ...prev.filter((x) => x !== path)].slice(0, 6)
        localStorage.setItem('unlockzip_recent', JSON.stringify(next))
        return next
      })
    } catch (e) {
      setArcErr(e instanceof Error ? e.message : '无法打开压缩包')
    }
  }, [])

  const startCompressFromPaths = useCallback((paths: string[]) => {
    if (!paths.length) return
    setCompInputs(paths)
    const first = paths[0]
    const dot = first.lastIndexOf('.')
    const slash = Math.max(first.lastIndexOf('\\'), first.lastIndexOf('/'))
    const base = dot > slash ? first.slice(0, dot) : first
    setCompOutPath(`${base}.${compFormat}`)
    setView('compress')
  }, [compFormat])

  const handleIncomingPaths = useCallback(async (paths: string[]) => {
    if (!paths?.length) return
    try {
      const info = await ipcCall<{ isArchive: boolean; firstPath: string }>('shell.inspectPaths', { paths })
      if (info.isArchive && info.firstPath) {
        await openArchive(info.firstPath)
      } else {
        startCompressFromPaths(paths)
      }
    } catch {
      startCompressFromPaths(paths)
    }
  }, [openArchive, startCompressFromPaths])

  useEffect(() => {
    ipcCall<{ theme: 'system' | 'light' | 'dark' }>('settings.get')
      .then((s) => applyThemeClass(s.theme))
      .catch(() => {})
    const offDrop = ipcOn<{ paths: string[] }>('app.filesDropped', (p) => {
      if (p?.paths?.length) handleIncomingPaths(p.paths)
    })
    const offProg = ipcOn<ProgressEvent>('task.progress', (ev) => {
      setProgress(ev)
    })
    return () => {
      offDrop()
      offProg()
    }
  }, [applyThemeClass, handleIncomingPaths])

  useEffect(() => {
    if (view !== 'archive' || !arcInfo) return
    ipcCall<{ items: ArchiveEntry[] }>('archive.query', {
      dir: arcDir,
      search,
      offset: 0,
      limit: 50000,
    })
      .then((r) => setEntries(r.items || []))
      .catch(() => {})
  }, [view, arcInfo, arcDir, search])

  const triggerExtract = async (pickDir: boolean) => {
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
    setProgress({ taskId: 'ext', phase: 'extract', percent: 0, currentFile: '准备解压...', done: false })
    await ipcCall('archive.extract', {
      taskId: 'ext',
      outDir,
      toSubfolder,
      deleteAfter: deleteAfterExt,
      openFolder,
      password: pwInput,
    })
  }

  const triggerCompress = async () => {
    if (!compInputs.length || !compOutPath) return
    setProgress({ taskId: 'cmp', phase: 'compress', percent: 0, currentFile: '准备打包...', done: false })
    await ipcCall('compress.start', {
      taskId: 'cmp',
      inputs: compInputs,
      outPath: compOutPath,
      format: compFormat,
      level: compLevel,
      password: compPw,
      encryptNames: compEncryptNames,
      deleteAfter: compDeleteAfter,
    })
  }

  const crumbs = arcDir ? arcDir.split('/').filter(Boolean) : []

  return (
    <div className="flex h-screen w-screen flex-col overflow-hidden bg-slate-50/85 text-slate-900 dark:bg-zinc-900/85 dark:text-zinc-100">
      {/* Unified Borderless Titlebar */}
      <header
        onMouseDown={(e) => {
          if ((e.target as HTMLElement).closest('button,input')) return
          ipcCall('window.drag').catch(() => {})
        }}
        className="flex h-12 shrink-0 items-center justify-between gap-3 border-b border-black/5 px-3 dark:border-white/10"
      >
        <div className="flex min-w-0 flex-1 items-center gap-2.5">
          <div className="flex h-7 w-7 shrink-0 items-center justify-center rounded-full bg-gradient-to-br from-blue-600 to-cyan-400 text-xs font-bold text-white shadow-sm">
            U
          </div>
          {view === 'archive' && arcInfo ? (
            <div className="flex min-w-0 items-center gap-1 text-xs">
              <button
                onClick={() => { setView('home'); setArcInfo(null) }}
                className="rounded-md p-1 hover:bg-black/5 dark:hover:bg-white/10"
                title="返回工作台"
              >
                <ArrowLeft className="h-3.5 w-3.5" />
              </button>
              <button
                onClick={() => setArcDir('')}
                className="truncate max-w-44 rounded-md px-1.5 py-1 font-semibold hover:bg-black/5 dark:hover:bg-white/10"
              >
                {arcInfo.path.split(/[\\/]/).pop()}
              </button>
              {crumbs.map((c, idx) => (
                <span key={idx} className="flex items-center gap-1">
                  <ChevronRight className="h-3 w-3 text-slate-400" />
                  <button
                    onClick={() => setArcDir(crumbs.slice(0, idx + 1).join('/'))}
                    className="truncate max-w-28 rounded-md px-1.5 py-1 hover:bg-black/5 dark:hover:bg-white/10"
                  >
                    {c}
                  </button>
                </span>
              ))}
            </div>
          ) : (
            <span className="text-sm font-semibold tracking-tight">UnlockZip</span>
          )}
        </div>

        {view === 'archive' && arcInfo && (
          <div className="relative hidden w-56 sm:block">
            <Search className="pointer-events-none absolute left-2.5 top-2 h-3.5 w-3.5 text-slate-400" />
            <input
              value={search}
              onChange={(e) => setSearch(e.target.value)}
              placeholder="搜索压缩包内文件..."
              className="w-full rounded-lg border border-black/10 bg-white/70 py-1 pl-8 pr-2.5 text-xs outline-none focus:border-blue-500 dark:border-white/10 dark:bg-zinc-800/70"
            />
          </div>
        )}

        <div className="flex shrink-0 items-center gap-1">
          <button
            onClick={() => applyThemeClass(theme === 'dark' ? 'light' : 'dark')}
            title="切换明暗主题"
            className="flex h-8 w-8 items-center justify-center rounded-lg text-slate-600 hover:bg-black/5 dark:text-zinc-300 dark:hover:bg-white/10"
          >
            {theme === 'dark' ? <Sun className="h-4 w-4" /> : <Moon className="h-4 w-4" />}
          </button>
          <button
            onClick={() => setShowSettings(true)}
            title="设置"
            className="flex h-8 w-8 items-center justify-center rounded-lg text-slate-600 hover:bg-black/5 dark:text-zinc-300 dark:hover:bg-white/10"
          >
            <Settings className="h-4 w-4" />
          </button>
          <button
            onClick={() => ipcCall('window.minimize').catch(() => {})}
            className="flex h-8 w-9 items-center justify-center rounded-lg text-slate-600 hover:bg-black/5 dark:text-zinc-300 dark:hover:bg-white/10"
          >
            <Minus className="h-4 w-4" />
          </button>
          <button
            onClick={() => ipcCall('window.maximize').catch(() => {})}
            className="flex h-8 w-9 items-center justify-center rounded-lg text-slate-600 hover:bg-black/5 dark:text-zinc-300 dark:hover:bg-white/10"
          >
            <Square className="h-3.5 w-3.5" />
          </button>
          <button
            onClick={() => ipcCall('window.close').catch(() => {})}
            className="flex h-8 w-9 items-center justify-center rounded-lg text-slate-600 hover:bg-red-500 hover:text-white dark:text-zinc-300"
          >
            <X className="h-4 w-4" />
          </button>
        </div>
      </header>

      {/* HOME WORKBENCH */}
      {view === 'home' && (
        <main className="flex flex-1 flex-col items-center justify-center gap-6 p-6">
          <div className="flex w-full max-w-2xl flex-col items-center justify-center rounded-3xl border-2 border-dashed border-blue-500/35 bg-white/75 p-10 text-center shadow-sm backdrop-blur-md transition hover:border-blue-500/65 dark:bg-zinc-800/60">
            <div className="mb-4 flex h-16 w-16 items-center justify-center rounded-2xl bg-gradient-to-br from-blue-500/15 to-cyan-500/15 text-blue-600 dark:text-blue-400">
              <UploadCloud className="h-8 w-8" />
            </div>
            <h1 className="text-lg font-semibold">拖入文件立即压缩，或拖入压缩包秒开预览与云解密</h1>
            <p className="mt-1.5 text-xs text-slate-500 dark:text-zinc-400">
              支持 7z / Zip / Rar / Zstd / Tar · 内置 PwFree 云端与离线自动解锁 · Evihcra 膨胀打包
            </p>
            {arcErr && <p className="mt-2 text-xs text-red-500">{arcErr}</p>}
            <div className="mt-6 flex flex-wrap justify-center gap-3">
              <button
                onClick={async () => {
                  const res = await ipcCall<{ path: string | null }>('dialog.openArchive')
                  if (res.path) openArchive(res.path)
                }}
                className="inline-flex items-center gap-2 rounded-xl bg-blue-600 px-4 py-2.5 text-sm font-medium text-white shadow-sm hover:bg-blue-700"
              >
                <FolderOpen className="h-4 w-4" />
                打开压缩包
              </button>
              <button
                onClick={async () => {
                  const res = await ipcCall<{ paths: string[] }>('dialog.openFiles')
                  if (res.paths?.length) startCompressFromPaths(res.paths)
                }}
                className="inline-flex items-center gap-2 rounded-xl border border-black/10 bg-white px-4 py-2.5 text-sm font-medium hover:bg-slate-50 dark:border-white/10 dark:bg-zinc-800 dark:hover:bg-zinc-700"
              >
                <PackagePlus className="h-4 w-4" />
                新建压缩包
              </button>
            </div>
          </div>

          {recentPaths.length > 0 && (
            <div className="w-full max-w-2xl">
              <div className="mb-2 text-xs font-medium text-slate-500 dark:text-zinc-400">最近打开</div>
              <div className="grid grid-cols-1 gap-2 sm:grid-cols-2">
                {recentPaths.map((p) => (
                  <button
                    key={p}
                    onClick={() => openArchive(p)}
                    className="flex items-center gap-2.5 rounded-xl border border-black/5 bg-white/65 px-3 py-2 text-left text-xs transition hover:bg-white dark:border-white/10 dark:bg-zinc-800/50 dark:hover:bg-zinc-800"
                  >
                    <Archive className="h-4 w-4 shrink-0 text-blue-500" />
                    <span className="truncate font-medium">{p.split(/[\\/]/).pop()}</span>
                  </button>
                ))}
              </div>
            </div>
          )}
        </main>
      )}

      {/* ARCHIVE EXPLORER */}
      {view === 'archive' && (
        <main className="flex min-h-0 flex-1 flex-col">
          {needPwPath ? (
            <div className="flex flex-1 flex-col items-center justify-center p-6">
              <div className="w-full max-w-sm rounded-2xl border border-black/10 bg-white/85 p-6 shadow-lg dark:border-white/10 dark:bg-zinc-800/80">
                <div className="flex items-center gap-2 text-sm font-semibold">
                  <KeyRound className="h-4 w-4 text-amber-500" />
                  压缩包已加密，请输入密码
                </div>
                <input
                  type="password"
                  value={pwInput}
                  onChange={(e) => setPwInput(e.target.value)}
                  onKeyDown={(e) => e.key === 'Enter' && openArchive(needPwPath, pwInput)}
                  placeholder="输入解压密码..."
                  className="mt-3 w-full rounded-xl border border-black/10 bg-transparent px-3 py-2 text-sm outline-none focus:border-blue-500 dark:border-white/15"
                />
                <div className="mt-4 flex justify-end gap-2">
                  <button
                    onClick={() => { setNeedPwPath(null); setView('home') }}
                    className="rounded-lg px-3 py-1.5 text-xs hover:bg-black/5 dark:hover:bg-white/10"
                  >
                    取消
                  </button>
                  <button
                    onClick={() => openArchive(needPwPath, pwInput)}
                    className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                  >
                    解锁打开
                  </button>
                </div>
              </div>
            </div>
          ) : arcInfo ? (
            <>
              {/* Action bar */}
              <div className="flex flex-wrap items-center justify-between gap-2 border-b border-black/5 px-4 py-2.5 dark:border-white/10">
                <div className="flex flex-wrap items-center gap-2">
                  <button
                    onClick={() => triggerExtract(false)}
                    className="inline-flex items-center gap-1.5 rounded-xl bg-blue-600 px-3.5 py-1.5 text-xs font-medium text-white shadow-sm hover:bg-blue-700"
                  >
                    <Zap className="h-3.5 w-3.5" />
                    一键解压
                  </button>
                  <button
                    onClick={() => triggerExtract(true)}
                    className="inline-flex items-center gap-1.5 rounded-xl border border-black/10 bg-white/80 px-3 py-1.5 text-xs font-medium hover:bg-white dark:border-white/10 dark:bg-zinc-800 dark:hover:bg-zinc-700"
                  >
                    <FolderOpen className="h-3.5 w-3.5" />
                    解压到指定位置...
                  </button>
                  <button
                    onClick={() => {
                      setProgress({ taskId: 'tst', phase: 'test', percent: 0, currentFile: '校验中...', done: false })
                      ipcCall('archive.test', { taskId: 'tst' })
                    }}
                    className="rounded-xl border border-black/10 bg-white/80 px-3 py-1.5 text-xs font-medium hover:bg-white dark:border-white/10 dark:bg-zinc-800 dark:hover:bg-zinc-700"
                  >
                    测试完整性
                  </button>
                </div>

                <div className="flex flex-wrap items-center gap-3 text-xs text-slate-500 dark:text-zinc-400">
                  <label className="flex cursor-pointer items-center gap-1">
                    <input type="checkbox" checked={toSubfolder} onChange={(e) => setToSubfolder(e.target.checked)} className="accent-blue-600" />
                    同名文件夹
                  </label>
                  <label className="flex cursor-pointer items-center gap-1">
                    <input type="checkbox" checked={openFolder} onChange={(e) => setOpenFolder(e.target.checked)} className="accent-blue-600" />
                    解压后打开目录
                  </label>
                  <label className="flex cursor-pointer items-center gap-1">
                    <input type="checkbox" checked={deleteAfterExt} onChange={(e) => setDeleteAfterExt(e.target.checked)} className="accent-blue-600" />
                    删除原包
                  </label>
                  {arcInfo.pwSource && (
                    <span className="inline-flex items-center gap-1 rounded-full bg-emerald-500/15 px-2.5 py-0.5 text-emerald-600 dark:text-emerald-400">
                      <ShieldCheck className="h-3.5 w-3.5" />
                      PwFree 已解锁 ({arcInfo.pwSource})
                    </span>
                  )}
                </div>
              </div>

              <VirtualArchiveList
                items={entries}
                canGoUp={!search && arcDir !== ''}
                onGoUp={() => {
                  const parts = arcDir.split('/').filter(Boolean)
                  parts.pop()
                  setArcDir(parts.join('/'))
                }}
                onOpenDir={(p) => { setSearch(''); setArcDir(p) }}
              />

              <footer className="flex h-7 shrink-0 items-center justify-between border-t border-black/5 px-4 text-[11px] text-slate-500 dark:border-white/10 dark:text-zinc-400">
                <span>共 {arcInfo.totalEntries} 项 · 格式 {arcInfo.format || 'Archive'}</span>
                <span>当前视图 {entries.length} 项</span>
              </footer>
            </>
          ) : null}
        </main>
      )}

      {/* COMPRESS WORKBENCH */}
      {view === 'compress' && (
        <main className="flex flex-1 flex-col items-center justify-center overflow-y-auto p-6">
          <div className="w-full max-w-xl rounded-2xl border border-black/10 bg-white/85 p-6 shadow-lg backdrop-blur-md dark:border-white/10 dark:bg-zinc-800/80">
            <div className="flex items-center justify-between border-b border-black/5 pb-3 dark:border-white/10">
              <div className="flex items-center gap-2">
                <PackagePlus className="h-5 w-5 text-blue-600" />
                <h2 className="text-base font-semibold">新建压缩包（已选 {compInputs.length} 项）</h2>
              </div>
              <button
                onClick={() => setView('home')}
                className="rounded-lg px-2.5 py-1 text-xs text-slate-500 hover:bg-black/5 dark:hover:bg-white/10"
              >
                返回
              </button>
            </div>

            <div className="mt-4 space-y-4 text-sm">
              <div>
                <label className="mb-1 block text-xs font-medium text-slate-500 dark:text-zinc-400">输出路径</label>
                <input
                  value={compOutPath}
                  onChange={(e) => setCompOutPath(e.target.value)}
                  className="w-full rounded-xl border border-black/10 bg-transparent px-3 py-2 text-xs outline-none focus:border-blue-500 dark:border-white/15"
                />
              </div>

              <div className="grid grid-cols-2 gap-3">
                <div>
                  <label className="mb-1 block text-xs font-medium text-slate-500 dark:text-zinc-400">压缩格式</label>
                  <div className="grid grid-cols-3 gap-1.5">
                    {(['zip', '7z', 'tar'] as const).map((fmt) => (
                      <button
                        key={fmt}
                        onClick={() => {
                          setCompFormat(fmt)
                          setCompOutPath((prev) => prev.replace(/\.(zip|7z|tar)$/i, `.${fmt}`))
                        }}
                        className={`rounded-xl border py-1.5 text-xs font-semibold uppercase ${
                          compFormat === fmt
                            ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                            : 'border-black/10 hover:bg-black/5 dark:border-white/10'
                        }`}
                      >
                        {fmt}
                      </button>
                    ))}
                  </div>
                </div>

                <div>
                  <label className="mb-1 block text-xs font-medium text-slate-500 dark:text-zinc-400">等级 / 膨胀倍率</label>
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
                    className="w-full rounded-xl border border-black/10 bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/15 dark:bg-zinc-900"
                  >
                    {EXPAND_LEVELS.map((lv) => (
                      <option key={lv.value} value={lv.value}>
                        {lv.label} — {lv.desc}
                      </option>
                    ))}
                  </select>
                </div>
              </div>

              <div>
                <label className="mb-1 block text-xs font-medium text-slate-500 dark:text-zinc-400">加密密码（可选）</label>
                <input
                  type="password"
                  value={compPw}
                  onChange={(e) => setCompPw(e.target.value)}
                  placeholder="留空则不加密"
                  className="w-full rounded-xl border border-black/10 bg-transparent px-3 py-2 text-xs outline-none focus:border-blue-500 dark:border-white/15"
                />
              </div>

              <div className="flex items-center justify-between">
                <label className="flex cursor-pointer items-center gap-2 text-xs">
                  <input
                    type="checkbox"
                    checked={compDeleteAfter}
                    onChange={(e) => setCompDeleteAfter(e.target.checked)}
                    className="accent-blue-600"
                  />
                  压缩完成后删除源文件
                </label>
                <button
                  onClick={() => setCompAdvanced(!compAdvanced)}
                  className="inline-flex items-center gap-1 text-xs text-blue-600 hover:underline dark:text-blue-400"
                >
                  高级选项
                  {compAdvanced ? <ChevronUp className="h-3.5 w-3.5" /> : <ChevronDown className="h-3.5 w-3.5" />}
                </button>
              </div>

              {compAdvanced && (
                <div className="rounded-xl border border-black/5 bg-slate-50/80 p-3 text-xs dark:border-white/10 dark:bg-zinc-900/50">
                  <label className="flex cursor-pointer items-center gap-2">
                    <input
                      type="checkbox"
                      checked={compEncryptNames}
                      onChange={(e) => setCompEncryptNames(e.target.checked)}
                      className="accent-blue-600"
                    />
                    加密文件名（仅 7z 格式生效）
                  </label>
                </div>
              )}

              <button
                onClick={triggerCompress}
                className="flex w-full items-center justify-center gap-2 rounded-xl bg-blue-600 py-2.5 text-sm font-semibold text-white shadow-sm hover:bg-blue-700"
              >
                <Sparkles className="h-4 w-4" />
                {compLevel >= 1002 ? '开始生成膨胀压缩包' : '开始压缩'}
              </button>
            </div>
          </div>
        </main>
      )}

      {/* PROGRESS OVERLAY */}
      {progress && (
        <div className="fixed inset-0 z-40 flex items-center justify-center bg-black/30 p-4 backdrop-blur-xs">
          <div className="w-full max-w-md rounded-2xl border border-black/10 bg-white/95 p-5 shadow-2xl dark:border-white/10 dark:bg-zinc-900/95">
            <div className="flex items-center justify-between">
              <span className="text-sm font-semibold">
                {progress.done
                  ? progress.ok
                    ? '任务已完成'
                    : '任务失败'
                  : progress.phase === 'extract'
                    ? '正在极速解压...'
                    : progress.phase === 'test'
                      ? '正在校验完整性...'
                      : '正在处理...'}
              </span>
              <span className="text-xs font-medium text-blue-600 tabular-nums">{progress.percent}%</span>
            </div>
            <div className="mt-3 h-2 w-full overflow-hidden rounded-full bg-slate-200 dark:bg-zinc-800">
              <div
                className={`h-full transition-all duration-150 ${progress.done && !progress.ok ? 'bg-red-500' : 'bg-blue-600'}`}
                style={{ width: `${progress.percent}%` }}
              />
            </div>
            <p className="mt-2 truncate text-xs text-slate-500 dark:text-zinc-400">
              {progress.done ? (progress.ok ? progress.outPath || '全部完成' : progress.error) : progress.currentFile}
            </p>
            {progress.done && (
              <div className="mt-4 flex justify-end gap-2">
                {progress.ok && progress.outPath && (
                  <button
                    onClick={() => ipcCall('shell.openPath', { path: progress.outPath }).catch(() => {})}
                    className="inline-flex items-center gap-1 rounded-lg border border-black/10 px-3 py-1.5 text-xs font-medium hover:bg-black/5 dark:border-white/10 dark:hover:bg-white/10"
                  >
                    <CheckCircle2 className="h-3.5 w-3.5 text-emerald-500" />
                    打开目录
                  </button>
                )}
                <button
                  onClick={() => setProgress(null)}
                  className="rounded-lg bg-blue-600 px-4 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                >
                  关闭
                </button>
              </div>
            )}
          </div>
        </div>
      )}

      {showSettings && (
        <SettingsModal onClose={() => setShowSettings(false)} onThemeApplied={applyThemeClass} />
      )}
    </div>
  )
}
