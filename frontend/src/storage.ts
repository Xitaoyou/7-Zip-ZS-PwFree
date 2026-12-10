/**
 * localStorage access that cannot throw.
 *
 * The app runs inside a WebView2 host where storage can be unavailable (private
 * mode, quota exhausted, policy-disabled). Every read must yield a usable
 * default and every write must fail silently-but-visibly rather than abort a
 * React event handler halfway through its state updates.
 */

export function readString(key: string, fallback: string): string {
  try {
    const value = window.localStorage.getItem(key)
    return value === null ? fallback : value
  } catch {
    return fallback
  }
}

export function writeString(key: string, value: string): boolean {
  try {
    window.localStorage.setItem(key, value)
    return true
  } catch {
    return false
  }
}

export function readFlag(key: string): boolean {
  return readString(key, '') === '1'
}

export function writeFlag(key: string, value: boolean): boolean {
  return writeString(key, value ? '1' : '0')
}

export function readJsonArray(key: string): unknown[] {
  const raw = readString(key, '')
  if (!raw) return []
  try {
    const parsed: unknown = JSON.parse(raw)
    return Array.isArray(parsed) ? parsed : []
  } catch {
    return []
  }
}

export function writeJson(key: string, value: unknown): boolean {
  try {
    return writeString(key, JSON.stringify(value))
  } catch {
    return false
  }
}

export function readStringArray(key: string): string[] {
  return readJsonArray(key).filter((item): item is string => typeof item === 'string')
}
