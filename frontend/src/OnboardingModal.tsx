import { useState } from 'react'
import { Check, Cloud, HardDrive, ShieldCheck } from 'lucide-react'

export interface OnboardingChoice {
  /** Whether the community (cloud) password vault should be used. */
  cloud: boolean
  /**
   * Whether successful unlock/creation events may contribute an anonymous
   * fingerprint back to the vault. Always false when `cloud` is false.
   */
  upload: boolean
}

interface Props {
  /** Called once the user picks a mode. May return a promise; the modal stays
   *  disabled (with the chosen card highlighted) until it settles. */
  onChoose: (choice: OnboardingChoice) => void | Promise<void>
}

type Mode = 'cloud' | 'local'

/**
 * First-run privacy consent.
 *
 * The cloud option is deliberately described in terms of what actually happens
 * on the wire, because the settings screen previously claimed uploads were off
 * by default while the native settings default is on.
 */
export function OnboardingModal({ onChoose }: Props) {
  const [busy, setBusy] = useState<Mode | null>(null)

  const choose = async (mode: Mode) => {
    if (busy) return
    setBusy(mode)
    try {
      await onChoose({ cloud: mode === 'cloud', upload: mode === 'cloud' })
    } finally {
      setBusy(null)
    }
  }

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/40 p-4 backdrop-blur-xs">
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="uz-onboarding-title"
        className="w-full max-w-lg overflow-hidden rounded-2xl bg-white shadow-2xl ring-1 ring-black/10 dark:bg-neutral-900 dark:ring-white/10"
      >
        <div className="border-b border-black/[0.06] px-6 pb-4 pt-6 dark:border-white/[0.08]">
          <div className="flex items-center gap-2.5">
            <span className="flex h-9 w-9 items-center justify-center rounded-xl bg-blue-600/10 text-blue-600 dark:bg-blue-500/15 dark:text-blue-400">
              <ShieldCheck className="h-5 w-5" />
            </span>
            <h2 id="uz-onboarding-title" className="text-sm font-semibold">
              是否开启云解密功能？
            </h2>
          </div>
          <p className="mt-3 text-xs leading-relaxed text-neutral-500 dark:text-neutral-400">
            UnlockZip 能在没有密码时尝试自动打开加密压缩包。云解密会向社区匿名密码库查询，
            <span className="font-medium text-neutral-700 dark:text-neutral-200">
              并且默认同时开启匿名密码上传
            </span>
            ——成功解压后仅上传不可逆的内容指纹与密码，绝不上传文件名、路径或文件内容。
          </p>
        </div>

        <div className="space-y-2.5 px-6 py-5">
          <button
            type="button"
            disabled={busy !== null}
            onClick={() => choose('cloud')}
            className={`group flex w-full items-start gap-3 rounded-xl border p-4 text-left transition disabled:cursor-not-allowed ${
              busy === 'cloud'
                ? 'border-blue-600 bg-blue-600/[0.06]'
                : 'border-black/[0.08] hover:border-blue-500/60 hover:bg-blue-600/[0.04] dark:border-white/[0.1] dark:hover:border-blue-500/60 dark:hover:bg-blue-500/[0.08]'
            } disabled:opacity-60`}
          >
            <span className="mt-0.5 flex h-8 w-8 shrink-0 items-center justify-center rounded-lg bg-blue-600/10 text-blue-600 dark:bg-blue-500/15 dark:text-blue-400">
              {busy === 'cloud' ? <Check className="h-4 w-4" /> : <Cloud className="h-4 w-4" />}
            </span>
            <span className="min-w-0">
              <span className="block text-xs font-semibold">开启云解密（推荐）</span>
              <span className="mt-1 block text-[11px] leading-relaxed text-neutral-500 dark:text-neutral-400">
                查询社区匿名密码库以提高自动解压成功率，同时默认开启匿名密码上传。
                两项都可在「设置 → 智能解密」中随时单独调整。
              </span>
            </span>
          </button>

          <button
            type="button"
            disabled={busy !== null}
            onClick={() => choose('local')}
            className={`group flex w-full items-start gap-3 rounded-xl border p-4 text-left transition disabled:cursor-not-allowed ${
              busy === 'local'
                ? 'border-blue-600 bg-blue-600/[0.06]'
                : 'border-black/[0.08] hover:border-blue-500/60 hover:bg-blue-600/[0.04] dark:border-white/[0.1] dark:hover:border-blue-500/60 dark:hover:bg-blue-500/[0.08]'
            } disabled:opacity-60`}
          >
            <span className="mt-0.5 flex h-8 w-8 shrink-0 items-center justify-center rounded-lg bg-neutral-500/10 text-neutral-600 dark:bg-white/[0.08] dark:text-neutral-300">
              {busy === 'local' ? <Check className="h-4 w-4" /> : <HardDrive className="h-4 w-4" />}
            </span>
            <span className="min-w-0">
              <span className="block text-xs font-semibold">仅使用本地模式</span>
              <span className="mt-1 block text-[11px] leading-relaxed text-neutral-500 dark:text-neutral-400">
                完全不联网：只用内置与本地高频字典尝试，也不会上传任何数据。
                自动解压成功率会低一些，之后可随时在设置中改为云解密。
              </span>
            </span>
          </button>
        </div>

        <div className="border-t border-black/[0.06] px-6 py-3 dark:border-white/[0.08]">
          <p className="text-[11px] leading-relaxed text-neutral-400">
            选择只影响解密与上传开关，不会收集使用数据。你也可以稍后在命令面板（Ctrl+K）中重新打开本页。
          </p>
        </div>
      </div>
    </div>
  )
}
