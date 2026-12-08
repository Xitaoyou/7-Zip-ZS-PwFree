import { useEffect, useState } from 'react'
import { CheckCircle2, FolderArchive, MousePointerClick, RefreshCw, Shield, SlidersHorizontal, X } from 'lucide-react'
import { ipcCall, type AppSettings } from './ipc'

interface Props {
  onClose: () => void
  onSettingsChanged: (cfg: AppSettings) => void
}

type TabKey = 'general' | 'context' | 'pwfree' | 'about'

export function SettingsModal({ onClose, onSettingsChanged }: Props) {
  const [tab, setTab] = useState<TabKey>('general')
  const [cfg, setCfg] = useState<AppSettings | null>(null)
  const [updStatus, setUpdStatus] = useState<string>('')
  const [downloadUrl, setDownloadUrl] = useState<string>('')
  const [checking, setChecking] = useState(false)

  useEffect(() => {
    ipcCall<AppSettings>('settings.get').then(setCfg).catch(() => {})
  }, [])

  const save = (next: AppSettings) => {
    setCfg(next)
    onSettingsChanged(next)
    ipcCall('settings.set', next as unknown as Record<string, unknown>).catch(() => {})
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

  const tabs: { key: TabKey; label: string; icon: typeof SlidersHorizontal }[] = [
    { key: 'general', label: '常规与解压', icon: SlidersHorizontal },
    { key: 'context', label: '右键菜单', icon: MousePointerClick },
    { key: 'pwfree', label: '智能解密', icon: Shield },
    { key: 'about', label: '更新与关于', icon: FolderArchive },
  ]

  return (
    <div
      onClick={(e) => { if (e.target === e.currentTarget) onClose() }}
      className="fixed inset-0 z-50 flex items-center justify-center bg-black/35 p-4 backdrop-blur-xs"
    >
      <div className="flex max-h-[85vh] w-full max-w-xl flex-col overflow-hidden rounded-2xl border border-black/10 bg-white shadow-2xl dark:border-white/10 dark:bg-neutral-900">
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
          <nav className="flex shrink-0 gap-1 border-b border-black/[0.06] p-2.5 sm:w-40 sm:flex-col sm:border-b-0 sm:border-r dark:border-white/[0.08]">
            {tabs.map((t) => {
              const Icon = t.icon
              const active = tab === t.key
              return (
                <button
                  key={t.key}
                  onClick={() => setTab(t.key)}
                  className={`flex items-center gap-2 rounded-xl px-3 py-2 text-xs font-medium transition ${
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
                        <span>自动创建同名文件夹</span>
                        <input
                          type="checkbox"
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
                          disabled={checking}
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
                              onClick={() => ipcCall('update.install', { downloadUrl }).catch(() => {})}
                              className="shrink-0 rounded-md bg-emerald-600 px-2.5 py-1 font-medium text-white hover:bg-emerald-700"
                            >
                              立即更新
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
