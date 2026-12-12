import { Languages, X } from 'lucide-react'

interface Props {
  detectedEncoding?: string
  confidence?: number
  currentCodepage: string
  onSelectCodepage: (cp: string) => void
  onDismiss: () => void
}

const QUICK_ENCODINGS = [
  { cp: '936', label: '简体 GBK' },
  { cp: '932', label: '日文 Shift-JIS' },
  { cp: '950', label: '繁体 Big5' },
  { cp: 'utf8', label: 'UTF-8' },
]

export function EncodingBanner({
  detectedEncoding,
  confidence,
  currentCodepage,
  onSelectCodepage,
  onDismiss,
}: Props) {
  const pct = typeof confidence === 'number' ? Math.round(confidence * 100) : null
  return (
    <div className="flex flex-wrap items-center justify-between gap-2 border-b border-amber-500/20 bg-amber-500/[0.07] px-5 py-1.5 text-[11px] text-amber-800 dark:text-amber-200">
      <div className="flex flex-wrap items-center gap-2">
        <Languages className="h-3.5 w-3.5 shrink-0 text-amber-600 dark:text-amber-400" />
        <span>
          检测到传统 ZIP 编码（{detectedEncoding || '自动'}
          {pct !== null ? ` · 置信度 ${pct}%` : ''}），如文件名乱码可一键切换：
        </span>
        <div className="flex flex-wrap items-center gap-1">
          {QUICK_ENCODINGS.map((enc) => (
            <button
              key={enc.cp}
              type="button"
              onClick={() => onSelectCodepage(enc.cp)}
              className={`rounded-md px-2 py-0.5 text-[11px] font-medium transition ${
                currentCodepage === enc.cp
                  ? 'bg-amber-600 text-white'
                  : 'border border-amber-500/30 bg-white/70 text-amber-800 hover:bg-amber-500/15 dark:bg-neutral-900/60 dark:text-amber-200'
              }`}
            >
              {enc.label}
            </button>
          ))}
        </div>
      </div>
      <button
        type="button"
        onClick={onDismiss}
        title="关闭编码提示"
        className="rounded p-0.5 opacity-70 hover:bg-amber-500/15 hover:opacity-100"
      >
        <X className="h-3.5 w-3.5" />
      </button>
    </div>
  )
}
