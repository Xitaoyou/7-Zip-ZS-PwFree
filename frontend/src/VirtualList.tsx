import { useEffect, useRef, useState } from 'react'
import { Eye, GripVertical, Lock } from 'lucide-react'
import type { ArchiveEntry } from './ipc'

function formatBytes(bytes: number, isDir: boolean): string {
  if (isDir) return '—'
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`
  return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`
}

const PREVIEWABLE_EXTS = new Set([
  'png', 'jpg', 'jpeg', 'gif', 'webp', 'bmp', 'svg', 'ico',
  'txt', 'md', 'json', 'xml', 'csv', 'log', 'ini', 'yml', 'yaml',
  'js', 'ts', 'tsx', 'jsx', 'py', 'c', 'cpp', 'h', 'hpp', 'cs', 'go', 'rs', 'java',
  'css', 'html', 'sh', 'ps1', 'bat', 'sql', 'toml'
])

export function isPreviewableEntry(it: ArchiveEntry): boolean {
  return !it.isDir && PREVIEWABLE_EXTS.has((it.ext || '').toLowerCase())
}

interface Props {
  items: ArchiveEntry[]
  canGoUp: boolean
  selected: Set<string>
  activePreviewPath?: string | null
  onSelectChange: (next: Set<string>) => void
  onGoUp: () => void
  onOpenDir: (fullPath: string) => void
  onPreviewFile: (fullPath: string) => void
  onQuickPreview: (item: ArchiveEntry) => void
  onDragOut: (paths: string[]) => void
}

const ROW_H = 38

export function VirtualArchiveList({
  items, canGoUp, selected, activePreviewPath, onSelectChange,
  onGoUp, onOpenDir, onPreviewFile, onQuickPreview, onDragOut
}: Props) {
  const containerRef = useRef<HTMLDivElement>(null)
  const [scrollTop, setScrollTop] = useState(0)
  const [viewportH, setViewportH] = useState(480)
  const anchorPathRef = useRef<string | null>(null)
  const dragPendingRef = useRef<{ x: number; y: number; fullPath: string } | null>(null)
  const dragSuppressClickRef = useRef(false)
  const marqueePendingRef = useRef<{ startX: number; startY: number; scrollTop0: number; ctrl: boolean; baseSel: Set<string> } | null>(null)
  const [marqueeBox, setMarqueeBox] = useState<{ left: number; top: number; width: number; height: number } | null>(null)

  useEffect(() => {
    const onMove = (e: MouseEvent) => {
      const pend = dragPendingRef.current
      if (pend) {
        if ((e.buttons & 1) === 0) {
          dragPendingRef.current = null
          return
        }
        if (Math.hypot(e.clientX - pend.x, e.clientY - pend.y) >= 6) {
          const fp = pend.fullPath
          dragPendingRef.current = null
          dragSuppressClickRef.current = true
          if (selected.has(fp) && selected.size > 0) {
            onDragOut(Array.from(selected))
          } else {
            onSelectChange(new Set([fp]))
            anchorPathRef.current = fp
            onDragOut([fp])
          }
          return
        }
      }

      const mq = marqueePendingRef.current
      const el = containerRef.current
      if (mq && el) {
        if ((e.buttons & 1) === 0) {
          marqueePendingRef.current = null
          setMarqueeBox(null)
          return
        }
        const rect = el.getBoundingClientRect()
        const curX = e.clientX - rect.left
        const curY = e.clientY - rect.top
        const dist = Math.hypot(curX - mq.startX, curY - mq.startY)
        if (dist >= 4) {
          dragSuppressClickRef.current = true
          const left = Math.max(0, Math.min(mq.startX, curX))
          const top = Math.max(0, Math.min(mq.startY, curY))
          const width = Math.min(rect.width - left, Math.abs(curX - mq.startX))
          const height = Math.min(rect.height - top, Math.abs(curY - mq.startY))
          setMarqueeBox({ left, top, width, height })

          const contentTop = top + el.scrollTop - 4
          const contentBottom = top + height + el.scrollTop - 4
          const next = mq.ctrl ? new Set(mq.baseSel) : new Set<string>()
          const offsetRows = canGoUp ? 1 : 0
          for (let i = 0; i < items.length; i++) {
            const rowTop = (i + offsetRows) * ROW_H
            const rowBot = rowTop + ROW_H
            if (rowBot > contentTop && rowTop < contentBottom) {
              next.add(items[i].fullPath)
            }
          }
          onSelectChange(next)
        }
      }
    }
    const onUp = () => {
      dragPendingRef.current = null
      marqueePendingRef.current = null
      setMarqueeBox(null)
      setTimeout(() => { dragSuppressClickRef.current = false }, 50)
    }
    const onKeyDown = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a') {
        e.preventDefault()
        onSelectChange(new Set(items.map((it) => it.fullPath)))
      } else if (e.key === 'Escape' && selected.size > 0) {
        onSelectChange(new Set())
      }
    }
    window.addEventListener('mousemove', onMove)
    window.addEventListener('mouseup', onUp)
    window.addEventListener('keydown', onKeyDown)
    return () => {
      window.removeEventListener('mousemove', onMove)
      window.removeEventListener('mouseup', onUp)
      window.removeEventListener('keydown', onKeyDown)
    }
  }, [items, canGoUp, selected, onSelectChange, onDragOut])

  useEffect(() => {
    const el = containerRef.current
    if (!el) return
    const update = () => setViewportH(el.clientHeight || 480)
    update()
    const ro = new ResizeObserver(update)
    ro.observe(el)
    return () => ro.disconnect()
  }, [])

  useEffect(() => {
    if (containerRef.current) containerRef.current.scrollTop = 0
    setScrollTop(0)
  }, [items])

  const totalRows = items.length + (canGoUp ? 1 : 0)
  const startIdx = Math.max(0, Math.floor(scrollTop / ROW_H) - 4)
  const visibleCount = Math.ceil(viewportH / ROW_H) + 10
  const endIdx = Math.min(totalRows, startIdx + visibleCount)

  const visibleRows: { key: string; isUp?: boolean; item?: ArchiveEntry; rowIndex: number }[] = []
  for (let i = startIdx; i < endIdx; i++) {
    if (canGoUp && i === 0) {
      visibleRows.push({ key: '__up__', isUp: true, rowIndex: 0 })
    } else {
      const item = items[canGoUp ? i - 1 : i]
      if (item) visibleRows.push({ key: `${item.index}-${item.fullPath}`, item, rowIndex: i })
    }
  }

  const allSelected = items.length > 0 && items.every((it) => selected.has(it.fullPath))
  const someSelected = !allSelected && items.some((it) => selected.has(it.fullPath))

  return (
    <div className="flex min-h-0 flex-1 flex-col select-none">
      {/* Table header with Select All */}
      <div className="flex h-8 shrink-0 items-center justify-between border-b border-black/[0.05] px-6 text-[11px] font-medium text-neutral-400 dark:border-white/[0.06] dark:text-neutral-500">
        <div className="flex items-center gap-2">
          <input
            type="checkbox"
            checked={allSelected}
            ref={(el) => { if (el) el.indeterminate = someSelected }}
            onChange={() => {
              if (allSelected) onSelectChange(new Set())
              else onSelectChange(new Set(items.map((it) => it.fullPath)))
            }}
            title={allSelected ? '取消全选' : '全选 (Ctrl+A)'}
            className="h-3.5 w-3.5 accent-blue-600"
          />
          <span>名称</span>
        </div>
        <div className="flex items-center gap-6">
          <span className="w-24 text-right">大小</span>
          <span className="hidden w-32 text-right sm:inline">修改时间</span>
        </div>
      </div>

      <div
        ref={containerRef}
        onScroll={(e) => setScrollTop(e.currentTarget.scrollTop)}
        onMouseDown={(e) => {
          if (e.button !== 0) return
          const tgt = e.target as HTMLElement | null
          if (tgt && tgt.closest('[data-row-item], input, button')) return
          const rect = e.currentTarget.getBoundingClientRect()
          marqueePendingRef.current = {
            startX: e.clientX - rect.left,
            startY: e.clientY - rect.top,
            scrollTop0: e.currentTarget.scrollTop,
            ctrl: e.ctrlKey || e.metaKey,
            baseSel: new Set(selected),
          }
          if (!e.ctrlKey && !e.metaKey) onSelectChange(new Set())
        }}
        className="relative flex-1 overflow-y-auto px-3 py-1"
      >
        {marqueeBox && (
          <div
            style={{ left: marqueeBox.left, top: marqueeBox.top + scrollTop, width: marqueeBox.width, height: marqueeBox.height }}
            className="pointer-events-none absolute z-20 rounded border border-blue-500/80 bg-blue-500/15"
          />
        )}
        <div style={{ height: totalRows * ROW_H, position: 'relative' }}>
          {visibleRows.map((row) => {
            const top = row.rowIndex * ROW_H
            if (row.isUp) {
              return (
                <div
                  key={row.key}
                  onClick={onGoUp}
                  style={{ top, height: ROW_H }}
                  className="absolute left-0 right-0 flex cursor-pointer items-center gap-3 rounded-lg px-3 text-[13px] transition-colors hover:bg-black/[0.04] dark:hover:bg-white/[0.06]"
                >
                  <span className="w-4 shrink-0" />
                  <img src="https://icon.unlockzip.local/__dir__" alt="" className="h-4 w-4 shrink-0" />
                  <span className="text-neutral-500 dark:text-neutral-400">..</span>
                </div>
              )
            }
            const it = row.item!
            const isSel = selected.has(it.fullPath)
            const isPrev = activePreviewPath === it.fullPath
            const canPrev = isPreviewableEntry(it)
            return (
              <div
                key={row.key}
                data-row-item="1"
                onMouseDown={(e) => {
                  const tgt = e.target as HTMLElement | null
                  if (tgt && tgt.closest('input, button')) return
                  if (e.button === 0) {
                    dragPendingRef.current = { x: e.clientX, y: e.clientY, fullPath: it.fullPath }
                  }
                }}
                onClick={(e) => {
                  if (dragSuppressClickRef.current) return
                  if (e.shiftKey && anchorPathRef.current) {
                    const aIdx = items.findIndex((x) => x.fullPath === anchorPathRef.current)
                    const bIdx = items.findIndex((x) => x.fullPath === it.fullPath)
                    if (aIdx >= 0 && bIdx >= 0) {
                      const lo = Math.min(aIdx, bIdx)
                      const hi = Math.max(aIdx, bIdx)
                      const next = (e.ctrlKey || e.metaKey) ? new Set(selected) : new Set<string>()
                      for (let k = lo; k <= hi; k++) next.add(items[k].fullPath)
                      onSelectChange(next)
                      return
                    }
                  }
                  if (e.ctrlKey || e.metaKey) {
                    const next = new Set(selected)
                    if (next.has(it.fullPath)) next.delete(it.fullPath)
                    else next.add(it.fullPath)
                    onSelectChange(next)
                    anchorPathRef.current = it.fullPath
                  } else {
                    onSelectChange(new Set([it.fullPath]))
                    anchorPathRef.current = it.fullPath
                  }
                }}
                onDoubleClick={() => {
                  if (it.isDir) onOpenDir(it.fullPath)
                  else if (canPrev) onQuickPreview(it)
                  else onPreviewFile(it.fullPath)
                }}
                title={it.isDir ? `${it.name}（双击打开 · 拖动到桌面/文件夹解压）` : `${it.name}（单击选中 · 双击预览/打开 · 拖动到桌面/文件夹解压）`}
                style={{ top, height: ROW_H }}
                className={`group absolute left-0 right-0 flex cursor-pointer select-none items-center justify-between rounded-lg px-3 text-[13px] transition-colors ${
                  isSel || isPrev
                    ? 'bg-blue-500/[0.1] dark:bg-blue-500/[0.16]'
                    : 'hover:bg-black/[0.04] dark:hover:bg-white/[0.06]'
                }`}
              >
                <div className="flex min-w-0 flex-1 items-center gap-2 pr-3">
                  <input
                    type="checkbox"
                    checked={isSel}
                    onClick={(e) => e.stopPropagation()}
                    onChange={() => {
                      const next = new Set(selected)
                      if (next.has(it.fullPath)) next.delete(it.fullPath)
                      else next.add(it.fullPath)
                      onSelectChange(next)
                      anchorPathRef.current = it.fullPath
                    }}
                    className={`h-3.5 w-3.5 shrink-0 accent-blue-600 transition-opacity ${
                      isSel || selected.size > 0 ? 'opacity-100' : 'opacity-0 group-hover:opacity-80'
                    }`}
                  />
                  <img
                    src={`https://icon.unlockzip.local/${encodeURIComponent(it.ext || '__file__')}`}
                    alt=""
                    draggable={false}
                    className="h-4 w-4 shrink-0"
                  />
                  <span className="truncate">{it.name}</span>
                  {it.encrypted && <Lock className="h-3.5 w-3.5 shrink-0 text-amber-500" />}
                </div>
                <div className="flex shrink-0 items-center gap-2 text-xs text-neutral-400 dark:text-neutral-500">
                  <button
                    type="button"
                    onMouseDown={(e) => {
                      e.stopPropagation()
                      dragPendingRef.current = { x: e.clientX, y: e.clientY, fullPath: it.fullPath }
                    }}
                    title="按住拖到桌面/文件夹直接解压"
                    className="rounded p-1 opacity-0 transition hover:bg-black/[0.07] hover:text-blue-600 group-hover:opacity-100 dark:hover:bg-white/[0.1]"
                  >
                    <GripVertical className="h-3.5 w-3.5" />
                  </button>
                  {canPrev && (
                    <button
                      type="button"
                      onClick={(e) => { e.stopPropagation(); onQuickPreview(it) }}
                      title="内置预览"
                      className="rounded p-1 opacity-0 transition hover:bg-black/[0.07] hover:text-blue-600 group-hover:opacity-100 dark:hover:bg-white/[0.1]"
                    >
                      <Eye className="h-3.5 w-3.5" />
                    </button>
                  )}
                  <span className="w-20 text-right tabular-nums">{formatBytes(it.size, it.isDir)}</span>
                  <span className="hidden w-32 text-right tabular-nums sm:inline">{it.mtime || '—'}</span>
                </div>
              </div>
            )
          })}
        </div>
      </div>
    </div>
  )
}
