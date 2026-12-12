import { useState } from 'react'
import {
  AlertTriangle, CheckCircle2, ChevronDown, ChevronRight, Clock, FolderOpen,
  Layers, Loader2, Square, Trash2, X, XCircle
} from 'lucide-react'
import type { PostExtractAction } from '../ipc'

export interface QueueTaskItem {
  taskId: string
  title: string
  archiveName: string
  phase: string
  percent: number
  currentFile: string
  status: 'queued' | 'running' | 'waiting_input' | 'done' | 'error' | 'cancelled'
  waitingReason?: string
  outPath?: string
  writtenFiles?: string[]
  error?: string
  createdAt: number
}

interface Props {
  open: boolean
  tasks: QueueTaskItem[]
  queueMode: 'parallel' | 'sequential'
  postAction: PostExtractAction
  onClose: () => void
  onQueueModeChange: (mode: 'parallel' | 'sequential') => void
  onPostActionChange: (action: PostExtractAction) => void
  onCancelTask: (taskId: string) => void
  onOpenOutput: (path: string) => void
  onClearFinished: () => void
}

const POST_ACTION_LABELS: { value: PostExtractAction; label: string }[] = [
  { value: 'openFolder', label: '完成后打开目标目录' },
  { value: 'none', label: '完成后无额外动作' },
  { value: 'closeWindow', label: '完成后自动关闭窗口' },
  { value: 'sleep', label: '完成后睡眠计算机' },
  { value: 'shutdown', label: '完成后关闭计算机' },
]

export function TaskQueuePanel({
  open,
  tasks,
  queueMode,
  postAction,
  onClose,
  onQueueModeChange,
  onPostActionChange,
  onCancelTask,
  onOpenOutput,
  onClearFinished,
}: Props) {
  const [expandedId, setExpandedId] = useState<string | null>(null)

  if (!open) return null

  const activeCount = tasks.filter((t) => t.status === 'running' || t.status === 'queued' || t.status === 'waiting_input').length
  const hasFinished = tasks.some((t) => t.status === 'done' || t.status === 'error' || t.status === 'cancelled')

  return (
    <div className="fixed inset-0 z-40 flex justify-end bg-black/25 backdrop-blur-[1px]" onClick={onClose}>
      <div
        role="dialog"
        aria-modal="true"
        aria-label="后台任务队列"
        onClick={(e) => e.stopPropagation()}
        className="flex h-full w-full max-w-md flex-col border-l border-black/[0.08] bg-white/95 shadow-2xl backdrop-blur-xl dark:border-white/[0.1] dark:bg-neutral-900/95"
      >
        {/* Header */}
        <div className="flex items-center justify-between border-b border-black/[0.06] px-4 py-3 dark:border-white/[0.08]">
          <div className="flex items-center gap-2">
            <Layers className="h-4 w-4 text-blue-600 dark:text-blue-400" />
            <span className="text-sm font-semibold">后台任务队列</span>
            {activeCount > 0 && (
              <span className="rounded-full bg-blue-500/15 px-2 py-0.5 text-[11px] font-medium text-blue-600 dark:text-blue-400">
                {activeCount} 进行中
              </span>
            )}
          </div>
          <div className="flex items-center gap-1">
            {hasFinished && (
              <button
                type="button"
                onClick={onClearFinished}
                className="inline-flex items-center gap-1 rounded-lg px-2 py-1 text-[11px] text-neutral-500 hover:bg-black/5 hover:text-neutral-800 dark:text-neutral-400 dark:hover:bg-white/10 dark:hover:text-neutral-200"
              >
                <Trash2 className="h-3 w-3" />
                清理已完成
              </button>
            )}
            <button
              type="button"
              onClick={onClose}
              className="rounded-lg p-1 text-neutral-400 hover:bg-black/5 hover:text-neutral-700 dark:hover:bg-white/10 dark:hover:text-neutral-200"
            >
              <X className="h-4 w-4" />
            </button>
          </div>
        </div>

        {/* Queue Mode + Post-Extract Action Controls */}
        <div className="space-y-2 border-b border-black/[0.06] bg-neutral-50/70 px-4 py-2.5 text-xs dark:border-white/[0.08] dark:bg-neutral-800/40">
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] text-neutral-500 dark:text-neutral-400">多任务调度</span>
            <div className="inline-flex rounded-lg border border-black/[0.08] bg-white p-0.5 dark:border-white/[0.1] dark:bg-neutral-900">
              <button
                type="button"
                onClick={() => onQueueModeChange('sequential')}
                className={`rounded-md px-2.5 py-0.5 text-[11px] font-medium transition ${
                  queueMode === 'sequential'
                    ? 'bg-blue-600 text-white'
                    : 'text-neutral-500 hover:text-neutral-800 dark:text-neutral-400 dark:hover:text-neutral-200'
                }`}
              >
                排队执行
              </button>
              <button
                type="button"
                onClick={() => onQueueModeChange('parallel')}
                className={`rounded-md px-2.5 py-0.5 text-[11px] font-medium transition ${
                  queueMode === 'parallel'
                    ? 'bg-blue-600 text-white'
                    : 'text-neutral-500 hover:text-neutral-800 dark:text-neutral-400 dark:hover:text-neutral-200'
                }`}
              >
                并行执行
              </button>
            </div>
          </div>

          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] text-neutral-500 dark:text-neutral-400">解压后流转</span>
            <select
              value={postAction}
              onChange={(e) => onPostActionChange(e.target.value as PostExtractAction)}
              className="rounded-lg border border-black/[0.1] bg-white px-2 py-1 text-[11px] text-neutral-700 outline-none focus:border-blue-500 dark:border-white/[0.12] dark:bg-neutral-900 dark:text-neutral-200"
            >
              {POST_ACTION_LABELS.map((opt) => (
                <option key={opt.value} value={opt.value}>
                  {opt.label}
                </option>
              ))}
            </select>
          </div>
        </div>

        {/* Task List */}
        <div className="flex-1 space-y-2.5 overflow-y-auto p-4">
          {tasks.length === 0 ? (
            <div className="flex h-40 flex-col items-center justify-center gap-1.5 text-xs text-neutral-400">
              <Layers className="h-6 w-6 opacity-40" />
              <span>暂无后台解压或压缩任务</span>
            </div>
          ) : (
            tasks.map((t) => {
              const expanded = expandedId === t.taskId
              const files = t.writtenFiles || []
              return (
                <div
                  key={t.taskId}
                  className="rounded-xl border border-black/[0.07] bg-white p-3 shadow-xs dark:border-white/[0.08] dark:bg-neutral-800/50"
                >
                  <div className="flex items-start justify-between gap-2">
                    <div className="min-w-0">
                      <div className="flex items-center gap-1.5">
                        {t.status === 'running' && <Loader2 className="h-3.5 w-3.5 shrink-0 animate-spin text-blue-600" />}
                        {t.status === 'queued' && <Clock className="h-3.5 w-3.5 shrink-0 text-neutral-400" />}
                        {t.status === 'waiting_input' && <AlertTriangle className="h-3.5 w-3.5 shrink-0 text-amber-500" />}
                        {t.status === 'done' && <CheckCircle2 className="h-3.5 w-3.5 shrink-0 text-emerald-500" />}
                        {(t.status === 'error' || t.status === 'cancelled') && <XCircle className="h-3.5 w-3.5 shrink-0 text-red-500" />}
                        <span className="truncate text-xs font-semibold">{t.archiveName || t.title}</span>
                      </div>
                      <div className="mt-0.5 truncate text-[11px] text-neutral-500 dark:text-neutral-400">
                        {t.status === 'waiting_input'
                          ? `等待输入：${t.waitingReason || '需要密码或覆盖确认'}`
                          : t.status === 'error'
                            ? t.error || '执行失败'
                            : t.status === 'cancelled'
                              ? '已取消'
                              : t.currentFile || t.phase}
                      </div>
                    </div>

                    <div className="flex shrink-0 items-center gap-1">
                      {(t.status === 'running' || t.status === 'queued' || t.status === 'waiting_input') && (
                        <button
                          type="button"
                          onClick={() => onCancelTask(t.taskId)}
                          title="取消任务"
                          className="inline-flex items-center gap-1 rounded-md border border-red-500/25 bg-red-500/10 px-2 py-0.5 text-[11px] text-red-600 hover:bg-red-500/15 dark:text-red-400"
                        >
                          <Square className="h-2.5 w-2.5 fill-current" />
                          取消
                        </button>
                      )}
                      {t.outPath && (
                        <button
                          type="button"
                          onClick={() => onOpenOutput(t.outPath!)}
                          title="打开输出目录"
                          className="inline-flex items-center gap-1 rounded-md border border-black/10 px-2 py-0.5 text-[11px] text-neutral-600 hover:bg-black/5 dark:border-white/10 dark:text-neutral-300 dark:hover:bg-white/10"
                        >
                          <FolderOpen className="h-3 w-3" />
                          目录
                        </button>
                      )}
                    </div>
                  </div>

                  {/* Progress bar */}
                  {(t.status === 'running' || t.status === 'waiting_input') && (
                    <div className="mt-2 h-1.5 w-full overflow-hidden rounded-full bg-black/[0.06] dark:bg-white/[0.08]">
                      <div
                        className={`h-full rounded-full transition-all ${
                          t.status === 'waiting_input' ? 'bg-amber-500' : 'bg-blue-600'
                        }`}
                        style={{ width: `${Math.max(4, Math.min(100, t.percent))}%` }}
                      />
                    </div>
                  )}

                  {/* Output path & written files expandable */}
                  {(t.outPath || files.length > 0) && (
                    <div className="mt-2 border-t border-black/[0.05] pt-1.5 dark:border-white/[0.06]">
                      {t.outPath && (
                        <div className="truncate font-mono text-[10px] text-neutral-400" title={t.outPath}>
                          输出：{t.outPath}
                        </div>
                      )}
                      {files.length > 0 && (
                        <button
                          type="button"
                          onClick={() => setExpandedId(expanded ? null : t.taskId)}
                          className="mt-1 inline-flex items-center gap-1 text-[11px] text-blue-600 hover:underline dark:text-blue-400"
                        >
                          {expanded ? <ChevronDown className="h-3 w-3" /> : <ChevronRight className="h-3 w-3" />}
                          已写出 {files.length} 个文件
                        </button>
                      )}
                      {expanded && files.length > 0 && (
                        <div className="mt-1.5 max-h-32 space-y-0.5 overflow-y-auto rounded-lg bg-black/[0.03] p-2 font-mono text-[10px] text-neutral-600 dark:bg-white/[0.04] dark:text-neutral-300">
                          {files.map((f, idx) => (
                            <div key={`${idx}:${f}`} className="truncate" title={f}>
                              {f}
                            </div>
                          ))}
                        </div>
                      )}
                    </div>
                  )}
                </div>
              )
            })
          )}
        </div>
      </div>
    </div>
  )
}
