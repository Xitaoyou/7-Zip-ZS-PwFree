// PasswordDialog.cpp - Unified 4-Layer PM Unlock Dialog for 7zG (ASCII-safe)

#include "StdAfx.h"

#include "PasswordDialog.h"
#ifndef Z7_SFX
#include "ModernWin32Style.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/UTFConvert.h"
#include "../../../Windows/FileFind.h"
#ifdef Z7_PWFREE
#include "../Common/PwFree/PwFree.h"
#include "../Common/PwFree/PwFreeVault.h"
#include "../Common/PwFree/PwFreeCommunity.h"
#include "../Common/PwFree/PwFreeSettings.h"
#include "../Common/PwFree/PwFreeVerify.h"
#endif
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

#ifndef Z7_SFX
static const UINT_PTR kUnlockTimer = 1;

struct CPasswordUnlockRequest
{
  UInt64 Generation;
  int Mode;
  UString ArcPath;
  std::shared_ptr<std::atomic<bool> > Cancel;
  std::atomic<bool> Ready;
  bool Found;
  bool FromCommunity;
  UString Password;

  CPasswordUnlockRequest(UInt64 generation, int mode, const UString &path,
      const std::shared_ptr<std::atomic<bool> > &cancel):
      Generation(generation), Mode(mode), ArcPath(path), Cancel(cancel),
      Ready(false), Found(false), FromCommunity(false) {}
};

static void UnlockDialogWorker(CPasswordUnlockRequest &request)
{
  #ifdef Z7_PWFREE
  if (!request.ArcPath.IsEmpty() && !request.Cancel->load())
  {
    if (request.Mode == 1)
    {
      if (!NPwFree::GetSettings().CanUseCloud())
        return;
      CObjectVector<UString> cands;
      if (NPwFree::Community_LookupByPrefix(us2fs(request.ArcPath), cands) && !cands.IsEmpty())
      {
        NPwFree::IVerify *ver = NPwFree::CreateVerifier(us2fs(request.ArcPath), (UInt32)(Int32)-1);
        for (unsigned i = 0; i < cands.Size(); i++)
        {
          if (request.Cancel->load()) break;
          AString utf8;
          ConvertUnicodeToUTF8(cands[i], utf8);
          if (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()))
          {
            request.Found = true;
            request.FromCommunity = true;
            request.Password = cands[i];
            break;
          }
        }
        delete ver;
      }
      if (!request.Found && !request.Cancel->load())
      {
        NWindows::NFile::NFind::CFileInfo fi;
        UInt64 fsize = 0, fmtime = 0;
        if (fi.Find(us2fs(request.ArcPath)))
        {
          fsize = fi.Size;
          fmtime = ((UInt64)fi.MTime.dwHighDateTime << 32) | fi.MTime.dwLowDateTime;
        }
        NPwFree::CRequest req;
        FString fp = us2fs(request.ArcPath);
        req.ArcPath = &fp;
        req.Size = fsize;
        req.MTime = fmtime;
        req.FormatIndex = (UInt32)(Int32)-1;
        req.HeadersEncrypted = true;
        NPwFree::CAnswer ans;
        if (NPwFree::Resolve(req, ans, request.Cancel.get()) == S_OK && !ans.Password.IsEmpty())
        {
          request.Found = true;
          request.FromCommunity = (ans.ProviderName == "Community");
          request.Password = ans.Password;
        }
      }
    }
    else
    {
      NWindows::NFile::NFind::CFileInfo fi;
      UInt64 fsize = 0, fmtime = 0;
      if (fi.Find(us2fs(request.ArcPath)))
      {
        fsize = fi.Size;
        fmtime = ((UInt64)fi.MTime.dwHighDateTime << 32) | fi.MTime.dwLowDateTime;
      }
      NPwFree::CRequest req;
      FString fp = us2fs(request.ArcPath);
      req.ArcPath = &fp;
      req.Size = fsize;
      req.MTime = fmtime;
      req.FormatIndex = (UInt32)(Int32)-1;
      req.HeadersEncrypted = true;
      NPwFree::CAnswer ans;
      if (NPwFree::ResolveLocal(req, ans, request.Cancel.get()) == S_OK && !ans.Password.IsEmpty())
      {
        request.Found = true;
        request.Password = ans.Password;
      }
    }
  }
  #endif

}

static DWORD WINAPI UnlockDialogWorkerProc(LPVOID param)
{
  std::unique_ptr<std::shared_ptr<CPasswordUnlockRequest> > arg(
      static_cast<std::shared_ptr<CPasswordUnlockRequest> *>(param));
  CPasswordUnlockRequest &request = **arg;
  try
  {
    UnlockDialogWorker(request);
  }
  catch (...)
  {
    request.Found = false;
  }
  request.Ready.store(true, std::memory_order_release);
  return 0;
}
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

  const int inpY = NModernWin32::ScalePx(62, dpi);
  const int inpH = NModernWin32::ScalePx(38, dpi);
  const int vW = NModernWin32::ScalePx(36, dpi);
  const int eW = NModernWin32::ScalePx(30, dpi);
  const int bGap = NModernWin32::ScalePx(4, dpi);
  _rcInputBox = { pad, inpY, w - pad, inpY + inpH };
  _rcVault = { _rcInputBox.right - vW - bGap, inpY + bGap, _rcInputBox.right - bGap, inpY + inpH - bGap };
  _rcEye   = { _rcVault.left - eW - bGap, inpY + bGap, _rcVault.left - bGap, inpY + inpH - bGap };

  const int nextY = inpY + inpH + NModernWin32::ScalePx(10, dpi);

  // Layer 3: Divider + 3 equal-width action cards
  const int cardsY = nextY + NModernWin32::ScalePx(22, dpi);
  const int cardsH = NModernWin32::ScalePx(54, dpi);
  const int cGap = NModernWin32::ScalePx(8, dpi);
  const int cW = (w - pad * 2 - cGap * 2) / 3;
  _rcCloud   = { pad, cardsY, pad + cW, cardsY + cardsH };
  _rcLocal   = { _rcCloud.right + cGap, cardsY, _rcCloud.right + cGap + cW, cardsY + cardsH };
  _rcRecover = { _rcLocal.right + cGap, cardsY, w - pad, cardsY + cardsH };

  _rcStatus = { pad, cardsY + cardsH + NModernWin32::ScalePx(6, dpi), w - pad, cardsY + cardsH + NModernWin32::ScalePx(26, dpi) };

  if (_advOpen)
  {
    const int advY = cardsY + cardsH + NModernWin32::ScalePx(28, dpi);
    const int rowH = NModernWin32::ScalePx(22, dpi);
    _rcSaveVault   = { pad, advY, w - pad, advY + rowH };
    if (_communityEnabled)
      _rcSkipContrib = { pad, advY + rowH + NModernWin32::ScalePx(4, dpi), w - pad, advY + rowH * 2 + NModernWin32::ScalePx(4, dpi) };
    else
      _rcSkipContrib = { 0, 0, 0, 0 };
  }
  else
  {
    _rcSaveVault = { 0, 0, 0, 0 };
    _rcSkipContrib = { 0, 0, 0, 0 };
  }

  const int btnH = NModernWin32::ScalePx(32, dpi);
  const int btnY = h - NModernWin32::ScalePx(16, dpi) - btnH;
  const int okW = NModernWin32::ScalePx(92, dpi);
  const int canW = NModernWin32::ScalePx(72, dpi);
  _rcAdvToggle = { pad, btnY + NModernWin32::ScalePx(4, dpi), pad + NModernWin32::ScalePx(62, dpi), btnY + btnH - NModernWin32::ScalePx(4, dpi) };
  _rcOk     = { w - pad - okW, btnY, w - pad, btnY + btnH };
  _rcCancel = { _rcOk.left - NModernWin32::ScalePx(8, dpi) - canW, btnY, _rcOk.left - NModernWin32::ScalePx(8, dpi), btnY + btnH };
}

void CPasswordDialog::ToggleAdvanced()
{
  _advOpen = !_advOpen;
  const int dpi = NModernWin32::GetDpiForWnd(*this);
  RECT r;
  ::GetWindowRect(*this, &r);
  const int w = r.right - r.left;
  const int expH = _communityEnabled ? 332 : 308;
  const int h = NModernWin32::ScalePx(_advOpen ? expH : 276, dpi);
  ::SetWindowPos(*this, NULL, r.left, r.top, w, h, SWP_NOZORDER | SWP_NOMOVE);
  ComputeLayout(w, h, dpi);
  ::InvalidateRect(*this, NULL, FALSE);
}

int CPasswordDialog::HitTestBtn(int x, int y) const
{
  POINT pt = { x, y };
  if (::PtInRect(&_rcClose, pt)) return 1;
  if (::PtInRect(&_rcEye, pt)) return 2;
  if (::PtInRect(&_rcVault, pt)) return 3;
  if (::PtInRect(&_rcCloud, pt)) return 5;
  if (::PtInRect(&_rcLocal, pt)) return 6;
  if (::PtInRect(&_rcRecover, pt)) return 7;
  if (::PtInRect(&_rcCancel, pt)) return 8;
  if (::PtInRect(&_rcOk, pt)) return 9;
  if (::PtInRect(&_rcAdvToggle, pt)) return 10;
  if (_advOpen && ::PtInRect(&_rcSaveVault, pt)) return 11;
  if (_advOpen && _communityEnabled && ::PtInRect(&_rcSkipContrib, pt)) return 12;
  return 0;
}

bool CPasswordDialog::TryClipboardUnlock(const FString &arcPath, UString &outPw)
{
  #ifdef Z7_PWFREE
  if (arcPath.IsEmpty() || !::OpenClipboard(NULL))
    return false;
  HANDLE hClip = ::GetClipboardData(CF_UNICODETEXT);
  UString clipPw;
  if (hClip)
  {
    const wchar_t *ws = (const wchar_t *)::GlobalLock(hClip);
    if (ws)
    {
      clipPw = ws;
      ::GlobalUnlock(hClip);
    }
  }
  ::CloseClipboard();
  clipPw.Trim();
  if (clipPw.IsEmpty() || clipPw.Len() > 128)
    return false;
  AString utf8;
  ConvertUnicodeToUTF8(clipPw, utf8);
  NPwFree::IVerify *ver = NPwFree::CreateVerifier(arcPath, (UInt32)(Int32)-1);
  const bool ok = (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()));
  delete ver;
  if (!ok)
    return false;
  outPw = clipPw;
  NPwFree::Community_ContributeAsync(arcPath, outPw);
  return true;
  #else
  (void)arcPath; (void)outPw;
  return false;
  #endif
}

void CPasswordDialog::HandlePostUnlock(const FString &arcPath, const UString &pw,
    bool saveToVault, bool skipContribute, bool unlockedFromCloud)
{
  #ifdef Z7_PWFREE
  if (pw.IsEmpty())
    return;
  if (!arcPath.IsEmpty())
  {
    AString utf8;
    ConvertUnicodeToUTF8(pw, utf8);
    NPwFree::IVerify *ver = NPwFree::CreateVerifier(arcPath, (UInt32)(Int32)-1);
    if (ver)
    {
      const bool valid = ver->Check((const Byte *)(const char *)utf8, utf8.Len());
      delete ver;
      if (!valid)
        return;
    }
  }
  if (saveToVault)
    NPwFree::Vault_Add(pw, L"");
  if (!skipContribute && !unlockedFromCloud && !arcPath.IsEmpty())
    NPwFree::Community_ContributeAsync(arcPath, pw);
  #else
  (void)arcPath; (void)pw; (void)saveToVault; (void)skipContribute; (void)unlockedFromCloud;
  #endif
}

void CPasswordDialog::ShowVaultMenu()
{
  #ifdef Z7_PWFREE
  CObjectVector<NPwFree::CVaultEntry> entries;
  NPwFree::Vault_List(entries);
  HMENU menu = ::CreatePopupMenu();
  if (!menu) return;
  if (entries.IsEmpty())
  {
    ::AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"\x4E2A\x4EBA\x5BC6\x7801\x672C\x4E3A\x7A7A");
  }
  else
  {
    for (unsigned i = 0; i < entries.Size() && i < 20; i++)
    {
      UString lbl = entries[i].Note.IsEmpty() ? entries[i].Password : (entries[i].Note + L"  (" + entries[i].Password + L")");
      ::AppendMenuW(menu, MF_STRING, (UINT_PTR)(1000 + i), lbl);
    }
  }
  POINT pt = { _rcVault.right, _rcVault.bottom };
  ::ClientToScreen(*this, &pt);
  UINT cmd = (UINT)::TrackPopupMenuEx(menu, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, *this, NULL);
  ::DestroyMenu(menu);
  if (cmd >= 1000 && (cmd - 1000) < entries.Size())
  {
    Password = entries[cmd - 1000].Password;
    End(IDOK);
  }
  #endif
}

void CPasswordDialog::CancelAsyncUnlock()
{
  ++_unlockGeneration;
  if (_unlockCancel)
    _unlockCancel->store(true);
  _unlockCancel.reset();
  _unlockRequest.reset();
  _unlockBusy = 0;
  ::KillTimer(*this, kUnlockTimer);
}

void CPasswordDialog::StartAsyncUnlock(int mode)
{
  if (_unlockBusy == mode)
  {
    CancelAsyncUnlock();
    _inlineOk = false;
    _inlineStatus = L"\x5DF2\x505C\x6B62\x667A\x80FD\x89E3\x5BC6";
    ::InvalidateRect(*this, NULL, FALSE);
    return;
  }
  CancelAsyncUnlock();
  _unlockBusy = mode;
  _inlineOk = false;
  _inlineStatus = (mode == 1)
      ? L"\x6B63\x5728\x67E5\x8BE2\x4E91\x7AEF\x533F\x540D\x5BC6\x7801\x5E93..."
      : L"\x6B63\x5728\x8FD0\x884C\x672C\x5730\x9AD8\x9891\x5B57\x5178\x7834\x89E3\xFF08\x518D\x70B9\x4E00\x6B21\x53EF\x505C\x6B62\xFF09...";
  ::InvalidateRect(*this, NULL, FALSE);

  _unlockCancel = std::make_shared<std::atomic<bool> >(false);
  _unlockRequest = std::make_shared<CPasswordUnlockRequest>(
      _unlockGeneration, mode, ArchivePath, _unlockCancel);
  if (!::SetTimer(*this, kUnlockTimer, 50, NULL))
  {
    CancelAsyncUnlock();
    return;
  }
  std::shared_ptr<CPasswordUnlockRequest> *arg =
      new std::shared_ptr<CPasswordUnlockRequest>(_unlockRequest);
  HANDLE thread = ::CreateThread(NULL, 0, UnlockDialogWorkerProc, arg, 0, NULL);
  if (thread)
    ::CloseHandle(thread);
  else
  {
    delete arg;
    CancelAsyncUnlock();
  }
}

void CPasswordDialog::LaunchRecoveryTool()
{
  wchar_t modPath[MAX_PATH];
  modPath[0] = 0;
  ::GetModuleFileNameW(NULL, modPath, MAX_PATH);
  UString fmExe(modPath);
  const int sl = fmExe.ReverseFind_PathSepar();
  if (sl >= 0) fmExe = fmExe.Left((unsigned)(sl + 1)) + L"7zFM.exe";
  UString cmd = L"\"";
  cmd += fmExe;
  cmd += L"\" --recover \"";
  cmd += ArchivePath;
  cmd += L"\"";
  STARTUPINFOW si;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi;
  ZeroMemory(&pi, sizeof(pi));
  if (::CreateProcessW(fmExe, (LPWSTR)(const wchar_t *)cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
  {
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
  }
  End(IDCANCEL);
}

bool CPasswordDialog::OnDestroy()
{
  CancelAsyncUnlock();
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

    case WM_TIMER:
    {
      if (wParam != kUnlockTimer)
        break;
      const std::shared_ptr<CPasswordUnlockRequest> request = _unlockRequest;
      if (!request || request->Generation != _unlockGeneration ||
          request->Cancel->load() || !request->Ready.load(std::memory_order_acquire))
        return true;
      CancelAsyncUnlock();
      if (request->Found && !request->Password.IsEmpty())
      {
        Password = request->Password;
        UnlockedFromCloud = request->FromCommunity;
        End(IDOK);
        return true;
      }
      _inlineOk = false;
      _inlineStatus = (request->Mode == 1)
          ? L"\x4E91\x5E93\x6682\x672A\x6536\x5F55\x8BE5\x5305\x5BC6\x7801\xFF0C\x53EF\x5C1D\x8BD5\x672C\x5730\x7834\x89E3"
          : L"\x672C\x5730\x9AD8\x9891\x5B57\x5178\x672A\x547D\x4E2D\xFF0C\x8BF7\x5C1D\x8BD5\x53F3\x4FA7\x5BC6\x7801\x6062\x590D";
      ::InvalidateRect(*this, NULL, FALSE);
      return true;
    }

    case WM_NCHITTEST:
    {
      POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
      ::ScreenToClient(*this, &pt);
      const int dpi = NModernWin32::GetDpiForWnd(*this);
      if (pt.y < NModernWin32::ScalePx(52, dpi) && HitTestBtn(pt.x, pt.y) == 0)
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
        if (hit == 1 || hit == 8) { CancelAsyncUnlock(); End(IDCANCEL); return true; }
        if (hit == 2)
        {
          ReadControls();
          ShowPassword = !ShowPassword;
          SetTextSpec();
          ::SetFocus(_passwordEdit);
          ::InvalidateRect(*this, NULL, FALSE);
          return true;
        }
        if (hit == 3) { ShowVaultMenu(); return true; }
        if (hit == 5) { StartAsyncUnlock(1); return true; }
        if (hit == 6) { StartAsyncUnlock(2); return true; }
        if (hit == 7) { LaunchRecoveryTool(); return true; }
        if (hit == 9) { OnOK(); return true; }
        if (hit == 10) { ToggleAdvanced(); return true; }
        if (hit == 11) { SaveToVault = !SaveToVault; ::InvalidateRect(*this, NULL, FALSE); return true; }
        if (hit == 12) { SkipContribute = !SkipContribute; ::InvalidateRect(*this, NULL, FALSE); return true; }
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
        ComputeLayout(w, h, dpi);
        if (_editFont) { ::DeleteObject(_editFont); _editFont = NULL; }
        _editFont = ::CreateFontW(-NModernWin32::ScalePx(14, dpi), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        if (_editFont)
          ::SendMessageW(_passwordEdit, WM_SETFONT, (WPARAM)_editFont, FALSE);
        const int ePadX = NModernWin32::ScalePx(12, dpi);
        const int ePadY = NModernWin32::ScalePx(10, dpi);
        ::SetWindowPos(_passwordEdit, NULL,
            _rcInputBox.left + ePadX, _rcInputBox.top + ePadY,
            (_rcEye.left - _rcInputBox.left) - ePadX - NModernWin32::ScalePx(4, dpi),
            (_rcInputBox.bottom - _rcInputBox.top) - ePadY * 2,
            SWP_NOZORDER);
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
        Gdiplus::Font subFont(&ff, (float)NModernWin32::ScalePx(11, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font cardTitle(&ff, (float)NModernWin32::ScalePx(12, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font cardSub(&ff, (float)NModernWin32::ScalePx(10, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfCenter;
        sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        // Layer 1: Header (badge + title + archive filename + close)
        NModernWin32::DrawBrandBadge(g, (float)pad, (float)NModernWin32::ScalePx(14, dpi), (float)NModernWin32::ScalePx(22, dpi));
        Gdiplus::SolidBrush primBr(pal.TextPrimary);
        Gdiplus::SolidBrush mutBr(pal.TextMuted);
        Gdiplus::SolidBrush secBr(pal.TextSecondary);
        g.DrawString(L"\x8F93\x5165\x89E3\x538B\x5BC6\x7801", -1, &titleFont,
            Gdiplus::RectF((float)(pad + NModernWin32::ScalePx(30, dpi)), (float)NModernWin32::ScalePx(10, dpi),
                (float)(W - pad * 2 - NModernWin32::ScalePx(62, dpi)), (float)NModernWin32::ScalePx(22, dpi)),
            &sfLeft, &primBr);

        const int sl = ArchivePath.ReverseFind_PathSepar();
        const UString arcLeaf = (sl >= 0) ? ArchivePath.Ptr((unsigned)(sl + 1)) : ArchivePath;
        if (!arcLeaf.IsEmpty())
        {
          g.DrawString(arcLeaf, -1, &subFont,
              Gdiplus::RectF((float)(pad + NModernWin32::ScalePx(30, dpi)), (float)NModernWin32::ScalePx(32, dpi),
                  (float)(W - pad * 2 - NModernWin32::ScalePx(62, dpi)), (float)NModernWin32::ScalePx(18, dpi)),
              &sfLeft, &mutBr);
        }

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

        // Layer 2: Rounded input frame + Eye + Vault dropdown
        Gdiplus::SolidBrush inpBr(pal.Surface);
        Gdiplus::Pen inpPen(pal.Accent, 1.4f);
        const float inpR = (float)NModernWin32::ScalePx(9, dpi);
        NModernWin32::FillRoundRect(g, (float)_rcInputBox.left, (float)_rcInputBox.top,
            (float)(_rcInputBox.right - _rcInputBox.left), (float)(_rcInputBox.bottom - _rcInputBox.top), inpR, inpBr);
        NModernWin32::DrawRoundRect(g, (float)_rcInputBox.left + 0.5f, (float)_rcInputBox.top + 0.5f,
            (float)(_rcInputBox.right - _rcInputBox.left) - 1.0f, (float)(_rcInputBox.bottom - _rcInputBox.top) - 1.0f, inpR, inpPen);

        // Pure vector icon buttons (Eye + Vault)
        auto drawIconBg = [&](const RECT &brc, bool hov, bool prs) {
          if (!hov && !prs) return;
          Gdiplus::SolidBrush bg(prs ? pal.Border : pal.SurfaceHover);
          NModernWin32::FillRoundRect(g, (float)brc.left, (float)brc.top,
              (float)(brc.right - brc.left), (float)(brc.bottom - brc.top),
              (float)NModernWin32::ScalePx(6, dpi), bg);
        };
        drawIconBg(_rcEye, _hoverBtn == 2, _pressedBtn == 2);
        drawIconBg(_rcVault, _hoverBtn == 3, _pressedBtn == 3);
        {
          const float ex = (_rcEye.left + _rcEye.right) * 0.5f;
          const float ey = (_rcEye.top + _rcEye.bottom) * 0.5f;
          const float rx = (float)NModernWin32::ScalePx(7, dpi);
          const float ry = (float)NModernWin32::ScalePx(4, dpi);
          Gdiplus::Pen ep(_hoverBtn == 2 ? pal.TextPrimary : pal.TextSecondary, 1.4f);
          g.DrawArc(&ep, ex - rx, ey - ry, rx * 2.0f, ry * 2.0f, 180.0f, 180.0f);
          g.DrawArc(&ep, ex - rx, ey - ry, rx * 2.0f, ry * 2.0f, 0.0f, 180.0f);
          Gdiplus::SolidBrush pb(_hoverBtn == 2 ? pal.TextPrimary : pal.TextSecondary);
          const float pr = (float)NModernWin32::ScalePx(2, dpi);
          g.FillEllipse(&pb, ex - pr, ey - pr, pr * 2.0f, pr * 2.0f);
          if (ShowPassword)
          {
            const float slashLen = (float)NModernWin32::ScalePx(6, dpi);
            g.DrawLine(&ep, ex - slashLen, ey + slashLen * 0.7f, ex + slashLen, ey - slashLen * 0.7f);
          }
        }
        {
          const float vx = (_rcVault.left + _rcVault.right) * 0.5f - (float)NModernWin32::ScalePx(3, dpi);
          const float vy = (_rcVault.top + _rcVault.bottom) * 0.5f;
          Gdiplus::Pen kp(_hoverBtn == 3 ? pal.Accent : pal.TextSecondary, 1.4f);
          const float kr = (float)NModernWin32::ScalePx(3, dpi);
          g.DrawEllipse(&kp, vx - kr * 2.0f, vy - kr, kr * 2.0f, kr * 2.0f);
          g.DrawLine(&kp, vx, vy, vx + kr * 2.2f, vy);
          g.DrawLine(&kp, vx + kr * 1.4f, vy, vx + kr * 1.4f, vy + kr * 0.9f);
          g.DrawLine(&kp, vx + kr * 2.2f, vy, vx + kr * 2.2f, vy + kr * 0.9f);
          // Tiny chevron
          const float cx = (float)(_rcVault.right - NModernWin32::ScalePx(8, dpi));
          const float ch = (float)NModernWin32::ScalePx(2, dpi);
          g.DrawLine(&kp, cx - ch, vy - ch * 0.4f, cx, vy + ch * 0.6f);
          g.DrawLine(&kp, cx, vy + ch * 0.6f, cx + ch, vy - ch * 0.4f);
        }

        // Layer 3: Divider + 3 Smart Unlock Cards (Cloud -> Local -> Recovery)
        const int divY = _rcCloud.top - NModernWin32::ScalePx(20, dpi);
        g.DrawString(L"\x4E0D\x77E5\x9053\x5BC6\x7801\xFF1F\x6309\x901F\x5EA6\x7531\x5FEB\x5230\x6162\x5C1D\x8BD5\x667A\x80FD\x89E3\x9501", -1, &cardSub,
            Gdiplus::RectF((float)pad, (float)divY, (float)(W - pad * 2), (float)NModernWin32::ScalePx(16, dpi)),
            &sfLeft, &mutBr);

        Gdiplus::SolidBrush accentBr(pal.Accent);
        auto drawSmartCard = [&](const RECT &crc, const wchar_t *t, const wchar_t *s, Gdiplus::Color dotCol, bool hov, bool active) {
          const float cr = (float)NModernWin32::ScalePx(9, dpi);
          Gdiplus::SolidBrush cbr(active ? Gdiplus::Color(28, dotCol.GetR(), dotCol.GetG(), dotCol.GetB()) : (hov ? pal.SurfaceHover : pal.Surface));
          Gdiplus::Pen cpen(active ? dotCol : (hov ? Gdiplus::Color(110, dotCol.GetR(), dotCol.GetG(), dotCol.GetB()) : pal.Border), 1.0f);
          NModernWin32::FillRoundRect(g, (float)crc.left, (float)crc.top,
              (float)(crc.right - crc.left), (float)(crc.bottom - crc.top), cr, cbr);
          NModernWin32::DrawRoundRect(g, (float)crc.left + 0.5f, (float)crc.top + 0.5f,
              (float)(crc.right - crc.left) - 1.0f, (float)(crc.bottom - crc.top) - 1.0f, cr, cpen);
          const float dotSz = (float)NModernWin32::ScalePx(6, dpi);
          Gdiplus::SolidBrush dotBr(dotCol);
          g.FillEllipse(&dotBr, (float)crc.left + NModernWin32::ScalePx(10, dpi), (float)crc.top + NModernWin32::ScalePx(14, dpi), dotSz, dotSz);
          g.DrawString(t, -1, &cardTitle,
              Gdiplus::RectF((float)crc.left, (float)(crc.top + NModernWin32::ScalePx(8, dpi)),
                  (float)(crc.right - crc.left), (float)NModernWin32::ScalePx(18, dpi)),
              &sfCenter, active ? &accentBr : &primBr);
          g.DrawString(s, -1, &cardSub,
              Gdiplus::RectF((float)crc.left, (float)(crc.top + NModernWin32::ScalePx(28, dpi)),
                  (float)(crc.right - crc.left), (float)NModernWin32::ScalePx(16, dpi)),
              &sfCenter, &mutBr);
        };

        drawSmartCard(_rcCloud,
            _unlockBusy == 1 ? L"\x67E5\x8BE2\x4E2D..." : L"\x4E91\x7AEF\x89E3\x5BC6",
            L"~0.2 \x79D2", Gdiplus::Color(255, 0, 114, 245), _hoverBtn == 5, _unlockBusy == 1);
        drawSmartCard(_rcLocal,
            _unlockBusy == 2 ? L"\x505C\x6B62\x7834\x89E3" : L"\x672C\x5730\x7834\x89E3",
            _unlockBusy == 2 ? L"\x70B9\x51FB\x4E2D\x6B62" : L"\x9AD8\x9891\x5B57\x5178", Gdiplus::Color(255, 245, 158, 11), _hoverBtn == 6, _unlockBusy == 2);
        drawSmartCard(_rcRecover,
            L"\x5BC6\x7801\x6062\x590D",
            L"\x63A9\x7801/\x81EA\x5B9A\x4E49", Gdiplus::Color(255, 139, 92, 246), _hoverBtn == 7, false);

        // Layer 4: Inline Feedback Strip + Collapsible Advanced + Bottom Action Pills
        if (!_inlineStatus.IsEmpty())
        {
          g.DrawString(_inlineStatus, -1, &subFont,
              Gdiplus::RectF((float)pad, (float)_rcStatus.top, (float)(_rcStatus.right - _rcStatus.left), (float)(_rcStatus.bottom - _rcStatus.top)),
              &sfLeft, _unlockBusy != 0 ? &accentBr : &secBr);
        }

        if (_advOpen)
        {
          auto drawChk = [&](const RECT &rcChk, const wchar_t *lbl, bool checked, bool hov) {
            const float bs = (float)NModernWin32::ScalePx(14, dpi);
            const float bx = (float)rcChk.left;
            const float by = (float)rcChk.top + ((rcChk.bottom - rcChk.top) - bs) * 0.5f;
            if (checked)
            {
              Gdiplus::SolidBrush ab(pal.Accent);
              NModernWin32::FillRoundRect(g, bx, by, bs, bs, (float)NModernWin32::ScalePx(4, dpi), ab);
              Gdiplus::Pen wp(Gdiplus::Color(255, 255, 255, 255), 1.6f);
              g.DrawLine(&wp, bx + bs * 0.24f, by + bs * 0.52f, bx + bs * 0.44f, by + bs * 0.72f);
              g.DrawLine(&wp, bx + bs * 0.44f, by + bs * 0.72f, bx + bs * 0.78f, by + bs * 0.30f);
            }
            else
            {
              Gdiplus::Pen bp(hov ? pal.Accent : pal.Border, 1.2f);
              NModernWin32::DrawRoundRect(g, bx + 0.5f, by + 0.5f, bs - 1.0f, bs - 1.0f, (float)NModernWin32::ScalePx(4, dpi), bp);
            }
            g.DrawString(lbl, -1, &subFont,
                Gdiplus::RectF(bx + bs + NModernWin32::ScalePx(8, dpi), (float)rcChk.top,
                    (float)(rcChk.right - rcChk.left) - bs - NModernWin32::ScalePx(8, dpi), (float)(rcChk.bottom - rcChk.top)),
                &sfLeft, &secBr);
          };
          drawChk(_rcSaveVault, L"\x8BB0\x4F4F\x5230\x5E38\x7528\x5BC6\x7801\x672C", SaveToVault, _hoverBtn == 11);
          if (_communityEnabled)
            drawChk(_rcSkipContrib, L"\x672C\x6B21\x4E0D\x8D21\x732E\x5230\x4E91\x7AEF\x5BC6\x7801\x672C", SkipContribute, _hoverBtn == 12);
        }

        g.DrawString(_advOpen ? L"\x9AD8\x7EA7 \x25B4" : L"\x9AD8\x7EA7 \x25BE", -1, &subFont,
            Gdiplus::RectF((float)_rcAdvToggle.left, (float)_rcAdvToggle.top,
                (float)(_rcAdvToggle.right - _rcAdvToggle.left), (float)(_rcAdvToggle.bottom - _rcAdvToggle.top)),
            &sfLeft, _hoverBtn == 10 ? &primBr : &mutBr);

        const float bFont = (float)NModernWin32::ScalePx(12, dpi);
        NModernWin32::DrawPillButton(g, _rcCancel, L"\x53D6\x6D88", pal, 0, _hoverBtn == 8, _pressedBtn == 8, bFont);
        NModernWin32::DrawPillButton(g, _rcOk, L"\x786E\x8BA4\x89E3\x9501", pal, 1, _hoverBtn == 9, _pressedBtn == 9, bFont);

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
  #ifdef Z7_PWFREE
  {
    NPwFree::CSettings pws;
    pws.Load();
    _communityEnabled = pws.CanUpload();
  }
  #endif

  LONG_PTR st = ::GetWindowLongPtrW(*this, GWL_STYLE);
  st &= ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME);
  st |= WS_POPUP | WS_CLIPCHILDREN;
  ::SetWindowLongPtrW(*this, GWL_STYLE, st);
  NModernWin32::ApplyWin11Frame(*this, _modernDark);

  HideItem(IDT_PASSWORD_ENTER);
  HideItem(IDX_PASSWORD_SHOW);
  HideItem(IDOK);
  HideItem(IDCANCEL);
  HideItem(IDE_PASSWORD_PASSWORD);

  const int dpi = NModernWin32::GetDpiForWnd(*this);
  const int w = NModernWin32::ScalePx(424, dpi);
  const int h = NModernWin32::ScalePx(276, dpi);
  RECT wa = { 0, 0, 1280, 800 };
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  const int x = wa.left + (wa.right - wa.left - w) / 2;
  const int y = wa.top + (wa.bottom - wa.top - h) / 2;
  ::SetWindowPos(*this, NULL, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
  ComputeLayout(w, h, dpi);

  const int ePadX = NModernWin32::ScalePx(12, dpi);
  const int ePadY = NModernWin32::ScalePx(10, dpi);
  HWND hNewEdit = ::CreateWindowExW(0, L"EDIT", L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD,
      _rcInputBox.left + ePadX, _rcInputBox.top + ePadY,
      (_rcEye.left - _rcInputBox.left) - ePadX - NModernWin32::ScalePx(4, dpi),
      (_rcInputBox.bottom - _rcInputBox.top) - ePadY * 2,
      *this, (HMENU)(UINT_PTR)IDE_PASSWORD_PASSWORD, ::GetModuleHandleW(NULL), NULL);
  if (hNewEdit)
  {
    _passwordEdit.Detach();
    _passwordEdit.Attach(hNewEdit);
  }

  _editFont = ::CreateFontW(-NModernWin32::ScalePx(14, dpi), 0, 0, 0, FW_NORMAL,
      FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
  if (_editFont)
    ::SendMessageW(_passwordEdit, WM_SETFONT, (WPARAM)_editFont, FALSE);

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
