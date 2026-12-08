import { useEffect, useState } from 'react'
import {
  CheckCircle2, Copy, ExternalLink, Eye, EyeOff, FileType2, FolderArchive, KeyRound,
  MousePointerClick, Plus, RefreshCw, Shield, SlidersHorizontal, Trash2, Upload, X
} from 'lucide-react'
import { ipcCall, type AppSettings, type AssocFormat, type VaultEntry } from './ipc'

interface Props {
  onClose: () => void
  onSettingsChanged: (cfg: AppSettings) => void
}

type TabKey = 'general' | 'assoc' | 'vault' | 'context' | 'pwfree' | 'about'

export function SettingsModal({ onClose, onSettingsChanged }: Props) {
  const [tab, setTab] = useState<TabKey>('general')
  const [cfg, setCfg] = useState<AppSettings | null>(null)
  const [updStatus, setUpdStatus] = useState<string>('')
  const [downloadUrl, setDownloadUrl] = useState<string>('')
  const [checking, setChecking] = useState(false)
  const [installing, setInstalling] = useState(false)

  // Personal Vault state
  const [vault, setVault] = useState<VaultEntry[]>([])
  const [newPw, setNewPw] = useState('')
  const [newNote, setNewNote] = useState('')
  const [showPlain, setShowPlain] = useState(false)
  const [showImport, setShowImport] = useState(false)
  const [importText, setImportText] = useState('')
  const [vaultMsg, setVaultMsg] = useState('')

  // File Associations state
  const [assocList, setAssocList] = useState<AssocFormat[]>([])
  const [assocMsg, setAssocMsg] = useState('')
  const [assocBusy, setAssocBusy] = useState(false)

  // Community vault sync state
  const [syncingComm, setSyncingComm] = useState(false)
  const [commMsg, setCommMsg] = useState('')

  const reloadVault = () => {
    ipcCall<{ entries: VaultEntry[] }>('vault.list')
      .then((r) => setVault(r.entries || []))
      .catch(() => {})
  }

  const reloadAssoc = () => {
    ipcCall<{ formats: AssocFormat[] }>('assoc.get')
      .then((r) => setAssocList(r.formats || []))
      .catch(() => {})
  }

  useEffect(() => {
    ipcCall<AppSettings>('settings.get').then(setCfg).catch(() => {})
    reloadVault()
    reloadAssoc()
  }, [])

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

  const save = (next: AppSettings) => {
    setCfg(next)
    onSettingsChanged(next)
    ipcCall('settings.set', next as unknown as Record<string, unknown>).catch(() => {})
  }

  const addVaultItem = async () => {
    const pw = newPw.trim()
    if (!pw) return
    await ipcCall('vault.add', { password: pw, note: newNote.trim() }).catch(() => {})
    setNewPw('')
    setNewNote('')
    setVaultMsg('已保存到加密密码本')
    reloadVault()
  }

  const removeVaultItem = async (password: string) => {
    await ipcCall('vault.remove', { password }).catch(() => {})
    reloadVault()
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
    const res = await ipcCall<{ text: string }>('vault.export').catch(() => ({ text: '' }))
    if (res.text) {
      await navigator.clipboard?.writeText(res.text).catch(() => {})
      setVaultMsg('已复制全部常用密码到剪贴板')
    } else {
      setVaultMsg('当前密码本为空')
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
          <h2 className="text-[15px] font-semibold">设置中心</h2>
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
            {!cfg ? (
              <div className="py-12 text-center text-xs text-neutral-400">加载设置中...</div>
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
                            onClick={() => save({ ...cfg, theme: t })}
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
                          onChange={(e) => save({ ...cfg, defaultSmartExtract: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                      <label className={`flex cursor-pointer items-center justify-between gap-3 ${cfg.defaultSmartExtract ? 'opacity-45' : ''}`}>
                        <span>总是创建同名文件夹</span>
                        <input
                          type="checkbox"
                          disabled={cfg.defaultSmartExtract}
                          checked={cfg.defaultToSubfolder}
                          onChange={(e) => save({ ...cfg, defaultToSubfolder: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>解压完成后打开目标目录</span>
                        <input
                          type="checkbox"
                          checked={cfg.defaultOpenFolder}
                          onChange={(e) => save({ ...cfg, defaultOpenFolder: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>解压成功后删除原压缩包</span>
                        <input
                          type="checkbox"
                          checked={cfg.defaultDeleteAfter}
                          onChange={(e) => save({ ...cfg, defaultDeleteAfter: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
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
                          onClick={() => setShowPlain(!showPlain)}
                          title={showPlain ? '隐藏明文' : '显示明文'}
                          className="rounded-lg border border-black/10 p-1.5 text-neutral-500 hover:bg-black/5 dark:border-white/10 dark:hover:bg-white/5"
                        >
                          {showPlain ? <EyeOff className="h-3.5 w-3.5" /> : <Eye className="h-3.5 w-3.5" />}
                        </button>
                        <button
                          onClick={() => setShowImport(!showImport)}
                          title="批量导入"
                          className="inline-flex items-center gap-1 rounded-lg border border-black/10 px-2 py-1 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                        >
                          <Upload className="h-3 w-3" />
                          导入
                        </button>
                        <button
                          onClick={doExport}
                          title="复制导出"
                          className="inline-flex items-center gap-1 rounded-lg border border-black/10 px-2 py-1 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/5"
                        >
                          <Copy className="h-3 w-3" />
                          导出
                        </button>
                      </div>
                    </div>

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
                        vault.map((v) => (
                          <div
                            key={v.password}
                            className="flex items-center justify-between gap-2 rounded-xl border border-black/[0.06] bg-neutral-50/70 px-3 py-2 text-xs dark:border-white/[0.07] dark:bg-neutral-800/40"
                          >
                            <div className="flex min-w-0 items-center gap-2">
                              <span className="truncate font-mono font-medium">
                                {showPlain ? v.password : '•'.repeat(Math.min(12, Math.max(4, v.password.length)))}
                              </span>
                              {v.note && (
                                <span className="truncate rounded-md bg-black/[0.05] px-1.5 py-0.5 text-[10px] text-neutral-500 dark:bg-white/[0.07] dark:text-neutral-400">
                                  {v.note}
                                </span>
                              )}
                            </div>
                            <button
                              onClick={() => removeVaultItem(v.password)}
                              title="删除"
                              className="shrink-0 rounded-md p-1 text-neutral-400 hover:bg-red-500/10 hover:text-red-500"
                            >
                              <Trash2 className="h-3.5 w-3.5" />
                            </button>
                          </div>
                        ))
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
                          onChange={(e) => save({ ...cfg, contextMenuIcons: e.target.checked })}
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
                          onChange={(e) => save({ ...cfg, contextMenuCascaded: e.target.checked })}
                          className="h-4 w-4 shrink-0 accent-blue-600"
                        />
                      </label>
                    </div>
                  </div>
                )}

                {tab === 'pwfree' && (
                  <div className="space-y-4">
                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center gap-2 text-xs font-semibold text-blue-600 dark:text-blue-400">
                        <Shield className="h-4 w-4" />
                        PwFree 智能解密引擎
                      </div>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>自动尝试解锁加密压缩包</span>
                        <input
                          type="checkbox"
                          checked={cfg.pwFreeEnabled}
                          onChange={(e) => save({ ...cfg, pwFreeEnabled: e.target.checked })}
                          className="h-4 w-4 accent-blue-600"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>查询云端密码库</span>
                        <input
                          type="checkbox"
                          disabled={!cfg.pwFreeEnabled}
                          checked={cfg.pwFreeCloud}
                          onChange={(e) => save({ ...cfg, pwFreeCloud: e.target.checked })}
                          className="h-4 w-4 accent-blue-600 disabled:opacity-40"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>启用本地离线字典</span>
                        <input
                          type="checkbox"
                          disabled={!cfg.pwFreeEnabled}
                          checked={cfg.pwFreeLocal}
                          onChange={(e) => save({ ...cfg, pwFreeLocal: e.target.checked })}
                          className="h-4 w-4 accent-blue-600 disabled:opacity-40"
                        />
                      </label>
                      <label className="flex cursor-pointer items-center justify-between gap-3">
                        <span>显示密码匹配来源</span>
                        <input
                          type="checkbox"
                          disabled={!cfg.pwFreeEnabled}
                          checked={cfg.pwFreeShowSource}
                          onChange={(e) => save({ ...cfg, pwFreeShowSource: e.target.checked })}
                          className="h-4 w-4 accent-blue-600 disabled:opacity-40"
                        />
                      </label>
                    </div>

                    <div className="space-y-3 rounded-xl border border-black/[0.06] bg-neutral-50/80 p-3.5 dark:border-white/[0.08] dark:bg-neutral-800/40">
                      <div className="flex items-center justify-between gap-2">
                        <div>
                          <div className="text-xs font-semibold text-neutral-700 dark:text-neutral-200">
                            UnlockZip 自有云端增量密码库（高级）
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

                      <div className="border-t border-black/[0.06] pt-3 dark:border-white/[0.08]">
                        <label className="flex cursor-pointer items-start justify-between gap-3">
                          <div>
                            <div className="font-medium">自动增量上传压缩包密码（全局开关）</div>
                            <div className="mt-0.5 text-[11px] leading-relaxed text-neutral-400">
                              默认关闭。开启后，成功解压或新建加密压缩包时仅上传不可逆内容指纹与密码（绝不上传文件名/路径），单次操作可在高级选项中勾选「本次不贡献」。
                            </div>
                          </div>
                          <input
                            type="checkbox"
                            checked={cfg.communityUpload}
                            onChange={(e) => save({ ...cfg, communityUpload: e.target.checked })}
                            className="mt-0.5 h-4 w-4 shrink-0 accent-blue-600"
                          />
                        </label>
                      </div>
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
                          onChange={(e) => save({ ...cfg, autoUpdate: e.target.checked })}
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
