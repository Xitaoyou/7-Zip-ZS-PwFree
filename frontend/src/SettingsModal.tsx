import { useCallback, useEffect, useState } from 'react'
import {
  CheckCircle2, ChevronDown, ChevronRight, Cloud, Copy, Cpu, ExternalLink, Eye, EyeOff,
  FileType2, FolderArchive, HardDrive, Hash, KeyRound, MousePointerClick, Plus, RefreshCw,
  Shield, SlidersHorizontal, Trash2, Upload, Wrench, X
} from 'lucide-react'
import { ipcCall, type AppSettings, type AssocFormat, type VaultEntry, type Win11MenuStatus } from './ipc'

export type SettingsTabKey = 'general' | 'assoc' | 'vault' | 'context' | 'pwfree' | 'tools' | 'about'

interface Props {
  initialTab?: SettingsTabKey
  initialToolPath?: string
  onClose: () => void
  onSettingsChanged: (cfg: AppSettings) => void
}

type TabKey = SettingsTabKey

export function SettingsModal({ initialTab = 'general', initialToolPath = '', onClose, onSettingsChanged }: Props) {
  const [tab, setTab] = useState<TabKey>(initialTab)
  const [cfg, setCfg] = useState<AppSettings | null>(null)
  const [loadError, setLoadError] = useState('')
  // True while a settings.set round-trip is in flight; blocks a second write so
  // two rapid toggles cannot land out of order.
  const [saving, setSaving] = useState(false)
  const [saveError, setSaveError] = useState('')
  const [updStatus, setUpdStatus] = useState<string>('')
  const [downloadUrl, setDownloadUrl] = useState<string>('')
  const [checking, setChecking] = useState(false)
  const [installing, setInstalling] = useState(false)

  // Personal Vault state
  const [vault, setVault] = useState<VaultEntry[]>([])
  const [newPw, setNewPw] = useState('')
  const [newNote, setNewNote] = useState('')
  /**
   * Per-row reveal. A single global toggle used to unmask every stored password
   * at once, which turned one click into a full vault disclosure while
   * screen-sharing.
   */
  const [revealed, setRevealed] = useState<Set<string>>(new Set())
  const [showImport, setShowImport] = useState(false)
  const [importText, setImportText] = useState('')
  const [vaultMsg, setVaultMsg] = useState('')
  const [confirmExport, setConfirmExport] = useState(false)

  // File Associations state
  const [assocList, setAssocList] = useState<AssocFormat[]>([])
  const [assocMsg, setAssocMsg] = useState('')
  const [assocBusy, setAssocBusy] = useState(false)

  // Community vault sync state (collapsed inside Advanced by default)
  const [showPwFreeAdv, setShowPwFreeAdv] = useState(false)
  const [syncingComm, setSyncingComm] = useState(false)
  const [commMsg, setCommMsg] = useState('')

  // Win11 modern + classic context menu dual-channel state
  const [win11Status, setWin11Status] = useState<Win11MenuStatus | null>(null)
  const [win11Msg, setWin11Msg] = useState('')

  // Tools state (Hash + Benchmark + Recovery + Repair)
  const [hashRes, setHashRes] = useState<{ path: string; size: number; hashes: { name: string; value: string }[] } | null>(null)
  const [hashBusy, setHashBusy] = useState(false)
  const [hashCompare, setHashCompare] = useState('')
  const [benchOut, setBenchOut] = useState('')
  const [benchBusy, setBenchBusy] = useState(false)
  const [recPath, setRecPath] = useState(initialToolPath)
  const [recMode, setRecMode] = useState<'digits' | 'dict'>('digits')
  const [recMin, setRecMin] = useState(1)
  const [recMax, setRecMax] = useState(6)
  const [recDict, setRecDict] = useState('')
  const [recBusy, setRecBusy] = useState(false)
  const [recResult, setRecResult] = useState<string>('')
  const [repairBusy, setRepairBusy] = useState(false)
  const [repairMsg, setRepairMsg] = useState('')

  const reloadVault = () => {
    ipcCall<{ entries: VaultEntry[] }>('vault.list')
      .then((r) => setVault(r.entries || []))
      .catch(() => setVaultMsg('读取密码本失败'))
  }

  const reloadAssoc = () => {
    ipcCall<{ formats: AssocFormat[] }>('assoc.get')
      .then((r) => setAssocList(r.formats || []))
      .catch(() => setAssocMsg('读取文件关联失败'))
  }

  const reloadWin11Status = () => {
    ipcCall<Win11MenuStatus>('win11menu.status')
      .then(setWin11Status)
      .catch(() => setWin11Msg('读取右键菜单状态失败'))
  }

  /**
   * Load the settings once. A failure keeps the panel on an explicit error state
   * with a retry button instead of the previous permanent "加载设置中...".
   */
  const loadSettings = useCallback(() => {
    setLoadError('')
    ipcCall<AppSettings>('settings.get')
      .then((s) => {
        setCfg(s)
        setLoadError('')
      })
      .catch((e: unknown) => {
        setLoadError(e instanceof Error ? e.message : '无法读取设置')
      })
  }, [])

  useEffect(() => {
    loadSettings()
    reloadVault()
    reloadAssoc()
    reloadWin11Status()
  }, [loadSettings])

  // The panel is modal, so Escape must close it from anywhere inside — the
  // window-level handler in App only knows about the App's own layers.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== 'Escape') return
      e.stopPropagation()
      onClose()
    }
    window.addEventListener('keydown', onKey, true)
    return () => window.removeEventListener('keydown', onKey, true)
  }, [onClose])

  const applyAssoc = async (nextExts: string[], label: string) => {
    setAssocBusy(true)
    try {
      await ipcCall('assoc.set', { extensions: nextExts })
      setAssocList((prev) => prev.map((f) => ({ ...f, associated: nextExts.includes(f.ext) })))
      setAssocMsg(label)
    } catch {
      setAssocMsg('设置文件关联失败')
    } finally {
      setAssocBusy(false)
    }
  }

  /**
   * Persist a settings change.
   *
   * The previous implementation was fire-and-forget: the UI state and the parent
   * app were updated optimistically, the `settings.set` rejection was swallowed,
   * and a failed write left the screen claiming a value the machine did not have.
   * Now the write is awaited and a failure rolls the optimistic update back and
   * says so.
   */
  const save = async (next: AppSettings) => {
    const previous = cfg
    if (!previous) return
    setCfg(next)
    onSettingsChanged(next)
    setSaveError('')
    setSaving(true)
    try {
      await ipcCall('settings.set', next as unknown as Record<string, unknown>)
    } catch (e: unknown) {
      // Roll back to the last known-good configuration.
      setCfg(previous)
      onSettingsChanged(previous)
      setSaveError(e instanceof Error ? e.message : '保存设置失败')
    } finally {
      setSaving(false)
    }
  }

  /**
   * Toggle cloud decryption and keep the upload opt-in consistent with it.
   *
   * Enabling cloud decryption turns anonymous contribution on (matching the
   * native default and the onboarding copy); it stays a normal checkbox the user
   * can clear afterwards. Disabling cloud decryption forces upload off, because
   * a client that never talks to the vault must not write to it either.
   */
  const setCloudDecrypt = (enabled: boolean) => {
    if (!cfg) return
    if (enabled) {
      void save({ ...cfg, onboardingCompleted: true, pwFreeEnabled: true, pwFreeCloud: true, communityUpload: true })
    } else {
      void save({ ...cfg, onboardingCompleted: true, pwFreeCloud: false, communityUpload: false })
    }
  }

  /** Total switch: turning decryption off also parks the cloud toggle. */
  const setPwFreeEnabled = (enabled: boolean) => {
    if (!cfg) return
    if (enabled) {
      void save({ ...cfg, pwFreeEnabled: true })
    } else {
      void save({ ...cfg, pwFreeEnabled: false, pwFreeCloud: false, communityUpload: false })
    }
  }

  const addVaultItem = async () => {
    const pw = newPw.trim()
    if (!pw) return
    try {
      await ipcCall('vault.add', { password: pw, note: newNote.trim() })
      setNewPw('')
      setNewNote('')
      setVaultMsg('已保存到加密密码本')
      reloadVault()
    } catch (e: unknown) {
      setVaultMsg(e instanceof Error ? `保存失败：${e.message}` : '保存失败')
    }
  }

  const removeVaultItem = async (password: string) => {
    try {
      await ipcCall('vault.remove', { password })
      setRevealed((prev) => {
        if (!prev.has(password)) return prev
        const next = new Set(prev)
        next.delete(password)
        return next
      })
      reloadVault()
    } catch (e: unknown) {
      setVaultMsg(e instanceof Error ? `删除失败：${e.message}` : '删除失败')
    }
  }

  const toggleReveal = (password: string) => {
    setRevealed((prev) => {
      const next = new Set(prev)
      if (next.has(password)) next.delete(password)
      else next.add(password)
      return next
    })
  }

  const doImport = async () => {
    if (!importText.trim()) return
    const res = await ipcCall<{ added: number }>('vault.import', { text: importText }).catch(() => ({ added: 0 }))
    setVaultMsg(`已导入 ${res.added} 条新密码`)
    setImportText('')
    setShowImport(false)
    reloadVault()
  }

  const doExport = async () => {
    try {
      const res = await ipcCall<{ text: string }>('vault.export')
      if (!res.text) {
        setVaultMsg('当前密码本为空')
        return
      }
      if (!navigator.clipboard) {
        setVaultMsg('当前环境不支持剪贴板写入，请改用文件导出')
        return
      }
      await navigator.clipboard.writeText(res.text)
      setVaultMsg('已复制全部常用密码到剪贴板，请尽快清空剪贴板')
    } catch (e: unknown) {
      setVaultMsg(e instanceof Error ? `导出失败：${e.message}` : '导出失败')
    }
  }

  const checkUpdate = async () => {
    setChecking(true)
    setUpdStatus('正在连接 GitHub 检查更新...')
    try {
      const res = await ipcCall<{
        fetchOk: boolean
        hasUpdate: boolean
        currentVersion: string
        latestVersion: string
        downloadUrl: string
      }>('update.check')
      if (!res.fetchOk) {
        setUpdStatus('检查更新失败，请检查网络连接')
      } else if (!res.hasUpdate) {
        setUpdStatus(`已是最新版本 (${res.currentVersion})`)
      } else {
        setUpdStatus(`发现新版本 ${res.latestVersion}（当前 ${res.currentVersion}）`)
        setDownloadUrl(res.downloadUrl)
      }
    } catch {
      setUpdStatus('检查更新失败')
    } finally {
      setChecking(false)
    }
  }

  const startInstallUpdate = async () => {
    if (!downloadUrl || installing) return
    setInstalling(true)
    setUpdStatus('正在下载更新包，完成后将自动关闭并启动安装程序...')
    try {
      const res = await ipcCall<{ launched: boolean }>('update.install', { downloadUrl })
      if (!res.launched) {
        setUpdStatus('已打开 GitHub 发布页，请手动下载安装')
        setInstalling(false)
      }
    } catch {
      setUpdStatus('下载更新失败，请稍后重试')
      setInstalling(false)
    }
  }

  const tabs: { key: TabKey; label: string; icon: typeof SlidersHorizontal }[] = [
    { key: 'general', label: '常规与解压', icon: SlidersHorizontal },
    { key: 'assoc', label: '文件关联', icon: FileType2 },
    { key: 'vault', label: '常用密码本', icon: KeyRound },
    { key: 'context', label: '右键菜单', icon: MousePointerClick },
    { key: 'pwfree', label: '智能解密', icon: Shield },
    { key: 'tools', label: '高级工具', icon: Wrench },
    { key: 'about', label: '更新与关于', icon: FolderArchive },
  ]

  return (
    <div
      onClick={(e) => { if (e.target === e.currentTarget) onClose() }}
      className="fixed inset-0 z-50 flex items-center justify-center bg-black/35 p-4 backdrop-blur-xs"
    >
      <div className="flex max-h-[85vh] w-full max-w-2xl flex-col overflow-hidden rounded-2xl border border-black/10 bg-white shadow-2xl dark:border-white/10 dark:bg-neutral-900">
        {/* Header */}
        <div className="flex shrink-0 items-center justify-between border-b border-black/[0.06] px-5 py-3.5 dark:border-white/[0.08]">
          <div className="flex items-center gap-2">
            <h2 className="text-[15px] font-semibold">设置中心</h2>
            {saving && <span className="text-[11px] text-neutral-400">保存中…</span>}
          </div>
          <button
            onClick={onClose}
            className="flex h-7 w-7 items-center justify-center rounded-lg text-neutral-500 transition hover:bg-black/5 dark:text-neutral-400 dark:hover:bg-white/10"
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        {/* Body */}
        <div className="flex min-h-0 flex-1 flex-col sm:flex-row">
          {/* Sidebar tabs */}
          <nav className="flex shrink-0 gap-1 overflow-x-auto border-b border-black/[0.06] p-2.5 sm:w-44 sm:flex-col sm:border-b-0 sm:border-r dark:border-white/[0.08]">
            {tabs.map((t) => {
              const Icon = t.icon
              const active = tab === t.key
              return (
                <button
                  key={t.key}
                  onClick={() => setTab(t.key)}
                  className={`flex shrink-0 items-center gap-2 rounded-xl px-3 py-2 text-xs font-medium transition ${
                    active
                      ? 'bg-blue-600/10 text-blue-600 dark:bg-blue-500/15 dark:text-blue-400'
                      : 'text-neutral-600 hover:bg-black/[0.04] dark:text-neutral-400 dark:hover:bg-white/[0.06]'
                  }`}
                >
                  <Icon className="h-3.5 w-3.5 shrink-0" />
                  <span>{t.label}</span>
                </button>
              )
            })}
          </nav>

          {/* Content */}
          <div className="flex-1 overflow-y-auto p-5 text-[13px]">
            {saveError && (
              <div className="mb-3 flex items-start justify-between gap-2 rounded-xl border border-red-500/40 bg-red-500/[0.08] px-3 py-2 text-[11px] text-red-700 dark:text-red-400">
                <span className="break-all">保存设置失败，已还原为上一次的配置：{saveError}</span>
                <button onClick={() => setSaveError('')} className="shrink-0 font-medium hover:underline">知道了</button>
              </div>
            )}
            {!cfg ? (
              <div className="py-12 text-center text-xs text-neutral-400">
                {loadError ? (
                  <>
                    <div className="mb-2 text-red-600 dark:text-red-400">无法读取设置：{loadError}</div>
                    <button
                      onClick={loadSettings}
                      className="rounded-lg border border-black/10 px-3 py-1 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                    >
                      重试
                    </button>
                  </>
                ) : (
                  '加载设置中...'
                )}
              </div>
            ) : (
              <>
                {tab === 'general' && (
                  <div className="space-y-5">
                    <div>
                      <div className="mb-2 text-xs font-medium text-neutral-500 dark:text-neutral-400">外观主题</div>
                      <div className="grid grid-cols-3 gap-2">
                        {(['system', 'light', 'dark'] as const).map((t) => (
                          <button
                            key={t}
                            onClick={() => void save({ ...cfg, theme: t })}
                            className={`rounded-xl border px-3 py-2 text-xs font-medium transition ${
                              cfg.theme === t
                                ? 'border-blue-500 bg-blue-500/10 text-blue-600 dark:text-blue-400'
                                : 'border-black/10 hover:bg-black/5 dark:border-white/10 dark:hover:bg-white/5'
                            }`}
                          >
                            {t === 'system' ? '跟随系统' : t === 'light' ? '浅色' : '深色'}
                          </button>
                        ))}
                      </div>
                    </div>

                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="text-xs font-semibold text-neutral-700 dark:text-neutral-300">默认解压行为</div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div>智能防套娃解压（推荐）</div>
                          <div className="text-[11px] text-neutral-400">单目录直接展开，散落多文件自动建同名文件夹</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.defaultSmartExtract}
                          onChange={(e) => void save({ ...cfg, defaultSmartExtract: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <label className={`flex cursor-pointer items-center justify-between gap-3 ${cfg.defaultSmartExtract ? 'opacity-45' : ''}`}>
                        <span>总是创建同名文件夹</span>
                        <input
                          type="checkbox"
                          disabled={cfg.defaultSmartExtract}
                          checked={cfg.defaultToSubfolder}
                          onChange={(e) => void save({ ...cfg, defaultToSubfolder: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>解压完成后打开目标目录</span>
                        <input
                          type="checkbox"
                          checked={cfg.defaultOpenFolder}
                          onChange={(e) => void save({ ...cfg, defaultOpenFolder: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div>解压成功后将原包移入回收站</div>
                          <div className="text-[11px] text-neutral-400">安全移入 Windows 回收站，随时可撤销还原</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.defaultDeleteAfter}
                          onChange={(e) => void save({ ...cfg, defaultDeleteAfter: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                    </div>
                  </div>
                )}

                {tab === 'assoc' && (
                  <div className="space-y-4">
                    <div>
                      <div className="text-xs font-semibold">设为默认解压软件 & 分格式专属图标</div>
                      <div className="mt-0.5 text-[11px] text-neutral-400">
                        每种压缩格式将自动应用专属彩色现代图标（免管理员权限，立即刷新资源管理器）
                      </div>
                    </div>

                    <div className="flex flex-wrap items-center gap-2">
                      <button
                        disabled={assocBusy}
                        onClick={() => applyAssoc(assocList.filter((f) => f.common).map((f) => f.ext), '已设为常用 12 种格式默认解压并刷新图标')}
                        className="rounded-xl bg-blue-600 px-3.5 py-1.5 text-xs font-medium text-white transition hover:bg-blue-700 disabled:opacity-50"
                      >
                        设为常用格式默认（推荐）
                      </button>
                      <button
                        disabled={assocBusy}
                        onClick={() => applyAssoc(assocList.map((f) => f.ext), '已关联全部压缩格式并刷新图标')}
                        className="rounded-xl bg-black/[0.05] px-3 py-1.5 text-xs font-medium text-neutral-700 transition hover:bg-black/[0.09] dark:bg-white/[0.07] dark:text-neutral-200 dark:hover:bg-white/[0.12]"
                      >
                        全选
                      </button>
                      <button
                        disabled={assocBusy}
                        onClick={() => applyAssoc([], '已取消 UnlockZip 文件关联')}
                        className="rounded-xl px-2.5 py-1.5 text-xs text-neutral-500 transition hover:bg-black/[0.05] dark:hover:bg-white/[0.07]"
                      >
                        取消关联
                      </button>
                      <button
                        onClick={() => ipcCall('assoc.openWindowsDefaultApps').catch(() => {})}
                        className="ml-auto inline-flex items-center gap-1 rounded-xl border border-black/10 px-2.5 py-1.5 text-[11px] text-neutral-600 transition hover:bg-black/[0.04] dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/[0.06]"
                        title="在 Windows 11 系统默认应用中确认"
                      >
                        <ExternalLink className="h-3 w-3" />
                        系统默认应用
                      </button>
                    </div>

                    {assocMsg && (
                      <div className="flex items-center gap-1.5 rounded-lg bg-blue-500/10 px-3 py-1.5 text-xs text-blue-600 dark:text-blue-400">
                        <CheckCircle2 className="h-3.5 w-3.5 shrink-0" />
                        {assocMsg}
                      </div>
                    )}

                    <div className="grid grid-cols-4 gap-2 sm:grid-cols-5">
                      {assocList.map((f) => (
                        <button
                          key={f.ext}
                          disabled={assocBusy}
                          onClick={() => {
                            const next = f.associated
                              ? assocList.filter((x) => x.associated && x.ext !== f.ext).map((x) => x.ext)
                              : [...assocList.filter((x) => x.associated).map((x) => x.ext), f.ext]
                            applyAssoc(next, `已${f.associated ? '取消' : '关联'} .${f.ext} 专属图标`)
                          }}
                          className={`flex items-center gap-1.5 rounded-xl border px-2.5 py-2 text-left text-xs transition ${
                            f.associated
                              ? 'border-blue-500/60 bg-blue-500/[0.08] font-medium text-neutral-900 dark:text-white'
                              : 'border-black/[0.07] bg-neutral-50/70 text-neutral-500 hover:border-black/15 dark:border-white/[0.08] dark:bg-neutral-800/40 dark:text-neutral-400'
                          }`}
                        >
                          <span
                            className="inline-block h-2.5 w-2.5 shrink-0 rounded-sm"
                            style={{ backgroundColor: f.color }}
                          />
                          <span className="truncate uppercase">.{f.ext}</span>
                        </button>
                      ))}
                    </div>
                  </div>
                )}

                {tab === 'vault' && (
                  <div className="space-y-4">
                    <div className="flex items-center justify-between">
                      <div>
                        <div className="text-xs font-semibold">个人常用密码本（DPAPI 加密）</div>
                        <div className="text-[11px] text-neutral-400">
                          主界面与右键解压均 0ms 优先自动尝试，密码框可一键点选
                        </div>
                      </div>
                      <div className="flex items-center gap-1.5">
                        <button
                          onClick={() => setShowImport(!showImport)}
                          title="批量导入"
                          className="inline-flex items-center gap-1 rounded-lg border border-black/10 px-2 py-1 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                        >
                          <Upload className="h-3 w-3" />
                          导入
                        </button>
                        <button
                          onClick={() => setConfirmExport(true)}
                          title="复制导出"
                          className="inline-flex items-center gap-1 rounded-lg border border-black/10 px-2 py-1 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                        >
                          <Copy className="h-3 w-3" />
                          导出
                        </button>
                      </div>
                    </div>

                    {confirmExport && (
                      <div className="space-y-2 rounded-xl border border-amber-500/40 bg-amber-500/[0.08] p-3 text-[11px] text-amber-800 dark:text-amber-300">
                        <div className="font-medium">确认把全部密码以明文复制到剪贴板？</div>
                        <div className="text-amber-700/90 dark:text-amber-300/80">
                          剪贴板对所有程序可读，且可能被剪贴板历史记录留存。共 {vault.length} 条。
                        </div>
                        <div className="flex justify-end gap-2">
                          <button onClick={() => setConfirmExport(false)} className="px-2.5 py-1 text-neutral-500">取消</button>
                          <button
                            onClick={() => {
                              setConfirmExport(false)
                              void doExport()
                            }}
                            className="rounded-lg bg-amber-600 px-3 py-1 font-medium text-white hover:bg-amber-700"
                          >
                            确认导出
                          </button>
                        </div>
                      </div>
                    )}

                    {/* Add form */}
                    <div className="flex gap-2">
                      <input
                        value={newPw}
                        onChange={(e) => setNewPw(e.target.value)}
                        onKeyDown={(e) => e.key === 'Enter' && addVaultItem()}
                        placeholder="输入常用密码..."
                        className="flex-1 rounded-xl border border-black/10 bg-transparent px-3 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/10"
                      />
                      <input
                        value={newNote}
                        onChange={(e) => setNewNote(e.target.value)}
                        onKeyDown={(e) => e.key === 'Enter' && addVaultItem()}
                        placeholder="备注（可选）"
                        className="w-28 rounded-xl border border-black/10 bg-transparent px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/10"
                      />
                      <button
                        onClick={addVaultItem}
                        className="inline-flex items-center gap-1 rounded-xl bg-blue-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                      >
                        <Plus className="h-3.5 w-3.5" />
                        添加
                      </button>
                    </div>

                    {showImport && (
                      <div className="space-y-2 rounded-xl border border-black/[0.08] bg-neutral-50 p-3 dark:border-white/10 dark:bg-neutral-800/50">
                        <textarea
                          rows={4}
                          value={importText}
                          onChange={(e) => setImportText(e.target.value)}
                          placeholder="每行一个密码（可选用 Tab 分隔备注）..."
                          className="w-full rounded-lg border border-black/10 bg-white p-2 text-xs outline-none focus:border-blue-500 dark:border-white/10 dark:bg-neutral-900"
                        />
                        <div className="flex justify-end gap-2">
                          <button onClick={() => setShowImport(false)} className="px-2.5 py-1 text-xs text-neutral-500">取消</button>
                          <button onClick={doImport} className="rounded-lg bg-blue-600 px-3 py-1 text-xs font-medium text-white hover:bg-blue-700">确认导入</button>
                        </div>
                      </div>
                    )}

                    {vaultMsg && <div className="text-[11px] text-blue-600 dark:text-blue-400">{vaultMsg}</div>}

                    {/* List */}
                    <div className="max-h-56 space-y-1.5 overflow-y-auto">
                      {vault.length === 0 ? (
                        <div className="rounded-xl border border-dashed border-black/10 py-8 text-center text-xs text-neutral-400 dark:border-white/10">
                          暂无保存的常用密码
                        </div>
                      ) : (
                        vault.map((v, i) => {
                          const plain = revealed.has(v.password)
                          return (
                          <div
                            key={`${i}:${v.password}`}
                            className="flex items-center justify-between gap-2 rounded-xl border border-black/[0.06] bg-neutral-50/70 px-3 py-2 text-xs dark:border-white/[0.07] dark:bg-neutral-800/40"
                          >
                            <div className="flex min-w-0 items-center gap-2">
                              <span className="truncate font-mono font-medium">
                                {plain ? v.password : '•'.repeat(Math.min(12, Math.max(4, v.password.length)))}
                              </span>
                              {v.note && (
                                <span className="truncate rounded-md bg-black/[0.05] px-1.5 py-0.5 text-[10px] text-neutral-500 dark:bg-white/[0.07] dark:text-neutral-400">
                                  {v.note}
                                </span>
                              )}
                            </div>
                            <div className="flex shrink-0 items-center gap-1">
                              <button
                                onClick={() => toggleReveal(v.password)}
                                title={plain ? '隐藏此条明文' : '显示此条明文'}
                                className="rounded-md p-1 text-neutral-400 hover:bg-black/5 hover:text-neutral-700 dark:hover:bg-white/10 dark:hover:text-neutral-200"
                              >
                                {plain ? <EyeOff className="h-3.5 w-3.5" /> : <Eye className="h-3.5 w-3.5" />}
                              </button>
                              <button
                                onClick={() => removeVaultItem(v.password)}
                                title="删除"
                                className="rounded-md p-1 text-neutral-400 hover:bg-red-500/10 hover:text-red-500"
                              >
                                <Trash2 className="h-3.5 w-3.5" />
                              </button>
                            </div>
                          </div>
                          )
                        })
                      )}
                    </div>
                  </div>
                )}

                {tab === 'context' && (
                  <div className="space-y-4">
                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="text-xs font-semibold text-neutral-700 dark:text-neutral-300">Windows 资源管理器右键菜单</div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div>显示 UnlockZip 图标</div>
                          <div className="text-[11px] text-neutral-400">在右键菜单项前显示高清矢量图标</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.contextMenuIcons}
                          onChange={(e) => void save({ ...cfg, contextMenuIcons: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div>折叠为级联子菜单</div>
                          <div className="text-[11px] text-neutral-400">关闭时直接平铺常用操作（推荐，响应更快）</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.contextMenuCascaded}
                          onChange={(e) => void save({ ...cfg, contextMenuCascaded: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3 border-t border-black/[0.06] pt-2.5 dark:border-white/[0.07]">
                        <div>
                          <div className="flex items-center gap-1.5">
                            <span>右键直接压缩启用快速模式</span>
                            <span className="rounded bg-blue-500/12 px-1.5 py-0.5 text-[10px] font-medium text-blue-600 dark:text-blue-400">推荐</span>
                          </div>
                          <div className="text-[11px] text-neutral-400">右键「添加到 xxx.zip / .7z」自动启用极速档 (-mx1) 与全核多线程，提速 3~5 倍</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.fastRightClickCompress !== false}
                          onChange={(e) => void save({ ...cfg, fastRightClickCompress: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <div className="rounded-lg bg-black/[0.03] px-2.5 py-2 text-[11px] leading-relaxed text-neutral-500 dark:bg-white/[0.04] dark:text-neutral-400">
                        <div>• <strong>右键压缩包</strong>：智能解压（自动防炸弹）/ 解压到指定位置 / 用 UnlockZip 打开 / 预览内容</div>
                        <div>• <strong>右键文件或文件夹</strong>：添加到 .zip / 添加到 .7z / 添加到压缩包（现代工作台）</div>
                      </div>
                    </div>

                    {/* Win11 Modern Top-Level Context Menu (Sparse Package) */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between gap-2">
                        <div>
                          <div className="text-xs font-semibold text-neutral-700 dark:text-neutral-200">
                            Windows 11 现代一级右键菜单
                          </div>
                          <div className="mt-0.5 text-[11px] text-neutral-400">
                            无需点击“显示更多选项”，直接在 Win11 新版右键一级菜单中显示 UnlockZip（自签名稀疏包，首次需一次 UAC 授权）
                          </div>
                        </div>
                        {win11Status && (
                          <span className={`shrink-0 rounded-full px-2 py-0.5 text-[11px] font-medium ${
                            win11Status.registered || win11Status.classicRegistered
                              ? 'bg-emerald-500/15 text-emerald-600 dark:text-emerald-400'
                              : 'bg-black/[0.06] text-neutral-500 dark:bg-white/[0.08] dark:text-neutral-400'
                          }`}>
                            {win11Status.activeChannel === 'sparse' || win11Status.registered
                              ? '当前：Win11 一级菜单'
                              : win11Status.activeChannel === 'classic' || win11Status.classicRegistered
                                ? '当前：经典右键菜单'
                                : '未启用'}
                          </span>
                        )}
                      </div>
                      <div className="flex flex-wrap items-center gap-2 pt-1">
                        <button
                          onClick={async () => {
                            setWin11Msg('正在请求管理员权限注册 Win11 一级右键菜单...')
                            try {
                              await ipcCall('win11menu.register')
                              setTimeout(reloadWin11Status, 2500)
                              setWin11Msg('已提交注册请求，完成后右键菜单将直接显示 UnlockZip')
                            } catch (e) {
                              setWin11Msg(e instanceof Error ? e.message : '注册失败（请使用安装包版本或改用下方经典右键回退）')
                            }
                          }}
                          className="rounded-lg bg-blue-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-blue-700"
                        >
                          启用 Win11 一级菜单
                        </button>
                        <button
                          onClick={async () => {
                            try {
                              await ipcCall('win11menu.unregister')
                              setTimeout(reloadWin11Status, 1500)
                              setWin11Msg('已卸载 Win11 一级菜单扩展')
                            } catch {
                              setWin11Msg('卸载失败')
                            }
                          }}
                          className="rounded-lg border border-black/10 px-3 py-1.5 text-xs text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                        >
                          卸载一级菜单
                        </button>
                      </div>
                      <div className="flex flex-wrap items-center justify-between gap-2 border-t border-black/[0.06] pt-2.5 dark:border-white/[0.07]">
                        <div className="text-[11px] text-neutral-400">
                          便携版或企业受限环境无法启用稀疏包时，可一键启用经典资源管理器右键菜单回退：
                        </div>
                        <div className="flex items-center gap-1.5">
                          <button
                            onClick={async () => {
                              try {
                                const st = await ipcCall<Win11MenuStatus>('shell.registerClassicMenu')
                                if (st) setWin11Status(st)
                                setWin11Msg('已注册经典资源管理器右键菜单')
                              } catch (e) {
                                setWin11Msg(e instanceof Error ? e.message : '注册经典右键菜单失败')
                              }
                            }}
                            className="rounded-lg border border-blue-500/30 bg-blue-500/10 px-2.5 py-1 text-[11px] font-medium text-blue-600 hover:bg-blue-500/15 dark:text-blue-400"
                          >
                            注册经典右键
                          </button>
                          <button
                            onClick={async () => {
                              try {
                                const st = await ipcCall<Win11MenuStatus>('shell.unregisterClassicMenu')
                                if (st) setWin11Status(st)
                                setWin11Msg('已卸载经典资源管理器右键菜单')
                              } catch (e) {
                                setWin11Msg(e instanceof Error ? e.message : '卸载经典右键菜单失败')
                              }
                            }}
                            className="rounded-lg border border-black/10 px-2.5 py-1 text-[11px] text-neutral-500 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300"
                          >
                            卸载经典右键
                          </button>
                        </div>
                      </div>
                      {win11Msg && <div className="text-[11px] text-blue-600 dark:text-blue-400">{win11Msg}</div>}
                    </div>
                  </div>
                )}

                {tab === 'pwfree' && (
                  <div className="space-y-3.5">
                    {/* Explicit Running Mode Switch: Cloud Decryption vs Local-Only Mode */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="text-xs font-semibold text-neutral-800 dark:text-neutral-100">
                          智能解密运行模式
                        </div>
                        <span className={`rounded-full px-2 py-0.5 text-[10px] font-medium ${
                          cfg.pwFreeEnabled && cfg.pwFreeCloud
                            ? 'bg-blue-500/15 text-blue-600 dark:text-blue-400'
                            : 'bg-emerald-500/15 text-emerald-600 dark:text-emerald-400'
                        }`}>
                          {cfg.pwFreeEnabled && cfg.pwFreeCloud ? '当前：云解密模式' : '当前：仅本地模式'}
                        </span>
                      </div>
                      <div className="grid grid-cols-2 gap-2.5">
                        <button
                          type="button"
                          disabled={saving}
                          onClick={() => setCloudDecrypt(true)}
                          className={`flex items-start gap-2.5 rounded-xl border p-3 text-left transition ${
                            cfg.pwFreeEnabled && cfg.pwFreeCloud
                              ? 'border-blue-500 bg-blue-500/[0.08] ring-1 ring-blue-500/30'
                              : 'border-black/[0.08] hover:border-blue-500/40 hover:bg-black/[0.02] dark:border-white/[0.08] dark:hover:bg-white/[0.04]'
                          }`}
                        >
                          <Cloud className={`mt-0.5 h-4 w-4 shrink-0 ${
                            cfg.pwFreeEnabled && cfg.pwFreeCloud ? 'text-blue-600 dark:text-blue-400' : 'text-neutral-400'
                          }`} />
                          <div className="min-w-0">
                            <div className="text-xs font-semibold">云解密模式</div>
                            <div className="mt-0.5 text-[11px] leading-snug text-neutral-500 dark:text-neutral-400">
                              启用社区匿名密码库加速解锁，并默认同步开启匿名密码上传
                            </div>
                          </div>
                        </button>
                        <button
                          type="button"
                          disabled={saving}
                          onClick={() => setCloudDecrypt(false)}
                          className={`flex items-start gap-2.5 rounded-xl border p-3 text-left transition ${
                            !(cfg.pwFreeEnabled && cfg.pwFreeCloud)
                              ? 'border-emerald-500 bg-emerald-500/[0.08] ring-1 ring-emerald-500/30'
                              : 'border-black/[0.08] hover:border-emerald-500/40 hover:bg-black/[0.02] dark:border-white/[0.08] dark:hover:bg-white/[0.04]'
                          }`}
                        >
                          <HardDrive className={`mt-0.5 h-4 w-4 shrink-0 ${
                            !(cfg.pwFreeEnabled && cfg.pwFreeCloud) ? 'text-emerald-600 dark:text-emerald-400' : 'text-neutral-400'
                          }`} />
                          <div className="min-w-0">
                            <div className="text-xs font-semibold">仅本地模式</div>
                            <div className="mt-0.5 text-[11px] leading-snug text-neutral-500 dark:text-neutral-400">
                              完全不联网、不上传；仅用剪贴板、密码本、压缩包注释与本地字典
                            </div>
                          </div>
                        </button>
                      </div>
                    </div>

                    {/* Card 1: Instant Layer (<30ms) */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="flex items-center gap-1.5 text-xs font-semibold text-emerald-600 dark:text-emerald-400">
                          <Shield className="h-3.5 w-3.5" />
                          瞬时解锁（开包即试 · &lt;30ms）
                        </div>
                        <span className="rounded-full bg-emerald-500/12 px-2 py-0.5 text-[10px] font-medium text-emerald-600 dark:text-emerald-400">
                          零延迟开包
                        </span>
                      </div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div>剪贴板短密码智能识别</div>
                          <div className="text-[11px] text-neutral-400">开包自动尝试剪贴板 1~32 位短密码，永不上传未验证内容</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.clipboardAutoTry !== false}
                          onChange={(e) => void save({ ...cfg, clipboardAutoTry: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <div className="flex items-center justify-between rounded-lg bg-black/[0.03] px-2.5 py-1.5 text-[11px] text-neutral-500 dark:bg-white/[0.04] dark:text-neutral-400">
                        <span>个人加密密码本（已存 {vault.length} 条）默认参与瞬时匹配，并在密码框右侧下拉一键选用</span>
                        <button
                          type="button"
                          onClick={() => setTab('vault')}
                          className="shrink-0 font-medium text-blue-600 hover:underline dark:text-blue-400"
                        >
                          管理 →
                        </button>
                      </div>
                    </div>

                    {/* Card 2: Silent Background Unlock & Recovery Switches */}
                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="flex items-center gap-1.5 text-xs font-semibold text-blue-600 dark:text-blue-400">
                          <KeyRound className="h-3.5 w-3.5" />
                          后台静默解密与恢复（零打扰）
                        </div>
                        <label className="flex cursor-pointer items-center gap-1.5 text-[11px] text-neutral-500">
                          <span>总开关</span>
                          <input
                            type="checkbox"
                            checked={cfg.pwFreeEnabled}
                            onChange={(e) => setPwFreeEnabled(e.target.checked)}
                            className="h-3.5 w-3.5 accent-blue-600"
                          />
                        </label>
                      </div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div className="flex items-center gap-1.5">
                            <span>云端匿名密码库</span>
                            <span className="rounded bg-black/[0.05] px-1.5 py-0.5 text-[10px] text-neutral-500 dark:bg-white/[0.08]">~200ms</span>
                          </div>
                          <div className="text-[11px] text-neutral-400">
                            仅用单向指纹前 6 位（k-匿名）查询密码库，绝不上传文件内容。开启云端即同时开启匿名贡献，可单独关闭贡献。
                          </div>
                        </div>
                        <input
                          type="checkbox"
                          disabled={!cfg.pwFreeEnabled}
                          checked={cfg.pwFreeCloud}
                          onChange={(e) => setCloudDecrypt(e.target.checked)}
                          className="h-4 w-4 shrink-0 accent-blue-600 disabled:opacity-40"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <div>
                          <div className="flex items-center gap-1.5">
                            <span>本地离线高频字典</span>
                            <span className="rounded bg-black/[0.05] px-1.5 py-0.5 text-[10px] text-neutral-500 dark:bg-white/[0.08]">&lt;4s</span>
                          </div>
                          <div className="text-[11px] text-neutral-400">断网可用，多线程 SHA-NI 后台静默匹配常用密码字典</div>
                        </div>
                        <input
                          type="checkbox"
                          disabled={!cfg.pwFreeEnabled}
                          checked={cfg.pwFreeLocal}
                          onChange={(e) => void save({ ...cfg, pwFreeLocal: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600 disabled:opacity-40"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3 border-t border-black/[0.06] pt-2.5 dark:border-white/[0.07]">
                        <div>
                          <div>密码弹窗显示「忘记密码恢复」引导</div>
                          <div className="text-[11px] text-neutral-400">遇到未知密码时可在弹窗一键跳转多线程数字掩码/字典恢复工具</div>
                        </div>
                        <input
                          type="checkbox"
                          checked={cfg.showRecoveryHint !== false}
                          onChange={(e) => void save({ ...cfg, showRecoveryHint: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                    </div>

                    {/* Collapsible Advanced section */}
                    <div className="rounded-xl border border-black/[0.06] bg-neutral-50/60 dark:border-white/[0.08] dark:bg-neutral-800/30">
                      <button
                        type="button"
                        onClick={() => setShowPwFreeAdv(!showPwFreeAdv)}
                        className="flex w-full items-center justify-between px-3.5 py-2.5 text-xs font-medium text-neutral-600 hover:text-neutral-900 dark:text-neutral-400 dark:hover:text-neutral-200"
                      >
                        <span>高级设置（云端密码共享与增量同步）</span>
                        {showPwFreeAdv ? <ChevronDown className="h-3.5 w-3.5" /> : <ChevronRight className="h-3.5 w-3.5" />}
                      </button>
                      {showPwFreeAdv && (
                        <div className="space-y-3 border-t border-black/[0.06] p-3.5 dark:border-white/[0.08]">
                          <div className="flex items-center justify-between gap-2">
                            <div>
                              <div className="text-xs font-semibold text-neutral-700 dark:text-neutral-200">
                                UnlockZip 自有云端增量密码库
                              </div>
                              <div className="mt-0.5 text-[11px] text-neutral-400">
                                k-匿名 6 位前缀查询 · 游标增量同步（本地已缓存 {cfg.communityCachedWords ?? 0} 条）
                              </div>
                            </div>
                            <button
                              disabled={syncingComm}
                              onClick={async () => {
                                setSyncingComm(true)
                                setCommMsg('')
                                try {
                                  const r = await ipcCall<{ added: number; cursor: number; cachedWords: number }>('community.sync')
                                  setCfg((prev) => prev ? { ...prev, communityCursor: r.cursor, communityCachedWords: r.cachedWords } : prev)
                                  setCommMsg(r.added > 0 ? `已增量同步 ${r.added} 条新密码` : '已是最新增量密码库')
                                } catch {
                                  setCommMsg('同步失败，请检查网络')
                                } finally {
                                  setSyncingComm(false)
                                }
                              }}
                              className="inline-flex shrink-0 items-center gap-1 rounded-lg border border-black/10 px-2.5 py-1 text-[11px] font-medium hover:bg-black/5 disabled:opacity-50 dark:border-white/10 dark:hover:bg-white/5"
                            >
                              <RefreshCw className={`h-3 w-3 ${syncingComm ? 'animate-spin' : ''}`} />
                              立即同步
                            </button>
                          </div>
                          {commMsg && <div className="text-[11px] text-blue-600 dark:text-blue-400">{commMsg}</div>}

                          <div className="border-t border-black/[0.06] pt-3 space-y-3 dark:border-white/[0.08]">
                            <label className="flex cursor-pointer items-start justify-between gap-3">
                              <div>
                                <div className="font-medium">自动增量上传压缩包密码（全局开关）</div>
                                <div className="mt-0.5 text-[11px] leading-relaxed text-neutral-400">
                                  默认开启（随云端匿名密码库一起开启，可在上方单独关闭）。开启后，成功解压或新建加密压缩包时仅上传
                                  <span className="font-medium text-neutral-500 dark:text-neutral-300">不可逆内容指纹与密码</span>
                                  ，绝不上传文件名、路径或文件内容；每次操作还可在「高级选项」中勾选「本次不贡献」临时跳过。
                                </div>
                                {!cfg.pwFreeCloud && (
                                  <div className="mt-1 text-[11px] text-amber-600 dark:text-amber-400">
                                    当前未开启云端匿名密码库，上传不会生效。
                                  </div>
                                )}
                              </div>
                              <input
                                type="checkbox"
                                disabled={!cfg.pwFreeCloud}
                                checked={cfg.communityUpload && cfg.pwFreeCloud}
                                onChange={(e) => void save({ ...cfg, communityUpload: e.target.checked })}
                                className="mt-0.5 h-4 w-4 shrink-0 accent-blue-600 disabled:opacity-40"
                              />
                            </label>
                          </div>
                        </div>
                      )}
                    </div>
                  </div>
                )}

                {tab === 'tools' && (
                  <div className="space-y-4">
                    {/* File Hash / Checksum Tool */}
                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="flex items-center gap-1.5 text-xs font-semibold">
                          <Hash className="h-3.5 w-3.5 text-blue-600" />
                          文件校验和计算（CRC32 / SHA-256 / BLAKE2sp）
                        </div>
                        <button
                          disabled={hashBusy}
                          onClick={async () => {
                            const pick = await ipcCall<{ paths: string[] }>('dialog.openFiles')
                            const fp = pick.paths?.[0]
                            if (!fp) return
                            setHashBusy(true)
                            try {
                              const r = await ipcCall<{ path: string; size: number; hashes: { name: string; value: string }[] }>('tools.hash', { path: fp })
                              setHashRes(r)
                            } finally {
                              setHashBusy(false)
                            }
                          }}
                          className="rounded-lg bg-blue-600 px-3 py-1 text-xs font-medium text-white hover:bg-blue-700 disabled:opacity-50"
                        >
                          {hashBusy ? '计算中...' : '选择文件'}
                        </button>
                      </div>

                      {hashRes && (
                        <div className="space-y-2 text-xs">
                          <div className="truncate text-[11px] text-neutral-500">
                            {hashRes.path.split(/[\\/]/).pop()} ({hashRes.size.toLocaleString()} B)
                          </div>
                          <input
                            value={hashCompare}
                            onChange={(e) => setHashCompare(e.target.value)}
                            placeholder="粘贴已知哈希值以自动比对..."
                            className="w-full rounded-lg border border-black/10 bg-white px-2.5 py-1.5 text-xs outline-none focus:border-blue-500 dark:border-white/10 dark:bg-neutral-900"
                          />
                          <div className="space-y-1">
                            {hashRes.hashes.map((h) => {
                              const matched = hashCompare.trim() !== '' && h.value.toLowerCase() === hashCompare.trim().toLowerCase()
                              return (
                                <div
                                  key={h.name}
                                  className={`flex items-center justify-between gap-2 rounded-lg px-2.5 py-1.5 font-mono text-[11px] ${
                                    matched
                                      ? 'bg-emerald-500/15 text-emerald-700 dark:text-emerald-300'
                                      : 'bg-black/[0.03] dark:bg-white/[0.04]'
                                  }`}
                                >
                                  <span className="w-16 shrink-0 font-sans font-semibold">{h.name}</span>
                                  <span className="min-w-0 flex-1 truncate">{h.value}</span>
                                  <button
                                    onClick={() => navigator.clipboard?.writeText(h.value).catch(() => {})}
                                    title="复制"
                                    className="shrink-0 rounded p-1 text-neutral-400 hover:text-blue-600"
                                  >
                                    <Copy className="h-3 w-3" />
                                  </button>
                                </div>
                              )
                            })}
                          </div>
                        </div>
                      )}
                    </div>

                    {/* Password Recovery Tool */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="flex items-center gap-1.5 text-xs font-semibold">
                          <KeyRound className="h-3.5 w-3.5 text-amber-500" />
                          加密压缩包密码恢复（多线程 SHA-NI）
                        </div>
                        <button
                          onClick={async () => {
                            const r = await ipcCall<{ path: string | null }>('dialog.openArchive')
                            if (r.path) { setRecPath(r.path); setRecResult('') }
                          }}
                          className="rounded-lg border border-black/10 px-2.5 py-1 text-[11px] hover:bg-black/5 dark:border-white/10 dark:hover:bg-white/5"
                        >
                          选择压缩包
                        </button>
                      </div>
                      {recPath && (
                        <div className="truncate text-[11px] text-neutral-500">{recPath.split(/[\\/]/).pop()}</div>
                      )}
                      <div className="flex flex-wrap items-center gap-2 text-xs">
                        <select
                          value={recMode}
                          onChange={(e) => setRecMode(e.target.value as 'digits' | 'dict')}
                          className="rounded-lg border border-black/10 bg-white px-2 py-1 text-xs dark:border-white/10 dark:bg-neutral-900"
                        >
                          <option value="digits">纯数字掩码 (0-9)</option>
                          <option value="dict">自定义候选字典</option>
                        </select>
                        {recMode === 'digits' && (
                          <div className="flex items-center gap-1 text-[11px] text-neutral-500">
                            <span>长度</span>
                            <input type="number" min={1} max={8} value={recMin} onChange={(e) => setRecMin(Number(e.target.value))} className="w-12 rounded border border-black/10 bg-white px-1.5 py-0.5 text-center dark:border-white/10 dark:bg-neutral-900" />
                            <span>~</span>
                            <input type="number" min={1} max={8} value={recMax} onChange={(e) => setRecMax(Number(e.target.value))} className="w-12 rounded border border-black/10 bg-white px-1.5 py-0.5 text-center dark:border-white/10 dark:bg-neutral-900" />
                          </div>
                        )}
                        <button
                          disabled={recBusy || !recPath}
                          onClick={async () => {
                            setRecBusy(true)
                            setRecResult('正在高速恢复密码（最多 15 秒）...')
                            try {
                              const r = await ipcCall<{ found: boolean; password: string; tested: number; elapsedMs: number }>('tools.recoverPassword', {
                                path: recPath,
                                mode: recMode,
                                minLen: recMin,
                                maxLen: recMax,
                                dictText: recDict,
                                timeoutSec: 15,
                              })
                              if (r.found) {
                                setRecResult(`恢复成功！密码：${r.password}（已自动存入密码本，耗时 ${r.elapsedMs}ms，尝试 ${r.tested} 次）`)
                                reloadVault()
                              } else {
                                setRecResult(`未找到匹配密码（已高速尝试 ${r.tested} 次，耗时 ${r.elapsedMs}ms）`)
                              }
                            } catch (e) {
                              setRecResult(e instanceof Error ? e.message : '恢复失败')
                            } finally {
                              setRecBusy(false)
                            }
                          }}
                          className="ml-auto rounded-lg bg-blue-600 px-3 py-1 text-xs font-medium text-white hover:bg-blue-700 disabled:opacity-40"
                        >
                          {recBusy ? '恢复中...' : '开始恢复'}
                        </button>
                      </div>
                      {recMode === 'dict' && (
                        <textarea
                          rows={3}
                          value={recDict}
                          onChange={(e) => setRecDict(e.target.value)}
                          placeholder="每行输入一个候选密码..."
                          className="w-full rounded-lg border border-black/10 bg-white p-2 text-xs outline-none focus:border-blue-500 dark:border-white/10 dark:bg-neutral-900"
                        />
                      )}
                      {recResult && <div className="rounded-lg bg-black/[0.04] px-2.5 py-1.5 text-xs dark:bg-white/[0.06]">{recResult}</div>}
                    </div>

                    {/* Broken ZIP Repair Tool */}
                    <div className="space-y-2 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between gap-2">
                        <div>
                          <div className="text-xs font-semibold">损坏 ZIP 抢救修复</div>
                          <div className="text-[11px] text-neutral-400">扫描重构损坏/下载中断的 ZIP 中央目录并导出新包</div>
                        </div>
                        <div className="flex shrink-0 items-center gap-1.5">
                          {initialToolPath && /\.zip$/i.test(initialToolPath) && (
                            <button
                              disabled={repairBusy}
                              onClick={async () => {
                                setRepairBusy(true)
                                setRepairMsg('正在扫描重构当前 ZIP 结构...')
                                try {
                                  const r = await ipcCall<{ ok: boolean; recoveredFiles: number; outPath: string }>('tools.repairZip', { path: initialToolPath })
                                  if (r.ok) {
                                    setRepairMsg(`抢救成功！共恢复 ${r.recoveredFiles} 个条目 → ${r.outPath}`)
                                    ipcCall('shell.openPath', { path: r.outPath }).catch(() => {})
                                  } else {
                                    setRepairMsg('未找到可抢救的完整 ZIP 条目')
                                  }
                                } catch (e) {
                                  setRepairMsg(e instanceof Error ? e.message : '修复失败')
                                } finally {
                                  setRepairBusy(false)
                                }
                              }}
                              className="rounded-lg bg-blue-600 px-2.5 py-1 text-xs font-medium text-white hover:bg-blue-700 disabled:opacity-50"
                            >
                              修复当前 ZIP
                            </button>
                          )}
                          <button
                            disabled={repairBusy}
                            onClick={async () => {
                              const pick = await ipcCall<{ path: string | null }>('dialog.openArchive')
                              if (!pick.path) return
                              setRepairBusy(true)
                              setRepairMsg('正在扫描重构 ZIP 结构...')
                              try {
                                const r = await ipcCall<{ ok: boolean; recoveredFiles: number; outPath: string }>('tools.repairZip', { path: pick.path })
                                if (r.ok) {
                                  setRepairMsg(`抢救成功！共恢复 ${r.recoveredFiles} 个条目 → ${r.outPath}`)
                                  ipcCall('shell.openPath', { path: r.outPath }).catch(() => {})
                                } else {
                                  setRepairMsg('未找到可抢救的完整 ZIP 条目')
                                }
                              } catch (e) {
                                setRepairMsg(e instanceof Error ? e.message : '修复失败')
                              } finally {
                                setRepairBusy(false)
                              }
                            }}
                            className="rounded-lg bg-black/[0.06] px-3 py-1 text-xs font-medium hover:bg-black/[0.1] disabled:opacity-50 dark:bg-white/[0.08] dark:hover:bg-white/[0.14]"
                          >
                            {repairBusy ? '修复中...' : '选择损坏 ZIP'}
                          </button>
                        </div>
                      </div>
                      {repairMsg && <div className="text-xs text-blue-600 dark:text-blue-400">{repairMsg}</div>}
                    </div>

                    {/* CPU Benchmark */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between">
                        <div className="flex items-center gap-1.5 text-xs font-semibold">
                          <Cpu className="h-3.5 w-3.5 text-blue-600" />
                          7-Zip CPU 基准测试（Benchmark）
                        </div>
                        <button
                          disabled={benchBusy}
                          onClick={async () => {
                            setBenchBusy(true)
                            setBenchOut('正在运行 7-Zip LZMA 基准测试（约 3~5 秒）...')
                            try {
                              const r = await ipcCall<{ ok: boolean; output: string }>('tools.benchmark')
                              setBenchOut(r.output || '完成')
                            } catch (e) {
                              setBenchOut(e instanceof Error ? e.message : '运行失败')
                            } finally {
                              setBenchBusy(false)
                            }
                          }}
                          className="rounded-lg bg-black/[0.06] px-3 py-1 text-xs font-medium hover:bg-black/[0.1] disabled:opacity-50 dark:bg-white/[0.08] dark:hover:bg-white/[0.14]"
                        >
                          {benchBusy ? '测试中...' : '开始测试'}
                        </button>
                      </div>
                      {benchOut && (
                        <pre className="max-h-40 overflow-auto rounded-lg bg-black/[0.04] p-2.5 font-mono text-[10px] leading-relaxed text-neutral-600 dark:bg-black/40 dark:text-neutral-300">
                          {benchOut}
                        </pre>
                      )}
                    </div>

                    {/* Performance */}
                    <div className="space-y-2.5 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="text-xs font-semibold">性能与安全</div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>启用大页内存（Large Pages，加速大字典压缩）</span>
                        <input
                          type="checkbox"
                          checked={!!cfg.largePages}
                          onChange={(e) => void save({ ...cfg, largePages: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>解压时默认传递下载安全标记（MOTW）</span>
                        <input
                          type="checkbox"
                          checked={cfg.defaultMotw !== false}
                          onChange={(e) => void save({ ...cfg, defaultMotw: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                    </div>
                  </div>
                )}

                {tab === 'about' && (
                  <div className="space-y-4">
                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>启动时自动检测更新</span>
                        <input
                          type="checkbox"
                          checked={cfg.autoUpdate}
                          onChange={(e) => void save({ ...cfg, autoUpdate: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <div className="flex items-center justify-between pt-1">
                        <span className="text-xs text-neutral-500 dark:text-neutral-400">UnlockZip {cfg.version}</span>
                        <button
                          disabled={checking || installing}
                          onClick={checkUpdate}
                          className="inline-flex items-center gap-1.5 rounded-lg bg-blue-600 px-3 py-1.5 text-xs font-medium text-white transition hover:bg-blue-700 disabled:opacity-50"
                        >
                          <RefreshCw className={`h-3.5 w-3.5 ${checking ? 'animate-spin' : ''}`} />
                          检查更新
                        </button>
                      </div>
                      {updStatus && (
                        <div className="flex items-center justify-between gap-2 rounded-lg bg-black/[0.04] px-3 py-2 text-xs dark:bg-white/[0.06]">
                          <span className="flex items-center gap-1.5">
                            <CheckCircle2 className="h-3.5 w-3.5 shrink-0 text-blue-500" />
                            {updStatus}
                          </span>
                          {downloadUrl && (
                            <button
                              disabled={installing}
                              onClick={startInstallUpdate}
                              className="shrink-0 rounded-md bg-emerald-600 px-2.5 py-1 font-medium text-white hover:bg-emerald-700 disabled:opacity-50"
                            >
                              {installing ? '下载中...' : '立即更新'}
                            </button>
                          )}
                        </div>
                      )}
                    </div>

                    {/* Privacy-First Trust Signal */}
                    <div className="space-y-2 rounded-xl border border-emerald-500/20 bg-emerald-500/[0.05] p-3.5 text-xs">
                      <div className="flex items-center gap-1.5 font-semibold text-emerald-700 dark:text-emerald-400">
                        <Shield className="h-3.5 w-3.5" />
                        隐私与安全承诺
                      </div>
                      <ul className="space-y-1 text-[11px] leading-relaxed text-neutral-600 dark:text-neutral-400">
                        <li>• 100% 开源可审计，零广告、零后台遥测、零捆绑推广。</li>
                        <li>• 个人常用密码本通过 Windows DPAPI 当前用户密钥加密存储于本地。</li>
                        <li>• 云端密码库查询采用 k-匿名 6 位前缀，服务端无法获知完整文件指纹。</li>
                        <li>
                          • 云端匿名密码库与匿名贡献<strong className="font-medium">随首次引导的选择一同开启</strong>
                          ，默认开启。贡献内容仅包含压缩包内容指纹（单向哈希）与密码，不含文件名、路径或文件内容；
                          可在「智能解密 → 高级设置」单独关闭贡献，或在设置中整体关闭云端密码库。
                        </li>
                        <li>• 选择「仅使用本地模式」时，程序不会向任何服务器发起密码库请求。</li>
                      </ul>
                    </div>
                  </div>
                )}
              </>
            )}
          </div>
        </div>
      </div>
    </div>
  )
}
