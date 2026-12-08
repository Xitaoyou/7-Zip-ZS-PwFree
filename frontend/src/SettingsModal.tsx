import { useEffect, useState } from 'react'
import { CheckCircle2, RefreshCw, Shield, X } from 'lucide-react'
import { ipcCall, type AppSettings } from './ipc'

interface Props {
  onClose: () => void
  onThemeApplied: (theme: 'system' | 'light' | 'dark') => void
}

export function SettingsModal({ onClose, onThemeApplied }: Props) {
  const [cfg, setCfg] = useState<AppSettings | null>(null)
  const [updStatus, setUpdStatus] = useState<string>('')
  const [downloadUrl, setDownloadUrl] = useState<string>('')
  const [checking, setChecking] = useState(false)

  useEffect(() => {
    ipcCall<AppSettings>('settings.get').then(setCfg).catch(() => {})
  }, [])

  const save = (next: AppSettings) => {
    setCfg(next)
    onThemeApplied(next.theme)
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

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/35 p-4 backdrop-blur-sm">
      <div className="w-full max-w-lg rounded-2xl border border-black/10 bg-white/95 p-5 shadow-2xl dark:border-white/10 dark:bg-zinc-900/95">
        <div className="flex items-center justify-between border-b border-black/5 pb-3 dark:border-white/10">
          <h2 className="text-base font-semibold">设置中心</h2>
          <button
            onClick={onClose}
            className="flex h-7 w-7 items-center justify-center rounded-lg hover:bg-black/5 dark:hover:bg-white/10"
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        {cfg ? (
          <div className="mt-4 space-y-5 text-sm">
            <div>
              <div className="mb-2 text-xs font-medium text-slate-500 dark:text-zinc-400">外观主题</div>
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

            <div className="space-y-2.5 rounded-xl border border-black/5 bg-slate-50/80 p-3.5 dark:border-white/10 dark:bg-zinc-800/50">
              <div className="flex items-center gap-2 text-xs font-semibold text-blue-600 dark:text-blue-400">
                <Shield className="h-4 w-4" />
                PwFree 智能解密引擎
              </div>
              <label className="flex cursor-pointer items-center justify-between">
                <span>自动尝试破解加密压缩包</span>
                <input
                  type="checkbox"
                  checked={cfg.pwFreeEnabled}
                  onChange={(e) => save({ ...cfg, pwFreeEnabled: e.target.checked })}
                  className="h-4 w-4 accent-blue-600"
                />
              </label>
              <label className="flex cursor-pointer items-center justify-between">
                <span>查询云端密码库</span>
                <input
                  type="checkbox"
                  checked={cfg.pwFreeCloud}
                  onChange={(e) => save({ ...cfg, pwFreeCloud: e.target.checked })}
                  className="h-4 w-4 accent-blue-600"
                />
              </label>
              <label className="flex cursor-pointer items-center justify-between">
                <span>启用本地离线字典</span>
                <input
                  type="checkbox"
                  checked={cfg.pwFreeLocal}
                  onChange={(e) => save({ ...cfg, pwFreeLocal: e.target.checked })}
                  className="h-4 w-4 accent-blue-600"
                />
              </label>
            </div>

            <div className="space-y-3 rounded-xl border border-black/5 bg-slate-50/80 p-3.5 dark:border-white/10 dark:bg-zinc-800/50">
              <label className="flex cursor-pointer items-center justify-between">
                <span>启动时自动检测更新</span>
                <input
                  type="checkbox"
                  checked={cfg.autoUpdate}
                  onChange={(e) => save({ ...cfg, autoUpdate: e.target.checked })}
                  className="h-4 w-4 accent-blue-600"
                />
              </label>
              <div className="flex items-center justify-between pt-1">
                <span className="text-xs text-slate-500 dark:text-zinc-400">当前版本：{cfg.version}</span>
                <button
                  disabled={checking}
                  onClick={checkUpdate}
                  className="inline-flex items-center gap-1.5 rounded-lg bg-blue-600 px-3 py-1.5 text-xs font-medium text-white hover:bg-blue-700 disabled:opacity-50"
                >
                  <RefreshCw className={`h-3.5 w-3.5 ${checking ? 'animate-spin' : ''}`} />
                  检查更新
                </button>
              </div>
              {updStatus && (
                <div className="flex items-center justify-between rounded-lg bg-black/5 px-3 py-2 text-xs dark:bg-white/5">
                  <span className="flex items-center gap-1.5">
                    <CheckCircle2 className="h-3.5 w-3.5 text-blue-500" />
                    {updStatus}
                  </span>
                  {downloadUrl && (
                    <button
                      onClick={() => ipcCall('update.install', { downloadUrl }).catch(() => {})}
                      className="rounded bg-emerald-600 px-2.5 py-1 font-medium text-white hover:bg-emerald-700"
                    >
                      立即更新
                    </button>
                  )}
                </div>
              )}
            </div>
          </div>
        ) : (
          <div className="py-10 text-center text-sm text-slate-400">加载设置中...</div>
        )}
      </div>
    </div>
  )
}
