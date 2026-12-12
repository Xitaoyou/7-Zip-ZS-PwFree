// PasswordDialog.cpp - Unified 4-Layer PM Unlock Dialog for 7zG (ASCII-safe)

#include "StdAfx.h"

#include "PasswordDialog.h"
#ifndef Z7_SFX
#include "ModernWin32Style.h"
#include "../Common/UiLang.h"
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
static const UINT_PTR kCancelTimer = 2;

struct CPasswordUnlockRequest
{
  UInt64 Generation;
  int Mode;
  UString ArcPath;
  std::shared_ptr<std::atomic<bool> > Cancel;
  std::atomic<bool> Ready;
  bool Found;
  bool FromCommunity;
  bool FromComment;
  UString Password;

  CPasswordUnlockRequest(UInt64 generation, int mode, const UString &path,
      const std::shared_ptr<std::atomic<bool> > &cancel):
      Generation(generation), Mode(mode), ArcPath(path), Cancel(cancel),
      Ready(false), Found(false), FromCommunity(false), FromComment(false) {}
};

static void UnlockDialogWorker(CPasswordUnlockRequest &request)
{
  #ifdef Z7_PWFREE
  if (!request.ArcPath.IsEmpty() && !request.Cancel->load())
  {
    if (request.Mode == 1)
    {
      if (NPwFree::TryArchiveCommentPassword(us2fs(request.ArcPath),
          (UInt32)(Int32)-1, request.Password, request.Cancel.get()))
      {
        request.Found = true;
        request.FromComment = true;
        return;
      }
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
          request.FromComment = (ans.Source == NPwFree::kSrcComment);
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
        request.FromComment = (ans.Source == NPwFree::kSrcComment);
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
  ShowPassword = IsButtonCheckedBool(IDX_PASSWORD_SHOW);
#ifndef Z7_SFX
  SaveToVault = IsButtonCheckedBool(IDX_PASSWORD_SAVE);
  SkipContribute = IsButtonCheckedBool(IDX_PASSWORD_NO_CONTRIB);
#endif
}

void CPasswordDialog::SetTextSpec()
{
  _passwordEdit.SetPasswordChar(ShowPassword ? 0 : TEXT('\x2022'));
  _passwordEdit.SetText(Password);
  ::InvalidateRect(_passwordEdit, NULL, TRUE);
}

#ifndef Z7_SFX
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
  RECT vault;
  if (!::GetWindowRect(GetItem(IDB_PASSWORD_VAULT), &vault))
  {
    ::DestroyMenu(menu);
    return;
  }
  POINT pt = { vault.right, vault.bottom };
  UINT cmd = (UINT)::TrackPopupMenuEx(menu, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, *this, NULL);
  ::DestroyMenu(menu);
  if (cmd >= 1000 && (cmd - 1000) < entries.Size())
  {
    Password = entries[cmd - 1000].Password;
    CheckButton(IDX_PASSWORD_SHOW, ShowPassword);
    SetTextSpec();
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
  ::KillTimer(*this, kUnlockTimer);
}

void CPasswordDialog::StartAsyncUnlock(int mode)
{
  CancelAsyncUnlock();
  SetItemText(IDT_PASSWORD_STATUS, mode == 1
      ? NUiLang::Tr(L"Trying the cloud password vault...", L"\u6b63\u5728\u67e5\u8be2\u4e91\u7aef\u5bc6\u7801\u672c\u2026")
      : NUiLang::Tr(L"Trying local passwords...", L"\u6b63\u5728\u5c1d\u8bd5\u672c\u5730\u5bc6\u7801\u2026"));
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
  return false;
}

bool CPasswordDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  NModernWin32::PreventInitialActivation(message, lParam, _background);
  if (message == WM_TIMER && wParam == kCancelTimer && CancelFlag && CancelFlag->load())
  {
    End(IDCANCEL);
    return true;
  }
  if (message == WM_TIMER && wParam == kUnlockTimer)
  {
    const std::shared_ptr<CPasswordUnlockRequest> request = _unlockRequest;
    if (!request || request->Generation != _unlockGeneration ||
        request->Cancel->load() || !request->Ready.load(std::memory_order_acquire))
      return true;
    CancelAsyncUnlock();
    if (request->Found && !request->Password.IsEmpty())
    {
      ReadControls();
      Password = request->Password;
      UnlockedFromCloud = request->FromCommunity;
      if (request->FromComment)
      {
        SaveToVault = false;
        SkipContribute = true;
      }
      End(IDOK);
      return true;
    }
    SetItemText(IDT_PASSWORD_STATUS, request->Mode == 1
        ? L"No matching cloud password. Try a local or manual password."
        : L"No matching local password. Enter a password to continue.");
    return true;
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
  const int slash = ArchivePath.ReverseFind_PathSepar();
  const UString name = slash >= 0 ? ArchivePath.Ptr((unsigned)(slash + 1)) : ArchivePath;
  SetItemText(IDT_PASSWORD_ARCHIVE, name);
  SetItemText(IDT_PASSWORD_STATUS, NUiLang::Tr(L"Waiting for an archive password.", L"\u7b49\u5f85\u8f93\u5165\u538b\u7f29\u5305\u5bc6\u7801\u3002"));
  if (NUiLang::IsZhCn())
  {
    SetText(L"\u89e3\u9501\u538b\u7f29\u5305");
    SetItemText(IDB_PASSWORD_VAULT, L"\u4ece\u5bc6\u7801\u672c\u9009\u62e9");
    SetItemText(IDB_PASSWORD_SKIP_CLOUD, L"\u8df3\u8fc7\u4e91\u67e5\u8be2");
    SetItemText(IDB_PASSWORD_CLOUD, L"\u67e5\u8be2\u4e91\u7aef");
    SetItemText(IDB_PASSWORD_LOCAL, L"\u672c\u5730\u5c1d\u8bd5");
    SetItemText(IDB_PASSWORD_RECOVER, L"\u5bc6\u7801\u6062\u590d");
    SetItemText(IDX_PASSWORD_SAVE, L"\u4fdd\u5b58\u5230\u5bc6\u7801\u672c");
    SetItemText(IDX_PASSWORD_NO_CONTRIB, L"\u4e0d\u8d21\u732e\u5bc6\u7801");
    SetItemText(IDOK, L"\u89e3\u9501");
    SetItemText(IDCANCEL, L"\u53d6\u6d88\u6b64\u4efb\u52a1");
  }
  NModernWin32::CenterOnOwnerMonitor(*this, PlacementOwner);
  _background = NModernWin32::FlashIfOwnerInBackground(*this, PlacementOwner);
  if (CancelFlag)
    ::SetTimer(*this, kCancelTimer, 100, NULL);
#ifdef Z7_PWFREE
  const NPwFree::CSettings settings = NPwFree::GetSettings();
  if (!settings.CanUpload())
    HideItem(IDX_PASSWORD_NO_CONTRIB);
  if (!settings.CanUseCloud())
  {
    HideItem(IDB_PASSWORD_CLOUD);
    HideItem(IDB_PASSWORD_SKIP_CLOUD);
  }
#else
  HideItem(IDB_PASSWORD_VAULT);
  HideItem(IDB_PASSWORD_LOCAL);
  HideItem(IDB_PASSWORD_CLOUD);
  HideItem(IDB_PASSWORD_SKIP_CLOUD);
  HideItem(IDX_PASSWORD_SAVE);
  HideItem(IDX_PASSWORD_NO_CONTRIB);
#endif
#endif
  CheckButton(IDX_PASSWORD_SHOW, ShowPassword);
  SetTextSpec();
  return CModalDialog::OnInit();
}

bool CPasswordDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
#ifndef Z7_SFX
  switch (buttonID)
  {
    case IDB_PASSWORD_VAULT: ShowVaultMenu(); return true;
    case IDB_PASSWORD_LOCAL: StartAsyncUnlock(2); return true;
    case IDB_PASSWORD_CLOUD: StartAsyncUnlock(1); return true;
    case IDB_PASSWORD_RECOVER: LaunchRecoveryTool(); return true;
    case IDB_PASSWORD_SKIP_CLOUD:
      if (_unlockRequest && _unlockRequest->Mode == 1)
        CancelAsyncUnlock();
      ::EnableWindow(GetItem(IDB_PASSWORD_CLOUD), FALSE);
      ::EnableWindow(GetItem(IDB_PASSWORD_SKIP_CLOUD), FALSE);
      if (!_unlockRequest)
        SetItemText(IDT_PASSWORD_STATUS, NUiLang::Tr(L"Cloud lookup skipped. Enter a password or try locally.",
            L"\u5df2\u8df3\u8fc7\u4e91\u67e5\u8be2\uff0c\u8bf7\u8f93\u5165\u5bc6\u7801\u6216\u5728\u672c\u5730\u5c1d\u8bd5\u3002"));
      return true;
  }
#endif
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
