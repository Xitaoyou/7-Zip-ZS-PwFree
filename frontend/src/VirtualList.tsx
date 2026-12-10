import { useEffect, useMemo, useRef, useState } from 'react'
import { ArrowDown, ArrowUp, Eye, GripVertical, Lock } from 'lucide-react'
import type { ArchiveEntry } from './ipc'

function formatBytes(bytes: number, isDir: boolean): string {
  if (isDir) return '—'
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`
  return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`
}

/**
 * Bitmap formats the preview drawer is allowed to render.
 *
 * SVG is deliberately absent even though the host reports `image/svg+xml` for
 * `.svg` entries: SVG is an executable document format, and the preview path
 * feeds bytes into an `<img src="data:...">` URL. Entries with an SVG extension
 * are therefore not treated as previewable at all.
 */
const PREVIEWABLE_BITMAP_EXTS = new Set(['png', 'jpg', 'jpeg', 'gif', 'webp', 'bmp', 'ico'])

/** Extensions rendered as text rather than as an image. */
const PREVIEWABLE_TEXT_EXTS = new Set([
  'txt', 'md', 'json', 'xml', 'csv', 'log', 'ini', 'yml', 'yaml',
  'js', 'ts', 'tsx', 'jsx', 'py', 'c', 'cpp', 'h', 'hpp', 'cs', 'go', 'rs', 'java',
  'css', 'html', 'sh', 'ps1', 'bat', 'sql', 'toml'
])

export type PreviewKind = 'image' | 'text'

/**
 * Decide how an entry should be previewed, or `null` when it must not be
 * previewed inline (SVG, unknown binary, directories, …).
 */
export function previewKindOf(it: ArchiveEntry): PreviewKind | null {
  if (!it || it.isDir) return null
  const ext = (it.ext || '').toLowerCase()
  if (PREVIEWABLE_BITMAP_EXTS.has(ext)) return 'image'
  if (PREVIEWABLE_TEXT_EXTS.has(ext)) return 'text'
  return null
}

export function isPreviewableEntry(it: ArchiveEntry): boolean {
  return previewKindOf(it) !== null
}

/**
 * True when a keystroke belongs to a text field rather than to the file list.
 *
 * Only `INPUT`/`TEXTAREA`/`SELECT` were previously excluded, so contenteditable
 * editors and any element that merely *contains* a focused field still lost
 * Ctrl+A and the arrow keys to the list.
 */
function isEditableTarget(target: EventTarget | null): boolean {
  const el = target as HTMLElement | null
  if (!el) return false
  const tag = el.tagName
  if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return true
  if (el.isContentEditable) return true
  // The event target can be a non-editable wrapper while a field inside it has
  // focus (e.g. a click on padding inside a form row).
  const active = document.activeElement as HTMLElement | null
  if (active && active !== el) {
    if (active.tagName === 'INPUT' || active.tagName === 'TEXTAREA' || active.tagName === 'SELECT') return true
    if (active.isContentEditable) return true
  }
  return false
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
  onRowContextMenu?: (item: ArchiveEntry, x: number, y: number) => void
  onDeleteSelected?: () => void
  onFocusSearch?: () => void
  /**
   * True while an overlay (modal, dialog, command palette) owns the keyboard.
   * The list then keeps its hands off global shortcuts.
   */
  keyboardSuspended?: boolean
}

const ROW_H = 38

export function VirtualArchiveList({
  items, canGoUp, selected, activePreviewPath, onSelectChange,
  onGoUp, onOpenDir, onPreviewFile, onQuickPreview, onDragOut,
  onRowContextMenu, onDeleteSelected, onFocusSearch, keyboardSuspended = false
}: Props) {
  const containerRef = useRef<HTMLDivElement>(null)
  const [scrollTop, setScrollTop] = useState(0)
  const [viewportH, setViewportH] = useState(480)
  const [sortBy, setSortBy] = useState<'name' | 'size' | 'mtime'>('name')
  const [sortAsc, setSortAsc] = useState(true)
  const anchorPathRef = useRef<string | null>(null)
  const dragPendingRef = useRef<{ x: number; y: number; fullPath: string } | null>(null)
  const dragSuppressClickRef = useRef(false)
  const suppressTimerRef = useRef<number | null>(null)
  const marqueePendingRef = useRef<{ startX: number; startY: number; scrollTop0: number; ctrl: boolean; baseSel: Set<string> } | null>(null)
  const listContentRef = useRef<HTMLDivElement>(null)
  const [marqueeBox, setMarqueeBox] = useState<{ left: number; top: number; width: number; height: number } | null>(null)

  const sortedItems = useMemo(() => {
    const arr = [...items]
    arr.sort((a, b) => {
      if (a.isDir !== b.isDir) return a.isDir ? -1 : 1
      let cmp = 0
      if (sortBy === 'name') cmp = a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: 'base' })
      else if (sortBy === 'size') cmp = (a.size || 0) - (b.size || 0)
      else cmp = (a.mtime || '').localeCompare(b.mtime || '')
      return sortAsc ? cmp : -cmp
    })
    return arr
  }, [items, sortBy, sortAsc])

  const toggleSort = (col: 'name' | 'size' | 'mtime') => {
    if (sortBy === col) setSortAsc(!sortAsc)
    else { setSortBy(col); setSortAsc(true) }
  }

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
      const listEl = listContentRef.current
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

          // `top` is measured in viewport space, while rows live in the scroll
          // container's content space. Converting each corner exactly once —
          // and anchoring rows on the list element's real offset instead of a
          // hardcoded padding value — keeps the selection aligned after any
          // amount of scrolling.
          const viewportToContent = el.scrollTop
          const contentTop = top + viewportToContent
          const contentBottom = top + height + viewportToContent
          const listOffsetTop = listEl ? listEl.offsetTop : 0
          const next = mq.ctrl ? new Set(mq.baseSel) : new Set<string>()
          const offsetRows = canGoUp ? 1 : 0
          for (let i = 0; i < sortedItems.length; i++) {
            const rowTop = listOffsetTop + (i + offsetRows) * ROW_H
            const rowBot = rowTop + ROW_H
            if (rowBot > contentTop && rowTop < contentBottom) {
              next.add(sortedItems[i].fullPath)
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
      if (suppressTimerRef.current !== null) window.clearTimeout(suppressTimerRef.current)
      suppressTimerRef.current = window.setTimeout(() => {
        suppressTimerRef.current = null
        dragSuppressClickRef.current = false
      }, 50)
    }
    const onKeyDown = (e: KeyboardEvent) => {
      // An open modal/palette or a focused text field owns the keyboard.
      if (keyboardSuspended || isEditableTarget(e.target)) return
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a') {
        e.preventDefault()
        onSelectChange(new Set(sortedItems.map((it) => it.fullPath)))
      } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'f') {
        if (onFocusSearch) { e.preventDefault(); onFocusSearch() }
      } else if (e.key === 'Escape' && selected.size > 0) {
        onSelectChange(new Set())
      } else if (e.key === 'Backspace' && canGoUp) {
        e.preventDefault()
        onGoUp()
      } else if (e.key === 'Delete' && selected.size > 0 && onDeleteSelected) {
        e.preventDefault()
        onDeleteSelected()
      } else if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && sortedItems.length > 0) {
        e.preventDefault()
        const curIdx = anchorPathRef.current ? sortedItems.findIndex((x) => x.fullPath === anchorPathRef.current) : -1
        const nextIdx = e.key === 'ArrowDown'
          ? Math.min(sortedItems.length - 1, curIdx + 1)
          : Math.max(0, curIdx <= 0 ? 0 : curIdx - 1)
        const target = sortedItems[nextIdx]
        if (target) {
          anchorPathRef.current = target.fullPath
          onSelectChange(new Set([target.fullPath]))
          const el = containerRef.current
          if (el) {
            const listOffsetTop = listContentRef.current ? listContentRef.current.offsetTop : 0
            const rowTop = listOffsetTop + (nextIdx + (canGoUp ? 1 : 0)) * ROW_H
            if (rowTop < el.scrollTop) el.scrollTop = rowTop
            else if (rowTop + ROW_H > el.scrollTop + el.clientHeight) el.scrollTop = rowTop + ROW_H - el.clientHeight
          }
        }
      } else if (e.key === 'Enter' && anchorPathRef.current) {
        const it = sortedItems.find((x) => x.fullPath === anchorPathRef.current)
        if (it) {
          e.preventDefault()
          if (it.isDir) onOpenDir(it.fullPath)
          else if (isPreviewableEntry(it)) onQuickPreview(it)
          else onPreviewFile(it.fullPath)
        }
      } else if (e.key === ' ' && anchorPathRef.current) {
        const it = sortedItems.find((x) => x.fullPath === anchorPathRef.current)
        if (it && !it.isDir && isPreviewableEntry(it)) {
          e.preventDefault()
          onQuickPreview(it)
        }
      }
    }
    window.addEventListener('mousemove', onMove)
    window.addEventListener('mouseup', onUp)
    window.addEventListener('keydown', onKeyDown)
    return () => {
      window.removeEventListener('mousemove', onMove)
      window.removeEventListener('mouseup', onUp)
      window.removeEventListener('keydown', onKeyDown)
      if (suppressTimerRef.current !== null) {
        window.clearTimeout(suppressTimerRef.current)
        suppressTimerRef.current = null
      }
    }
  }, [sortedItems, canGoUp, selected, onSelectChange, onDragOut, onGoUp, onOpenDir, onQuickPreview, onPreviewFile, onDeleteSelected, onFocusSearch, keyboardSuspended])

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

  const totalRows = sortedItems.length + (canGoUp ? 1 : 0)
  const startIdx = Math.max(0, Math.floor(scrollTop / ROW_H) - 4)
  const visibleCount = Math.ceil(viewportH / ROW_H) + 10
  const endIdx = Math.min(totalRows, startIdx + visibleCount)

  const visibleRows: { key: string; isUp?: boolean; item?: ArchiveEntry; rowIndex: number }[] = []
  for (let i = startIdx; i < endIdx; i++) {
    if (canGoUp && i === 0) {
      visibleRows.push({ key: '__up__', isUp: true, rowIndex: 0 })
    } else {
      const item = sortedItems[canGoUp ? i - 1 : i]
      if (item) visibleRows.push({ key: `${item.index}-${item.fullPath}`, item, rowIndex: i })
    }
  }

  const allSelected = sortedItems.length > 0 && sortedItems.every((it) => selected.has(it.fullPath))
  const someSelected = !allSelected && sortedItems.some((it) => selected.has(it.fullPath))

  return (
    <div className="flex min-h-0 flex-1 flex-col select-none">
      {/* Table header with Select All & Sortable Columns */}
      <div className="flex h-8 shrink-0 items-center justify-between border-b border-black/[0.05] px-6 text-[11px] font-medium text-neutral-400 dark:border-white/[0.06] dark:text-neutral-500">
        <div className="flex items-center gap-2">
          <input
            type="checkbox"
            checked={allSelected}
            ref={(el) => { if (el) el.indeterminate = someSelected }}
            onChange={() => {
              if (allSelected) onSelectChange(new Set())
              else onSelectChange(new Set(sortedItems.map((it) => it.fullPath)))
            }}
            title={allSelected ? '取消全选' : '全选 (Ctrl+A)'}
            className="h-3.5 w-3.5 accent-blue-600 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-blue-500/60"
          />
          <button type="button" onClick={() => toggleSort('name')} className="inline-flex items-center gap-1 hover:text-neutral-700 dark:hover:text-neutral-200">
            <span>名称</span>
            {sortBy === 'name' && (sortAsc ? <ArrowUp className="h-3 w-3" /> : <ArrowDown className="h-3 w-3" />)}
          </button>
        </div>
        <div className="flex items-center gap-6">
          <button type="button" onClick={() => toggleSort('size')} className="inline-flex w-24 items-center justify-end gap-1 hover:text-neutral-700 dark:hover:text-neutral-200">
            {sortBy === 'size' && (sortAsc ? <ArrowUp className="h-3 w-3" /> : <ArrowDown className="h-3 w-3" />)}
            <span>大小</span>
          </button>
          <button type="button" onClick={() => toggleSort('mtime')} className="hidden w-32 items-center justify-end gap-1 hover:text-neutral-700 sm:inline-flex dark:hover:text-neutral-200">
            {sortBy === 'mtime' && (sortAsc ? <ArrowUp className="h-3 w-3" /> : <ArrowDown className="h-3 w-3" />)}
            <span>修改时间</span>
          </button>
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
        <div ref={listContentRef} style={{ height: totalRows * ROW_H, position: 'relative' }}>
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
                    const aIdx = sortedItems.findIndex((x) => x.fullPath === anchorPathRef.current)
                    const bIdx = sortedItems.findIndex((x) => x.fullPath === it.fullPath)
                    if (aIdx >= 0 && bIdx >= 0) {
                      const lo = Math.min(aIdx, bIdx)
                      const hi = Math.max(aIdx, bIdx)
                      const next = (e.ctrlKey || e.metaKey) ? new Set(selected) : new Set<string>()
                      for (let k = lo; k <= hi; k++) next.add(sortedItems[k].fullPath)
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
                onContextMenu={(e) => {
                  if (!onRowContextMenu) return
                  e.preventDefault()
                  if (!selected.has(it.fullPath)) {
                    onSelectChange(new Set([it.fullPath]))
                    anchorPathRef.current = it.fullPath
                  }
                  onRowContextMenu(it, e.clientX, e.clientY)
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
