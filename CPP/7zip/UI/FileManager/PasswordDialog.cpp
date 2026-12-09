// PasswordDialog.cpp - Modern Win11 Mica Password Dialog for 7zG (ASCII-safe)

#include "StdAfx.h"

#include "PasswordDialog.h"
#ifndef Z7_SFX
#include "ModernWin32Style.h"
#endif

#ifdef Z7_LANG
#include "LangUtils.h"
#endif

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_PASSWORD_ENTER,
  IDX_PASSWORD_SHOW
};
#endif

void CPasswordDialog::ReadControls()
{
  _passwordEdit.GetText(Password);
  #ifdef Z7_SFX
  ShowPassword = IsButtonCheckedBool(IDX_PASSWORD_SHOW);
  #endif
}

void CPasswordDialog::SetTextSpec()
{
  _passwordEdit.SetPasswordChar(ShowPassword ? 0 : TEXT('\x2022'));
  _passwordEdit.SetText(Password);
  ::InvalidateRect(_passwordEdit, NULL, TRUE);
}

#ifndef Z7_SFX
void CPasswordDialog::ComputeLayout(int w, int h, int dpi)
{
  const int pad = NModernWin32::ScalePx(20, dpi);
  const int topBtn = NModernWin32::ScalePx(28, dpi);
  const int topY = NModernWin32::ScalePx(10, dpi);
  _rcClose = { w - pad - topBtn, topY, w - pad, topY + topBtn };

  const int inpY = NModernWin32::ScalePx(56, dpi);
  const int inpH = NModernWin32::ScalePx(38, dpi);
  const int eyeW = NModernWin32::ScalePx(52, dpi);
  _rcInputBox = { pad, inpY, w - pad, inpY + inpH };
  _rcEye = { _rcInputBox.right - eyeW - NModernWin32::ScalePx(4, dpi), inpY + NModernWin32::ScalePx(4, dpi),
             _rcInputBox.right - NModernWin32::ScalePx(4, dpi), inpY + inpH - NModernWin32::ScalePx(4, dpi) };

  if (!_clipPw.IsEmpty())
  {
    const int cy = inpY + inpH + NModernWin32::ScalePx(10, dpi);
    _rcClip = { pad, cy, w - pad, cy + NModernWin32::ScalePx(26, dpi) };
  }
  else
  {
    _rcClip = { 0, 0, 0, 0 };
  }

  const int btnH = NModernWin32::ScalePx(32, dpi);
  const int btnY = h - NModernWin32::ScalePx(18, dpi) - btnH;
  const int okW = NModernWin32::ScalePx(92, dpi);
  const int canW = NModernWin32::ScalePx(72, dpi);
  const int gap = NModernWin32::ScalePx(8, dpi);
  _rcOk     = { w - pad - okW, btnY, w - pad, btnY + btnH };
  _rcCancel = { _rcOk.left - gap - canW, btnY, _rcOk.left - gap, btnY + btnH };
}

int CPasswordDialog::HitTestBtn(int x, int y) const
{
  POINT pt = { x, y };
  if (::PtInRect(&_rcClose, pt)) return 1;
  if (::PtInRect(&_rcEye, pt)) return 2;
  if (!_clipPw.IsEmpty() && ::PtInRect(&_rcClip, pt)) return 3;
  if (::PtInRect(&_rcCancel, pt)) return 4;
  if (::PtInRect(&_rcOk, pt)) return 5;
  return 0;
}

bool CPasswordDialog::OnDestroy()
{
  if (_editBrush) { ::DeleteObject(_editBrush); _editBrush = NULL; }
  if (_editFont) { ::DeleteObject(_editFont); _editFont = NULL; }
  return false;
}

bool CPasswordDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
    case WM_ERASEBKGND:
      return true;

    case WM_CTLCOLOREDIT:
    {
      HDC hdc = (HDC)wParam;
      const NModernWin32::CThemePalette pal = NModernWin32::GetPalette(_modernDark);
      ::SetTextColor(hdc, pal.TextRef);
      ::SetBkColor(hdc, pal.SurfaceRef);
      if (!_editBrush)
        _editBrush = ::CreateSolidBrush(pal.SurfaceRef);
      ::SetWindowLongPtrW(*this, DWLP_MSGRESULT, (LONG_PTR)_editBrush);
      return true;
    }

    case WM_NCHITTEST:
    {
      POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
      ::ScreenToClient(*this, &pt);
      const int dpi = NModernWin32::GetDpiForWnd(*this);
      if (pt.y < NModernWin32::ScalePx(46, dpi) && HitTestBtn(pt.x, pt.y) == 0)
      {
        ::SetWindowLongPtrW(*this, DWLP_MSGRESULT, HTCAPTION);
        return true;
      }
      return false;
    }

    case WM_MOUSEMOVE:
    {
      const int hit = HitTestBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      if (hit != _hoverBtn)
      {
        _hoverBtn = hit;
        ::InvalidateRect(*this, NULL, FALSE);
      }
      TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, *this, 0 };
      ::TrackMouseEvent(&tme);
      return true;
    }

    case WM_MOUSELEAVE:
      if (_hoverBtn || _pressedBtn) { _hoverBtn = 0; _pressedBtn = 0; ::InvalidateRect(*this, NULL, FALSE); }
      return true;

    case WM_LBUTTONDOWN:
    {
      _pressedBtn = HitTestBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      if (_pressedBtn) { ::SetCapture(*this); ::InvalidateRect(*this, NULL, FALSE); return true; }
      return false;
    }

    case WM_LBUTTONUP:
    {
      const int was = _pressedBtn;
      _pressedBtn = 0;
      if (::GetCapture() == *this) ::ReleaseCapture();
      const int hit = HitTestBtn((int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam));
      ::InvalidateRect(*this, NULL, FALSE);
      if (was != 0 && was == hit)
      {
        if (hit == 1 || hit == 4) { End(IDCANCEL); return true; }
        if (hit == 2)
        {
          ReadControls();
          ShowPassword = !ShowPassword;
          SetTextSpec();
          ::SetFocus(_passwordEdit);
          ::InvalidateRect(*this, NULL, FALSE);
          return true;
        }
        if (hit == 3 && !_clipPw.IsEmpty())
        {
          Password = _clipPw;
          End(IDOK);
          return true;
        }
        if (hit == 5) { OnOK(); return true; }
      }
      return false;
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
        Gdiplus::Font noteFont(&ff, (float)NModernWin32::ScalePx(11, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        // Header: badge + title + close
        NModernWin32::DrawBrandBadge(g, (float)pad, (float)NModernWin32::ScalePx(14, dpi), (float)NModernWin32::ScalePx(20, dpi));
        Gdiplus::SolidBrush primBr(pal.TextPrimary);
        g.DrawString(L"\x8F93\x5165\x89E3\x538B\x5BC6\x7801", -1, &titleFont,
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

        // Rounded input frame
        Gdiplus::SolidBrush inpBr(pal.Surface);
        Gdiplus::Pen inpPen(pal.Accent, 1.4f);
        const float inpR = (float)NModernWin32::ScalePx(9, dpi);
        NModernWin32::FillRoundRect(g, (float)_rcInputBox.left, (float)_rcInputBox.top,
            (float)(_rcInputBox.right - _rcInputBox.left), (float)(_rcInputBox.bottom - _rcInputBox.top), inpR, inpBr);
        NModernWin32::DrawRoundRect(g, (float)_rcInputBox.left + 0.5f, (float)_rcInputBox.top + 0.5f,
            (float)(_rcInputBox.right - _rcInputBox.left) - 1.0f, (float)(_rcInputBox.bottom - _rcInputBox.top) - 1.0f, inpR, inpPen);

        // Eye toggle pill inside right of input
        NModernWin32::DrawPillButton(g, _rcEye,
            ShowPassword ? L"\x9690\x85CF" : L"\x663E\x793A",
            pal, 0, _hoverBtn == 2, _pressedBtn == 2, (float)NModernWin32::ScalePx(11, dpi));

        // Optional 1-click clipboard paste chip
        if (!_clipPw.IsEmpty())
        {
          Gdiplus::SolidBrush cbr(Gdiplus::Color(_hoverBtn == 3 ? 45 : 26, 0, 114, 245));
          NModernWin32::FillRoundRect(g, (float)_rcClip.left, (float)_rcClip.top,
              (float)(_rcClip.right - _rcClip.left), (float)(_rcClip.bottom - _rcClip.top),
              (float)NModernWin32::ScalePx(7, dpi), cbr);
          UString clipTxt = L"\x7C98\x8D34\x526A\x8D34\x677F\x300C" + _clipPw + L"\x300D\x5E76\x89E3\x9501";
          Gdiplus::SolidBrush abr(pal.Accent);
          g.DrawString(clipTxt, -1, &noteFont,
              Gdiplus::RectF((float)(_rcClip.left + NModernWin32::ScalePx(10, dpi)), (float)_rcClip.top,
                  (float)(_rcClip.right - _rcClip.left - NModernWin32::ScalePx(20, dpi)), (float)(_rcClip.bottom - _rcClip.top)),
              &sfLeft, &abr);
        }

        // Subtle footer hint
        const int noteY = _rcOk.top - NModernWin32::ScalePx(24, dpi);
        Gdiplus::SolidBrush mutBr(pal.TextMuted);
        g.DrawString(L"\x652F\x6301\x4E2D\x6587\x5BC6\x7801 \x00B7 \x89E3\x9501\x540E\x81EA\x52A8\x5B58\x5165\x5BC6\x7801\x672C", -1, &noteFont,
            Gdiplus::RectF((float)pad, (float)noteY, (float)(W - pad * 2), (float)NModernWin32::ScalePx(18, dpi)),
            &sfLeft, &mutBr);

        // Action pills
        const float bFont = (float)NModernWin32::ScalePx(12, dpi);
        NModernWin32::DrawPillButton(g, _rcCancel, L"\x53D6\x6D88", pal, 0, _hoverBtn == 4, _pressedBtn == 4, bFont);
        NModernWin32::DrawPillButton(g, _rcOk, L"\x786E\x8BA4\x89E3\x9501", pal, 1, _hoverBtn == 5, _pressedBtn == 5, bFont);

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

bool CPasswordDialog::OnInit()
{
  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_PASSWORD);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
  _passwordEdit.Attach(GetItem(IDE_PASSWORD_PASSWORD));

  #ifndef Z7_SFX
  NModernWin32::EnsureGdiPlus();
  _modernDark = NModernWin32::ResolveDarkMode();
  NModernWin32::ReadClipboardShort(_clipPw);

  LONG_PTR st = ::GetWindowLongPtrW(*this, GWL_STYLE);
  st &= ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME);
  st |= WS_POPUP | WS_CLIPCHILDREN;
  ::SetWindowLongPtrW(*this, GWL_STYLE, st);
  NModernWin32::ApplyWin11Frame(*this, _modernDark);

  HideItem(IDT_PASSWORD_ENTER);
  HideItem(IDX_PASSWORD_SHOW);
  HideItem(IDOK);
  HideItem(IDCANCEL);

  const int dpi = NModernWin32::GetDpiForWnd(*this);
  const int w = NModernWin32::ScalePx(380, dpi);
  const int h = NModernWin32::ScalePx(_clipPw.IsEmpty() ? 188 : 224, dpi);
  RECT wa = { 0, 0, 1280, 800 };
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  const int x = wa.left + (wa.right - wa.left - w) / 2;
  const int y = wa.top + (wa.bottom - wa.top - h) / 2;
  ::SetWindowPos(*this, NULL, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
  ComputeLayout(w, h, dpi);

  // Strip edit border & position cleanly inside our GDI+ rounded input box
  LONG_PTR est = ::GetWindowLongPtrW(_passwordEdit, GWL_STYLE);
  est &= ~WS_BORDER;
  ::SetWindowLongPtrW(_passwordEdit, GWL_STYLE, est);
  LONG_PTR eex = ::GetWindowLongPtrW(_passwordEdit, GWL_EXSTYLE);
  eex &= ~WS_EX_CLIENTEDGE;
  ::SetWindowLongPtrW(_passwordEdit, GWL_EXSTYLE, eex);

  _editFont = ::CreateFontW(-NModernWin32::ScalePx(14, dpi), 0, 0, 0, FW_NORMAL,
      FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
  if (_editFont)
    ::SendMessageW(_passwordEdit, WM_SETFONT, (WPARAM)_editFont, FALSE);

  const int ePadX = NModernWin32::ScalePx(12, dpi);
  const int ePadY = NModernWin32::ScalePx(9, dpi);
  ::SetWindowPos(_passwordEdit, NULL,
      _rcInputBox.left + ePadX, _rcInputBox.top + ePadY,
      (_rcEye.left - _rcInputBox.left) - ePadX - NModernWin32::ScalePx(6, dpi),
      (_rcInputBox.bottom - _rcInputBox.top) - ePadY * 2,
      SWP_NOZORDER | SWP_FRAMECHANGED);
  SetTextSpec();
  ::SetFocus(_passwordEdit);
  return false;
  #else
  CheckButton(IDX_PASSWORD_SHOW, ShowPassword);
  SetTextSpec();
  return CModalDialog::OnInit();
  #endif
}

bool CPasswordDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  if (buttonID == IDX_PASSWORD_SHOW)
  {
    ReadControls();
    SetTextSpec();
    return true;
  }
  return CDialog::OnButtonClicked(buttonID, buttonHWND);
}

void CPasswordDialog::OnOK()
{
  ReadControls();
  CModalDialog::OnOK();
}
