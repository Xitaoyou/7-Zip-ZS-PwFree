// ModernWin32Style.h - Shared Win11 Mica + GDI+ 60fps UI primitives for 7zG (ASCII-safe)

#ifndef ZIP7_INC_MODERN_WIN32_STYLE_H
#define ZIP7_INC_MODERN_WIN32_STYLE_H

#ifndef Z7_SFX

#include <stdio.h>
#include <Gdiplus.h>
#include "../../../Common/MyString.h"

namespace NModernWin32 {

inline void CenterOnOwnerMonitor(HWND dialog, HWND owner = NULL)
{
  if (!owner) owner = ::GetWindow(dialog, GW_OWNER);
  MONITORINFO info = {};
  info.cbSize = sizeof(info);
  RECT rect;
  if (!::GetMonitorInfoW(::MonitorFromWindow(owner ? owner : dialog,
      MONITOR_DEFAULTTONEAREST), &info) || !::GetWindowRect(dialog, &rect))
    return;
  const RECT &work = info.rcWork;
  const LONG x = work.left + (work.right - work.left - (rect.right - rect.left)) / 2;
  const LONG y = work.top + (work.bottom - work.top - (rect.bottom - rect.top)) / 2;
  ::SetWindowPos(dialog, NULL, x < work.left ? work.left : x,
      y < work.top ? work.top : y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

inline bool FlashIfOwnerInBackground(HWND dialog, HWND owner = NULL)
{
  if (!owner) owner = ::GetWindow(dialog, GW_OWNER);
  const HWND foreground = ::GetForegroundWindow();
  if (!owner || (foreground && ::GetAncestor(owner, GA_ROOTOWNER) ==
      ::GetAncestor(foreground, GA_ROOTOWNER)))
    return false;
  FLASHWINFO flash = { sizeof(FLASHWINFO), ::GetAncestor(owner, GA_ROOTOWNER),
      FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0 };
  ::FlashWindowEx(&flash);
  return true;
}

inline void PreventInitialActivation(UINT message, LPARAM param, bool &background)
{
  if (message == WM_WINDOWPOSCHANGING && background)
  {
    WINDOWPOS *position = (WINDOWPOS *)param;
    if (position->flags & SWP_SHOWWINDOW)
    {
      position->flags |= SWP_NOACTIVATE | SWP_NOZORDER;
      background = false;
    }
  }
}


struct CThemePalette
{
  bool IsDark;
  Gdiplus::Color Bg;
  Gdiplus::Color Surface;
  Gdiplus::Color SurfaceHover;
  Gdiplus::Color Border;
  Gdiplus::Color TextPrimary;
  Gdiplus::Color TextSecondary;
  Gdiplus::Color TextMuted;
  Gdiplus::Color Accent;
  Gdiplus::Color AccentHover;
  Gdiplus::Color Success;
  Gdiplus::Color Warning;
  Gdiplus::Color Danger;
  Gdiplus::Color TrackBg;
  COLORREF BgRef;
  COLORREF SurfaceRef;
  COLORREF TextRef;
};

inline void EnablePerMonitorDpiV2()
{
  HMODULE hUser = ::GetModuleHandleW(L"user32.dll");
  if (!hUser) return;
  typedef BOOL (WINAPI *PFN_SetProcessDpiAwarenessContext)(HANDLE);
  PFN_SetProcessDpiAwarenessContext pfn =
      (PFN_SetProcessDpiAwarenessContext)(void *)::GetProcAddress(hUser, "SetProcessDpiAwarenessContext");
  if (pfn && pfn((HANDLE)(INT_PTR)-4))
    return;
  typedef BOOL (WINAPI *PFN_SetProcessDPIAware)();
  PFN_SetProcessDPIAware pfnOld =
      (PFN_SetProcessDPIAware)(void *)::GetProcAddress(hUser, "SetProcessDPIAware");
  if (pfnOld) pfnOld();
}

inline void EnsureGdiPlus()
{
  static bool s_inited = false;
  static ULONG_PTR s_token = 0;
  if (!s_inited)
  {
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&s_token, &input, NULL) == Gdiplus::Ok)
      s_inited = true;
  }
}

inline int GetDpiForWnd(HWND hwnd)
{
  HMODULE hUser = ::GetModuleHandleW(L"user32.dll");
  if (hUser && hwnd)
  {
    typedef UINT (WINAPI *PFN_GetDpiForWindow)(HWND);
    PFN_GetDpiForWindow pfn = (PFN_GetDpiForWindow)(void *)::GetProcAddress(hUser, "GetDpiForWindow");
    if (pfn)
    {
      UINT d = pfn(hwnd);
      if (d >= 96) return (int)d;
    }
  }
  HDC hdc = ::GetDC(NULL);
  int d = 96;
  if (hdc)
  {
    d = ::GetDeviceCaps(hdc, LOGPIXELSX);
    ::ReleaseDC(NULL, hdc);
  }
  return d >= 96 ? d : 96;
}

inline int ScalePx(int px, int dpi)
{
  return ::MulDiv(px, dpi, 96);
}

inline bool IsSystemDarkMode()
{
  HKEY hk = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      0, KEY_READ, &hk) == ERROR_SUCCESS && hk)
  {
    DWORD val = 1, sz = sizeof(val), type = 0;
    const LONG r = ::RegQueryValueExW(hk, L"AppsUseLightTheme", NULL, &type, (LPBYTE)&val, &sz);
    ::RegCloseKey(hk);
    if (r == ERROR_SUCCESS && type == REG_DWORD)
      return (val == 0);
  }
  return false;
}

inline bool ResolveDarkMode()
{
  HKEY hk = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\UnlockZip", 0, KEY_READ, &hk) == ERROR_SUCCESS && hk)
  {
    wchar_t buf[32];
    DWORD sz = sizeof(buf), type = 0;
    const LONG r = ::RegQueryValueExW(hk, L"Theme", NULL, &type, (LPBYTE)buf, &sz);
    ::RegCloseKey(hk);
    if (r == ERROR_SUCCESS && type == REG_SZ)
    {
      if (wcscmp(buf, L"dark") == 0) return true;
      if (wcscmp(buf, L"light") == 0) return false;
    }
  }
  return IsSystemDarkMode();
}

inline CThemePalette GetPalette(bool isDark)
{
  CThemePalette p;
  p.IsDark = isDark;
  if (isDark)
  {
    p.Bg            = Gdiplus::Color(255, 24, 24, 29);
    p.Surface       = Gdiplus::Color(255, 36, 36, 44);
    p.SurfaceHover  = Gdiplus::Color(255, 48, 48, 58);
    p.Border        = Gdiplus::Color(255, 58, 58, 70);
    p.TextPrimary   = Gdiplus::Color(255, 244, 244, 248);
    p.TextSecondary = Gdiplus::Color(255, 184, 188, 198);
    p.TextMuted     = Gdiplus::Color(255, 130, 135, 148);
    p.Accent        = Gdiplus::Color(255, 37, 132, 255);
    p.AccentHover   = Gdiplus::Color(255, 64, 148, 255);
    p.Success       = Gdiplus::Color(255, 16, 185, 129);
    p.Warning       = Gdiplus::Color(255, 245, 158, 11);
    p.Danger        = Gdiplus::Color(255, 239, 68, 68);
    p.TrackBg       = Gdiplus::Color(255, 46, 48, 58);
    p.BgRef         = RGB(24, 24, 29);
    p.SurfaceRef    = RGB(36, 36, 44);
    p.TextRef       = RGB(244, 244, 248);
  }
  else
  {
    p.Bg            = Gdiplus::Color(255, 248, 249, 252);
    p.Surface       = Gdiplus::Color(255, 255, 255, 255);
    p.SurfaceHover  = Gdiplus::Color(255, 239, 242, 247);
    p.Border        = Gdiplus::Color(255, 224, 228, 236);
    p.TextPrimary   = Gdiplus::Color(255, 20, 23, 30);
    p.TextSecondary = Gdiplus::Color(255, 88, 96, 110);
    p.TextMuted     = Gdiplus::Color(255, 138, 146, 160);
    p.Accent        = Gdiplus::Color(255, 0, 114, 245);
    p.AccentHover   = Gdiplus::Color(255, 0, 98, 218);
    p.Success       = Gdiplus::Color(255, 16, 163, 108);
    p.Warning       = Gdiplus::Color(255, 217, 119, 6);
    p.Danger        = Gdiplus::Color(255, 220, 38, 38);
    p.TrackBg       = Gdiplus::Color(255, 228, 232, 240);
    p.BgRef         = RGB(248, 249, 252);
    p.SurfaceRef    = RGB(255, 255, 255);
    p.TextRef       = RGB(20, 23, 30);
  }
  return p;
}

inline void ApplyWin11Frame(HWND hwnd, bool isDark)
{
  HMODULE hDwm = ::LoadLibraryW(L"dwmapi.dll");
  if (!hDwm) return;
  typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
  PFN_DwmSetWindowAttribute pSet =
      (PFN_DwmSetWindowAttribute)(void *)::GetProcAddress(hDwm, "DwmSetWindowAttribute");
  if (pSet)
  {
    BOOL dark = isDark ? TRUE : FALSE;
    pSet(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2 /* DWMWCP_ROUND */;
    pSet(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    DWORD backdrop = 2 /* DWMSBT_MAINWINDOW (Mica) */;
    pSet(hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof(backdrop));
  }
  ::FreeLibrary(hDwm);
}

inline void AddRoundRect(Gdiplus::GraphicsPath &path, float x, float y, float w, float h, float r)
{
  float d = r * 2.0f;
  if (d > w) d = w;
  if (d > h) d = h;
  if (d < 0.5f)
  {
    path.AddRectangle(Gdiplus::RectF(x, y, w, h));
    return;
  }
  path.AddArc(x, y, d, d, 180.0f, 90.0f);
  path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
  path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
  path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

inline void FillRoundRect(Gdiplus::Graphics &g, float x, float y, float w, float h, float r, const Gdiplus::Brush &br)
{
  Gdiplus::GraphicsPath path;
  AddRoundRect(path, x, y, w, h, r);
  g.FillPath(&br, &path);
}

inline void DrawRoundRect(Gdiplus::Graphics &g, float x, float y, float w, float h, float r, const Gdiplus::Pen &pen)
{
  Gdiplus::GraphicsPath path;
  AddRoundRect(path, x, y, w, h, r);
  g.DrawPath(&pen, &path);
}

inline void DrawBrandBadge(Gdiplus::Graphics &g, float x, float y, float s)
{
  Gdiplus::LinearGradientBrush br(
      Gdiplus::PointF(x, y), Gdiplus::PointF(x + s, y + s),
      Gdiplus::Color(255, 0, 168, 255), Gdiplus::Color(255, 0, 102, 245));
  FillRoundRect(g, x, y, s, s, s * 0.28f, br);

  // Crisp white unlocked shackle + lock body
  Gdiplus::Pen shackle(Gdiplus::Color(255, 255, 255, 255), s * 0.095f);
  shackle.SetStartCap(Gdiplus::LineCapRound);
  shackle.SetEndCap(Gdiplus::LineCapRound);
  g.DrawArc(&shackle, x + s * 0.30f, y + s * 0.16f, s * 0.40f, s * 0.40f, 180.0f, 145.0f);

  Gdiplus::SolidBrush wh(Gdiplus::Color(255, 255, 255, 255));
  FillRoundRect(g, x + s * 0.24f, y + s * 0.44f, s * 0.52f, s * 0.38f, s * 0.10f, wh);

  Gdiplus::SolidBrush dot(Gdiplus::Color(255, 0, 114, 245));
  g.FillEllipse(&dot, x + s * 0.44f, y + s * 0.55f, s * 0.12f, s * 0.12f);
}

inline void DrawPillButton(Gdiplus::Graphics &g, const RECT &rc, const wchar_t *label,
    const CThemePalette &pal, int style, bool hovered, bool pressed, float fontPx)
{
  const float x = (float)rc.left;
  const float y = (float)rc.top;
  const float w = (float)(rc.right - rc.left);
  const float h = (float)(rc.bottom - rc.top);
  const float r = h * 0.32f;

  Gdiplus::Color fill = pal.Surface;
  Gdiplus::Color border = pal.Border;
  Gdiplus::Color fg = pal.TextPrimary;

  if (style == 1) // Primary accent
  {
    fill = pressed ? pal.AccentHover : (hovered ? pal.AccentHover : pal.Accent);
    border = fill;
    fg = Gdiplus::Color(255, 255, 255, 255);
  }
  else if (style == 2) // Subtle danger on hover
  {
    if (hovered || pressed)
    {
      fill = Gdiplus::Color(pal.IsDark ? 55 : 28, 239, 68, 68);
      border = Gdiplus::Color(pal.IsDark ? 120 : 90, 239, 68, 68);
      fg = pal.Danger;
    }
  }
  else // Secondary surface
  {
    if (hovered || pressed)
      fill = pal.SurfaceHover;
  }

  Gdiplus::SolidBrush fbr(fill);
  Gdiplus::Pen bpen(border, 1.0f);
  FillRoundRect(g, x, y, w, h, r, fbr);
  DrawRoundRect(g, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, r, bpen);

  Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
  Gdiplus::Font font(&ff, fontPx, style == 1 ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  Gdiplus::StringFormat sf;
  sf.SetAlignment(Gdiplus::StringAlignmentCenter);
  sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  Gdiplus::SolidBrush tbr(fg);
  g.DrawString(label, -1, &font, Gdiplus::RectF(x, y, w, h), &sf, &tbr);
}

inline UString FormatBytesShort(UInt64 bytes)
{
  wchar_t buf[64];
  const double b = (double)bytes;
  if (bytes >= 1073741824ULL)
    swprintf_s(buf, 64, L"%.2f GB", b / 1073741824.0);
  else if (bytes >= 1048576ULL)
    swprintf_s(buf, 64, L"%.1f MB", b / 1048576.0);
  else if (bytes >= 1024ULL)
    swprintf_s(buf, 64, L"%.0f KB", b / 1024.0);
  else
    swprintf_s(buf, 64, L"%llu B", (unsigned long long)bytes);
  return UString(buf);
}

inline UString FormatTimeShort(UInt64 sec)
{
  wchar_t buf[32];
  const unsigned h = (unsigned)(sec / 3600);
  const unsigned m = (unsigned)((sec % 3600) / 60);
  const unsigned s = (unsigned)(sec % 60);
  if (h > 0)
    swprintf_s(buf, 32, L"%u:%02u:%02u", h, m, s);
  else
    swprintf_s(buf, 32, L"%02u:%02u", m, s);
  return UString(buf);
}

inline bool ReadClipboardShort(UString &out)
{
  out.Empty();
  if (!::IsClipboardFormatAvailable(CF_UNICODETEXT)) return false;
  if (!::OpenClipboard(NULL)) return false;
  HANDLE h = ::GetClipboardData(CF_UNICODETEXT);
  if (h)
  {
    const wchar_t *p = (const wchar_t *)::GlobalLock(h);
    if (p)
    {
      UString s(p);
      ::GlobalUnlock(h);
      s.Trim();
      if (s.Len() >= 1 && s.Len() <= 32 &&
          s.Find(L'\r') < 0 && s.Find(L'\n') < 0 &&
          s.Find(L":\\") < 0 && s.Find(L"://") < 0)
      {
        out = s;
      }
    }
  }
  ::CloseClipboard();
  return !out.IsEmpty();
}

} // namespace NModernWin32

#endif // !Z7_SFX
#endif // ZIP7_INC_MODERN_WIN32_STYLE_H
