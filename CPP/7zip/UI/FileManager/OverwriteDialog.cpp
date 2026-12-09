// OverwriteDialog.cpp

#include "StdAfx.h"

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/FileFind.h"
#include "../../../Windows/PropVariantConv.h"
#include "../../../Windows/ResourceString.h"

#include "../../../Windows/Control/Static.h"

#include "FormatUtils.h"
#include "LangUtils.h"
#ifndef Z7_SFX
#include "ModernWin32Style.h"
#endif
#include "OverwriteDialog.h"

#include "PropertyNameRes.h"

using namespace NWindows;

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_OVERWRITE_HEADER,
  IDT_OVERWRITE_QUESTION_BEGIN,
  IDT_OVERWRITE_QUESTION_END,
  IDB_YES_TO_ALL,
  IDB_NO_TO_ALL,
  IDB_AUTO_RENAME
};
#endif

static const unsigned kCurrentFileNameSizeLimit = 72;

void COverwriteDialog::ReduceString(UString &s)
{
  const unsigned size =
#ifdef UNDER_CE
      !_isBig ? 30 : // kCurrentFileNameSizeLimit2
#endif
      kCurrentFileNameSizeLimit;

  if (s.Len() > size)
  {
    s.Delete(size / 2, s.Len() - size);
    s.Insert(size / 2, L" ... ");
  }
  if (!s.IsEmpty() && s.Back() == ' ')
  {
    // s += (wchar_t)(0x2423); // visible space
    s.InsertAtFront(L'\"');
    s.Add_Char('\"');
  }
}


void COverwriteDialog::SetItemIcon(unsigned iconID, HICON hIcon)
{
  NControl::CStatic staticContol;
  staticContol.Attach(GetItem(iconID));
  hIcon = staticContol.SetIcon(hIcon);
  if (hIcon)
    DestroyIcon(hIcon);
}

void AddSizeValue(UString &s, UInt64 value);
void AddSizeValue(UString &s, UInt64 value)
{
  {
    wchar_t sz[32];
    ConvertUInt64ToString(value, sz);
    s += MyFormatNew(IDS_FILE_SIZE, sz);
  }
  if (value >= (1 << 10))
  {
    char c;
          if (value >= ((UInt64)10 << 30)) { value >>= 30; c = 'G'; }
    else  if (value >=         (10 << 20)) { value >>= 20; c = 'M'; }
    else                                   { value >>= 10; c = 'K'; }
    s += " : ";
    s.Add_UInt64(value);
    s.Add_Space();
    s.Add_Char(c);
    s += "iB";
  }
}


void COverwriteDialog::SetFileInfoControl(
    const NOverwriteDialog::CFileInfo &fileInfo,
    unsigned textID,
    unsigned iconID,
    unsigned iconID_2)
{
  {
    const UString &path = fileInfo.Path;
    const int slashPos = path.ReverseFind_PathSepar();
    UString s = path.Left((unsigned)(slashPos + 1));
    ReduceString(s);
    s.Add_LF();
    {
      UString s2 = path.Ptr((unsigned)(slashPos + 1));
      ReduceString(s2);
      s += s2;
    }
    s.Add_LF();
    if (fileInfo.Size_IsDefined)
      AddSizeValue(s, fileInfo.Size);
    s.Add_LF();
    if (fileInfo.Time_IsDefined)
    {
      AddLangString(s, IDS_PROP_MTIME);
      s += ": ";
      char t[64];
      ConvertUtcFileTimeToString(fileInfo.Time, t);
      s += t;
    }
    SetItemText(textID, s);
  }
/*
  SHGetFileInfo():
    DOCs: If uFlags does not contain SHGFI_EXETYPE or SHGFI_SYSICONINDEX,
          the return value is nonzero if successful, or zero otherwise.
    We don't use SHGFI_EXETYPE or SHGFI_SYSICONINDEX here.
  win10: we call with SHGFI_ICON flag set.
    it returns 0: if error : (shFileInfo::*) members are not set.
    it returns non_0, if successful, and retrieve:
      { shFileInfo.hIcon != NULL : the handle to icon (must be destroyed by our code)
        shFileInfo.iIcon is index of the icon image within the system image list.
      }
  Note:
    If we send path to ".exe" file,
    SHGFI_USEFILEATTRIBUTES flag is ignored, and it tries to open file.
    and return icon from that exe file.
    So we still need to reduce path, if want to get raw icon of exe file.
    
  if (name.Len() >= MAX_PATH))
  {
    it can return:
      return 0.
      return 1 and:
        { shFileInfo.hIcon != NULL : is some default icon for file
          shFileInfo.iIcon == 0
        }
    return results (0 or 1) can depend from:
      - unicode/non-unicode
      - (SHGFI_USEFILEATTRIBUTES) flag
      - exact file extension (.exe).
  }
*/
  int iconIndex = -1;
  for (unsigned i = 0; i < 2; i++)
  {
    CSysString name = GetSystemString(fileInfo.Path);
    if (i != 0)
    {
      if (!fileInfo.Is_FileSystemFile)
        break;
      if (name.Len() < 4 ||
          (!StringsAreEqualNoCase_Ascii(name.RightPtr(4), ".exe") &&
           !StringsAreEqualNoCase_Ascii(name.RightPtr(4), ".ico")))
        break;
      // if path for ".exe" file is long, it returns default icon (shFileInfo.iIcon == 0).
      // We don't want to show that default icon.
      // But we will check for default icon later instead of MAX_PATH check here.
      // if (name.Len() >= MAX_PATH) break; // optional
    }
    else
    {
      // we need only file extension with dot
      const int separ = name.ReverseFind_PathSepar();
      name.DeleteFrontal((unsigned)(separ + 1));
      // if (name.Len() >= MAX_PATH)
      {
        const int dot = name.ReverseFind_Dot();
        if (dot >= 0)
          name.DeleteFrontal((unsigned)dot);
        // else name.Empty(); to set default name below
      }
      // name.Empty(); // for debug
    }

    if (name.IsEmpty())
    {
      // If we send empty name, SHGetFileInfo() returns some strange icon.
      // So we use common dummy name without extension,
      // and SHGetFileInfo() will return default icon (iIcon == 0)
      name = "__file__";
    }

    DWORD attrib = FILE_ATTRIBUTE_ARCHIVE;
    if (fileInfo.Is_FileSystemFile)
    {
      NFile::NFind::CFileInfo fi;
      if (fi.Find(us2fs(fileInfo.Path)) && !fi.IsAltStream && !fi.IsDir())
        attrib = fi.Attrib;
    }

    SHFILEINFO shFileInfo;
    // ZeroMemory(&shFileInfo, sizeof(shFileInfo)); // optional
    shFileInfo.hIcon = NULL; // optional
    shFileInfo.iIcon = -1;   // optional
    // memset(&shFileInfo, 1, sizeof(shFileInfo)); // for debug
    const DWORD_PTR res = ::SHGetFileInfo(name, attrib,
        &shFileInfo, sizeof(shFileInfo),
        SHGFI_ICON | SHGFI_LARGEICON | SHGFI_SHELLICONSIZE |
        // (i == 0 ? SHGFI_USEFILEATTRIBUTES : 0)
        SHGFI_USEFILEATTRIBUTES
        // we use SHGFI_USEFILEATTRIBUTES for second icon, because
        // it still returns real icon from exe files
        );
    if (res && shFileInfo.hIcon)
    {
      // we don't show second icon, if icon index (iIcon) is same
      // as first icon index of first shown icon (exe file without icon)
      if (   shFileInfo.iIcon >= 0
          && shFileInfo.iIcon != iconIndex
          && (shFileInfo.iIcon != 0 || i == 0)) // we don't want default icon for second icon
      {
        iconIndex = shFileInfo.iIcon;
        SetItemIcon(i == 0 ? iconID : iconID_2, shFileInfo.hIcon);
      }
      else
        DestroyIcon(shFileInfo.hIcon);
    }
  }
}



bool COverwriteDialog::OnInit()
{
  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_OVERWRITE);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
  SetFileInfoControl(OldFileInfo,
      IDT_OVERWRITE_OLD_FILE_SIZE_TIME,
      IDI_OVERWRITE_OLD_FILE,
      IDI_OVERWRITE_OLD_FILE_2);
  SetFileInfoControl(NewFileInfo,
      IDT_OVERWRITE_NEW_FILE_SIZE_TIME,
      IDI_OVERWRITE_NEW_FILE,
      IDI_OVERWRITE_NEW_FILE_2);
  NormalizePosition();

  if (!ShowExtraButtons)
  {
    HideItem(IDB_YES_TO_ALL);
    HideItem(IDB_NO_TO_ALL);
    HideItem(IDB_AUTO_RENAME);
  }

  if (DefaultButton_is_NO)
  {
    PostMsg(DM_SETDEFID, IDNO);
    HWND h = GetItem(IDNO);
    PostMsg(WM_NEXTDLGCTL, (WPARAM)h, TRUE);
    // ::SetFocus(h);
  }

#ifndef Z7_SFX
  NModernWin32::EnsureGdiPlus();
  _modernDark = NModernWin32::ResolveDarkMode();

  LONG_PTR st = ::GetWindowLongPtrW(*this, GWL_STYLE);
  st &= ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME);
  st |= WS_POPUP | WS_CLIPCHILDREN;
  ::SetWindowLongPtrW(*this, GWL_STYLE, st);
  NModernWin32::ApplyWin11Frame(*this, _modernDark);

  const UINT hideIds[] = {
    IDT_OVERWRITE_HEADER, IDT_OVERWRITE_QUESTION_BEGIN, IDT_OVERWRITE_QUESTION_END,
    IDT_OVERWRITE_OLD_FILE_SIZE_TIME, IDT_OVERWRITE_NEW_FILE_SIZE_TIME,
    IDI_OVERWRITE_OLD_FILE, IDI_OVERWRITE_OLD_FILE_2,
    IDI_OVERWRITE_NEW_FILE, IDI_OVERWRITE_NEW_FILE_2,
    IDYES, IDNO, IDB_YES_TO_ALL, IDB_NO_TO_ALL, IDB_AUTO_RENAME, IDCANCEL
  };
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(hideIds); i++)
    HideItem((int)hideIds[i]);

  const int dpi = NModernWin32::GetDpiForWnd(*this);
  const int w = NModernWin32::ScalePx(564, dpi);
  const int h = NModernWin32::ScalePx(264, dpi);
  RECT wa = { 0, 0, 1280, 800 };
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  const int x = wa.left + (wa.right - wa.left - w) / 2;
  const int y = wa.top + (wa.bottom - wa.top - h) / 2;
  ::SetWindowPos(*this, NULL, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
  ComputeModernLayout(w, h, dpi);
  return CModalDialog::OnInit();
#else
  return CModalDialog::OnInit();
#endif
}

#ifndef Z7_SFX
void COverwriteDialog::ComputeModernLayout(int w, int h, int dpi)
{
  const int pad = NModernWin32::ScalePx(20, dpi);
  const int topBtn = NModernWin32::ScalePx(28, dpi);
  const int topY = NModernWin32::ScalePx(10, dpi);
  _rcClose = { w - pad - topBtn, topY, w - pad, topY + topBtn };

  const int btnH = NModernWin32::ScalePx(32, dpi);
  const int btnY = h - NModernWin32::ScalePx(18, dpi) - btnH;
  const int gap = NModernWin32::ScalePx(8, dpi);
  if (ArchiveConflictMode)
  {
    const int wRename = NModernWin32::ScalePx(124, dpi);
    const int wYes    = NModernWin32::ScalePx(84, dpi);
    const int wCancel = NModernWin32::ScalePx(68, dpi);
    _rcRename = { w - pad - wRename, btnY, w - pad, btnY + btnH };
    _rcYes    = { _rcRename.left - gap - wYes, btnY, _rcRename.left - gap, btnY + btnH };
    _rcCancel = { _rcYes.left - gap - wCancel, btnY, _rcYes.left - gap, btnY + btnH };
    _rcYesAll = { 0, 0, 0, 0 };
    _rcNo     = { 0, 0, 0, 0 };
    _rcNoAll  = { 0, 0, 0, 0 };
    return;
  }
  const int wCancel = NModernWin32::ScalePx(60, dpi);
  const int wRename = NModernWin32::ScalePx(84, dpi);
  const int wNoAll  = NModernWin32::ScalePx(76, dpi);
  const int wNo     = NModernWin32::ScalePx(60, dpi);
  const int wYes    = NModernWin32::ScalePx(64, dpi);
  const int wYesAll = NModernWin32::ScalePx(76, dpi);

  _rcCancel = { w - pad - wCancel, btnY, w - pad, btnY + btnH };
  _rcRename = { _rcCancel.left - NModernWin32::ScalePx(7, dpi) - wRename, btnY, _rcCancel.left - NModernWin32::ScalePx(7, dpi), btnY + btnH };
  _rcNoAll  = { _rcRename.left - NModernWin32::ScalePx(7, dpi) - wNoAll, btnY, _rcRename.left - NModernWin32::ScalePx(7, dpi), btnY + btnH };
  _rcNo     = { _rcNoAll.left - NModernWin32::ScalePx(7, dpi) - wNo, btnY, _rcNoAll.left - NModernWin32::ScalePx(7, dpi), btnY + btnH };
  _rcYes    = { _rcNo.left - NModernWin32::ScalePx(7, dpi) - wYes, btnY, _rcNo.left - NModernWin32::ScalePx(7, dpi), btnY + btnH };
  _rcYesAll = { pad, btnY, pad + wYesAll, btnY + btnH };
}

int COverwriteDialog::HitTestModernBtn(int x, int y) const
{
  POINT pt = { x, y };
  if (::PtInRect(&_rcClose, pt)) return 1;
  if (ArchiveConflictMode)
  {
    if (::PtInRect(&_rcYes, pt)) return 3;
    if (::PtInRect(&_rcRename, pt)) return 6;
    if (::PtInRect(&_rcCancel, pt)) return 7;
    return 0;
  }
  if (ShowExtraButtons && ::PtInRect(&_rcYesAll, pt)) return 2;
  if (::PtInRect(&_rcYes, pt)) return 3;
  if (::PtInRect(&_rcNo, pt)) return 4;
  if (ShowExtraButtons && ::PtInRect(&_rcNoAll, pt)) return 5;
  if (ShowExtraButtons && ::PtInRect(&_rcRename, pt)) return 6;
  if (::PtInRect(&_rcCancel, pt)) return 7;
  return 0;
}

bool COverwriteDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
    case WM_ERASEBKGND:
      return true;

    case WM_NCHITTEST:
    {
      POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
      ::ScreenToClient(*this, &pt);
      const int dpi = NModernWin32::GetDpiForWnd(*this);
      if (pt.y < NModernWin32::ScalePx(46, dpi) && HitTestModernBtn(pt.x, pt.y) == 0)
      {
        ::SetWindowLongPtrW(*this, DWLP_MSGRESULT, HTCAPTION);
        return true;
      }
      return false;
    }

    case WM_MOUSEMOVE:
    {
      const int hit = HitTestModernBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      if (hit != _hoverBtn) { _hoverBtn = hit; ::InvalidateRect(*this, NULL, FALSE); }
      TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, *this, 0 };
      ::TrackMouseEvent(&tme);
      return true;
    }

    case WM_MOUSELEAVE:
      if (_hoverBtn || _pressedBtn) { _hoverBtn = 0; _pressedBtn = 0; ::InvalidateRect(*this, NULL, FALSE); }
      return true;

    case WM_LBUTTONDOWN:
    {
      _pressedBtn = HitTestModernBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      if (_pressedBtn) { ::SetCapture(*this); ::InvalidateRect(*this, NULL, FALSE); return true; }
      return false;
    }

    case WM_LBUTTONUP:
    {
      const int was = _pressedBtn;
      _pressedBtn = 0;
      if (::GetCapture() == *this) ::ReleaseCapture();
      const int hit = HitTestModernBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      ::InvalidateRect(*this, NULL, FALSE);
      if (was != 0 && was == hit)
      {
        if (hit == 1 || hit == 7) End(IDCANCEL);
        else if (hit == 2) End(IDB_YES_TO_ALL);
        else if (hit == 3) End(IDYES);
        else if (hit == 4) End(IDNO);
        else if (hit == 5) End(IDB_NO_TO_ALL);
        else if (hit == 6) End(IDB_AUTO_RENAME);
        return true;
      }
      return false;
    }

    case 0x02E0: // WM_DPICHANGED
    {
      const RECT *prc = (const RECT *)lParam;
      const int dpi = HIWORD(wParam);
      if (prc)
      {
        const int w = prc->right - prc->left;
        const int h = prc->bottom - prc->top;
        ::SetWindowPos(*this, NULL, prc->left, prc->top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        ComputeModernLayout(w, h, dpi);
        ::InvalidateRect(*this, NULL, FALSE);
      }
      return true;
    }

    case WM_PAINT:
    {
      PAINTSTRUCT ps;
      HDC hdc = ::BeginPaint(*this, &ps);
      RECT rc;
      ::GetClientRect(*this, &rc);
      const int W = rc.right, H = rc.bottom;
      if (W > 0 && H > 0)
      {
        const int dpi = NModernWin32::GetDpiForWnd(*this);
        const NModernWin32::CThemePalette pal = NModernWin32::GetPalette(_modernDark);
        const int pad = NModernWin32::ScalePx(20, dpi);

        Gdiplus::Bitmap bmp(W, H, PixelFormat32bppPARGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        g.Clear(pal.Bg);
        Gdiplus::Pen outerPen(pal.Border, 1.0f);
        NModernWin32::DrawRoundRect(g, 0.5f, 0.5f, (float)(W - 1), (float)(H - 1), (float)NModernWin32::ScalePx(10, dpi), outerPen);

        Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
        Gdiplus::Font titleFont(&ff, (float)NModernWin32::ScalePx(14, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font lblFont(&ff, (float)NModernWin32::ScalePx(11, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font bodyFont(&ff, (float)NModernWin32::ScalePx(11, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        // Header
        NModernWin32::DrawBrandBadge(g, (float)pad, (float)NModernWin32::ScalePx(14, dpi), (float)NModernWin32::ScalePx(20, dpi));
        Gdiplus::SolidBrush primBr(pal.TextPrimary);
        const wchar_t *hdrText = ArchiveConflictMode
            ? L"\x76EE\x6807\x538B\x7F29\x5305\x5DF2\x5B58\x5728\xFF0C\x5982\x4F55\x5904\x7406\xFF1F"
            : L"\x76EE\x6807\x6587\x4EF6\x5DF2\x5B58\x5728\xFF0C\x662F\x5426\x8986\x76D6\xFF1F";
        g.DrawString(hdrText, -1, &titleFont,
            Gdiplus::RectF((float)(pad + NModernWin32::ScalePx(28, dpi)), (float)NModernWin32::ScalePx(10, dpi),
                (float)(W - pad * 2 - NModernWin32::ScalePx(60, dpi)), (float)NModernWin32::ScalePx(28, dpi)),
            &sfLeft, &primBr);

        if (_hoverBtn == 1)
        {
          Gdiplus::SolidBrush hb(Gdiplus::Color(220, 232, 17, 35));
          NModernWin32::FillRoundRect(g, (float)_rcClose.left, (float)_rcClose.top,
              (float)(_rcClose.right - _rcClose.left), (float)(_rcClose.bottom - _rcClose.top),
              (float)NModernWin32::ScalePx(6, dpi), hb);
        }
        {
          Gdiplus::Pen cp(_hoverBtn == 1 ? Gdiplus::Color(255, 255, 255, 255) : pal.TextSecondary, 1.4f);
          const float cx = (_rcClose.left + _rcClose.right) * 0.5f;
          const float cy = (_rcClose.top + _rcClose.bottom) * 0.5f;
          const float hs = (float)NModernWin32::ScalePx(4, dpi);
          g.DrawLine(&cp, cx - hs, cy - hs, cx + hs, cy + hs);
          g.DrawLine(&cp, cx + hs, cy - hs, cx - hs, cy + hs);
        }

        // Side-by-side comparison cards
        const int cardY = NModernWin32::ScalePx(56, dpi);
        const int cardH = NModernWin32::ScalePx(124, dpi);
        const int cGap = NModernWin32::ScalePx(12, dpi);
        const float cardW = (float)(W - pad * 2 - cGap) * 0.5f;
        const float cardR = (float)NModernWin32::ScalePx(10, dpi);

        auto drawFileCard = [&](float x, const wchar_t *badge, bool accent, const NOverwriteDialog::CFileInfo &fi) {
          Gdiplus::SolidBrush cbr(pal.Surface);
          Gdiplus::Pen cpen(accent ? pal.Accent : pal.Border, 1.0f);
          NModernWin32::FillRoundRect(g, x, (float)cardY, cardW, (float)cardH, cardR, cbr);
          NModernWin32::DrawRoundRect(g, x + 0.5f, (float)cardY + 0.5f, cardW - 1.0f, (float)cardH - 1.0f, cardR, cpen);

          const float ip = (float)NModernWin32::ScalePx(12, dpi);
          Gdiplus::SolidBrush tagBr(accent ? pal.Accent : pal.TextMuted);
          g.DrawString(badge, -1, &lblFont,
              Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(12, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(18, dpi)),
              &sfLeft, &tagBr);

          const int sl = fi.Path.ReverseFind_PathSepar();
          const UString name = (sl >= 0) ? fi.Path.Ptr((unsigned)(sl + 1)) : fi.Path;
          g.DrawString(name, -1, &lblFont,
              Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(36, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(20, dpi)),
              &sfLeft, &primBr);

          if (ArchiveConflictMode && accent)
          {
            Gdiplus::SolidBrush secBr(pal.TextSecondary);
            g.DrawString(L"\x4FDD\x7559\x539F\x6709\x538B\x7F29\x5305\x4E0D\x8986\x76D6", -1, &bodyFont,
                Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(66, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(18, dpi)),
                &sfLeft, &secBr);
            Gdiplus::SolidBrush mutBr(pal.TextMuted);
            g.DrawString(L"\x65B0\x5EFA\x65F6\x81EA\x52A8\x987A\x5EF6\x62EC\x53F7\x7F16\x53F7", -1, &bodyFont,
                Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(90, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(18, dpi)),
                &sfLeft, &mutBr);
          }
          else
          {
            UString szLine = L"\x5927\x5C0F\xFF1A";
            szLine += fi.Size_IsDefined ? NModernWin32::FormatBytesShort(fi.Size) : UString(L"--");
            Gdiplus::SolidBrush secBr(pal.TextSecondary);
            g.DrawString(szLine, -1, &bodyFont,
                Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(66, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(18, dpi)),
                &sfLeft, &secBr);

            UString tmLine = L"\x65F6\x95F4\xFF1A";
            if (fi.Time_IsDefined)
            {
              char tbuf[64];
              ConvertUtcFileTimeToString(fi.Time, tbuf);
              tmLine += GetUnicodeString(tbuf);
            }
            else tmLine += L"--";
            Gdiplus::SolidBrush mutBr(pal.TextMuted);
            g.DrawString(tmLine, -1, &bodyFont,
                Gdiplus::RectF(x + ip, (float)(cardY + NModernWin32::ScalePx(90, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(18, dpi)),
                &sfLeft, &mutBr);
          }
        };

        drawFileCard((float)pad,
            ArchiveConflictMode ? L"\x5DF2\x6709\x538B\x7F29\x5305" : L"\x5DF2\x6709\x6587\x4EF6",
            false, OldFileInfo);
        drawFileCard((float)pad + cardW + cGap,
            ArchiveConflictMode ? L"\x5EFA\x8BAE\x81EA\x52A8\x91CD\x547D\x540D" : L"\x538B\x7F29\x5305\x4E2D\x6587\x4EF6",
            true, NewFileInfo);

        const float bFont = (float)NModernWin32::ScalePx(11, dpi);
        if (ArchiveConflictMode)
        {
          NModernWin32::DrawPillButton(g, _rcCancel, L"\x53D6\x6D88", pal, 2, _hoverBtn == 7, _pressedBtn == 7, bFont);
          NModernWin32::DrawPillButton(g, _rcYes, L"\x8986\x76D6\x91CD\x5EFA", pal, 0, _hoverBtn == 3, _pressedBtn == 3, bFont);
          NModernWin32::DrawPillButton(g, _rcRename, L"\x81EA\x52A8\x91CD\x547D\x540D (2)", pal, 1, _hoverBtn == 6, _pressedBtn == 6, bFont);
        }
        else
        {
          if (ShowExtraButtons)
            NModernWin32::DrawPillButton(g, _rcYesAll, L"\x5168\x90E8\x8986\x76D6", pal, 0, _hoverBtn == 2, _pressedBtn == 2, bFont);
          NModernWin32::DrawPillButton(g, _rcYes, L"\x8986\x76D6", pal, 1, _hoverBtn == 3, _pressedBtn == 3, bFont);
          NModernWin32::DrawPillButton(g, _rcNo, L"\x8DF3\x8FC7", pal, 0, _hoverBtn == 4, _pressedBtn == 4, bFont);
          if (ShowExtraButtons)
            NModernWin32::DrawPillButton(g, _rcNoAll, L"\x5168\x90E8\x8DF3\x8FC7", pal, 0, _hoverBtn == 5, _pressedBtn == 5, bFont);
          if (ShowExtraButtons)
            NModernWin32::DrawPillButton(g, _rcRename, L"\x81EA\x52A8\x91CD\x547D\x540D", pal, 0, _hoverBtn == 6, _pressedBtn == 6, bFont);
          NModernWin32::DrawPillButton(g, _rcCancel, L"\x53D6\x6D88", pal, 2, _hoverBtn == 7, _pressedBtn == 7, bFont);
        }

        Gdiplus::Graphics screenG(hdc);
        screenG.DrawImage(&bmp, 0, 0);
      }
      ::EndPaint(*this, &ps);
      return true;
    }
  }
  return CModalDialog::OnMessage(message, wParam, lParam);
}
#endif

bool COverwriteDialog::OnDestroy()
{
  SetItemIcon(IDI_OVERWRITE_OLD_FILE, NULL);
  SetItemIcon(IDI_OVERWRITE_OLD_FILE_2, NULL);
  SetItemIcon(IDI_OVERWRITE_NEW_FILE, NULL);
  SetItemIcon(IDI_OVERWRITE_NEW_FILE_2, NULL);
  return false; // we return (false) to perform default dialog operation
}

bool COverwriteDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  switch (buttonID)
  {
    case IDYES:
    case IDNO:
    case IDB_YES_TO_ALL:
    case IDB_NO_TO_ALL:
    case IDB_AUTO_RENAME:
      End((INT_PTR)buttonID);
      return true;
  }
  return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
}
