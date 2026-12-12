// ModernService.cpp - Async C++ Core Engine Service for WebView2 UI (ASCII-safe)

#include "StdAfx.h"

#include <ShlObj.h>
#include <ShellAPI.h>
#include <powrprof.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <map>
#include <string>
#include <vector>

#include "../../../../C/7zCrc.h"
#include "../../../Common/IntToString.h"
#include "../../../Common/MyCom.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/UTFConvert.h"
#include "../../../Common/Wildcard.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileFind.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/PropVariantConv.h"
#include "../../../Windows/Synchronization.h"
#include "../../../Windows/Thread.h"

#include "../../Archive/IArchive.h"
#include "../../IPassword.h"

#include "../Common/ArchiveExtractCallback.h"
#include "../Common/ArchiveExpander.h"
#include "../Common/ArchiveOpenCallback.h"
#include "../Common/AutoUpdate.h"
#include "../Common/Extract.h"
#include "../../Common/FilePathAutoRename.h"
#include "../Common/LoadCodecs.h"
#include "../Common/OpenArchive.h"
#include "../Common/PropIDUtils.h"
#include "../Common/Update.h"
#include "../Common/ZipRegistry.h"
#include "../FileManager/RegistryUtils.h"
#include "../FileManager/PasswordDialog.h"
#include "../FileManager/OverwriteDialog.h"
#include "../FileManager/TaskCancelEvent.h"

#include "../Explorer/ContextMenuFlags.h"

#ifdef Z7_PWFREE
#include "../Common/PwFree/PwFree.h"
#include "../Common/PwFree/PwFreeCommunity.h"
#include "../Common/PwFree/PwFreeSettings.h"
#include "../Common/PwFree/PwFreeVault.h"
#include "../Common/PwFree/PwFreeVerify.h"
#endif

#include "ModernService.h"
#include "ModernTempPath.h"
#include "ModernZipEncoding.h"

CCodecs *g_CodecsObj = NULL;
#ifdef Z7_EXTERNAL_CODECS
CExternalCodecs g_ExternalCodecs;
const CExternalCodecs *g_ExternalCodecs_Ptr = NULL;
static CCodecs::CReleaser g_CodecsReleaser;
#else
CMyComPtr<IUnknown> g_CodecsRef;
#endif
static NWindows::NSynchronization::CCriticalSection g_CodecsCs;

void FreeGlobalCodecs()
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_CodecsCs);
  #ifdef Z7_EXTERNAL_CODECS
  if (g_CodecsObj)
    g_CodecsObj->CloseLibs();
  g_CodecsReleaser.Set(NULL);
  g_CodecsObj = NULL;
  g_ExternalCodecs.ClearAndRelease();
  g_ExternalCodecs_Ptr = NULL;
  #else
  g_CodecsRef.Release();
  g_CodecsObj = NULL;
  #endif
}

HRESULT LoadGlobalCodecs()
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_CodecsCs);
  if (g_CodecsObj)
    return S_OK;
  g_CodecsObj = new CCodecs;
  #ifdef Z7_EXTERNAL_CODECS
  g_ExternalCodecs.GetCodecs = g_CodecsObj;
  g_ExternalCodecs.GetHashers = g_CodecsObj;
  g_CodecsReleaser.Set(g_CodecsObj);
  #else
  g_CodecsRef.Release();
  g_CodecsRef = g_CodecsObj;
  #endif
  RINOK(g_CodecsObj->Load());
  if (g_CodecsObj->Formats.IsEmpty())
  {
    FreeGlobalCodecs();
    return E_FAIL;
  }
  #ifdef Z7_EXTERNAL_CODECS
  g_ExternalCodecs_Ptr = &g_ExternalCodecs;
  #endif
  return S_OK;
}

using namespace NWindows;
using namespace NFile;

namespace NModernApp {

void SendDragOutResult(IModernEventSink &sink, const UStringVector &entryPaths, const wchar_t *error)
{
  UString event = error ? L"{\"ok\":false" : L"{\"ok\":true";
  event += L",\"error\":";
  NModernJson::AppendEscapedW(event, error);
  event += L",\"entryPaths\":[";
  for (unsigned i = 0; i < entryPaths.Size(); ++i)
  {
    if (i) event += L',';
    NModernJson::AppendEscapedW(event, entryPaths[i]);
  }
  event += L"]}";
  sink.SendEvent(L"dragOut.result", event);
}



namespace {

const wchar_t * const kModernRegKey = L"Software\\7-Zip-Zstandard\\UnlockZip";

static void ReadRegStr(const wchar_t *name, UString &val, const wchar_t *def)
{
  val = def;
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kModernRegKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
  {
    wchar_t buf[256];
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    if (::RegQueryValueExW(hKey, name, NULL, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ))
    {
      buf[255] = 0;
      val = buf;
    }
    ::RegCloseKey(hKey);
  }
}

static void WriteRegStr(const wchar_t *name, const UString &val)
{
  HKEY hKey = NULL;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, kModernRegKey, 0, NULL,
      REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
  {
    ::RegSetValueExW(hKey, name, 0, REG_SZ,
        (const BYTE *)(const wchar_t *)val, (DWORD)((val.Len() + 1) * sizeof(wchar_t)));
    ::RegCloseKey(hKey);
  }
}

static bool ReadRegBool(const wchar_t *name, bool defVal)
{
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kModernRegKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return defVal;
  DWORD val = defVal ? 1u : 0u;
  DWORD sz = sizeof(val);
  const LONG r = ::RegQueryValueExW(hKey, name, NULL, NULL, (LPBYTE)&val, &sz);
  ::RegCloseKey(hKey);
  return (r == ERROR_SUCCESS) ? (val != 0) : defVal;
}

static void WriteRegBool(const wchar_t *name, bool v)
{
  HKEY hKey = NULL;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, kModernRegKey, 0, NULL,
      REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
  {
    const DWORD val = v ? 1u : 0u;
    ::RegSetValueExW(hKey, name, 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
    ::RegCloseKey(hKey);
  }
}

struct CAssocFormatDef
{
  const wchar_t *Ext;
  int IconIndex; // 0-based index inside 7z.dll (Format7zF/resource.rc)
  bool IsCommon;
  const wchar_t *Color;
};

static const CAssocFormatDef kAssocFormats[] = {
  { L"zip",  1,  true,  L"#0072F5" },
  { L"7z",   0,  true,  L"#4F46E5" },
  { L"rar",  3,  true,  L"#E11D48" },
  { L"tar",  13, true,  L"#EA580C" },
  { L"gz",   14, true,  L"#D97706" },
  { L"tgz",  14, true,  L"#D97706" },
  { L"xz",   23, true,  L"#C2410C" },
  { L"bz2",  2,  true,  L"#B45309" },
  { L"zst",  25, true,  L"#059669" },
  { L"lz4",  26, true,  L"#0D9488" },
  { L"iso",  8,  true,  L"#475569" },
  { L"001",  9,  true,  L"#4F46E5" },
  { L"txz",  23, false, L"#C2410C" },
  { L"tbz2", 2,  false, L"#B45309" },
  { L"tzst", 25, false, L"#059669" },
  { L"lz5",  27, false, L"#0D9488" },
  { L"br",   32, false, L"#0891B2" },
  { L"wim",  15, false, L"#334155" },
  { L"cab",  7,  false, L"#0284C7" },
  { L"arj",  4,  false, L"#2563EB" },
  { L"lzh",  6,  false, L"#2563EB" },
  { L"deb",  11, false, L"#BE123C" },
  { L"rpm",  10, false, L"#B91C1C" },
  { L"dmg",  17, false, L"#475569" },
  { L"vhd",  20, false, L"#334155" }
};

static void WriteHkcuStr(const wchar_t *subKey, const wchar_t *valName, const UString &val)
{
  HKEY hKey = NULL;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, NULL,
      REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
  {
    ::RegSetValueExW(hKey, valName, 0, REG_SZ,
        (const BYTE *)(const wchar_t *)val, (DWORD)((val.Len() + 1) * sizeof(wchar_t)));
    ::RegCloseKey(hKey);
  }
}

static bool ReadHkcuStr(const wchar_t *subKey, const wchar_t *valName, UString &out)
{
  out.Empty();
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return false;
  wchar_t buf[256];
  DWORD sz = sizeof(buf), type = 0;
  const LONG r = ::RegQueryValueExW(hKey, valName, NULL, &type, (LPBYTE)buf, &sz);
  ::RegCloseKey(hKey);
  if (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
  {
    buf[255] = 0;
    out = buf;
    return true;
  }
  return false;
}

static UString GetEncodingPreference(const UString &path, const UString *save)
{
  FString full;
  NWindows::NFile::NFind::CFileInfo info;
  if (!NWindows::NFile::NName::GetFullPath(us2fs(path), full) || !info.Find(full))
    return UString();
  UString fingerprint = fs2us(full);
  fingerprint.MakeLower_Ascii();
  fingerprint += L'|';
  fingerprint += NModernJson::UInt64ToW(info.Size);
  fingerprint += L'|';
  fingerprint += NModernJson::UInt64ToW(((UInt64)info.MTime.dwHighDateTime << 32) | info.MTime.dwLowDateTime);
  UInt64 hash = 14695981039346656037ULL;
  for (unsigned i = 0; i < fingerprint.Len(); ++i)
    hash = (hash ^ (UInt64)fingerprint[i]) * 1099511628211ULL;
  const UString key = L"Software\\UnlockZip\\EncodingCache\\" + NModernJson::UInt64ToW(hash);
  if (save)
  {
    WriteHkcuStr(key, NULL, *save + L"|" + fingerprint);
    return UString();
  }
  DWORD size = 0;
  if (::RegGetValueW(HKEY_CURRENT_USER, key, NULL, RRF_RT_REG_SZ, NULL, NULL, &size) != ERROR_SUCCESS ||
      size == 0 || size > 65536)
    return UString();
  std::vector<wchar_t> value((size + sizeof(wchar_t) - 1) / sizeof(wchar_t), 0);
  if (::RegGetValueW(HKEY_CURRENT_USER, key, NULL, RRF_RT_REG_SZ, NULL, value.data(), &size) != ERROR_SUCCESS)
    return UString();
  const UString cached(value.data());
  const int separator = cached.Find(L'|');
  if (separator <= 0 || fingerprint != cached.Ptr((unsigned)separator + 1))
    return UString();
  return cached.Left((unsigned)separator);
}

static UString GetModuleDirWithSlash()
{
  wchar_t buf[MAX_PATH * 2];
  buf[0] = 0;
  ::GetModuleFileNameW(NULL, buf, Z7_ARRAY_SIZE(buf));
  UString p(buf);
  const int slash = p.ReverseFind_PathSepar();
  if (slash >= 0)
    p.DeleteFrom((unsigned)(slash + 1));
  return p;
}

static void RegisterUnlockZipCapabilities()
{
  WriteHkcuStr(L"Software\\UnlockZip\\Capabilities", L"ApplicationName", L"UnlockZip");
  WriteHkcuStr(L"Software\\UnlockZip\\Capabilities", L"ApplicationDescription", L"Modern Archive Manager & Auto-Unlock");
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kAssocFormats); i++)
  {
    UString dotExt = L".";
    dotExt += kAssocFormats[i].Ext;
    UString progId = L"UnlockZip.";
    progId += kAssocFormats[i].Ext;
    WriteHkcuStr(L"Software\\UnlockZip\\Capabilities\\FileAssociations", dotExt, progId);
  }
  WriteHkcuStr(L"Software\\RegisteredApplications", L"UnlockZip", L"Software\\UnlockZip\\Capabilities");
}

static bool IsExtAssociated(const wchar_t *ext)
{
  UString key = L"Software\\Classes\\.";
  key += ext;
  UString cur;
  if (!ReadHkcuStr(key, NULL, cur))
    return false;
  UString expected = L"UnlockZip.";
  expected += ext;
  return cur.IsEqualTo_NoCase(expected);
}

static void ApplyFileAssociations(const UStringVector &selectedExts)
{
  const UString dir = GetModuleDirWithSlash();
  const UString fmExe = dir + L"7zFM.exe";
  const UString dllPath = dir + L"7z.dll";
  const bool hasDll = (::GetFileAttributesW(dllPath) != INVALID_FILE_ATTRIBUTES);

  RegisterUnlockZipCapabilities();

  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kAssocFormats); i++)
  {
    const CAssocFormatDef &f = kAssocFormats[i];
    bool want = false;
    for (unsigned j = 0; j < selectedExts.Size(); j++)
    {
      if (selectedExts[j].IsEqualTo_NoCase(f.Ext))
      {
        want = true;
        break;
      }
    }

    UString progId = L"UnlockZip.";
    progId += f.Ext;
    UString extKey = L"Software\\Classes\\.";
    extKey += f.Ext;
    UString progKey = L"Software\\Classes\\";
    progKey += progId;

    if (want)
    {
      UString upperExt;
      for (const wchar_t *p = f.Ext; *p; p++)
        upperExt += (*p >= L'a' && *p <= L'z') ? (wchar_t)(*p - L'a' + L'A') : *p;
      UString friendly = L"UnlockZip ";
      friendly += upperExt;
      friendly += L" Archive";
      WriteHkcuStr(progKey, NULL, friendly);

      UString iconVal;
      if (hasDll)
      {
        iconVal = dllPath;
        iconVal += L",";
        iconVal += NModernJson::Int64ToW(f.IconIndex);
      }
      else
      {
        iconVal = fmExe + L",0";
      }
      WriteHkcuStr(progKey + L"\\DefaultIcon", NULL, iconVal);

      UString cmd = L"\"";
      cmd += fmExe;
      cmd += L"\" \"%1\"";
      WriteHkcuStr(progKey + L"\\shell\\open\\command", NULL, cmd);

      WriteHkcuStr(extKey, NULL, progId);
      WriteHkcuStr(extKey + L"\\OpenWithProgids", progId, L"");
    }
    else
    {
      UString cur;
      if (ReadHkcuStr(extKey, NULL, cur) && cur.IsEqualTo_NoCase(progId))
      {
        HKEY hKey = NULL;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, extKey, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS)
        {
          ::RegDeleteValueW(hKey, NULL);
          ::RegCloseKey(hKey);
        }
      }
    }
  }

  ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
}

static bool MoveToRecycleBin(const UString &filePath)
{
  if (filePath.IsEmpty()) return false;
  CByteBuffer buf((filePath.Len() + 2) * sizeof(wchar_t));
  wchar_t *p = (wchar_t *)(void *)buf;
  memcpy(p, (const wchar_t *)filePath, filePath.Len() * sizeof(wchar_t));
  p[filePath.Len()] = 0;
  p[filePath.Len() + 1] = 0;
  SHFILEOPSTRUCTW op;
  ZeroMemory(&op, sizeof(op));
  op.wFunc = FO_DELETE;
  op.pFrom = p;
  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
  return ::SHFileOperationW(&op) == 0;
}

static bool ReadClipboardShortPassword(UString &outText)
{
  outText.Empty();
  if (!::IsClipboardFormatAvailable(CF_UNICODETEXT))
    return false;
  if (!::OpenClipboard(NULL))
    return false;
  bool ok = false;
  HANDLE hData = ::GetClipboardData(CF_UNICODETEXT);
  if (hData)
  {
    const wchar_t *w = (const wchar_t *)::GlobalLock(hData);
    if (w)
    {
      UString s(w);
      ::GlobalUnlock(hData);
      s.Trim();
      if (s.Len() >= 1 && s.Len() <= 32 && s.Find(L'\n') < 0 && s.Find(L'\r') < 0)
      {
        outText = s;
        ok = true;
      }
    }
  }
  ::CloseClipboard();
  return ok;
}

static void Base64Encode(const Byte *src, size_t len, UString &dst)
{
  static const wchar_t kTbl[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  dst.Empty();
  size_t i = 0;
  while (i + 3 <= len)
  {
    const UInt32 v = ((UInt32)src[i] << 16) | ((UInt32)src[i + 1] << 8) | (UInt32)src[i + 2];
    dst += kTbl[(v >> 18) & 63u];
    dst += kTbl[(v >> 12) & 63u];
    dst += kTbl[(v >> 6) & 63u];
    dst += kTbl[v & 63u];
    i += 3;
  }
  const size_t rem = len - i;
  if (rem == 1)
  {
    const UInt32 v = (UInt32)src[i] << 16;
    dst += kTbl[(v >> 18) & 63u];
    dst += kTbl[(v >> 12) & 63u];
    dst += L'=';
    dst += L'=';
  }
  else if (rem == 2)
  {
    const UInt32 v = ((UInt32)src[i] << 16) | ((UInt32)src[i + 1] << 8);
    dst += kTbl[(v >> 18) & 63u];
    dst += kTbl[(v >> 12) & 63u];
    dst += kTbl[(v >> 6) & 63u];
    dst += L'=';
  }
}

static const wchar_t kClassicClsid[] = L"{23170F69-20BB-278A-1000-000100020000}";
static const wchar_t kClassicDllKey[] = L"CLSID\\{23170F69-20BB-278A-1000-000100020000}\\InprocServer32";
static const wchar_t * const kClassicHandlerKeys[] = {
  L"*\\shellex\\ContextMenuHandlers\\7-Zip-Zstandard",
  L"Folder\\shellex\\ContextMenuHandlers\\7-Zip-Zstandard",
  L"Directory\\shellex\\ContextMenuHandlers\\7-Zip-Zstandard",
  L"Directory\\shellex\\DragDropHandlers\\7-Zip-Zstandard",
  L"Drive\\shellex\\DragDropHandlers\\7-Zip-Zstandard"
};

static bool ReadClassicDefault(HKEY root, const wchar_t *path, UString &value)
{
  wchar_t data[32768];
  DWORD size = sizeof(data), kind = 0;
  if (::RegGetValueW(root, path, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
      &kind, data, &size) != ERROR_SUCCESS)
    return false;
  value = data;
  return true;
}

static bool IsClassicMenuRegistered()
{
  UString registered, dll;
  return ReadClassicDefault(HKEY_CLASSES_ROOT, kClassicHandlerKeys[0], registered) &&
      registered.IsEqualTo_NoCase(kClassicClsid) &&
      ReadClassicDefault(HKEY_CLASSES_ROOT, kClassicDllKey, dll) &&
      ::GetFileAttributesW(dll) != INVALID_FILE_ATTRIBUTES;
}

static LONG SetClassicMenuForUser(bool enable)
{
  const UString classes = L"Software\\Classes\\";
  const UString dllPath = GetModuleDirWithSlash() + L"7-zip.dll";
  const UString dllKey = classes + kClassicDllKey;
  if (enable && ::GetFileAttributesW(dllPath) == INVALID_FILE_ATTRIBUTES)
    return ERROR_FILE_NOT_FOUND;

  UString registered;
  const bool perUserDll = ReadClassicDefault(HKEY_CURRENT_USER, dllKey, registered);
  if (perUserDll && !registered.IsEqualTo_NoCase(dllPath))
    return ERROR_ALREADY_EXISTS;
  if (!enable && !perUserDll)
    return ERROR_SUCCESS;

  LONG result = ERROR_SUCCESS;
  if (enable)
  {
    HKEY key = NULL;
    result = ::RegCreateKeyExW(HKEY_CURRENT_USER, dllKey, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &key, NULL);
    if (result != ERROR_SUCCESS) return result;
    result = ::RegSetValueExW(key, NULL, 0, REG_SZ, (const BYTE *)(const wchar_t *)dllPath,
        (dllPath.Len() + 1) * sizeof(wchar_t));
    if (result == ERROR_SUCCESS)
    {
      static const wchar_t model[] = L"Apartment";
      result = ::RegSetValueExW(key, L"ThreadingModel", 0, REG_SZ, (const BYTE *)model, sizeof(model));
    }
    ::RegCloseKey(key);
    if (result != ERROR_SUCCESS) return result;
  }

  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kClassicHandlerKeys); ++i)
  {
    const UString key = classes + kClassicHandlerKeys[i];
    if (enable)
    {
      HKEY handler = NULL;
      const LONG opened = ::RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL,
          REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &handler, NULL);
      if (opened != ERROR_SUCCESS) { result = opened; break; }
      result = ::RegSetValueExW(handler, NULL, 0, REG_SZ, (const BYTE *)kClassicClsid, sizeof(kClassicClsid));
      ::RegCloseKey(handler);
    }
    else if (ReadClassicDefault(HKEY_CURRENT_USER, key, registered) && registered.IsEqualTo_NoCase(kClassicClsid))
      result = ::RegDeleteKeyW(HKEY_CURRENT_USER, key);
    if (result != ERROR_SUCCESS) break;
  }
  if (!enable && result == ERROR_SUCCESS)
    result = ::RegDeleteKeyW(HKEY_CURRENT_USER, dllKey);
  ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
  return result;
}

static bool IsWin11SparseRegistered()
{
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
      L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages",
      0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return false;
  bool found = false;
  for (DWORD idx = 0; ; idx++)
  {
    wchar_t name[256];
    DWORD sz = Z7_ARRAY_SIZE(name);
    if (::RegEnumKeyExW(hKey, idx, name, &sz, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
      break;
    UString s(name);
    if (s.IsPrefixedBy(L"UnlockZip.ShellExt_"))
    {
      found = true;
      break;
    }
  }
  ::RegCloseKey(hKey);
  return found;
}

static bool HasWin11SparseFiles()
{
  const UString dir = GetModuleDirWithSlash();
  const UString msix = dir + L"UnlockZipSparse.msix";
  const UString ps1 = dir + L"register-win11-menu.ps1";
  return (::GetFileAttributesW(msix) != INVALID_FILE_ATTRIBUTES) &&
         (::GetFileAttributesW(ps1) != INVALID_FILE_ATTRIBUTES);
}

static bool IsAsciiDigits(const wchar_t *s, unsigned len)
{
  if (len == 0) return false;
  for (unsigned i = 0; i < len; i++)
    if (s[i] < L'0' || s[i] > L'9')
      return false;
  return true;
}

static void ResolveMultiVolume(UString &path, UString &outMissingErr)
{
  outMissingErr.Empty();
  const int dot = path.ReverseFind_Dot();
  if (dot <= 0)
    return;
  const UString ext = path.Ptr((unsigned)(dot + 1));
  UString extLower = ext;
  extLower.MakeLower_Ascii();

  // Case 1: .z01 .. .z99 -> switch to main .zip
  if (extLower.Len() == 3 && extLower[0] == L'z' && IsAsciiDigits(extLower.Ptr(1), 2))
  {
    UString mainZip = path.Left((unsigned)dot) + L".zip";
    NFind::CFileInfo fi;
    if (fi.Find(us2fs(mainZip)))
      path = mainZip;
    else
      outMissingErr = L"Missing main volume: " + mainZip;
    return;
  }

  // Case 2: .001 .. .999 split volumes
  if (ext.Len() == 3 && IsAsciiDigits(ext, 3))
  {
    const UString stem = path.Left((unsigned)(dot + 1));
    const UString firstVol = stem + L"001";
    NFind::CFileInfo fi;
    if (ext != L"001")
    {
      if (fi.Find(us2fs(firstVol)))
        path = firstVol;
      else
      {
        outMissingErr = L"Missing first volume: " + firstVol;
        return;
      }
    }
    // Probe up to 64 volumes to detect missing middle gaps (e.g. .001 & .003 exist, .002 missing)
    unsigned maxFound = 1;
    bool present[65];
    for (unsigned k = 0; k <= 64; k++) present[k] = false;
    present[1] = true;
    for (unsigned k = 2; k <= 64; k++)
    {
      wchar_t num[8];
      swprintf_s(num, 8, L"%03u", k);
      UString cand = stem + num;
      if (fi.Find(us2fs(cand)))
      {
        present[k] = true;
        maxFound = k;
      }
    }
    for (unsigned k = 2; k < maxFound; k++)
    {
      if (!present[k])
      {
        wchar_t num[8];
        swprintf_s(num, 8, L"%03u", k);
        outMissingErr = L"Missing volume: " + stem + num;
        return;
      }
    }
    return;
  }

  // Case 3: .partN.rar
  if (extLower == L"rar")
  {
    UString beforeRar = path.Left((unsigned)dot);
    const int dot2 = beforeRar.ReverseFind_Dot();
    if (dot2 > 0)
    {
      UString partTok = beforeRar.Ptr((unsigned)(dot2 + 1));
      UString partLower = partTok;
      partLower.MakeLower_Ascii();
      if (partLower.IsPrefixedBy(L"part") && IsAsciiDigits(partLower.Ptr(4), partLower.Len() - 4))
      {
        const unsigned digits = partLower.Len() - 4;
        const UString stem = beforeRar.Left((unsigned)(dot2 + 1)) + L"part";
        NFind::CFileInfo fi;
        wchar_t fmt[16];
        swprintf_s(fmt, 16, L"%%0%uu", digits);
        wchar_t oneBuf[16];
        swprintf_s(oneBuf, 16, fmt, 1u);
        UString firstPart = stem + oneBuf + L".rar";
        if (fi.Find(us2fs(firstPart)))
          path = firstPart;
        else
        {
          outMissingErr = L"Missing first volume: " + firstPart;
          return;
        }
        unsigned maxFound = 1;
        bool present[65];
        for (unsigned k = 0; k <= 64; k++) present[k] = false;
        present[1] = true;
        for (unsigned k = 2; k <= 64; k++)
        {
          wchar_t nb[16];
          swprintf_s(nb, 16, fmt, k);
          UString cand = stem + nb + L".rar";
          if (fi.Find(us2fs(cand)))
          {
            present[k] = true;
            maxFound = k;
          }
        }
        for (unsigned k = 2; k < maxFound; k++)
        {
          if (!present[k])
          {
            wchar_t nb[16];
            swprintf_s(nb, 16, fmt, k);
            outMissingErr = L"Missing volume: " + stem + nb + L".rar";
            return;
          }
        }
      }
    }
  }
}

static UInt64 ParseVolumeSizeBytes(UString s)
{
  s.Trim();
  if (s.IsEmpty()) return 0;
  UInt64 mult = 1;
  const wchar_t last = s.Back();
  if (last == L'k' || last == L'K') { mult = 1024ULL; s.DeleteBack(); }
  else if (last == L'm' || last == L'M') { mult = 1024ULL * 1024ULL; s.DeleteBack(); }
  else if (last == L'g' || last == L'G') { mult = 1024ULL * 1024ULL * 1024ULL; s.DeleteBack(); }
  else if (last == L'b' || last == L'B') { s.DeleteBack(); }
  s.Trim();
  if (s.IsEmpty()) return 0;
  const Int64 n = _wtoi64(s);
  return (n > 0) ? (UInt64)n * mult : 0;
}

struct CModernArcItem
{
  UInt32 Index;
  UString FullPath; // normalized with '/' separators
  UString Name;
  UString Ext;
  bool IsDir;
  UInt64 Size;
  UInt64 PackedSize;
  UString MTime;
  bool Encrypted;
};

struct CRowView
{
  Int32 Index; // -1 for synthesized virtual folder
  UString Name;
  UString FullPath;
  UString Ext;
  bool IsDir;
  UInt64 Size;
  UInt64 PackedSize;
  UString MTime;
  bool Encrypted;
};

static int CompareRows(void *const *a, void *const *b, void *)
{
  const CRowView *ra = *(const CRowView *const *)a;
  const CRowView *rb = *(const CRowView *const *)b;
  if (ra->IsDir != rb->IsDir)
    return ra->IsDir ? -1 : 1;
  return MyStringCompareNoCase(ra->Name, rb->Name);
}

static void NormalizeArcPath(UString &p)
{
  p.Replace(L'\\', L'/');
  while (!p.IsEmpty() && p[0] == L'/')
    p.Delete(0);
  while (!p.IsEmpty() && p.Back() == L'/')
    p.DeleteBack();
}

static UString GetExtLower(const UString &name, bool isDir)
{
  if (isDir)
    return L"__dir__";
  const int dot = name.ReverseFind_Dot();
  if (dot < 0 || (unsigned)dot + 1 >= name.Len())
    return L"__file__";
  UString ext = name.Ptr((unsigned)(dot + 1));
  ext.MakeLower_Ascii();
  return ext;
}

static UString FileTimeToDisplay(const FILETIME &ft)
{
  FILETIME localFt;
  SYSTEMTIME st;
  if (!::FileTimeToLocalFileTime(&ft, &localFt) || !::FileTimeToSystemTime(&localFt, &st))
    return L"";
  wchar_t buf[32];
  swprintf_s(buf, 32, L"%04u-%02u-%02u %02u:%02u",
      (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay,
      (unsigned)st.wHour, (unsigned)st.wMinute);
  return UString(buf);
}

static UString TaskArchiveName(const UString &path)
{
  const int slash = path.ReverseFind_PathSepar();
  return slash < 0 ? path : UString(path.Ptr((unsigned)slash + 1));
}

static UString VolumePath(const UString &path, unsigned index)
{
  wchar_t extension[16];
  swprintf_s(extension, Z7_ARRAY_SIZE(extension), L".%03u", index);
  return path + extension;
}

class CCompressionBackup
{
  UStringVector _original;
  UStringVector _backup;
  unsigned _moved = 0;

public:
  ~CCompressionBackup() { Finish(false); }

  DWORD Prepare(const UString &path, bool split)
  {
    if (NFind::DoesFileExist_Raw(us2fs(path)))
      _original.Add(path);
    if (split)
      for (unsigned index = 1; index <= 999; ++index)
      {
        const UString volume = VolumePath(path, index);
        if (!NFind::DoesFileExist_Raw(us2fs(volume))) break;
        _original.Add(volume);
      }
    if (_original.IsEmpty())
      return ERROR_SUCCESS;
    GUID id;
    wchar_t guid[40];
    if (::CoCreateGuid(&id) != S_OK || !::StringFromGUID2(id, guid, Z7_ARRAY_SIZE(guid)))
      return ERROR_GEN_FAILURE;
    for (unsigned i = 0; i < _original.Size(); ++i)
      _backup.Add(_original[i] + L".unlockzip-backup-" + guid);
    for (; _moved < _original.Size(); ++_moved)
      if (!::MoveFileExW(_original[_moved], _backup[_moved], MOVEFILE_WRITE_THROUGH))
        return ::GetLastError();
    return ERROR_SUCCESS;
  }

  UString Finish(bool keepNew)
  {
    UString failed;
    while (_moved != 0)
    {
      --_moved;
      const UString &source = _backup[_moved];
      const bool ok = keepNew
          ? NDir::DeleteFileAlways(us2fs(source))
          : ::MoveFileExW(source, _original[_moved], MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
      if (!ok) failed = source;
    }
    return failed;
  }
};

struct CExtractSource
{
  UString Path;
  UString Password;
  UString Codepage;
};

enum class EPostAction { None, OpenFolder, CloseWindow, Sleep, Shutdown };

static bool ReadPostAction(const NModernJson::CVal &params, EPostAction &action)
{
  const NModernJson::CVal *value = params.Get(L"postAction");
  if (!value)
  {
    action = params.GetBool(L"openFolder", true) ? EPostAction::OpenFolder : EPostAction::None;
    return true;
  }
  if (value->Type != NModernJson::kString)
    return false;
  const UString &name = value->StrVal;
  if (name == L"none") action = EPostAction::None;
  else if (name == L"openFolder") action = EPostAction::OpenFolder;
  else if (name == L"closeWindow") action = EPostAction::CloseWindow;
  else if (name == L"sleep") action = EPostAction::Sleep;
  else if (name == L"shutdown") action = EPostAction::Shutdown;
  else return false;
  return true;
}

static UString DescribeWin32Error(const wchar_t *operation, DWORD code)
{
  UString error(operation);
  error += L" (Windows error ";
  error += NModernJson::UInt64ToW(code);
  error += L")";
  return error;
}

static UString RunPostAction(EPostAction action, const UString &outPath)
{
  if (action == EPostAction::OpenFolder)
  {
    const INT_PTR result = (INT_PTR)::ShellExecuteW(NULL, L"open", outPath, NULL, NULL, SW_SHOWNORMAL);
    return result > 32 ? UString() : DescribeWin32Error(L"Cannot open the extraction folder", (DWORD)result);
  }
  if (action != EPostAction::Sleep && action != EPostAction::Shutdown)
    return UString();

  static std::mutex powerMutex;
  std::lock_guard<std::mutex> lock(powerMutex);
  HANDLE token = NULL;
  const wchar_t *operation = action == EPostAction::Sleep ? L"Cannot suspend this computer" : L"Cannot shut down this computer";
  if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
    return DescribeWin32Error(operation, ::GetLastError());
  TOKEN_PRIVILEGES request = {}, previous = {};
  DWORD previousSize = sizeof(previous);
  DWORD error = ERROR_SUCCESS;
  request.PrivilegeCount = 1;
  request.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
  if (!::LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &request.Privileges[0].Luid) ||
      !::AdjustTokenPrivileges(token, FALSE, &request, sizeof(previous), &previous, &previousSize))
    error = ::GetLastError();
  else
  {
    error = ::GetLastError();
    if (error == ERROR_SUCCESS)
    {
      if (action == EPostAction::Sleep)
      {
        ::SetLastError(ERROR_SUCCESS);
        if (!::SetSuspendState(FALSE, FALSE, FALSE))
        {
          error = ::GetLastError();
          if (!error) error = ERROR_NOT_SUPPORTED;
        }
      }
      else if (!::InitiateSystemShutdownExW(NULL, NULL, 0, FALSE, FALSE,
          SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_FLAG_PLANNED))
        error = ::GetLastError();
      ::AdjustTokenPrivileges(token, FALSE, &previous, 0, NULL, NULL);
    }
  }
  ::CloseHandle(token);
  return error == ERROR_SUCCESS ? UString() : DescribeWin32Error(operation, error);
}

static void SendTaskFinished(IModernEventSink &sink, const UString &taskId, const wchar_t *phase,
    const UString &outPath, const UStringVector &writtenFiles, const UString &error, EPostAction action)
{
  UString json = L"{\"taskId\":";
  NModernJson::AppendEscapedW(json, taskId);
  json += L",\"phase\":";
  NModernJson::AppendEscapedW(json, phase);
  json += L",\"percent\":100,\"currentFile\":\"\",\"done\":true,\"ok\":";
  json += error.IsEmpty() ? L"true" : L"false";
  json += L",\"outPath\":";
  NModernJson::AppendEscapedW(json, outPath);
  json += L",\"writtenFiles\":[";
  for (unsigned i = 0; i < writtenFiles.Size(); ++i)
  {
    if (i) json += L',';
    NModernJson::AppendEscapedW(json, writtenFiles[i]);
  }
  json += L"]";
  if (!error.IsEmpty())
  {
    json += L",\"error\":";
    NModernJson::AppendEscapedW(json, error);
  }
  if (action == EPostAction::CloseWindow && error.IsEmpty())
    json += L",\"postAction\":\"closeWindow\"";
  json += L"}";
  sink.SendEvent(L"task.progress", json);
}

class CModernOpenCb Z7_final : public IOpenCallbackUI
{
public:
  UString Password;
  bool PasswordIsDefined;
  bool PasswordAsked;
  const std::atomic<bool> *Cancel;
  ICryptoGetTextPassword *Prompt = NULL;

  explicit CModernOpenCb(const std::atomic<bool> *cancel = NULL):
      PasswordIsDefined(false), PasswordAsked(false), Cancel(cancel) {}

  HRESULT Open_CheckBreak() Z7_override { return Cancel && Cancel->load() ? E_ABORT : S_OK; }
  HRESULT Open_SetTotal(const UInt64 *, const UInt64 *) Z7_override { return Open_CheckBreak(); }
  HRESULT Open_SetCompleted(const UInt64 *, const UInt64 *) Z7_override { return Open_CheckBreak(); }
  HRESULT Open_Finished() Z7_override { return S_OK; }
  HRESULT Open_CryptoGetTextPassword(BSTR *password) Z7_override
  {
    PasswordAsked = true;
    if (!PasswordIsDefined)
      return Prompt ? Prompt->CryptoGetTextPassword(password) : E_ABORT;
    return StringToBstr(Password, password);
  }
};

class CModernExtractCb Z7_final :
  public IExtractCallbackUI,
  public IFolderArchiveExtractCallback,
  public ICryptoGetTextPassword,
  public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_3(IProgress, IFolderArchiveExtractCallback, ICryptoGetTextPassword)

  IModernEventSink *_sink;
  UString _taskId;
  UInt64 _total;
  UInt64 _completed;
  DWORD _lastEmitTick;
  UString _curFile;
  const wchar_t *_phase = L"extract";
public:
  UString Password;
  bool PasswordIsDefined;
  const std::atomic<bool> *Cancel;
  UString LastError;
  UString ArchivePath;
  bool Interactive = false;
  NExtract::NOverwriteMode::EEnum OverwriteRemaining = NExtract::NOverwriteMode::kAsk;
  bool SaveToVault = false;
  bool SkipContribute = true;

  void WaitingForInput(const wchar_t *reason)
  {
    UString event = L"{\"taskId\":";
    NModernJson::AppendEscapedW(event, _taskId);
    event += L",\"archiveName\":";
    NModernJson::AppendEscapedW(event, TaskArchiveName(ArchivePath));
    event += L",\"reason\":";
    NModernJson::AppendEscapedW(event, reason);
    event += L"}";
    _sink->SendEvent(L"task.waitingInput", event);
  }

  CModernExtractCb(IModernEventSink *sink, const UString &taskId, const std::atomic<bool> *cancel = NULL)
    : _sink(sink), _taskId(taskId), _total(0), _completed(0), _lastEmitTick(0),
      PasswordIsDefined(false), Cancel(cancel) {}

  void SetPhase(const wchar_t *phase) { _phase = phase; }

  void EmitProgress(bool force)
  {
    if (_taskId.IsEmpty())
      return;
    const DWORD now = ::GetTickCount();
    if (!force && (now - _lastEmitTick) < 40)
      return;
    _lastEmitTick = now;
    int pct = 0;
    if (_total > 0)
      pct = (int)((_completed * 100) / _total);
    if (pct > 100) pct = 100;

    UString ev = L"{\"taskId\":";
    NModernJson::AppendEscapedW(ev, _taskId);
    ev += L",\"phase\":";
    NModernJson::AppendEscapedW(ev, _phase);
    ev += L",\"percent\":";
    ev += NModernJson::Int64ToW(pct);
    ev += L",\"currentFile\":";
    NModernJson::AppendEscapedW(ev, _curFile);
    ev += L",\"done\":false}";
    _sink->SendEvent(L"task.progress", ev);
  }

  // IProgress
  STDMETHOD(SetTotal)(UInt64 total) Z7_override
  {
    _total = total;
    return Cancel && Cancel->load() ? E_ABORT : S_OK;
  }
  STDMETHOD(SetCompleted)(const UInt64 *completeValue) Z7_override
  {
    if (Cancel && Cancel->load())
      return E_ABORT;
    if (completeValue)
      _completed = *completeValue;
    EmitProgress(false);
    return S_OK;
  }

  // IFolderArchiveExtractCallback
  STDMETHOD(AskOverwrite)(
      const wchar_t *existing, const FILETIME *existingTime, const UInt64 *existingSize,
      const wchar_t *incoming, const FILETIME *incomingTime, const UInt64 *incomingSize,
      Int32 *answer) Z7_override
  {
    if (Cancel && Cancel->load()) return E_ABORT;
    if (!Interactive)
    {
      *answer = NOverwriteAnswer::kYesToAll;
      return S_OK;
    }
    WaitingForInput(L"conflict");
    COverwriteDialog dialog;
    dialog.PlacementOwner = _sink->GetOwnerHwnd();
    dialog.CancelFlag = Cancel;
    dialog.DefaultButton_is_NO = true;
    dialog.OldFileInfo.Path = existing;
    dialog.OldFileInfo.Is_FileSystemFile = true;
    dialog.OldFileInfo.SetTime2(existingTime);
    dialog.OldFileInfo.SetSize2(existingSize);
    dialog.NewFileInfo.Path = incoming;
    dialog.NewFileInfo.SetTime2(incomingTime);
    dialog.NewFileInfo.SetSize2(incomingSize);
    switch (dialog.Create())
    {
      case IDYES: *answer = NOverwriteAnswer::kYes; break;
      case IDNO: *answer = NOverwriteAnswer::kNo; break;
      case IDB_YES_TO_ALL:
        OverwriteRemaining = NExtract::NOverwriteMode::kOverwrite;
        *answer = NOverwriteAnswer::kYesToAll;
        break;
      case IDB_NO_TO_ALL:
        OverwriteRemaining = NExtract::NOverwriteMode::kSkip;
        *answer = NOverwriteAnswer::kNoToAll;
        break;
      case IDB_AUTO_RENAME:
        OverwriteRemaining = NExtract::NOverwriteMode::kRename;
        *answer = NOverwriteAnswer::kAutoRename;
        break;
      case IDB_AUTO_RENAME_ONCE: *answer = NOverwriteAnswer::kAutoRenameOnce; break;
      default: return E_ABORT;
    }
    EmitProgress(true);
    return S_OK;
  }
  STDMETHOD(PrepareOperation)(const wchar_t *name, Int32, Int32, const UInt64 *) Z7_override
  {
    if (Cancel && Cancel->load())
      return E_ABORT;
    if (name) _curFile = name;
    EmitProgress(false);
    return S_OK;
  }
  STDMETHOD(MessageError)(const wchar_t *message) Z7_override
  {
    if (message && LastError.IsEmpty())
      LastError = message;
    return S_OK;
  }
  STDMETHOD(SetOperationResult)(Int32 opRes, Int32) Z7_override
  {
    if (opRes != NArchive::NExtract::NOperationResult::kOK && LastError.IsEmpty())
    {
      if (opRes == NArchive::NExtract::NOperationResult::kWrongPassword)
        LastError = L"Wrong password";
      else if (opRes == NArchive::NExtract::NOperationResult::kCRCError)
        LastError = L"CRC error";
      else if (opRes == NArchive::NExtract::NOperationResult::kDataError)
        LastError = L"Data error";
      else
        LastError = L"Extraction error";
    }
    return S_OK;
  }

  // ICryptoGetTextPassword
  STDMETHOD(CryptoGetTextPassword)(BSTR *password) Z7_override
  {
    if (Cancel && Cancel->load()) return E_ABORT;
    if (!PasswordIsDefined)
    {
      if (!Interactive) return E_ABORT;
#ifdef Z7_PWFREE
      PasswordIsDefined = NPwFree::TryArchiveCommentPassword(us2fs(ArchivePath),
          (UInt32)(Int32)-1, Password, Cancel);
      if (!PasswordIsDefined && ReadRegBool(L"ClipboardAutoTry", true))
        PasswordIsDefined = CPasswordDialog::TryClipboardUnlock(us2fs(ArchivePath), Password);
#endif
      if (!PasswordIsDefined)
      {
        WaitingForInput(L"password");
        CPasswordDialog dialog;
        dialog.ArchivePath = ArchivePath;
        dialog.PlacementOwner = _sink->GetOwnerHwnd();
        dialog.CancelFlag = Cancel;
        if (dialog.Create() != IDOK) return E_ABORT;
        Password = dialog.Password;
        PasswordIsDefined = true;
        SaveToVault = dialog.SaveToVault;
        SkipContribute = dialog.SkipContribute || dialog.UnlockedFromCloud;
        EmitProgress(true);
      }
    }
    return StringToBstr(Password, password);
  }

  // IExtractCallbackUI
  HRESULT BeforeOpen(const wchar_t *, bool) Z7_override { return S_OK; }
  HRESULT OpenResult(const CCodecs *, const CArchiveLink &, const wchar_t *, HRESULT) Z7_override { return S_OK; }
  HRESULT ThereAreNoFiles() Z7_override
  {
    if (Interactive) LastError = L"No matching archive entries";
    return S_OK;
  }
  HRESULT ExtractResult(HRESULT) Z7_override { return S_OK; }
  #ifndef Z7_NO_CRYPTO
  HRESULT SetPassword(const UString &password) Z7_override
  {
    Password = password;
    PasswordIsDefined = true;
    return S_OK;
  }
  #endif
};

class CModernUpdateCb Z7_final : public IUpdateCallbackUI2
{
  IModernEventSink *_sink;
  UString _taskId;
  UInt64 _total;
  UInt64 _completed;
  DWORD _lastEmitTick;
  UString _curFile;
public:
  UString Password;
  bool PasswordIsDefined;
  volatile LONG CancelFlag;

  CModernUpdateCb(IModernEventSink *sink, const UString &taskId)
    : _sink(sink), _taskId(taskId), _total(0), _completed(0), _lastEmitTick(0),
      PasswordIsDefined(false), CancelFlag(0) {}

  void EmitProgress(bool force)
  {
    if (_taskId.IsEmpty())
      return;
    const DWORD now = ::GetTickCount();
    if (!force && (now - _lastEmitTick) < 40)
      return;
    _lastEmitTick = now;
    int pct = 0;
    if (_total > 0)
      pct = (int)((_completed * 100) / _total);
    if (pct > 100) pct = 100;

    UString ev = L"{\"taskId\":";
    NModernJson::AppendEscapedW(ev, _taskId);
    ev += L",\"phase\":\"compress\",\"percent\":";
    ev += NModernJson::Int64ToW(pct);
    ev += L",\"currentFile\":";
    NModernJson::AppendEscapedW(ev, _curFile);
    ev += L",\"done\":false}";
    _sink->SendEvent(L"task.progress", ev);
  }

  HRESULT WriteSfx(const wchar_t *, UInt64) Z7_override { return S_OK; }
  HRESULT SetTotal(UInt64 size) Z7_override { _total = size; return S_OK; }
  HRESULT SetCompleted(const UInt64 *completeValue) Z7_override
  {
    if (::InterlockedCompareExchange(&CancelFlag, 0, 0) != 0)
      return E_ABORT;
    if (completeValue) _completed = *completeValue;
    EmitProgress(false);
    return S_OK;
  }
  HRESULT SetRatioInfo(const UInt64 *, const UInt64 *) Z7_override { return S_OK; }
  HRESULT CheckBreak() Z7_override
  {
    return (::InterlockedCompareExchange(&CancelFlag, 0, 0) != 0) ? E_ABORT : S_OK;
  }
  HRESULT SetNumItems(const CArcToDoStat &) Z7_override { return S_OK; }
  HRESULT GetStream(const wchar_t *name, bool, bool, UInt32) Z7_override
  {
    if (name) _curFile = name;
    EmitProgress(false);
    return S_OK;
  }
  HRESULT OpenFileError(const FString &, DWORD) Z7_override { return S_OK; }
  HRESULT ReadingFileError(const FString &, DWORD) Z7_override { return S_OK; }
  HRESULT SetOperationResult(Int32) Z7_override { return S_OK; }
  HRESULT ReportExtractResult(Int32, Int32, const wchar_t *) Z7_override { return S_OK; }
  HRESULT ReportUpdateOperation(UInt32, const wchar_t *name, bool) Z7_override
  {
    if (name) _curFile = name;
    return S_OK;
  }
  HRESULT CryptoGetTextPassword2(Int32 *passwordIsDefined, BSTR *password) Z7_override
  {
    if (passwordIsDefined)
      *passwordIsDefined = BoolToInt(PasswordIsDefined);
    if (!PasswordIsDefined)
      return S_OK;
    return StringToBstr(Password, password);
  }
  HRESULT CryptoGetTextPassword(BSTR *password) Z7_override
  {
    if (!PasswordIsDefined)
      return E_ABORT;
    return StringToBstr(Password, password);
  }
  HRESULT ShowDeleteFile(const wchar_t *, bool) Z7_override { return S_OK; }
  HRESULT OpenResult(const CCodecs *, const CArchiveLink &, const wchar_t *, HRESULT) Z7_override { return S_OK; }
  HRESULT StartScanning() Z7_override { return S_OK; }
  HRESULT FinishScanning(const CDirItemsStat &) Z7_override { return S_OK; }
  HRESULT StartOpenArchive(const wchar_t *) Z7_override { return S_OK; }
  HRESULT StartArchive(const wchar_t *, bool) Z7_override { return S_OK; }
  HRESULT FinishArchive(const CFinishArchiveStat &) Z7_override { return S_OK; }
  HRESULT DeletingAfterArchiving(const FString &, bool) Z7_override { return S_OK; }
  HRESULT FinishDeletingAfterArchiving() Z7_override { return S_OK; }
  HRESULT MoveArc_Start(const wchar_t *, const wchar_t *, UInt64, Int32) Z7_override { return S_OK; }
  HRESULT MoveArc_Progress(UInt64, UInt64) Z7_override { return S_OK; }
  HRESULT MoveArc_Finish() Z7_override { return S_OK; }
  HRESULT ScanError(const FString &, DWORD) Z7_override { return S_OK; }
  HRESULT ScanProgress(const CDirItemsStat &, const FString &, bool) Z7_override { return S_OK; }
};

class CExpandCb Z7_final : public NArchiveExpander::IExpandProgressCallback
{
  IModernEventSink *_sink;
  UString _taskId;
  DWORD _lastTick;
  const std::atomic<bool> &_cancel;
public:
  CExpandCb(IModernEventSink *sink, const UString &taskId, const std::atomic<bool> &cancel)
    : _sink(sink), _taskId(taskId), _lastTick(0), _cancel(cancel) {}

  void OnExpandProgress(UInt64 completedBytes, UInt64 totalBytes, const wchar_t *currentFile) Z7_override
  {
    const DWORD now = ::GetTickCount();
    if ((now - _lastTick) < 40) return;
    _lastTick = now;
    int pct = totalBytes > 0 ? (int)((completedBytes * 100) / totalBytes) : 0;
    if (pct > 100) pct = 100;
    UString ev = L"{\"taskId\":";
    NModernJson::AppendEscapedW(ev, _taskId);
    ev += L",\"phase\":\"expand\",\"percent\":";
    ev += NModernJson::Int64ToW(pct);
    ev += L",\"currentFile\":";
    NModernJson::AppendEscapedW(ev, currentFile ? currentFile : L"");
    ev += L",\"done\":false}";
    _sink->SendEvent(L"task.progress", ev);
  }

  bool ShouldCancelExpand() Z7_override { return _cancel.load(); }
};

} // namespace

struct CModernService::Impl : std::enable_shared_from_this<CModernService::Impl>
{
  IModernEventSink *Sink;
  CRITICAL_SECTION Cs;
  std::mutex WorkerMutex;
  std::condition_variable WorkersDone;
  unsigned ActiveWorkers;
  std::atomic<bool> ShutdownFlag;
  std::atomic<bool> OpenCancelFlag;
  volatile LONG BgUnlockCancelFlag;
  UString CheckedUpdateUrl;

  typedef std::shared_ptr<std::atomic<bool> > CTaskCancel;
  std::map<std::wstring, CTaskCancel> Tasks;

  CTaskCancel StartTask(const UString &id)
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    if (id.IsEmpty() || ShutdownFlag.load())
      return CTaskCancel();
    const CTaskCancel cancel = std::make_shared<std::atomic<bool> >(false);
    return Tasks.emplace((const wchar_t *)id, cancel).second ? cancel : CTaskCancel();
  }

  bool CancelTask(const UString &id)
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    const auto task = Tasks.find((const wchar_t *)id);
    if (task == Tasks.end()) return false;
    task->second->store(true);
    return true;
  }

  void FinishTask(const UString &id)
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    Tasks.erase((const wchar_t *)id);
  }

  struct CWorkerRegistration
  {
    Impl &Svc;
    explicit CWorkerRegistration(Impl &svc): Svc(svc) {}
    ~CWorkerRegistration() { Svc.WorkerFinished(); }
  };

  bool RegisterWorker()
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    if (ShutdownFlag.load())
      return false;
    ++ActiveWorkers;
    return true;
  }

  void WorkerFinished()
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    if (--ActiveWorkers == 0)
      WorkersDone.notify_all();
  }

  void Shutdown()
  {
    std::unique_lock<std::mutex> lock(WorkerMutex);
    ShutdownFlag.store(true);
    for (const auto &task : Tasks) task.second->store(true);
    OpenCancelFlag.store(true);
    ::InterlockedExchange(&BgUnlockCancelFlag, 1);
    WorkersDone.wait(lock, [this] { return ActiveWorkers == 0; });
    Sink = NULL;
  }

  void ResetOpenCancellation()
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    if (!ShutdownFlag.load())
      OpenCancelFlag.store(false);
  }

  void Notify7zGEdited()
  {
    std::lock_guard<std::mutex> lock(WorkerMutex);
    if (!ShutdownFlag.load())
      Sink->SendEvent(L"archive.edited", L"{\"ok\":true}");
  }

  // Cached currently open archive
  UString ArcPath;
  UString ArcFormat;
  UString ArcPassword;
  UString ArcCodepage;
  UString PwSource;
  bool ArcEncrypted;
  UInt64 TotalSize;
  UInt64 TotalPacked;
  CObjectVector<CModernArcItem> Items;

  Impl(IModernEventSink *sink)
    : Sink(sink), ActiveWorkers(0), ShutdownFlag(0), OpenCancelFlag(0), BgUnlockCancelFlag(0),
      ArcEncrypted(false), TotalSize(0), TotalPacked(0)
  {
    ::InitializeCriticalSection(&Cs);
  }

  ~Impl()
  {
    ::DeleteCriticalSection(&Cs);
  }

  static bool IsKnownArchiveExt(const UString &path)
  {
    const int dot = path.ReverseFind_Dot();
    if (dot < 0) return false;
    UString ext = path.Ptr((unsigned)(dot + 1));
    ext.MakeLower_Ascii();
    static const wchar_t * const kExts[] = {
      L"7z", L"zip", L"rar", L"tar", L"gz", L"tgz", L"xz", L"txz",
      L"bz2", L"tbz2", L"zst", L"tzst", L"lz4", L"lz5", L"br",
      L"cab", L"iso", L"wim", L"esd", L"deb", L"rpm", L"arj", L"lzh", L"001"
    };
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(kExts); i++)
      if (ext == kExts[i])
        return true;
    return false;
  }

  HRESULT OpenArchiveCore(UString path, const UString &userPass, UString &codepage,
      CZipEncoding &encoding,
      UString &outFormat, UString &outPass, UString &outPwSource,
      bool &outEncrypted, UInt64 &outTotalSize, UInt64 &outTotalPacked,
      CObjectVector<CModernArcItem> &outItems, bool &outNeedPassword,
      UString &outErrMsg, UString &outResolvedPath)
  {
    outItems.Clear();
    outFormat.Empty();
    outPass = userPass;
    outPwSource.Empty();
    outEncrypted = false;
    outTotalSize = 0;
    outTotalPacked = 0;
    outNeedPassword = false;
    outErrMsg.Empty();

    UString missingVolErr;
    ResolveMultiVolume(path, missingVolErr);
    outResolvedPath = path;
    if (!missingVolErr.IsEmpty())
    {
      outErrMsg = missingVolErr;
      return E_FAIL;
    }

    const bool automatic = codepage.IsEmpty() || codepage == L"auto";
    bool remembered = false;
    if (automatic)
    {
      UString saved = GetEncodingPreference(path, NULL);
      if (!saved.IsEmpty() && saved != L"auto" && NormalizeCodepage(saved))
      {
        codepage = saved;
        remembered = true;
      }
    }
    RINOK(LoadGlobalCodecs());
    CArchiveLink arcLink;
    CModernOpenCb openCb(&OpenCancelFlag);
    if (!userPass.IsEmpty())
    {
      openCb.Password = userPass;
      openCb.PasswordIsDefined = true;
      outPwSource = L"User";
    }

    CObjectVector<COpenType> emptyTypes;
    CIntVector emptyExcl;
    CObjectVector<CProperty> openProps;
    if (!codepage.IsEmpty() && codepage != L"auto")
    {
      CProperty cpProp;
      cpProp.Name = L"cp";
      cpProp.Value = (codepage == L"utf8") ? UString(L"65001") : codepage;
      openProps.Add(cpProp);
    }

    COpenOptions op;
    op.codecs = g_CodecsObj;
    op.types = &emptyTypes;
    op.excludedFormats = &emptyExcl;
    #ifndef Z7_SFX
    op.props = openProps.IsEmpty() ? NULL : &openProps;
    #endif
    op.filePath = path;

    // Open2 borrows a stream and callback in its options. Start each attempt
    // from the file path so a previous archive's released stream is never reused.
    const auto openFromPath = [&]()
    {
      COpenOptions attempt = op;
      return arcLink.Open2(attempt, &openCb);
    };
    HRESULT hr = openFromPath();

    // Clipboard Intelligence: if header-encrypted and no userPass given, try short clipboard text once
    if (hr != S_OK && openCb.PasswordAsked && userPass.IsEmpty() && ReadRegBool(L"ClipboardAutoTry", true))
    {
      UString clipPw;
      if (ReadClipboardShortPassword(clipPw))
      {
        openCb.Password = clipPw;
        openCb.PasswordIsDefined = true;
        openCb.PasswordAsked = false;
        hr = openFromPath();
        if (hr == S_OK)
        {
          outPass = clipPw;
          outPwSource = L"clipboard";
        }
        else
        {
          openCb.Password.Empty();
          openCb.PasswordIsDefined = false;
        }
      }
    }

    // Trim-whitespace fallback if user pasted a password with stray spaces/newlines
    if (hr != S_OK && openCb.PasswordAsked && !userPass.IsEmpty())
    {
      UString trimmed = userPass;
      trimmed.Trim();
      if (!trimmed.IsEmpty() && trimmed != userPass)
      {
        openCb.Password = trimmed;
        openCb.PasswordIsDefined = true;
        openCb.PasswordAsked = false;
        hr = openFromPath();
        if (hr == S_OK)
          outPass = trimmed;
      }
    }

    // Instant layer (<150ms): ONLY clipboard short password is tried on open so header-encrypted archives
    // enter the Unlock Dialog immediately without blocking.
    if (hr != S_OK && openCb.PasswordAsked)
    {
      outNeedPassword = true;
      return hr;
    }

    if (arcLink.Arcs.IsEmpty())
      return E_FAIL;

    const CArc *arcPtr = arcLink.GetArc();
    if (!arcPtr)
      return E_FAIL;
    if (arcPtr->FormatIndex >= 0 && (unsigned)arcPtr->FormatIndex < g_CodecsObj->Formats.Size())
      outFormat = g_CodecsObj->Formats[(unsigned)arcPtr->FormatIndex].Name;

    UInt32 numItems = 0;
    RINOK(arcPtr->Archive->GetNumberOfItems(&numItems));
    if (outFormat.IsEqualTo_NoCase(L"zip"))
    {
      if (automatic && !remembered)
      {
        encoding.Detect(arcPtr->Archive, numItems);
        if (!encoding.ShowBanner && !encoding.Detected.IsEmpty())
        {
          codepage = encoding.Detected == L"UTF-8" ? UString(L"65001") : encoding.Detected;
          CProperty &property = openProps.AddNew();
          property.Name = L"cp";
          property.Value = codepage;
          op.props = &openProps;
          RINOK(arcLink.Close());
          RINOK(openFromPath());
          arcPtr = arcLink.GetArc();
          if (!arcPtr)
            return E_FAIL;
          RINOK(arcPtr->Archive->GetNumberOfItems(&numItems));
        }
      }
      else
      {
        encoding.Detected = (codepage == L"65001" || codepage == L"utf8") ? UString(L"UTF-8") : codepage;
        encoding.Confidence = 100;
      }
    }
    const CArc &arc = *arcPtr;
    IInArchive *inArc = arc.Archive;

    for (UInt32 i = 0; i < numItems; i++)
    {
      CModernArcItem item;
      item.Index = i;

      NCOM::CPropVariant prop;
      if (inArc->GetProperty(i, kpidPath, &prop) == S_OK && prop.vt == VT_BSTR && prop.bstrVal)
        item.FullPath = prop.bstrVal;
      else
        item.FullPath = L"item";
      NormalizeArcPath(item.FullPath);

      const int slash = item.FullPath.ReverseFind(L'/');
      item.Name = (slash >= 0) ? item.FullPath.Ptr((unsigned)(slash + 1)) : item.FullPath;

      bool isDir = false;
      Archive_IsItem_Dir(inArc, i, isDir);
      item.IsDir = isDir;
      item.Ext = GetExtLower(item.Name, isDir);

      UInt64 sz = 0, psz = 0;
      prop.Clear();
      if (inArc->GetProperty(i, kpidSize, &prop) == S_OK)
        ConvertPropVariantToUInt64(prop, sz);
      prop.Clear();
      if (inArc->GetProperty(i, kpidPackSize, &prop) == S_OK)
        ConvertPropVariantToUInt64(prop, psz);
      item.Size = sz;
      item.PackedSize = psz;
      if (!isDir)
      {
        outTotalSize += sz;
        outTotalPacked += psz;
      }

      prop.Clear();
      if (inArc->GetProperty(i, kpidMTime, &prop) == S_OK && prop.vt == VT_FILETIME)
        item.MTime = FileTimeToDisplay(prop.filetime);

      bool enc = false;
      Archive_GetItemBoolProp(inArc, i, kpidEncrypted, enc);
      item.Encrypted = enc;
      if (enc) outEncrypted = true;

      outItems.Add(item);
    }

    // If archive has encrypted entries but headers weren't encrypted, try PwFree once automatically!
    #ifdef Z7_PWFREE
    if (outEncrypted && userPass.IsEmpty() && outPwSource.IsEmpty())
    {
      NFind::CFileInfo fi;
      UInt64 fsize = 0, fmtime = 0;
      if (fi.Find(us2fs(path)))
      {
        fsize = fi.Size;
        fmtime = ((UInt64)fi.MTime.dwHighDateTime << 32) | fi.MTime.dwLowDateTime;
      }
      NPwFree::CRequest req;
      FString fPath = us2fs(path);
      req.ArcPath = &fPath;
      req.Size = fsize;
      req.MTime = fmtime;
      req.FormatIndex = (arc.FormatIndex >= 0) ? (UInt32)arc.FormatIndex : (UInt32)(Int32)-1;
      req.HeadersEncrypted = false;
      UString archiveComment;
      NCOM::CPropVariant comment;
      // The ZIP EOCD path decodes its raw comment before applying heuristics.
      if (!outFormat.IsEqualTo_NoCase(L"zip") &&
          inArc->GetArchiveProperty(kpidComment, &comment) == S_OK && comment.vt == VT_BSTR && comment.bstrVal)
      {
        archiveComment = comment.bstrVal;
        req.ArchiveComment = &archiveComment;
      }

      NPwFree::CAnswer ans;
      if (NPwFree::Resolve(req, ans, &OpenCancelFlag) == S_OK && !ans.Password.IsEmpty())
      {
        outPass = ans.Password;
        for (unsigned i = 0; i < ans.ProviderName.Len(); i++)
          outPwSource += (wchar_t)(Byte)ans.ProviderName[i];
      }
    }
    #endif

    return S_OK;
  }

  struct CBgUnlockArg
  {
    std::shared_ptr<Impl> Svc;
    UString ArcPath;
  };

  static void TrySilentBgUnlock(const CBgUnlockArg *arg)
  {
    #ifdef Z7_PWFREE
    if (::InterlockedCompareExchange(&arg->Svc->BgUnlockCancelFlag, 0, 0) == 0 &&
        !arg->Svc->ShutdownFlag.load() &&
        ::OpenClipboard(NULL))
    {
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
      if (!clipPw.IsEmpty() && clipPw.Len() <= 128 &&
          ::InterlockedCompareExchange(&arg->Svc->BgUnlockCancelFlag, 0, 0) == 0)
      {
        AString utf8;
        ConvertUnicodeToUTF8(clipPw, utf8);
        NPwFree::IVerify *ver = NPwFree::CreateVerifier(us2fs(arg->ArcPath), (UInt32)(Int32)-1);
        const bool ok = (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()));
        delete ver;
        if (ok &&
            ::InterlockedCompareExchange(&arg->Svc->BgUnlockCancelFlag, 0, 0) == 0 &&
            !arg->Svc->ShutdownFlag.load())
        {
          ::EnterCriticalSection(&arg->Svc->Cs);
          const bool current = arg->Svc->ArcPath == arg->ArcPath;
          if (current)
          {
            arg->Svc->ArcPassword = clipPw;
            arg->Svc->PwSource = L"clipboard";
          }
          ::LeaveCriticalSection(&arg->Svc->Cs);
          if (!current)
            return;

          UString ev = L"{\"path\":";
          NModernJson::AppendEscapedW(ev, arg->ArcPath);
          ev += L",\"password\":";
          NModernJson::AppendEscapedW(ev, clipPw);
          ev += L",\"pwSource\":\"clipboard\"}";
          arg->Svc->Sink->SendEvent(L"archive.unlocked", ev);
          NPwFree::Community_ContributeAsync(us2fs(arg->ArcPath), clipPw);
        }
      }
    }
    #else
    (void)arg;
    #endif
  }

  static DWORD WINAPI BgUnlockThreadProc(LPVOID lp)
  {
    std::unique_ptr<CBgUnlockArg> arg(static_cast<CBgUnlockArg *>(lp));
    CWorkerRegistration registration(*arg->Svc);
    try
    {
      TrySilentBgUnlock(arg.get());
    }
    catch (...) {}
    return 0;
  }

  void StartSilentBgUnlock(const UString &path)
  {
    #ifdef Z7_PWFREE
    std::unique_ptr<CBgUnlockArg> arg(new CBgUnlockArg());
    arg->Svc = shared_from_this();
    arg->ArcPath = path;
    ::InterlockedExchange(&BgUnlockCancelFlag, 0);
    if (!RegisterWorker())
      return;
    CBgUnlockArg *raw = arg.release();
    HANDLE h = ::CreateThread(NULL, 0, BgUnlockThreadProc, raw, 0, NULL);
    if (h) ::CloseHandle(h);
    else { WorkerFinished(); delete raw; }
    #else
    (void)path;
    #endif
  }

  static UString QuoteArg(const UString &s)
  {
    UString quoted(L"\"");
    unsigned slashes = 0;
    for (unsigned i = 0; i < s.Len(); ++i)
    {
      const wchar_t c = s[i];
      if (c == L'\\')
      {
        ++slashes;
        continue;
      }
      const unsigned escaping = c == L'"' ? slashes * 2 + 1 : slashes;
      for (unsigned j = 0; j < escaping; ++j)
        quoted += L'\\';
      quoted += c;
      slashes = 0;
    }
    for (unsigned j = 0; j < slashes * 2; ++j)
      quoted += L'\\';
    quoted += L'"';
    return quoted;
  }

  static bool NormalizeCodepage(UString &codepage)
  {
    if (codepage.IsEmpty() || codepage == L"auto")
      return true;
    if (codepage == L"utf8")
      codepage = L"65001";
    if (codepage.Len() > 5)
      return false;
    for (unsigned i = 0; i < codepage.Len(); ++i)
      if (codepage[i] < L'0' || codepage[i] > L'9')
        return false;
    return wcstoul(codepage, NULL, 10) <= 65535;
  }

  static void AppendCodepageArg(UString &args, UString codepage)
  {
    if (NormalizeCodepage(codepage) && !codepage.IsEmpty() && codepage != L"auto")
    {
      args += L"-mcp=";
      args += codepage;
      args += L' ';
    }
  }

  static std::unique_ptr<NDir::CTempFile> WriteUtf8ListFile(const UStringVector &items)
  {
    std::unique_ptr<NDir::CTempFile> list(new NDir::CTempFile);
    NIO::COutFile file;
    if (items.IsEmpty() || !list->CreateRandomInTempFolder(FTEXT("UnlockZip_7zg"), &file))
      return NULL;
    for (unsigned i = 0; i < items.Size(); ++i)
    {
      const UString &line = items[i];
      if (line.IsEmpty() || line.Find(L'\r') >= 0 || line.Find(L'\n') >= 0 ||
          wmemchr(line, 0, line.Len()))
        return NULL;
      AString utf8;
      // 7-Zip strips a single pair of enclosing quotes after trimming the line.
      ConvertUnicodeToUTF8(UString(L"\"") + line + L'"', utf8);
      if (utf8.IsEmpty() || !file.WriteFull((const char *)utf8, utf8.Len()) ||
          !file.WriteFull("\r\n", 2))
        return NULL;
    }
    if (!file.Close())
      return NULL;
    return list;
  }

  struct C7zGPostJob
  {
    std::shared_ptr<Impl> Svc;
    HANDLE HProcess;
    std::unique_ptr<NDir::CTempFile> TempListFile;
    C7zGPostJob(): HProcess(NULL) {}
  };

  static DWORD WINAPI Wait7zGThreadProc(LPVOID lp)
  {
    std::unique_ptr<C7zGPostJob> job(static_cast<C7zGPostJob *>(lp));
    DWORD exitCode = 1;
    if (job->HProcess)
    {
      ::WaitForSingleObject(job->HProcess, INFINITE);
      ::GetExitCodeProcess(job->HProcess, &exitCode);
      ::CloseHandle(job->HProcess);
    }
    job->TempListFile.reset();
    if (exitCode == 0)
      job->Svc->Notify7zGEdited();
    return 0;
  }

  bool Launch7zG(const UString &args, C7zGPostJob *postJob)
  {
    std::unique_ptr<C7zGPostJob> job(postJob);
    const UString exePath = GetModuleDirWithSlash() + L"7zG.exe";
    UString cmdLine = QuoteArg(exePath);
    cmdLine += L" ";
    cmdLine += args;

    CByteBuffer cmdBuf((cmdLine.Len() + 1) * sizeof(wchar_t));
    memcpy((void *)cmdBuf, (const wchar_t *)cmdLine, (cmdLine.Len() + 1) * sizeof(wchar_t));

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    if (!::CreateProcessW(exePath, (LPWSTR)(void *)cmdBuf, NULL, NULL, FALSE,
        job ? CREATE_SUSPENDED : 0, NULL, NULL, &si, &pi))
      return false;

    bool launched = true;
    if (job)
    {
      job->Svc = shared_from_this();
      if (!::DuplicateHandle(::GetCurrentProcess(), pi.hProcess, ::GetCurrentProcess(),
          &job->HProcess, 0, FALSE, DUPLICATE_SAME_ACCESS))
      {
        ::TerminateProcess(pi.hProcess, 1);
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
        return false;
      }
      C7zGPostJob *raw = job.release();
      HANDLE waitThread = ::CreateThread(NULL, 0, Wait7zGThreadProc, raw, 0, NULL);
      if (!waitThread)
      {
        job.reset(raw);
        ::TerminateProcess(pi.hProcess, 1);
        ::CloseHandle(job->HProcess);
        launched = false;
      }
      else
      {
        // Keep our own process handle for the resume-failure path.
        if (::ResumeThread(pi.hThread) == (DWORD)-1)
        {
          ::TerminateProcess(pi.hProcess, 1);
          launched = false;
        }
        ::CloseHandle(waitThread);
      }
    }
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    return launched;
  }

  UString RunTrackedCompression(const UString &args, const std::atomic<bool> &cancel)
  {
    if (cancel.load())
      return UString(L"Task cancelled");
    GUID id;
    wchar_t guid[40];
    if (::CoCreateGuid(&id) != S_OK || !::StringFromGUID2(id, guid, Z7_ARRAY_SIZE(guid)))
      return UString(L"Cannot create a compression cancellation identifier");
    const UString name = UString(L"Local\\UnlockZip-") + guid;
    HANDLE event = ::CreateEventW(NULL, TRUE, FALSE, name);
    if (!event)
      return DescribeWin32Error(L"Cannot create the compression cancellation event", ::GetLastError());

    LPWCH parent = ::GetEnvironmentStringsW();
    if (!parent)
    {
      const DWORD error = ::GetLastError();
      ::CloseHandle(event);
      return DescribeWin32Error(L"Cannot read the compression environment", error);
    }
    const UString entry = UString(kTaskCancelEnv) + L"=" + name;
    std::vector<wchar_t> environment;
    bool added = false;
    for (const wchar_t *env = parent; *env; env += wcslen(env) + 1)
    {
      const size_t length = wcslen(env);
      const size_t keyLength = Z7_ARRAY_SIZE(kTaskCancelEnv) - 1;
      if (_wcsnicmp(env, kTaskCancelEnv, keyLength) == 0 && env[keyLength] == L'=')
        continue;
      if (!added && _wcsicmp(env, entry) > 0)
      {
        environment.insert(environment.end(), (const wchar_t *)entry, (const wchar_t *)entry + entry.Len() + 1);
        added = true;
      }
      environment.insert(environment.end(), env, env + length + 1);
    }
    ::FreeEnvironmentStringsW(parent);
    if (!added)
      environment.insert(environment.end(), (const wchar_t *)entry, (const wchar_t *)entry + entry.Len() + 1);
    environment.push_back(0);

    const UString exePath = GetModuleDirWithSlash() + L"7zG.exe";
    UString command = QuoteArg(exePath) + L" " + args;
    const wchar_t *const commandText = command;
    std::vector<wchar_t> commandLine(commandText, commandText + command.Len() + 1);
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!::CreateProcessW(exePath, commandLine.data(), NULL, NULL, FALSE,
        CREATE_UNICODE_ENVIRONMENT, environment.data(), NULL, &startup, &process))
    {
      const DWORD error = ::GetLastError();
      ::CloseHandle(event);
      return DescribeWin32Error(L"Cannot launch 7zG.exe", error);
    }
    ::CloseHandle(process.hThread);
    DWORD status = WAIT_TIMEOUT;
    while ((status = ::WaitForSingleObject(process.hProcess, 50)) == WAIT_TIMEOUT)
      if (cancel.load())
      {
        ::SetEvent(event);
        status = ::WaitForSingleObject(process.hProcess, INFINITE);
        break;
      }
    DWORD exitCode = 1;
    const bool exited = status == WAIT_OBJECT_0 && ::GetExitCodeProcess(process.hProcess, &exitCode);
    const DWORD waitError = exited ? ERROR_SUCCESS : ::GetLastError();
    ::CloseHandle(process.hProcess);
    ::CloseHandle(event);
    if (!exited)
      return DescribeWin32Error(L"Cannot wait for 7zG.exe", waitError);
    if (exitCode == 0)
      return UString();
    if (cancel.load() || exitCode == 255)
      return UString(L"Task cancelled");
    return DescribeWin32Error(L"7zG compression failed", exitCode);
  }

  void HandleOpenArchive(Int64 id, const UString &path, const UString &password,
      const UString &codepage, bool saveToVault, bool skipContribute)
  {
    ResetOpenCancellation();
    ::InterlockedExchange(&BgUnlockCancelFlag, 1);
    UString fmt, pass, pwSrc, errMsg, resolvedPath;
    bool enc = false, needPw = false;
    UInt64 totSz = 0, totPk = 0;
    CObjectVector<CModernArcItem> items;

    UString effectiveCodepage = codepage;
    CZipEncoding encoding;
    const HRESULT hr = OpenArchiveCore(path, password, effectiveCodepage, encoding,
        fmt, pass, pwSrc, enc, totSz, totPk, items, needPw, errMsg, resolvedPath);
    const UString finalPath = resolvedPath.IsEmpty() ? path : resolvedPath;
    if (needPw)
    {
      UString res = L"{\"needPassword\":true,\"path\":";
      NModernJson::AppendEscapedW(res, finalPath);
      encoding.AppendJson(res);
      res += L"}";
      Sink->SendRpcReply(id, true, res);
      return;
    }
    if (hr != S_OK)
    {
      Sink->SendRpcReply(id, false, !errMsg.IsEmpty() ? errMsg : UString(L"Failed to open archive"));
      return;
    }

    if (fmt.IsEqualTo_NoCase(L"zip") && !codepage.IsEmpty() && codepage != L"auto")
      GetEncodingPreference(finalPath, &effectiveCodepage);

    #ifdef Z7_PWFREE
    if (!pass.IsEmpty())
    {
      if (saveToVault && pwSrc == L"User")
        NPwFree::Vault_Add(pass, L"");
      if (!skipContribute && pwSrc != L"Cloud" && pwSrc != L"cloud" && pwSrc != L"comment")
        NPwFree::Community_ContributeAsync(us2fs(finalPath), pass);
    }
    #endif

    ::EnterCriticalSection(&Cs);
    ArcPath = finalPath;
    ArcFormat = fmt;
    ArcPassword = pass;
    ArcCodepage = effectiveCodepage.IsEmpty() ? UString(L"auto") : effectiveCodepage;
    PwSource = pwSrc;
    ArcEncrypted = enc;
    TotalSize = totSz;
    TotalPacked = totPk;
    Items = items;
    ::LeaveCriticalSection(&Cs);

    UString res = L"{\"needPassword\":false,\"path\":";
    NModernJson::AppendEscapedW(res, finalPath);
    res += L",\"format\":";
    NModernJson::AppendEscapedW(res, fmt);
    res += L",\"codepage\":";
    NModernJson::AppendEscapedW(res, effectiveCodepage.IsEmpty() ? UString(L"auto") : effectiveCodepage);
    encoding.AppendJson(res);
    res += L",\"totalEntries\":";
    res += NModernJson::UInt64ToW(items.Size());
    res += L",\"totalSize\":";
    res += NModernJson::UInt64ToW(totSz);
    res += L",\"totalPacked\":";
    res += NModernJson::UInt64ToW(totPk);
    res += L",\"encrypted\":";
    res += enc ? L"true" : L"false";
    res += L",\"pwSource\":";
    NModernJson::AppendEscapedW(res, pwSrc);
    res += L",\"crackedPassword\":";
    NModernJson::AppendEscapedW(res, pass);
    res += L"}";
    Sink->SendRpcReply(id, true, res);

    // Non-header encrypted archive (e.g. ZIP): silently try 1-shot clipboard unlock in background without disturbing user!
    if (enc && pass.IsEmpty())
      StartSilentBgUnlock(finalPath);
  }

  void HandleQueryEntries(Int64 id, UString dir, UString search, unsigned offset, unsigned limit)
  {
    NormalizeArcPath(dir);
    UString searchLower = search;
    searchLower.MakeLower_Ascii();

    CObjectVector<CRowView> rows;
    ::EnterCriticalSection(&Cs);
    const unsigned n = Items.Size();
    if (!searchLower.IsEmpty())
    {
      for (unsigned i = 0; i < n; i++)
      {
        const CModernArcItem &it = Items[i];
        UString lower = it.FullPath;
        lower.MakeLower_Ascii();
        if (lower.Find(searchLower) >= 0)
        {
          CRowView &r = rows.AddNew();
          r.Index = (Int32)it.Index;
          r.Name = it.Name;
          r.FullPath = it.FullPath;
          r.Ext = it.Ext;
          r.IsDir = it.IsDir;
          r.Size = it.Size;
          r.PackedSize = it.PackedSize;
          r.MTime = it.MTime;
          r.Encrypted = it.Encrypted;
        }
      }
    }
    else
    {
      UString prefix = dir;
      if (!prefix.IsEmpty()) prefix += L'/';
      UStringVector seenFolders;

      for (unsigned i = 0; i < n; i++)
      {
        const CModernArcItem &it = Items[i];
        if (!prefix.IsEmpty() && !it.FullPath.IsPrefixedBy(prefix))
          continue;
        const wchar_t *rel = it.FullPath.Ptr(prefix.Len());
        if (!*rel) continue;

        const wchar_t *slash = wcschr(rel, L'/');
        if (!slash)
        {
          CRowView &r = rows.AddNew();
          r.Index = (Int32)it.Index;
          r.Name = rel;
          r.FullPath = it.FullPath;
          r.Ext = it.Ext;
          r.IsDir = it.IsDir;
          r.Size = it.Size;
          r.PackedSize = it.PackedSize;
          r.MTime = it.MTime;
          r.Encrypted = it.Encrypted;
          if (it.IsDir)
            seenFolders.AddToUniqueSorted(r.Name);
        }
        else
        {
          UString subDir;
          subDir.SetFrom(rel, (unsigned)(slash - rel));
          if (seenFolders.FindInSorted(subDir) < 0)
          {
            seenFolders.AddToUniqueSorted(subDir);
            CRowView &r = rows.AddNew();
            r.Index = -1;
            r.Name = subDir;
            r.FullPath = prefix + subDir;
            r.Ext = L"__dir__";
            r.IsDir = true;
            r.Size = 0;
            r.PackedSize = 0;
            r.Encrypted = false;
          }
        }
      }
    }
    ::LeaveCriticalSection(&Cs);

    rows.Sort(CompareRows, NULL);

    const unsigned total = rows.Size();
    if (offset > total) offset = total;
    unsigned end = offset + limit;
    if (end > total) end = total;

    UString res = L"{\"total\":";
    res += NModernJson::UInt64ToW(total);
    res += L",\"dir\":";
    NModernJson::AppendEscapedW(res, dir);
    res += L",\"items\":[";
    for (unsigned i = offset; i < end; i++)
    {
      const CRowView &r = rows[i];
      if (i > offset) res += L",";
      res += L"{\"index\":";
      res += NModernJson::Int64ToW(r.Index);
      res += L",\"name\":";
      NModernJson::AppendEscapedW(res, r.Name);
      res += L",\"fullPath\":";
      NModernJson::AppendEscapedW(res, r.FullPath);
      res += L",\"ext\":";
      NModernJson::AppendEscapedW(res, r.Ext);
      res += L",\"isDir\":";
      res += r.IsDir ? L"true" : L"false";
      res += L",\"size\":";
      res += NModernJson::UInt64ToW(r.Size);
      res += L",\"packedSize\":";
      res += NModernJson::UInt64ToW(r.PackedSize);
      res += L",\"mtime\":";
      NModernJson::AppendEscapedW(res, r.MTime);
      res += L",\"encrypted\":";
      res += r.Encrypted ? L"true" : L"false";
      res += L"}";
    }
    res += L"]}";
    Sink->SendRpcReply(id, true, res);
  }

  static NExtract::NOverwriteMode::EEnum ParseOverwriteMode(const UString &mode)
  {
    using namespace NExtract::NOverwriteMode;
    if (mode == L"overwrite") return kOverwrite;
    if (mode == L"skip") return kSkip;
    if (mode == L"rename") return kRename;
    if (mode == L"renameExisting") return kRenameExisting;
    return kAsk;
  }

  UString ExtractOne(const UString &taskId, const UString &arcPath, const UString &arcPass,
      const UString &codepage, UString outDir, bool toSubfolder, bool smartExtract,
      bool testOnly, const UStringVector &selectedPaths, NExtract::NOverwriteMode::EEnum &overwriteMode,
      const UString &pathMode, bool motw, bool saveToVault, bool skipContribute,
      const std::atomic<bool> &cancel, FString &actualOut, UStringVector &written)
  {
    if (cancel.load()) return UString(L"Task cancelled");
    if (arcPath.IsEmpty()) return UString(L"No archive open");
    if (!testOnly && outDir.IsEmpty())
    {
      const int slash = arcPath.ReverseFind_PathSepar();
      outDir = slash >= 0 ? arcPath.Left((unsigned)slash + 1) : UString(L".\\");
    }
    CExtractOptions options;
    ConfigureTemporaryExtraction(options, outDir, codepage);
    options.TestMode = testOnly;
    options.ActualOutputDir = &actualOut;
    options.WrittenFiles = &written;
    options.OverwriteMode = overwriteMode;
    options.PathMode = pathMode == L"none" ? NExtract::NPathMode::kNoPaths : NExtract::NPathMode::kFullPaths;
    options.ZoneMode = motw ? NExtract::NZoneIdMode::kAll : NExtract::NZoneIdMode::kNone;

    if (!testOnly && selectedPaths.IsEmpty() && (smartExtract || toSubfolder))
    {
      NName::NormalizeDirPathPrefix(options.OutputDir);
      options.OutputDir += FTEXT("*\\");
      options.ElimDup.Val = smartExtract;
    }
    NWildcard::CCensorNode censor;
    if (selectedPaths.IsEmpty())
      censor.Add_Wildcard();
    else
      for (unsigned i = 0; i < selectedPaths.Size(); ++i)
      {
        UString path = selectedPaths[i];
        path.Replace(L'/', L'\\');
        NWildcard::CItem item;
        SplitPathToParts(path, item.PathParts);
        item.Recursive = false;
        item.ForFile = true;
        item.ForDir = true;
        item.WildcardMatching = false;
        censor.AddItem(true, item);
      }

    CModernExtractCb *callback = new CModernExtractCb(Sink, taskId, &cancel);
    callback->SetPhase(testOnly ? L"test" : L"extract");
    CMyComPtr<IFolderArchiveExtractCallback> callbackRef(callback);
    callback->ArchivePath = arcPath;
    callback->Interactive = !testOnly;
    callback->Password = arcPass;
    callback->PasswordIsDefined = !arcPass.IsEmpty();
    CModernOpenCb open(&cancel);
    open.Prompt = callback;
    open.Password = arcPass;
    open.PasswordIsDefined = !arcPass.IsEmpty();
    UStringVector paths, fullPaths;
    paths.Add(arcPath);
    fullPaths.Add(arcPath);
    CDecompressStat stats;
    UString error;
    HRESULT result = LoadGlobalCodecs();
    if (result == S_OK)
      result = Extract(g_CodecsObj, CObjectVector<COpenType>(), CIntVector(),
          paths, fullPaths, censor, options, &open, callback, callback, NULL, error, stats);
    if (callback->OverwriteRemaining != NExtract::NOverwriteMode::kAsk)
      overwriteMode = callback->OverwriteRemaining;
    if (result == E_ABORT || cancel.load()) return UString(L"Task cancelled");
    if (!callback->LastError.IsEmpty()) return callback->LastError;
    if (result != S_OK)
      return error.IsEmpty() ? UString(L"Archive extraction failed") : error;
#ifdef Z7_PWFREE
    if (!callback->Password.IsEmpty() && !testOnly)
    {
      if (saveToVault || callback->SaveToVault)
        NPwFree::Vault_Add(callback->Password, L"");
      if (!skipContribute || !callback->SkipContribute)
        NPwFree::Community_ContributeAsync(us2fs(arcPath), callback->Password);
    }
#endif
    return UString();
  }

  void CompleteExtraction(const UString &taskId, const wchar_t *phase, const UString &outPath,
      const UStringVector &written, UString error, EPostAction action)
  {
    UString prefix = outPath;
    NName::NormalizeDirPathPrefix(prefix);
    UStringVector relative;
    for (unsigned i = 0; i < written.Size(); ++i)
      if (written[i].Len() > prefix.Len() &&
          ::CompareStringOrdinal(written[i], (int)prefix.Len(), prefix,
              (int)prefix.Len(), TRUE) == CSTR_EQUAL)
      {
        UString path = written[i].Ptr(prefix.Len());
        path.Replace(L'\\', L'/');
        relative.Add(path);
      }
    if (error.IsEmpty())
      error = RunPostAction(action, outPath);
    SendTaskFinished(*Sink, taskId, phase, outPath, relative, error, action);
  }

  CExtractSource GetExtractSource()
  {
    CExtractSource source;
    ::EnterCriticalSection(&Cs);
    source.Path = ArcPath;
    source.Password = ArcPassword;
    source.Codepage = ArcCodepage;
    ::LeaveCriticalSection(&Cs);
    return source;
  }

  void HandleExtract(const UString &taskId, const CExtractSource &source, const UString &outDir,
      bool toSubfolder,
      bool deleteAfter, EPostAction action, const UString &userPass, bool testOnly,
      bool smartExtract, bool saveToVault, bool skipContribute,
      const UStringVector &selectedPaths, const UString &overwriteMode,
      const UString &pathMode, bool motw, const std::atomic<bool> &cancel)
  {
    const UString &password = userPass.IsEmpty() ? source.Password : userPass;
    FString actual;
    UStringVector written;
    NExtract::NOverwriteMode::EEnum mode = ParseOverwriteMode(overwriteMode);
    UString error = ExtractOne(taskId, source.Path, password, source.Codepage, outDir, toSubfolder,
        smartExtract, testOnly, selectedPaths, mode, pathMode, motw, saveToVault,
        skipContribute || userPass.IsEmpty(), cancel, actual, written);
    if (cancel.load() && error.IsEmpty()) error = L"Task cancelled";
    if (error.IsEmpty() && deleteAfter && !testOnly && !MoveToRecycleBin(source.Path))
      error = L"Extraction completed but the source archive could not be recycled";
    CompleteExtraction(taskId, testOnly ? L"test" : L"extract", fs2us(actual), written, error, action);
  }

  static void ConfigureTemporaryExtraction(CExtractOptions &eo, const UString &outDir,
      const UString &codepage)
  {
    eo.OutputDir = us2fs(outDir);
    eo.OverwriteMode = NExtract::NOverwriteMode::kOverwrite;
    eo.OverwriteMode_Force = true;
    eo.YesToAll = true;
    eo.PathMode = NExtract::NPathMode::kFullPaths;
    eo.PathMode_Force = true;
    eo.NtOptions.SymLinks.Val = false;
    eo.NtOptions.HardLinks.Val = false;
    eo.NtOptions.AltStreams.Val = false;
    #ifndef Z7_SFX
    if (!codepage.IsEmpty() && codepage != L"auto")
    {
      CProperty cp;
      cp.Name = L"cp";
      cp.Value = (codepage == L"utf8") ? UString(L"65001") : codepage;
      eo.Properties.Add(cp);
    }
    #endif
  }

  static bool AddTemporaryFileCensor(NWildcard::CCensorNode &root, const UString &path)
  {
    NWildcard::CItem item;
    if (!SplitTemporaryRelativePath(path, item.PathParts))
      return false;
    item.Recursive = false;
    item.ForFile = true;
    item.ForDir = false;
    item.WildcardMatching = false;
    root.AddItem(true, item);
    return true;
  }

  HRESULT ExtractPreview(const UString &fullPath, const UString &outDir, UString &error)
  {
    UString arcPath, arcPass, arcCp;
    {
      ::EnterCriticalSection(&Cs);
      arcPath = ArcPath;
      arcPass = ArcPassword;
      arcCp = ArcCodepage;
      ::LeaveCriticalSection(&Cs);
    }
    if (arcPath.IsEmpty())
    {
      error = L"No archive open";
      return E_FAIL;
    }

    NWildcard::CCensorNode censor;
    if (!AddTemporaryFileCensor(censor, fullPath))
    {
      error = L"Invalid archive entry path";
      return E_INVALIDARG;
    }
    CExtractOptions eo;
    ConfigureTemporaryExtraction(eo, outDir, arcCp);
    CModernOpenCb openCb(&ShutdownFlag);
    CModernExtractCb *extCb = new CModernExtractCb(Sink, L"", &ShutdownFlag);
    CMyComPtr<IFolderArchiveExtractCallback> extCbRef(extCb);
    if (!arcPass.IsEmpty())
    {
      openCb.Password = arcPass;
      openCb.PasswordIsDefined = true;
      extCb->Password = arcPass;
      extCb->PasswordIsDefined = true;
    }
    UStringVector paths, fullPaths;
    paths.Add(arcPath);
    fullPaths.Add(arcPath);
    CDecompressStat stat;
    RINOK(LoadGlobalCodecs());
    const HRESULT hr = Extract(g_CodecsObj, CObjectVector<COpenType>(), CIntVector(),
        paths, fullPaths, censor, eo, &openCb, extCb, extCb, NULL, error, stat);
    if (!extCb->LastError.IsEmpty())
    {
      error = extCb->LastError;
      return E_FAIL;
    }
    return hr;
  }

  void HandlePreviewItem(Int64 id, const UString &fullPath)
  {
    NDir::CTempDir temp;
    UString outDir, error;
    if (!CreateTemporaryDirectory(temp, FTEXT("UnlockZipPreview"), outDir))
    {
      Sink->SendRpcReply(id, false, L"Temp directory unavailable");
      return;
    }
    if (ExtractPreview(fullPath, outDir, error) != S_OK)
    {
      Sink->SendRpcReply(id, false, error.IsEmpty() ? UString(L"Preview failed") : error);
      return;
    }
    CValidatedTemporaryFile target;
    if (!target.Open(outDir, fullPath) ||
        (INT_PTR)::ShellExecuteW(NULL, L"open", target.Path, NULL, NULL, SW_SHOWNORMAL) <= 32)
    {
      Sink->SendRpcReply(id, false, L"Cannot open extracted preview");
      return;
    }
    // The associated application may open the file after ShellExecute returns.
    temp.DisableDeleting();
    Sink->SendRpcReply(id, true, L"{\"ok\":true}");
  }

  void HandleCompress(const UString &taskId, const UStringVector &inputs,
      const UString &outPath, const UString &format, Int64 level,
      const UString &password, bool encryptNames, bool deleteAfter,
      const UString &methodName, Int64 threads, const UString &solidMode,
      const UString &volumeSize, bool skipContribute,
      const UString &dictSize, const UString &wordSize, const UString &encMethod,
      bool sfxMode, const UString &updateMode, const UString &extraParams,
      bool overwriteExisting, const std::atomic<bool> &cancel)
  {
    if (cancel.load())
    {
      SendTaskFinished(*Sink, taskId, L"compress", outPath,
          UStringVector(), L"Task cancelled", EPostAction::None);
      return;
    }
    const bool expand = NArchiveExpander::IsExpandLevel((UInt32)level);
    // Evihcra archive expansion (2x-10x) runs directly via headless expander
    if (expand)
    {
      NWildcard::CCensor censor;
      for (unsigned i = 0; i < inputs.Size(); i++)
      {
        UString p = inputs[i];
        while (p.Len() > 3 && (p.Back() == L'\\' || p.Back() == L'/'))
          p.DeleteBack();
        const int slash = p.ReverseFind_PathSepar();
        UString prefix = (slash >= 0) ? p.Left((unsigned)(slash + 1)) : UString();
        UString name = (slash >= 0) ? p.Ptr((unsigned)(slash + 1)) : p;
        if (name.IsEmpty()) continue;
        NWildcard::CItem item;
        item.PathParts.Add(name);
        item.Recursive = true;
        item.ForFile = true;
        item.ForDir = true;
        item.WildcardMatching = false;
        NWildcard::CPair &pair = censor.Pairs.AddNew();
        pair.Prefix = prefix;
        pair.Head.AddItem(true, item);
      }
      CExpandCb cb(Sink, taskId, cancel);
      const HRESULT hr = NArchiveExpander::ExpandToZipDirect(
          censor, outPath, NArchiveExpander::LevelToTargetPercent((UInt32)level), &cb);
      UStringVector results;
      if (hr == S_OK) results.Add(TaskArchiveName(outPath));
      SendTaskFinished(*Sink, taskId, L"compress", outPath, results,
          hr == S_OK ? UString() : UString(hr == E_ABORT ? L"Task cancelled" : L"Archive expansion failed"),
          EPostAction::None);
      return;
    }

    // The worker waits for the native compressor and forwards its result.
    UStringVector cleanInputs;
    for (unsigned i = 0; i < inputs.Size(); i++)
    {
      UString p = inputs[i];
      while (p.Len() > 3 && (p.Back() == L'\\' || p.Back() == L'/'))
        p.DeleteBack();
      if (!p.IsEmpty()) cleanInputs.Add(p);
    }
    std::unique_ptr<NDir::CTempFile> listFile = WriteUtf8ListFile(cleanInputs);
    if (!listFile)
    {
      UString ev = L"{\"taskId\":";
      NModernJson::AppendEscapedW(ev, taskId);
      ev += L",\"phase\":\"compress\",\"percent\":100,\"currentFile\":\"\",\"done\":true,\"ok\":false,\"error\":\"No input files\"}";
      Sink->SendEvent(L"task.progress", ev);
      return;
    }

    UString args = (updateMode == L"update") ? L"u " : L"a ";
    if (updateMode == L"sync") args = L"u -up0q0r2x2y2z1w2 ";
    if (!format.IsEmpty()) { args += L"-t"; args += format; args += L" "; }
    args += L"-mx=";
    args += NModernJson::Int64ToW(level);
    args += L" ";
    const bool supportsMt = (format == L"zip" || format == L"7z" || format == L"zst" ||
        format == L"xz" || format == L"bz2" || format == L"lz4" || format == L"lz5" || format == L"br");
    if (supportsMt)
    {
      if (threads > 0) { args += L"-mmt="; args += NModernJson::Int64ToW(threads); args += L" "; }
      else args += L"-mmt=on ";
    }
    if (!methodName.IsEmpty() && methodName != L"auto")
    {
      args += (format == L"7z") ? L"-m0=" : L"-mm=";
      args += methodName;
      args += L" ";
    }
    if (!dictSize.IsEmpty() && dictSize != L"auto") { args += L"-md="; args += dictSize; args += L" "; }
    if (!wordSize.IsEmpty() && wordSize != L"auto") { args += L"-mfb="; args += wordSize; args += L" "; }
    if (!encMethod.IsEmpty() && encMethod != L"auto" && format == L"zip") { args += L"-mem="; args += encMethod; args += L" "; }
    if (format == L"7z" && (solidMode == L"on" || solidMode == L"off")) { args += L"-ms="; args += solidMode; args += L" "; }
    if (encryptNames && format == L"7z") args += L"-mhe=on ";
    if (sfxMode && format == L"7z") args += L"-sfx ";
    if (deleteAfter) args += L"-sdel ";
    const UInt64 volBytes = ParseVolumeSizeBytes(volumeSize);
    if (volBytes >= 1024ULL) { args += L"-v"; args += NModernJson::UInt64ToW(volBytes); args += L"b "; }
    if (!password.IsEmpty()) { args += L"-p"; args += QuoteArg(password); args += L" "; }
    if (!extraParams.IsEmpty()) { args += extraParams; args += L" "; }
    args += L"-scsUTF-8 ";
    args += QuoteArg(outPath);
    args += L" @";
    args += QuoteArg(fs2us(listFile->GetPath()));

    UString expectedPath = outPath;
    if (extraParams.IsEmpty() && LoadGlobalCodecs() == S_OK)
    {
      const int index = g_CodecsObj->FindFormatForArchiveType(format);
      if (index >= 0)
      {
        CArchivePath archive;
        archive.VolExtension = g_CodecsObj->Formats[(unsigned)index].GetMainExt();
        archive.BaseExtension = sfxMode && format == L"7z" ? UString(L"exe") : archive.VolExtension;
        archive.ParseFromPath(outPath, k_ArcNameMode_Smart);
        expectedPath = volBytes >= 1024ULL ? archive.GetFinalVolPath() : archive.GetFinalPath();
      }
    }

    CCompressionBackup backup;
    DWORD backupError = ERROR_SUCCESS;
    if (overwriteExisting && updateMode == L"add" && !cancel.load())
      backupError = backup.Prepare(expectedPath, volBytes >= 1024ULL);
    UString error = backupError == ERROR_SUCCESS
        ? RunTrackedCompression(args, cancel)
        : DescribeWin32Error(L"Cannot stage the existing archive for replacement", backupError);
    const bool created = error.IsEmpty();
    const UString remainingBackup = backup.Finish(created);
    if (!remainingBackup.IsEmpty())
    {
      if (!error.IsEmpty()) error += L". ";
      error += L"Archive backup remains at ";
      error += remainingBackup;
    }
    UStringVector files;
    UString actualPath = outPath;
    if (created)
    {
      const UString probe = volBytes >= 1024ULL ? VolumePath(outPath, 1) : outPath;
      if (!NFind::DoesFileExist_Raw(us2fs(probe)))
        actualPath = expectedPath;
    }
    if (created)
    {
      if (volBytes >= 1024ULL)
      {
        for (unsigned i = 1; i <= 50; ++i)
        {
          const UString volumePath = VolumePath(actualPath, i);
          if (!NFind::DoesFileExist_Raw(us2fs(volumePath))) break;
          files.Add(TaskArchiveName(volumePath));
        }
      }
      else if (NFind::DoesFileExist_Raw(us2fs(actualPath)))
        files.Add(TaskArchiveName(actualPath));
#ifdef Z7_PWFREE
      if (!password.IsEmpty() && !skipContribute)
        NPwFree::Community_ContributeAsync(us2fs(actualPath), password);
#endif
    }
    SendTaskFinished(*Sink, taskId, L"compress", actualPath, files, error, EPostAction::None);
  }

  void HandleArchiveEdit(const UString &taskId, bool isDelete, const UStringVector &paths)
  {
    UString arcPath, arcPass;
    ::EnterCriticalSection(&Cs);
    arcPath = ArcPath;
    arcPass = ArcPassword;
    ::LeaveCriticalSection(&Cs);

    if (arcPath.IsEmpty() || paths.IsEmpty())
    {
      UString ev = L"{\"taskId\":";
      NModernJson::AppendEscapedW(ev, taskId);
      ev += L",\"phase\":\"edit\",\"percent\":100,\"currentFile\":\"\",\"done\":true,\"ok\":false,\"error\":\"Nothing to update\"}";
      Sink->SendEvent(L"task.progress", ev);
      return;
    }

    UStringVector norm;
    for (unsigned i = 0; i < paths.Size(); i++)
    {
      UString p = paths[i];
      if (isDelete) p.Replace(L'/', L'\\');
      norm.Add(p);
    }
    std::unique_ptr<NDir::CTempFile> listFile = WriteUtf8ListFile(norm);
    if (!listFile)
      return;

    UString args = isDelete ? L"d -mmt=on -scsUTF-8 " : L"a -mmt=on -scsUTF-8 ";
    if (!arcPass.IsEmpty()) { args += L"-p"; args += QuoteArg(arcPass); args += L" "; }
    args += QuoteArg(arcPath);
    args += L" @";
    args += QuoteArg(fs2us(listFile->GetPath()));

    C7zGPostJob *job = new C7zGPostJob();
    job->TempListFile = std::move(listFile);
    if (Launch7zG(args, job))
      Sink->SendEvent(L"task.delegated", L"{\"phase\":\"edit\"}");
  }

  void HandleTryClipboard(Int64 id)
  {
    UString arcPath;
    ::EnterCriticalSection(&Cs);
    arcPath = ArcPath;
    ::LeaveCriticalSection(&Cs);

    bool found = false;
    UString foundPw;
    #ifdef Z7_PWFREE
    if (!arcPath.IsEmpty() && ::OpenClipboard(NULL))
    {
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
      if (!clipPw.IsEmpty() && clipPw.Len() <= 128)
      {
        AString utf8;
        ConvertUnicodeToUTF8(clipPw, utf8);
        NPwFree::IVerify *ver = NPwFree::CreateVerifier(us2fs(arcPath), (UInt32)(Int32)-1);
        const bool ok = (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()));
        delete ver;
        if (ok)
        {
          found = true;
          foundPw = clipPw;
          ::EnterCriticalSection(&Cs);
          if (ArcPath == arcPath)
          {
            ArcPassword = foundPw;
            PwSource = L"clipboard";
          }
          ::LeaveCriticalSection(&Cs);
          NPwFree::Community_ContributeAsync(us2fs(arcPath), foundPw);
        }
      }
    }
    #endif
    UString res = L"{\"found\":";
    res += found ? L"true" : L"false";
    res += L",\"password\":";
    NModernJson::AppendEscapedW(res, foundPw);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }

  void HandleUnlockCloud(Int64 id, const UString &path)
  {
    ResetOpenCancellation();
    const DWORD t0 = ::GetTickCount();
    bool found = false;
    UString foundPw;
    #ifdef Z7_PWFREE
    found = !path.IsEmpty() && NPwFree::TryArchiveCommentPassword(
        us2fs(path), (UInt32)(Int32)-1, foundPw, &OpenCancelFlag);
    if (!found && !path.IsEmpty() && NPwFree::GetSettings().CanUseCloud() && !OpenCancelFlag.load())
    {
      CObjectVector<UString> cands;
      if (NPwFree::Community_LookupByPrefix(us2fs(path), cands) && !cands.IsEmpty())
      {
        NPwFree::IVerify *ver = NPwFree::CreateVerifier(us2fs(path), (UInt32)(Int32)-1);
        for (unsigned i = 0; i < cands.Size(); i++)
        {
          if (OpenCancelFlag.load()) break;
          AString utf8;
          ConvertUnicodeToUTF8(cands[i], utf8);
          if (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()))
          {
            found = true;
            foundPw = cands[i];
            break;
          }
        }
        delete ver;
      }
      if (!found && !OpenCancelFlag.load())
      {
        NFind::CFileInfo fi;
        UInt64 fsize = 0, fmtime = 0;
        if (fi.Find(us2fs(path)))
        {
          fsize = fi.Size;
          fmtime = ((UInt64)fi.MTime.dwHighDateTime << 32) | fi.MTime.dwLowDateTime;
        }
        NPwFree::CRequest req;
        FString fp = us2fs(path);
        req.ArcPath = &fp;
        req.Size = fsize;
        req.MTime = fmtime;
        req.FormatIndex = (UInt32)(Int32)-1;
        req.HeadersEncrypted = true;
        NPwFree::CAnswer ans;
        if (NPwFree::Resolve(req, ans, &OpenCancelFlag) == S_OK && !ans.Password.IsEmpty())
        {
          found = true;
          foundPw = ans.Password;
          if (ans.ProviderName != "Community" && ans.ProviderName != "comment")
            NPwFree::Community_ContributeAsync(us2fs(path), foundPw);
        }
      }
    }
    #endif
    const DWORD elapsed = ::GetTickCount() - t0;
    UString res = L"{\"found\":";
    res += found ? L"true" : L"false";
    res += L",\"password\":";
    NModernJson::AppendEscapedW(res, foundPw);
    res += L",\"elapsedMs\":";
    res += NModernJson::UInt64ToW(elapsed);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }

  void HandleUnlockLocal(Int64 id, const UString &path)
  {
    ResetOpenCancellation();
    const DWORD t0 = ::GetTickCount();
    bool found = false;
    UString foundPw;
    #ifdef Z7_PWFREE
    if (!path.IsEmpty())
    {
      NFind::CFileInfo fi;
      UInt64 fsize = 0, fmtime = 0;
      if (fi.Find(us2fs(path)))
      {
        fsize = fi.Size;
        fmtime = ((UInt64)fi.MTime.dwHighDateTime << 32) | fi.MTime.dwLowDateTime;
      }
      NPwFree::CRequest req;
      FString fp = us2fs(path);
      req.ArcPath = &fp;
      req.Size = fsize;
      req.MTime = fmtime;
      req.FormatIndex = (UInt32)(Int32)-1;
      req.HeadersEncrypted = true;
      NPwFree::CAnswer ans;
      if (NPwFree::ResolveLocal(req, ans, &OpenCancelFlag) == S_OK && !ans.Password.IsEmpty())
      {
        found = true;
        foundPw = ans.Password;
        NPwFree::Community_ContributeAsync(us2fs(path), foundPw);
      }
    }
    #endif
    const DWORD elapsed = ::GetTickCount() - t0;
    UString res = L"{\"found\":";
    res += found ? L"true" : L"false";
    res += L",\"password\":";
    NModernJson::AppendEscapedW(res, foundPw);
    res += L",\"elapsedMs\":";
    res += NModernJson::UInt64ToW(elapsed);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }

  void HandleToolsHash(Int64 id, const UString &filePath)
  {
    if (filePath.IsEmpty())
    {
      Sink->SendRpcReply(id, false, L"No file selected");
      return;
    }
    if (LoadGlobalCodecs() != S_OK || !g_CodecsObj)
    {
      Sink->SendRpcReply(id, false, L"Failed to load codecs");
      return;
    }
    NFile::NIO::CInFile f;
    if (!f.Open(us2fs(filePath)))
    {
      Sink->SendRpcReply(id, false, L"Cannot open file");
      return;
    }
    UInt64 fileSize = 0;
    f.GetLength(fileSize);

    static const wchar_t * const kWanted[] = { L"CRC32", L"CRC64", L"SHA1", L"SHA256", L"BLAKE2sp" };
    CObjectVector< CMyComPtr<IHasher> > hashers;
    UStringVector names;
    #ifdef Z7_EXTERNAL_CODECS
    IHashers *hashersIf = g_CodecsObj;
    const UInt32 numHashers = hashersIf->GetNumHashers();
    for (unsigned w = 0; w < Z7_ARRAY_SIZE(kWanted); w++)
    {
      for (UInt32 h = 0; h < numHashers; h++)
      {
        NCOM::CPropVariant prop;
        if (hashersIf->GetHasherProp(h, NMethodPropID::kName, &prop) == S_OK &&
            prop.vt == VT_BSTR && prop.bstrVal)
        {
          UString hName(prop.bstrVal);
          if (hName.IsEqualTo_NoCase(kWanted[w]))
          {
            CMyComPtr<IHasher> hrObj;
            if (hashersIf->CreateHasher(h, &hrObj) == S_OK && hrObj)
            {
              hrObj->Init();
              hashers.Add(hrObj);
              names.Add(kWanted[w]);
            }
            break;
          }
        }
      }
    }
    #endif

    const UInt32 kBufSz = 1u << 18; // 256 KB
    CByteBuffer buf(kBufSz);
    while (!ShutdownFlag.load())
    {
      UInt32 processed = 0;
      if (!f.Read((void *)buf, kBufSz, processed) || processed == 0)
        break;
      for (unsigned i = 0; i < hashers.Size(); i++)
        hashers[i]->Update((const Byte *)buf, processed);
    }

    UString res = L"{\"path\":";
    NModernJson::AppendEscapedW(res, filePath);
    res += L",\"size\":";
    res += NModernJson::UInt64ToW(fileSize);
    res += L",\"hashes\":[";
    static const wchar_t kHex[] = L"0123456789ABCDEF";
    for (unsigned i = 0; i < hashers.Size(); i++)
    {
      if (i > 0) res += L",";
      const UInt32 dsz = hashers[i]->GetDigestSize();
      Byte digest[64];
      ZeroMemory(digest, sizeof(digest));
      if (dsz <= sizeof(digest))
        hashers[i]->Final(digest);
      UString hex;
      // CRC32/CRC64 in 7-Zip are little-endian digest bytes -> display big-endian
      const bool rev = (names[i] == L"CRC32" || names[i] == L"CRC64");
      for (unsigned b = 0; b < dsz && b < sizeof(digest); b++)
      {
        const Byte v = rev ? digest[dsz - 1 - b] : digest[b];
        hex += kHex[(v >> 4) & 0xFu];
        hex += kHex[v & 0xFu];
      }
      res += L"{\"name\":";
      NModernJson::AppendEscapedW(res, names[i]);
      res += L",\"value\":";
      NModernJson::AppendEscapedW(res, hex);
      res += L"}";
    }
    res += L"]}";
    Sink->SendRpcReply(id, true, res);
  }

  struct CSubprocessResult
  {
    AString Output;
    const wchar_t *Error;
    DWORD ExitCode;
    bool Exited, TimedOut, Truncated;
    CSubprocessResult(): Error(NULL), ExitCode(1), Exited(false), TimedOut(false), Truncated(false) {}
  };

  CSubprocessResult RunCapturedProcess(const UString &exePath, const UString &arguments)
  {
    CSubprocessResult result;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    if (!::CreatePipe(&hRead, &hWrite, &sa, 0))
    {
      result.Error = L"Pipe failed";
      return result;
    }
    NWindows::CHandle pipeRead, pipeWrite, stdinHandle;
    pipeRead.Attach(hRead);
    pipeWrite.Attach(hWrite);
    if (!::SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0))
    {
      result.Error = L"Cannot restrict pipe inheritance";
      return result;
    }
    const HANDLE nullInput = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (nullInput == INVALID_HANDLE_VALUE)
    {
      result.Error = L"Cannot initialize subprocess input";
      return result;
    }
    stdinHandle.Attach(nullInput);

    // Restrict inheritance when subprocesses overlap.
    const UString cmd = QuoteArg(exePath) + L' ' + arguments;
    const wchar_t *cmdStart = cmd;
    std::vector<wchar_t> cmdBuf(cmdStart, cmdStart + cmd.Len() + 1);
    SIZE_T size = 0;
    ::InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    std::vector<BYTE> attributes(size);
    STARTUPINFOEXW si = {};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nullInput;
    si.StartupInfo.hStdOutput = hWrite;
    si.StartupInfo.hStdError = hWrite;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!size || !::InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size))
    {
      result.Error = L"Cannot initialize subprocess attributes";
      return result;
    }
    HANDLE inherited[] = { nullInput, hWrite };
    PROCESS_INFORMATION pi = {};
    const BOOL created = ::UpdateProcThreadAttribute(si.lpAttributeList, 0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), NULL, NULL) &&
        ::CreateProcessW(exePath, cmdBuf.data(), NULL, NULL, TRUE,
            CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &si.StartupInfo, &pi);
    ::DeleteProcThreadAttributeList(si.lpAttributeList);
    pipeWrite.Close();
    stdinHandle.Close();
    if (!created)
    {
      result.Error = L"Cannot start subprocess";
      return result;
    }

    ::CloseHandle(pi.hThread);
    NWindows::CHandle process;
    process.Attach(pi.hProcess);
    const DWORD start = ::GetTickCount();
    for (;;)
    {
      const DWORD elapsed = ::GetTickCount() - start;
      if (elapsed >= 30000 || ShutdownFlag.load())
      {
        result.TimedOut = elapsed >= 30000;
        ::TerminateProcess(process, ERROR_CANCELLED);
        break;
      }

      DWORD available = 0;
      if (!::PeekNamedPipe(pipeRead, NULL, 0, NULL, &available, NULL) &&
          ::GetLastError() != ERROR_BROKEN_PIPE)
      {
        ::TerminateProcess(process, ERROR_READ_FAULT);
        break;
      }
      if (available)
      {
        char chunk[4096];
        DWORD got = 0;
        const DWORD toRead = available < sizeof(chunk) ? available : (DWORD)sizeof(chunk);
        if (!::ReadFile(pipeRead, chunk, toRead, &got, NULL))
        {
          ::TerminateProcess(process, ERROR_READ_FAULT);
          break;
        }
        const unsigned remaining = 128 * 1024 - result.Output.Len();
        const unsigned append = got < remaining ? got : remaining;
        if (append)
          result.Output.AddFrom(chunk, append);
        result.Truncated = result.Truncated || got > append;
        continue;
      }

      const DWORD wait = ::WaitForSingleObject(process, 20);
      if (wait == WAIT_OBJECT_0)
      {
        // A final write can race with the preceding peek.
        if (::PeekNamedPipe(pipeRead, NULL, 0, NULL, &available, NULL) && available)
          continue;
        result.Exited = ::GetExitCodeProcess(process, &result.ExitCode) != FALSE;
        break;
      }
      if (wait != WAIT_TIMEOUT)
      {
        ::TerminateProcess(process, ERROR_GEN_FAILURE);
        break;
      }
    }
    return result;
  }

  void HandleToolsBenchmark(Int64 id)
  {
    const UString exe = GetModuleDirWithSlash() + L"7z.exe";
    if (::GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
    {
      Sink->SendRpcReply(id, false, L"7z.exe not found in install directory");
      return;
    }
    const CSubprocessResult result = RunCapturedProcess(exe, L"b 1 -md20");
    if (result.Error)
    {
      Sink->SendRpcReply(id, false, result.Error);
      return;
    }
    UString outU;
    ConvertUTF8ToUnicode(result.Output, outU);
    UString res = L"{\"ok\":";
    res += (result.Exited && result.ExitCode == 0) ? L"true" : L"false";
    res += L",\"output\":";
    NModernJson::AppendEscapedW(res, outU);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }

  void HandleBatchExtract(const UString &taskId, const UStringVector &archives, const UString &outDir,
      bool toSubfolder, bool deleteAfter, EPostAction action, bool motw, bool smartExtract,
      const std::atomic<bool> &cancel)
  {
    UString error = archives.IsEmpty() ? UString(L"No archives") : UString();
    UString output = outDir;
    NExtract::NOverwriteMode::EEnum overwriteMode = NExtract::NOverwriteMode::kAsk;
    UStringVector written;
    for (unsigned i = 0; i < archives.Size() && error.IsEmpty(); ++i)
    {
      FString actual;
      UString archivePath = archives[i], missingPart;
      ResolveMultiVolume(archivePath, missingPart);
      error = missingPart;
      if (error.IsEmpty())
      {
        const UString codepage = GetEncodingPreference(archivePath, NULL);
        error = ExtractOne(taskId, archivePath, L"", codepage, outDir,
            toSubfolder, smartExtract, false, UStringVector(), overwriteMode, L"full",
            motw, false, true, cancel, actual, written);
      }
      if (outDir.IsEmpty() && !actual.IsEmpty())
        output = fs2us(actual);
      if (cancel.load() && error.IsEmpty()) error = L"Task cancelled";
      if (error.IsEmpty() && deleteAfter && !MoveToRecycleBin(archivePath))
        error = L"Extraction completed but the source archive could not be recycled";
    }
    CompleteExtraction(taskId, L"extract", output, written, error, action);
  }

  void HandleReadEntryBytes(Int64 id, const UString &fullPath, const UString &encoding)
  {
    const int dot = fullPath.ReverseFind_Dot();
    UString ext = (dot > 0) ? fullPath.Ptr((unsigned)(dot + 1)) : UString();
    ext.MakeLower_Ascii();
    const wchar_t *imgMime = NULL;
    if (ext == L"png") imgMime = L"image/png";
    else if (ext == L"jpg" || ext == L"jpeg") imgMime = L"image/jpeg";
    else if (ext == L"gif") imgMime = L"image/gif";
    else if (ext == L"webp") imgMime = L"image/webp";
    else if (ext == L"bmp") imgMime = L"image/bmp";
    else if (ext == L"ico") imgMime = L"image/x-icon";

    NDir::CTempDir temp;
    UString outDir, error;
    if (!CreateTemporaryDirectory(temp, FTEXT("UnlockZipPreview"), outDir))
    {
      Sink->SendRpcReply(id, false, L"Temp directory unavailable");
      return;
    }
    if (ExtractPreview(fullPath, outDir, error) != S_OK)
    {
      Sink->SendRpcReply(id, false, error.IsEmpty() ? UString(L"Preview extraction failed") : error);
      return;
    }

    CValidatedTemporaryFile target;
    NIO::CInFile f;
    if (!target.Open(outDir, fullPath) || !f.Open(us2fs(target.Path)))
    {
      Sink->SendRpcReply(id, false, L"Cannot read extracted preview");
      return;
    }
    UInt64 fsz = 0;
    if (!f.GetLength(fsz))
    {
      Sink->SendRpcReply(id, false, L"Cannot read extracted preview size");
      return;
    }
    if (imgMime)
    {
      if (fsz > (10ULL << 20))
      {
        Sink->SendRpcReply(id, false, L"Image larger than 10MB");
        return;
      }
      CByteBuffer buf((size_t)fsz);
      size_t got = 0;
      if (!f.ReadFull((void *)buf, (size_t)fsz, got) || got != fsz)
      {
        Sink->SendRpcReply(id, false, L"Cannot read extracted image");
        return;
      }
      UString b64;
      Base64Encode((const Byte *)buf, got, b64);
      UString res = L"{\"kind\":\"image\",\"mime\":";
      NModernJson::AppendEscapedW(res, imgMime);
      res += L",\"size\":";
      res += NModernJson::UInt64ToW(fsz);
      res += L",\"base64\":";
      NModernJson::AppendEscapedW(res, b64);
      res += L"}";
      Sink->SendRpcReply(id, true, res);
    }
    else
    {
      const size_t cap = (fsz > 262144ULL) ? 262144u : (size_t)fsz;
      const bool truncated = (fsz > 262144ULL);
      CByteBuffer buf(cap);
      size_t got = 0;
      if (!f.ReadFull((void *)buf, cap, got) || got != cap)
      {
        Sink->SendRpcReply(id, false, L"Cannot read extracted text");
        return;
      }
      AString raw;
      raw.SetFrom_CalcLen((const char *)(const Byte *)buf, (unsigned)got);
      UString txt;
      if (encoding == L"gbk")
      {
        const int wlen = ::MultiByteToWideChar(936, 0, raw, (int)raw.Len(), NULL, 0);
        if (wlen > 0)
        {
          wchar_t *wbuf = txt.GetBuf((unsigned)wlen);
          ::MultiByteToWideChar(936, 0, raw, (int)raw.Len(), wbuf, wlen);
          txt.ReleaseBuf_SetEnd((unsigned)wlen);
        }
      }
      else if (encoding == L"sjis")
      {
        const int wlen = ::MultiByteToWideChar(932, 0, raw, (int)raw.Len(), NULL, 0);
        if (wlen > 0)
        {
          wchar_t *wbuf = txt.GetBuf((unsigned)wlen);
          ::MultiByteToWideChar(932, 0, raw, (int)raw.Len(), wbuf, wlen);
          txt.ReleaseBuf_SetEnd((unsigned)wlen);
        }
      }
      else if (encoding == L"utf8")
      {
        if (!ConvertUTF8ToUnicode(raw, txt))
          MultiByteToUnicodeString2(txt, raw);
      }
      else
      {
        if (!ConvertUTF8ToUnicode(raw, txt))
          MultiByteToUnicodeString2(txt, raw);
      }
      UString res = L"{\"kind\":\"text\",\"size\":";
      res += NModernJson::UInt64ToW(fsz);
      res += L",\"truncated\":";
      res += truncated ? L"true" : L"false";
      res += L",\"text\":";
      NModernJson::AppendEscapedW(res, txt);
      res += L"}";
      Sink->SendRpcReply(id, true, res);
    }
  }

  class CServiceVirtualDragProvider : public IVirtualDragProvider
  {
    UString ArcPath, ArcPass, ArcCp, BaseDir;
    bool ArcEncrypted;
    UInt64 EstSize;
    UStringVector ExtractPaths;
    UStringVector RelPaths;

  public:
    CServiceVirtualDragProvider(const UString &arcPath, const UString &arcPass, const UString &arcCp,
        bool arcEnc, UInt64 estSize, const UString &baseDir,
        const UStringVector &extractPaths, const UStringVector &relPaths)
      : ArcPath(arcPath), ArcPass(arcPass), ArcCp(arcCp), BaseDir(baseDir),
        ArcEncrypted(arcEnc), EstSize(estSize), ExtractPaths(extractPaths), RelPaths(relPaths) {}

    HRESULT ExtractToTemp(const UString &outDir, HWND ownerHwnd) Z7_override
    {
      (void)ownerHwnd;
      UString pass = ArcPass;
      if (ArcEncrypted && pass.IsEmpty())
      {
        #ifdef Z7_PWFREE
        if (::OpenClipboard(NULL))
        {
          HANDLE hClip = ::GetClipboardData(CF_UNICODETEXT);
          UString clipPw;
          if (hClip)
          {
            const wchar_t *ws = (const wchar_t *)::GlobalLock(hClip);
            if (ws) { clipPw = ws; ::GlobalUnlock(hClip); }
          }
          ::CloseClipboard();
          clipPw.Trim();
          if (!clipPw.IsEmpty() && clipPw.Len() <= 128)
          {
            AString utf8;
            ConvertUnicodeToUTF8(clipPw, utf8);
            NPwFree::IVerify *ver = NPwFree::CreateVerifier(us2fs(ArcPath), (UInt32)(Int32)-1);
            const bool ok = (ver && ver->Check((const Byte *)(const char *)utf8, utf8.Len()));
            delete ver;
            if (ok)
            {
              pass = clipPw;
              NPwFree::Community_ContributeAsync(us2fs(ArcPath), pass);
            }
          }
        }
        #endif
      }

      if (ExtractPaths.IsEmpty())
        return S_OK;
      NDir::CTempDir raw;
      UString extractRoot = outDir;
      if (!BaseDir.IsEmpty() && !CreateTemporaryDirectory(raw, FTEXT("UnlockZipDragRaw"), extractRoot))
        return E_FAIL;

      const bool use7zG = (ArcEncrypted && pass.IsEmpty()) || (EstSize > (50ULL << 20));
      bool ok = false;
      if (use7zG)
      {
        UStringVector files;
        for (unsigned i = 0; i < ExtractPaths.Size(); ++i)
        {
          UString path = ExtractPaths[i];
          path.Replace(L'/', L'\\');
          files.Add(path);
        }
        std::unique_ptr<NDir::CTempFile> listFile = WriteUtf8ListFile(files);
        if (listFile)
        {
          UString outTrim = extractRoot;
          if (!outTrim.IsEmpty() && outTrim.Back() == L'\\')
            outTrim.DeleteBack();
          UString args = L"x -aoa -scsUTF-8 -spd -snl- -snh- -sns- ";
          AppendCodepageArg(args, ArcCp);
          if (!pass.IsEmpty())
          {
            args += L"-p";
            args += QuoteArg(pass);
            args += L" ";
          }
          args += L"-o";
          args += QuoteArg(outTrim);
          args += L" ";
          args += QuoteArg(ArcPath);
          args += L" @";
          args += QuoteArg(fs2us(listFile->GetPath()));

          const UString exePath = GetModuleDirWithSlash() + L"7zG.exe";
          UString cmdLine = QuoteArg(exePath) + L" " + args;
          CByteBuffer cmdBuf((cmdLine.Len() + 1) * sizeof(wchar_t));
          memcpy((void *)cmdBuf, (const wchar_t *)cmdLine, (cmdLine.Len() + 1) * sizeof(wchar_t));
          STARTUPINFOW si;
          ZeroMemory(&si, sizeof(si));
          si.cb = sizeof(si);
          PROCESS_INFORMATION pi;
          ZeroMemory(&pi, sizeof(pi));
          if (::CreateProcessW(exePath, (LPWSTR)(void *)cmdBuf, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
          {
            ::CloseHandle(pi.hThread);
            ::WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD ec = 1;
            ::GetExitCodeProcess(pi.hProcess, &ec);
            ::CloseHandle(pi.hProcess);
            ok = (ec == 0);
          }
        }
      }
      else
      {
        CExtractOptions eo;
        ConfigureTemporaryExtraction(eo, extractRoot, ArcCp);
        CModernOpenCb openCb;
        CModernExtractCb *extCb = new CModernExtractCb(NULL, L"");
        CMyComPtr<IFolderArchiveExtractCallback> extCbRef(extCb);
        if (!pass.IsEmpty())
        {
          openCb.Password = pass;
          openCb.PasswordIsDefined = true;
          extCb->Password = pass;
          extCb->PasswordIsDefined = true;
        }
        NWildcard::CCensorNode censorRoot;
        for (unsigned i = 0; i < ExtractPaths.Size(); ++i)
          if (!AddTemporaryFileCensor(censorRoot, ExtractPaths[i]))
            return E_INVALIDARG;
        UStringVector ap, apf;
        ap.Add(ArcPath);
        apf.Add(ArcPath);
        UString errMsg;
        CDecompressStat st;
        LoadGlobalCodecs();
        const HRESULT hr = Extract(g_CodecsObj, CObjectVector<COpenType>(), CIntVector(),
            ap, apf, censorRoot, eo, &openCb, extCb, extCb, NULL, errMsg, st);
        ok = (hr == S_OK && extCb->LastError.IsEmpty());
      }

      if (!ok) return E_FAIL;

      for (unsigned i = 0; i < ExtractPaths.Size(); ++i)
      {
        CValidatedTemporaryFile source;
        if (!source.Open(extractRoot, ExtractPaths[i]))
          return E_ACCESSDENIED;
        if (BaseDir.IsEmpty())
          continue;
        UStringVector parts;
        if (!SplitTemporaryRelativePath(RelPaths[i], parts))
          return E_INVALIDARG;
        const UString dst = outDir + RelPaths[i];
        const int slash = dst.ReverseFind_PathSepar();
        if (slash < 0 || !NDir::CreateComplexDir(us2fs(dst.Left((unsigned)slash))) ||
            !::CopyFileW(source.Path, dst, TRUE))
          return E_FAIL;
        CValidatedTemporaryFile destination;
        if (!destination.Open(outDir, RelPaths[i]))
          return E_ACCESSDENIED;
      }
      return S_OK;
    }
  };

  void HandleStartVirtualDrag(Int64 id, const UStringVector &paths, const UString &baseDir)
  {
    UString arcPath, arcPass, arcCp;
    bool arcEnc = false;
    UInt64 estSize = 0;
    CObjectVector<CVirtualDragItem> specs;
    UStringVector extractPaths, relPaths;
    bool invalidPath = false;

    UString cleanBase = baseDir;
    cleanBase.Replace(L'/', L'\\');
    while (!cleanBase.IsEmpty() && cleanBase[0] == L'\\') cleanBase.Delete(0);
    while (!cleanBase.IsEmpty() && cleanBase.Back() == L'\\') cleanBase.DeleteBack();
    UString baseFwd = cleanBase;
    baseFwd.Replace(L'\\', L'/');
    const unsigned baseStripLen = baseFwd.IsEmpty() ? 0 : (baseFwd.Len() + 1);

    ::EnterCriticalSection(&Cs);
    arcPath = ArcPath;
    arcPass = ArcPassword;
    arcCp = ArcCodepage;
    arcEnc = ArcEncrypted;

    auto addSpec = [&](const UString &fullFwd, bool isDir, UInt64 sz) {
      UString rel = (baseStripLen > 0 && fullFwd.Len() > baseStripLen && fullFwd.IsPrefixedBy(baseFwd + L"/"))
          ? fullFwd.Ptr(baseStripLen) : fullFwd;
      rel.Replace(L'/', L'\\');
      UStringVector parts;
      if (rel.Len() >= MAX_PATH || !SplitTemporaryRelativePath(fullFwd, parts) ||
          !SplitTemporaryRelativePath(rel, parts))
      {
        invalidPath = true;
        return;
      }
      for (unsigned k = 0; k < specs.Size(); k++)
      {
        if (specs[k].RelPath.IsEqualTo_NoCase(rel)) return;
      }
      CVirtualDragItem &sp = specs.AddNew();
      sp.RelPath = rel;
      sp.IsDir = isDir;
      sp.Size = sz;
      if (!isDir)
      {
        extractPaths.Add(fullFwd);
        relPaths.Add(rel);
      }
    };

    for (unsigned i = 0; i < paths.Size(); i++)
    {
      UString p = paths[i];
      p.Replace(L'\\', L'/');
      while (!p.IsEmpty() && p[0] == L'/') p.Delete(0);
      while (!p.IsEmpty() && p.Back() == L'/') p.DeleteBack();
      if (p.IsEmpty()) continue;

      bool isDir = false;
      bool foundExact = false;
      UInt64 exactSz = 0;
      const UString pSlash = p + L"/";
      for (unsigned j = 0; j < Items.Size(); j++)
      {
        if (Items[j].FullPath == p)
        {
          foundExact = true;
          isDir = Items[j].IsDir;
          exactSz = Items[j].Size;
          break;
        }
        if (Items[j].FullPath.IsPrefixedBy(pSlash))
        {
          isDir = true;
        }
      }
      if (isDir)
      {
        addSpec(p, true, 0);
        for (unsigned j = 0; j < Items.Size(); j++)
        {
          if (Items[j].FullPath.IsPrefixedBy(pSlash))
          {
            addSpec(Items[j].FullPath, Items[j].IsDir, Items[j].Size);
            if (!Items[j].IsDir) estSize += Items[j].Size;
          }
        }
      }
      else if (foundExact)
      {
        addSpec(p, false, exactSz);
        estSize += exactSz;
      }
    }
    ::LeaveCriticalSection(&Cs);

    if (invalidPath)
    {
      SendDragOutResult(*Sink, paths, L"Invalid virtual drag path");
      Sink->SendRpcReply(id, false, L"Invalid virtual drag path");
      return;
    }
    if (arcPath.IsEmpty() || specs.IsEmpty())
    {
      SendDragOutResult(*Sink, paths, L"Nothing to drag");
      Sink->SendRpcReply(id, false, L"Nothing to drag");
      return;
    }

    CServiceVirtualDragProvider *prov = new CServiceVirtualDragProvider(
        arcPath, arcPass, arcCp, arcEnc, estSize, baseFwd,
        extractPaths, relPaths);
    if (!Sink->StartVirtualDrag(specs, paths, prov))
    {
      SendDragOutResult(*Sink, paths, L"Could not start the drag.");
      Sink->SendRpcReply(id, false, L"Could not start the drag.");
      return;
    }
    Sink->SendRpcReply(id, true, L"{\"started\":true}");
  }

  void HandleRecoverPassword(Int64 id, const UString &arcPath, const UString &mode,
      Int64 minLen, Int64 maxLen, const UString &dictText, Int64 timeoutSec)
  {
    #ifndef Z7_PWFREE
    UNUSED_VAR(arcPath); UNUSED_VAR(mode); UNUSED_VAR(minLen); UNUSED_VAR(maxLen); UNUSED_VAR(dictText); UNUSED_VAR(timeoutSec);
    Sink->SendRpcReply(id, false, L"PwFree not enabled");
    return;
    #else
    if (arcPath.IsEmpty())
    {
      Sink->SendRpcReply(id, false, L"No archive selected");
      return;
    }
    NPwFree::IVerify *v = NPwFree::CreateVerifier(us2fs(arcPath), (UInt32)(Int32)-1);
    if (!v)
    {
      Sink->SendRpcReply(id, false, L"Archive is not encrypted or format unsupported for fast recovery");
      return;
    }

    const DWORD tStart = ::GetTickCount();
    const DWORD budgetMs = (DWORD)((timeoutSec > 0 && timeoutSec <= 120) ? timeoutSec : 15) * 1000u;
    UInt64 tested = 0;
    bool found = false;
    UString foundPw;

    // 1. Dictionary mode
    if (mode == L"dict" || !dictText.IsEmpty())
    {
      unsigned pos = 0;
      const unsigned len = dictText.Len();
      while (pos < len && !found && !ShutdownFlag.load() && (::GetTickCount() - tStart) < budgetMs)
      {
        const int nl = dictText.Find(L'\n', pos);
        const unsigned end = (nl >= 0) ? (unsigned)nl : len;
        UString line = dictText.Mid(pos, end - pos);
        line.Trim();
        pos = end + 1;
        if (line.IsEmpty()) continue;
        AString utf8;
        ConvertUnicodeToUTF8(line, utf8);
        tested++;
        if (v->Check((const Byte *)(const char *)utf8, utf8.Len()))
        {
          found = true;
          foundPw = line;
          break;
        }
      }
    }

    // 2. Numeric mask walk
    if (!found && mode == L"digits")
    {
      const unsigned lo = (minLen >= 1 && minLen <= 8) ? (unsigned)minLen : 1u;
      const unsigned hi = (maxLen >= (Int64)lo && maxLen <= 8) ? (unsigned)maxLen : 6u;
      for (unsigned digits = lo; digits <= hi && !found; digits++)
      {
        UInt64 limit = 1;
        for (unsigned k = 0; k < digits; k++) limit *= 10;
        char fmt[16];
        sprintf_s(fmt, 16, "%%0%ullu", digits);
        for (UInt64 n = 0; n < limit; n++)
        {
          if (ShutdownFlag.load() || ((tested & 0x3FFu) == 0 && (::GetTickCount() - tStart) >= budgetMs))
            break;
          char buf[16];
          const int blen = sprintf_s(buf, 16, fmt, n);
          tested++;
          if (blen > 0 && v->Check((const Byte *)buf, (size_t)blen))
          {
            found = true;
            for (int c = 0; c < blen; c++) foundPw += (wchar_t)buf[c];
            break;
          }
        }
      }
    }

    delete v;
    const DWORD elapsed = ::GetTickCount() - tStart;
    if (found && !foundPw.IsEmpty())
    {
      NPwFree::Vault_Add(foundPw, L"Recovered");
      NPwFree::Community_ContributeAsync(us2fs(arcPath), foundPw);
    }

    UString res = L"{\"found\":";
    res += found ? L"true" : L"false";
    res += L",\"password\":";
    NModernJson::AppendEscapedW(res, foundPw);
    res += L",\"tested\":";
    res += NModernJson::UInt64ToW(tested);
    res += L",\"elapsedMs\":";
    res += NModernJson::UInt64ToW(elapsed);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
    #endif
  }

  void HandleRepairZip(Int64 id, const UString &zipPath)
  {
    NFile::NIO::CInFile inf;
    if (!inf.Open(us2fs(zipPath)))
    {
      Sink->SendRpcReply(id, false, L"Cannot open ZIP file");
      return;
    }
    UInt64 fsz = 0;
    if (!inf.GetLength(fsz) || fsz < 30 || fsz > (256ULL << 20))
    {
      Sink->SendRpcReply(id, false, L"ZIP file empty or exceeds 256MB repair limit");
      return;
    }
    CByteBuffer raw((size_t)fsz);
    size_t got = 0;
    if (!inf.ReadFull((void *)raw, (size_t)fsz, got) || got != fsz)
    {
      Sink->SendRpcReply(id, false, L"Failed to read ZIP file");
      return;
    }

    const int dot = zipPath.ReverseFind_Dot();
    const int slash = zipPath.ReverseFind_PathSepar();
    const UString stem = dot > slash + 1 ? zipPath.Left((unsigned)dot) : zipPath;
    const UString outPath = stem + L"_repaired.zip";
    NDir::CTempFile temp;
    NFile::NIO::COutFile outf;
    if (!temp.Create(us2fs(outPath), &outf))
    {
      Sink->SendRpcReply(id, false, L"Cannot create output repaired ZIP");
      return;
    }

    const Byte *p = (const Byte *)raw;
    CObjectVector<CByteBuffer> cdRecords;
    UInt64 outOffset = 0;
    unsigned recovered = 0;
    size_t pos = 0;
    while (got - pos >= 30)
    {
      if (p[pos] == 0x50 && p[pos + 1] == 0x4B && p[pos + 2] == 0x03 && p[pos + 3] == 0x04)
      {
        const UInt16 ver = (UInt16)(p[pos + 4] | ((UInt16)p[pos + 5] << 8));
        const UInt16 flags = (UInt16)(p[pos + 6] | ((UInt16)p[pos + 7] << 8));
        const UInt16 method = (UInt16)(p[pos + 8] | ((UInt16)p[pos + 9] << 8));
        const UInt16 mtime = (UInt16)(p[pos + 10] | ((UInt16)p[pos + 11] << 8));
        const UInt16 mdate = (UInt16)(p[pos + 12] | ((UInt16)p[pos + 13] << 8));
        const UInt32 crc = (UInt32)p[pos + 14] | ((UInt32)p[pos + 15] << 8) | ((UInt32)p[pos + 16] << 16) | ((UInt32)p[pos + 17] << 24);
        const UInt32 compSz = (UInt32)p[pos + 18] | ((UInt32)p[pos + 19] << 8) | ((UInt32)p[pos + 20] << 16) | ((UInt32)p[pos + 21] << 24);
        const UInt32 uncompSz = (UInt32)p[pos + 22] | ((UInt32)p[pos + 23] << 8) | ((UInt32)p[pos + 24] << 16) | ((UInt32)p[pos + 25] << 24);
        const UInt16 nameLen = (UInt16)(p[pos + 26] | ((UInt16)p[pos + 27] << 8));
        const UInt16 extraLen = (UInt16)(p[pos + 28] | ((UInt16)p[pos + 29] << 8));
        const UInt64 entrySize = 30ULL + nameLen + extraLen + compSz;
        // A data descriptor or ZIP64 size cannot be reconstructed from this header alone.
        if (nameLen > 0 && (flags & 8) == 0 && uncompSz != 0xFFFFFFFFu && entrySize <= got - pos)
        {
          if (recovered == 0xFFFEu)
          {
            Sink->SendRpcReply(id, false, L"ZIP repair exceeds the ZIP32 entry limit");
            return;
          }
          const size_t totalEntry = (size_t)entrySize;
          if (!outf.WriteFull(p + pos, totalEntry))
          {
            Sink->SendRpcReply(id, false, L"Failed writing repaired ZIP data");
            return;
          }
          CByteBuffer &cd = cdRecords.AddNew();
          cd.Alloc(46u + nameLen);
          Byte *d = (Byte *)cd;
          ZeroMemory(d, 46u + nameLen);
          d[0] = 0x50; d[1] = 0x4B; d[2] = 0x01; d[3] = 0x02;
          d[4] = (Byte)(ver & 0xFF); d[5] = (Byte)(ver >> 8);
          d[6] = (Byte)(ver & 0xFF); d[7] = (Byte)(ver >> 8);
          d[8] = (Byte)(flags & 0xFF); d[9] = (Byte)(flags >> 8);
          d[10] = (Byte)(method & 0xFF); d[11] = (Byte)(method >> 8);
          d[12] = (Byte)(mtime & 0xFF); d[13] = (Byte)(mtime >> 8);
          d[14] = (Byte)(mdate & 0xFF); d[15] = (Byte)(mdate >> 8);
          memcpy(d + 16, &crc, 4);
          memcpy(d + 20, &compSz, 4);
          memcpy(d + 24, &uncompSz, 4);
          memcpy(d + 28, &nameLen, 2);
          const UInt32 offset32 = (UInt32)outOffset; // Input is limited to 256 MiB.
          memcpy(d + 42, &offset32, 4);
          memcpy(d + 46, p + pos + 30, nameLen);
          outOffset += totalEntry;
          recovered++;
          pos += totalEntry;
          continue;
        }
      }
      pos++;
    }

    if (!recovered)
    {
      Sink->SendRpcReply(id, false, L"No supported ZIP entries could be recovered");
      return;
    }
    UInt64 cdSize = 0;
    for (unsigned i = 0; i < cdRecords.Size(); i++)
    {
      const CByteBuffer &record = cdRecords[i];
      if (!outf.WriteFull((const Byte *)record, record.Size()))
      {
        Sink->SendRpcReply(id, false, L"Failed writing repaired ZIP directory");
        return;
      }
      cdSize += record.Size();
    }
    if (cdSize >= 0xFFFFFFFFULL || outOffset >= 0xFFFFFFFFULL)
    {
      Sink->SendRpcReply(id, false, L"ZIP repair exceeds the ZIP32 size limit");
      return;
    }
    Byte eocd[22];
    ZeroMemory(eocd, sizeof(eocd));
    eocd[0] = 0x50; eocd[1] = 0x4B; eocd[2] = 0x05; eocd[3] = 0x06;
    const UInt16 cnt16 = (UInt16)recovered;
    const UInt32 cdSize32 = (UInt32)cdSize;
    const UInt32 outOffset32 = (UInt32)outOffset;
    memcpy(eocd + 8, &cnt16, 2);
    memcpy(eocd + 10, &cnt16, 2);
    memcpy(eocd + 12, &cdSize32, 4);
    memcpy(eocd + 16, &outOffset32, 4);
    if (!outf.WriteFull(eocd, sizeof(eocd)) || !::FlushFileBuffers(outf.GetHandle()) || !outf.Close() ||
        !::MoveFileExW(temp.GetPath(), outPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
      Sink->SendRpcReply(id, false, L"Cannot finalize repaired ZIP file");
      return;
    }

    UString res = L"{\"ok\":true";
    res += L",\"recoveredFiles\":";
    res += NModernJson::UInt64ToW(recovered);
    res += L",\"outPath\":";
    NModernJson::AppendEscapedW(res, outPath);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }

  void HandleDefenderScan(Int64 id, const UString &targetPath)
  {
    UString pathToScan = targetPath;
    if (pathToScan.IsEmpty())
    {
      ::EnterCriticalSection(&Cs);
      pathToScan = ArcPath;
      ::LeaveCriticalSection(&Cs);
    }
    if (pathToScan.IsEmpty() || wmemchr(pathToScan, 0, pathToScan.Len()))
    {
      Sink->SendRpcReply(id, false, L"No valid file to scan");
      return;
    }

    wchar_t pf[MAX_PATH];
    if (FAILED(::SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, pf)))
    {
      Sink->SendRpcReply(id, false, L"Program Files directory unavailable");
      return;
    }
    const UString mpExe = UString(pf) + L"\\Windows Defender\\MpCmdRun.exe";
    if (::GetFileAttributesW(mpExe) == INVALID_FILE_ATTRIBUTES)
    {
      Sink->SendRpcReply(id, false, L"Windows Defender (MpCmdRun.exe) not found");
      return;
    }

    const CSubprocessResult result = RunCapturedProcess(mpExe,
        UString(L"-Scan -ScanType 3 -File ") + QuoteArg(pathToScan));
    if (result.Error)
    {
      Sink->SendRpcReply(id, false, result.Error);
      return;
    }
    UString outU;
    MultiByteToUnicodeString2(outU, result.Output);
    UString res = L"{\"ok\":";
    res += result.Exited ? L"true" : L"false";
    res += L",\"clean\":";
    res += (result.Exited && result.ExitCode == 0) ? L"true" : L"false";
    res += L",\"timedOut\":";
    res += result.TimedOut ? L"true" : L"false";
    res += L",\"outputTruncated\":";
    res += result.Truncated ? L"true" : L"false";
    res += L",\"exitCode\":";
    res += NModernJson::UInt64ToW(result.ExitCode);
    res += L",\"output\":";
    NModernJson::AppendEscapedW(res, outU);
    res += L"}";
    Sink->SendRpcReply(id, true, res);
  }
};

struct CAsyncTaskArg
{
  std::shared_ptr<CModernService::Impl> Svc;
  Int64 Id;
  UString Method;
  CModernService::Impl::CTaskCancel TaskCancel;
  EPostAction PostAction = EPostAction::None;
  CExtractSource ExtractSource;
  UString Str1;
  UString Str2;
  UString Str3;
  UString Str4;
  UString Str5;
  UString Str6;
  UString Str7;
  UString Str8;
  UString Str9;
  UString Str10;
  UString Str11;
  UString Str12;
  UStringVector Vec1;
  bool Bool1;
  bool Bool2;
  bool Bool3;
  bool Bool4;
  bool Bool5;
  bool Bool6;
  bool Bool7;
  Int64 Int1;
  Int64 Int2;
};

static void RunAsyncTask(CAsyncTaskArg *a)
{
  if (a->Method == L"archive.open")
    a->Svc->HandleOpenArchive(a->Id, a->Str1, a->Str2, a->Str3, a->Bool1, a->Bool2);
  else if (a->Method == L"archive.extract")
    a->Svc->HandleExtract(a->Str1, a->ExtractSource, a->Str2, a->Bool1, a->Bool2, a->PostAction, a->Str3, false,
        a->Bool4, a->Bool5, a->Bool6, a->Vec1, a->Str4, a->Str5, a->Bool7, *a->TaskCancel);
  else if (a->Method == L"archive.test")
    a->Svc->HandleExtract(a->Str1, a->ExtractSource, L"", false, false, EPostAction::None, L"", true,
        false, false, true, UStringVector(), L"overwrite", L"full", false, *a->TaskCancel);
  else if (a->Method == L"archive.preview")
    a->Svc->HandlePreviewItem(a->Id, a->Str1);
  else if (a->Method == L"archive.addFiles")
    a->Svc->HandleArchiveEdit(a->Str1, false, a->Vec1);
  else if (a->Method == L"archive.deleteItems")
    a->Svc->HandleArchiveEdit(a->Str1, true, a->Vec1);
  else if (a->Method == L"compress.start")
    a->Svc->HandleCompress(a->Str1, a->Vec1, a->Str2, a->Str3, a->Int1, a->Str4, a->Bool1, a->Bool2,
        a->Str5, a->Int2, a->Str6, a->Str7, a->Bool3,
        a->Str8, a->Str9, a->Str10, a->Bool4, a->Str11, a->Str12, a->Bool5, *a->TaskCancel);
  else if (a->Method == L"archive.tryClipboard")
    a->Svc->HandleTryClipboard(a->Id);
  else if (a->Method == L"archive.unlockCloud")
    a->Svc->HandleUnlockCloud(a->Id, a->Str1);
  else if (a->Method == L"archive.unlockLocal")
    a->Svc->HandleUnlockLocal(a->Id, a->Str1);
  else if (a->Method == L"tools.hash")
    a->Svc->HandleToolsHash(a->Id, a->Str1);
  else if (a->Method == L"tools.benchmark")
    a->Svc->HandleToolsBenchmark(a->Id);
  else if (a->Method == L"archive.batchExtract")
    a->Svc->HandleBatchExtract(a->Str1, a->Vec1, a->Str2, a->Bool1, a->Bool2, a->PostAction, a->Bool4, a->Bool5, *a->TaskCancel);
  else if (a->Method == L"archive.readEntryBytes")
    a->Svc->HandleReadEntryBytes(a->Id, a->Str1, a->Str2);
  else if (a->Method == L"tools.recoverPassword")
    a->Svc->HandleRecoverPassword(a->Id, a->Str1, a->Str2, a->Int1, a->Int2, a->Str3, a->Bool1 ? 30 : 15);
  else if (a->Method == L"tools.repairZip")
    a->Svc->HandleRepairZip(a->Id, a->Str1);
  else if (a->Method == L"tools.defenderScan")
    a->Svc->HandleDefenderScan(a->Id, a->Str1);
  else if (a->Method == L"community.sync")
  {
    unsigned added = 0;
    UInt64 cursor = 0;
    unsigned totalCached = 0;
    #ifdef Z7_PWFREE
    added = NPwFree::Community_SyncDelta(true, &cursor);
    NPwFree::Community_GetLocalStats(cursor, totalCached);
    #endif
    UString res = L"{\"added\":";
    res += NModernJson::UInt64ToW(added);
    res += L",\"cursor\":";
    res += NModernJson::UInt64ToW(cursor);
    res += L",\"cachedWords\":";
    res += NModernJson::UInt64ToW(totalCached);
    res += L"}";
    a->Svc->Sink->SendRpcReply(a->Id, true, res);
  }
  else if (a->Method == L"update.check")
  {
    NAutoUpdate::CUpdateCheckInfo info;
    NAutoUpdate::CheckUpdateSync(info);
    {
      std::lock_guard<std::mutex> lock(a->Svc->WorkerMutex);
      a->Svc->CheckedUpdateUrl = info.HasUpdate ? info.DownloadUrl : UString();
    }
    UString res = L"{\"fetchOk\":";
    res += info.FetchOk ? L"true" : L"false";
    res += L",\"hasUpdate\":";
    res += info.HasUpdate ? L"true" : L"false";
    res += L",\"currentVersion\":";
    NModernJson::AppendEscapedW(res, info.CurrentVersion);
    res += L",\"latestVersion\":";
    NModernJson::AppendEscapedW(res, info.LatestVersion);
    res += L",\"downloadUrl\":";
    NModernJson::AppendEscapedW(res, info.DownloadUrl);
    res += L"}";
    a->Svc->Sink->SendRpcReply(a->Id, true, res);
  }
  else if (a->Method == L"update.install")
  {
    UString checkedUrl;
    {
      std::lock_guard<std::mutex> lock(a->Svc->WorkerMutex);
      checkedUrl = a->Svc->CheckedUpdateUrl;
      a->Svc->CheckedUpdateUrl.Empty();
    }
    const bool ok = !a->Svc->ShutdownFlag.load() && NAutoUpdate::DownloadAndRunUpdate(checkedUrl);
    a->Svc->Sink->SendRpcReply(a->Id, true, ok ? L"{\"launched\":true}" : L"{\"launched\":false}");
    if (ok)
    {
      HWND owner = a->Svc->Sink->GetOwnerHwnd();
      if (owner)
        ::PostMessageW(owner, WM_CLOSE, 0, 0);
    }
  }
}

static THREAD_FUNC_DECL AsyncWorkerProc(void *p)
{
  std::unique_ptr<CAsyncTaskArg> task(static_cast<CAsyncTaskArg *>(p));
  CModernService::Impl::CWorkerRegistration registration(*task->Svc);
  try
  {
    if (!task->Svc->ShutdownFlag.load())
      RunAsyncTask(task.get());
  }
  catch (...)
  {
    if (task->TaskCancel)
      SendTaskFinished(*task->Svc->Sink, task->Str1,
          task->Method == L"compress.start" ? L"compress" : L"extract",
          UString(), UStringVector(), L"Background task failed", EPostAction::None);
    else
      task->Svc->Sink->SendRpcReply(task->Id, false, L"Background task failed");
  }
  if (task->TaskCancel)
    task->Svc->FinishTask(task->Str1);
  return 0;
}

static void LaunchAsync(CAsyncTaskArg *arg)
{
  std::unique_ptr<CAsyncTaskArg> task(arg);
  if (!task->Svc->RegisterWorker())
    return;
  NWindows::CThread th;
  if (th.Create(AsyncWorkerProc, task.release()) != 0)
  {
    task.reset(arg);
    CModernService::Impl::CWorkerRegistration registration(*task->Svc);
    if (task->TaskCancel)
    {
      task->Svc->FinishTask(task->Str1);
      SendTaskFinished(*task->Svc->Sink, task->Str1,
          task->Method == L"compress.start" ? L"compress" : L"extract",
          UString(), UStringVector(), L"Failed to start worker thread", EPostAction::None);
    }
    else
      task->Svc->Sink->SendRpcReply(task->Id, false, L"Failed to start worker thread");
  }
}

static void LaunchTrackedTask(CAsyncTaskArg *arg)
{
  arg->TaskCancel = arg->Svc->StartTask(arg->Str1);
  if (!arg->TaskCancel)
  {
    arg->Svc->Sink->SendRpcReply(arg->Id, false, L"Task ID is missing or already running");
    delete arg;
    return;
  }
  if (arg->Method == L"archive.extract" || arg->Method == L"archive.test")
    arg->ExtractSource = arg->Svc->GetExtractSource();
  arg->Svc->Sink->SendRpcReply(arg->Id, true, L"{\"started\":true}");
  UString event = L"{\"taskId\":";
  NModernJson::AppendEscapedW(event, arg->Str1);
  event += L",\"phase\":";
  NModernJson::AppendEscapedW(event, arg->Method == L"compress.start" ? L"compress" :
      (arg->Method == L"archive.test" ? L"test" : L"extract"));
  event += L",\"percent\":0,\"currentFile\":\"\",\"done\":false}";
  arg->Svc->Sink->SendEvent(L"task.progress", event);
  LaunchAsync(arg);
}

CModernService::CModernService(IModernEventSink *sink)
  : _impl(new Impl(sink))
{
}

CModernService::~CModernService()
{
  _impl->Shutdown();
}

void CModernService::Dispatch(Int64 id, const UString &method, const NModernJson::CVal &params)
{
  if (method == L"archive.query")
  {
    const UString dir = params.GetStr(L"dir");
    const UString search = params.GetStr(L"search");
    const Int64 offset = params.GetInt(L"offset", 0);
    const Int64 limit = params.GetInt(L"limit", 100);
    _impl->HandleQueryEntries(id, dir, search,
        offset > 0 ? (unsigned)offset : 0u,
        limit > 0 ? (unsigned)limit : 100u);
    return;
  }

  if (method == L"shell.inspectPaths")
  {
    const NModernJson::CVal *arr = params.Get(L"paths");
    bool singleArc = false;
    bool allArcs = false;
    unsigned arcCount = 0;
    UString firstPath;
    if (arr && arr->Type == NModernJson::kArray && arr->Arr.Size() > 0)
    {
      allArcs = true;
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
      {
        if (arr->Arr[i].Type != NModernJson::kString) { allArcs = false; continue; }
        const UString &p = arr->Arr[i].StrVal;
        if (i == 0) firstPath = p;
        NFind::CFileInfo fi;
        if (fi.Find(us2fs(p)) && !fi.IsDir() && Impl::IsKnownArchiveExt(p))
          arcCount++;
        else
          allArcs = false;
      }
      singleArc = (arr->Arr.Size() == 1 && arcCount == 1);
    }
    UString res = L"{\"isArchive\":";
    res += singleArc ? L"true" : L"false";
    res += L",\"allArchives\":";
    res += (allArcs && arcCount > 1) ? L"true" : L"false";
    res += L",\"archiveCount\":";
    res += NModernJson::UInt64ToW(arcCount);
    res += L",\"firstPath\":";
    NModernJson::AppendEscapedW(res, firstPath);
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"shell.getClipboardShortText")
  {
    UString clip;
    const bool ok = ReadClipboardShortPassword(clip);
    UString res = L"{\"text\":";
    if (ok)
      NModernJson::AppendEscapedW(res, clip);
    else
      res += L"null";
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"shell.openPath")
  {
    const UString p = params.GetStr(L"path");
    if (!p.IsEmpty())
    {
      const DWORD attrs = ::GetFileAttributesW(p);
      if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
      {
        UString args = L"/select,\"";
        args += p;
        args += L"\"";
        ::ShellExecuteW(NULL, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
      }
      else
      {
        ::ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL);
      }
    }
    _impl->Sink->SendRpcReply(id, true, L"{}");
    return;
  }

  if (method == L"settings.get")
  {
    UString theme, lang;
    ReadRegStr(L"Theme", theme, L"system");
    ReadRegStr(L"Lang", lang, L"zh-CN");
    const bool autoUpd = NAutoUpdate::IsAutoUpdateEnabled();
    const bool defSmart = ReadRegBool(L"DefaultSmartExtract", true);
    const bool defSub = ReadRegBool(L"DefaultToSubfolder", true);
    const bool defOpen = ReadRegBool(L"DefaultOpenFolder", true);
    const bool defDel = ReadRegBool(L"DefaultDeleteAfter", false);
    const bool defMotw = ReadRegBool(L"DefaultMotw", true);
    const bool clipAuto = ReadRegBool(L"ClipboardAutoTry", true);
    const bool largePages = ReadLockMemoryEnable();
    UString tempDir;
    ReadRegStr(L"TempDir", tempDir, L"");

    bool pwEnabled = true, pwCloud = false, pwLocal = true, pwShowSrc = true, commUpload = false;
    bool onboardingCompleted = false;
    UInt64 commCursor = 0;
    unsigned commCached = 0;
    #ifdef Z7_PWFREE
    NPwFree::CSettings pws;
    pws.Load();
    pwEnabled = pws.Enabled;
    pwCloud = pws.OnboardingCompleted && pws.UseCloud;
    pwLocal = pws.UseLocalDict;
    pwShowSrc = pws.ShowSource;
    commUpload = pws.OnboardingCompleted && pws.CommunityUpload;
    onboardingCompleted = pws.OnboardingCompleted;
    NPwFree::Community_GetLocalStats(commCursor, commCached);
    #endif

    CContextMenuInfo cmi;
    cmi.Load();

    UString res = L"{\"theme\":";
    NModernJson::AppendEscapedW(res, theme);
    res += L",\"lang\":";
    NModernJson::AppendEscapedW(res, lang);
    res += L",\"autoUpdate\":";
    res += autoUpd ? L"true" : L"false";
    res += L",\"defaultSmartExtract\":";
    res += defSmart ? L"true" : L"false";
    res += L",\"defaultToSubfolder\":";
    res += defSub ? L"true" : L"false";
    res += L",\"defaultOpenFolder\":";
    res += defOpen ? L"true" : L"false";
    res += L",\"defaultDeleteAfter\":";
    res += defDel ? L"true" : L"false";
    res += L",\"defaultMotw\":";
    res += defMotw ? L"true" : L"false";
    res += L",\"clipboardAutoTry\":";
    res += clipAuto ? L"true" : L"false";
    res += L",\"largePages\":";
    res += largePages ? L"true" : L"false";
    res += L",\"tempDir\":";
    NModernJson::AppendEscapedW(res, tempDir);
    res += L",\"pwFreeEnabled\":";
    res += pwEnabled ? L"true" : L"false";
    res += L",\"pwFreeCloud\":";
    res += pwCloud ? L"true" : L"false";
    res += L",\"pwFreeLocal\":";
    res += pwLocal ? L"true" : L"false";
    res += L",\"pwFreeShowSource\":";
    res += pwShowSrc ? L"true" : L"false";
    res += L",\"onboardingCompleted\":";
    res += onboardingCompleted ? L"true" : L"false";
    res += L",\"communityUpload\":";
    res += commUpload ? L"true" : L"false";
    res += L",\"communityCursor\":";
    res += NModernJson::UInt64ToW(commCursor);
    res += L",\"communityCachedWords\":";
    res += NModernJson::UInt64ToW(commCached);
    res += L",\"contextMenuIcons\":";
    res += cmi.MenuIcons.Val ? L"true" : L"false";
    res += L",\"contextMenuCascaded\":";
    res += cmi.Cascaded.Val ? L"true" : L"false";
    res += L",\"fastRightClickCompress\":";
    res += ReadRegBool(L"FastRightClickCompress", true) ? L"true" : L"false";
    res += L",\"showRecoveryHint\":";
    res += ReadRegBool(L"ShowRecoveryHint", true) ? L"true" : L"false";
    res += L",\"version\":";
    NModernJson::AppendEscapedW(res, NAutoUpdate::GetCurrentVersionStr());
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"settings.set")
  {
    if (params.Get(L"theme"))
    {
      const UString theme = params.GetStr(L"theme", L"system");
      WriteRegStr(L"Theme", theme);
      if (theme == L"dark")
        _impl->Sink->SetDarkMode(true);
      else if (theme == L"light")
        _impl->Sink->SetDarkMode(false);
    }
    if (params.Get(L"lang"))
      WriteRegStr(L"Lang", params.GetStr(L"lang", L"zh-CN"));
    if (params.Get(L"autoUpdate"))
      NAutoUpdate::SetAutoUpdateEnabled(params.GetBool(L"autoUpdate", true));
    if (params.Get(L"defaultSmartExtract"))
      WriteRegBool(L"DefaultSmartExtract", params.GetBool(L"defaultSmartExtract", true));
    if (params.Get(L"defaultToSubfolder"))
      WriteRegBool(L"DefaultToSubfolder", params.GetBool(L"defaultToSubfolder", true));
    if (params.Get(L"defaultOpenFolder"))
      WriteRegBool(L"DefaultOpenFolder", params.GetBool(L"defaultOpenFolder", true));
    if (params.Get(L"defaultDeleteAfter"))
      WriteRegBool(L"DefaultDeleteAfter", params.GetBool(L"defaultDeleteAfter", false));
    if (params.Get(L"defaultMotw"))
      WriteRegBool(L"DefaultMotw", params.GetBool(L"defaultMotw", true));
    if (params.Get(L"clipboardAutoTry"))
      WriteRegBool(L"ClipboardAutoTry", params.GetBool(L"clipboardAutoTry", true));
    if (params.Get(L"fastRightClickCompress"))
      WriteRegBool(L"FastRightClickCompress", params.GetBool(L"fastRightClickCompress", true));
    if (params.Get(L"showRecoveryHint"))
      WriteRegBool(L"ShowRecoveryHint", params.GetBool(L"showRecoveryHint", true));
    if (params.Get(L"largePages"))
      SaveLockMemoryEnable(params.GetBool(L"largePages", false));
    if (params.Get(L"tempDir"))
      WriteRegStr(L"TempDir", params.GetStr(L"tempDir"));

    #ifdef Z7_PWFREE
    if (params.Get(L"pwFreeEnabled") || params.Get(L"pwFreeCloud") || params.Get(L"pwFreeLocal") ||
        params.Get(L"pwFreeShowSource") || params.Get(L"communityUpload") ||
        params.Get(L"onboardingCompleted"))
    {
      NPwFree::CSettings pws;
      pws.Load();
      if (params.Get(L"pwFreeEnabled")) pws.Enabled = params.GetBool(L"pwFreeEnabled", true);
      if (params.Get(L"onboardingCompleted"))
        pws.OnboardingCompleted = params.GetBool(L"onboardingCompleted", pws.OnboardingCompleted);
      if (params.Get(L"pwFreeCloud"))
        pws.SetCloudEnabled(params.GetBool(L"pwFreeCloud", pws.UseCloud));
      if (params.Get(L"pwFreeLocal")) pws.UseLocalDict = params.GetBool(L"pwFreeLocal", true);
      if (params.Get(L"pwFreeShowSource")) pws.ShowSource = params.GetBool(L"pwFreeShowSource", true);
      if (params.Get(L"communityUpload") && pws.UseCloud)
        pws.CommunityUpload = params.GetBool(L"communityUpload", pws.CommunityUpload);
      pws.Save();
    }
    #endif

    if (params.Get(L"contextMenuCascaded") || params.Get(L"contextMenuIcons"))
    {
      CContextMenuInfo cmi;
      cmi.Load();
      if (params.Get(L"contextMenuCascaded"))
      {
        cmi.Cascaded.Val = params.GetBool(L"contextMenuCascaded", false);
        cmi.Cascaded.Def = true;
      }
      if (params.Get(L"contextMenuIcons"))
      {
        cmi.MenuIcons.Val = params.GetBool(L"contextMenuIcons", true);
        cmi.MenuIcons.Def = true;
      }
      cmi.Save();
    }

    _impl->Sink->SendRpcReply(id, true, L"{\"ok\":true}");
    return;
  }

  if (method == L"assoc.get")
  {
    UString res = L"{\"formats\":[";
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(kAssocFormats); i++)
    {
      if (i > 0) res += L",";
      res += L"{\"ext\":";
      NModernJson::AppendEscapedW(res, kAssocFormats[i].Ext);
      res += L",\"associated\":";
      res += IsExtAssociated(kAssocFormats[i].Ext) ? L"true" : L"false";
      res += L",\"common\":";
      res += kAssocFormats[i].IsCommon ? L"true" : L"false";
      res += L",\"color\":";
      NModernJson::AppendEscapedW(res, kAssocFormats[i].Color);
      res += L"}";
    }
    res += L"]}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"assoc.set")
  {
    UStringVector exts;
    const NModernJson::CVal *arr = params.Get(L"extensions");
    if (arr && arr->Type == NModernJson::kArray)
    {
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
        if (arr->Arr[i].Type == NModernJson::kString)
          exts.Add(arr->Arr[i].StrVal);
    }
    ApplyFileAssociations(exts);
    _impl->Sink->SendRpcReply(id, true, L"{\"ok\":true}");
    return;
  }

  if (method == L"assoc.openWindowsDefaultApps")
  {
    ::ShellExecuteW(NULL, L"open", L"ms-settings:defaultapps", NULL, NULL, SW_SHOWNORMAL);
    _impl->Sink->SendRpcReply(id, true, L"{\"ok\":true}");
    return;
  }

  if (method == L"vault.list")
  {
    UString res = L"{\"entries\":[";
    #ifdef Z7_PWFREE
    CObjectVector<NPwFree::CVaultEntry> list;
    NPwFree::Vault_List(list);
    for (unsigned i = 0; i < list.Size(); i++)
    {
      if (i > 0) res += L",";
      res += L"{\"password\":";
      NModernJson::AppendEscapedW(res, list[i].Password);
      res += L",\"note\":";
      NModernJson::AppendEscapedW(res, list[i].Note);
      res += L"}";
    }
    #endif
    res += L"]}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"vault.add")
  {
    bool ok = false;
    #ifdef Z7_PWFREE
    ok = NPwFree::Vault_Add(params.GetStr(L"password"), params.GetStr(L"note"));
    #endif
    _impl->Sink->SendRpcReply(id, true, ok ? L"{\"ok\":true}" : L"{\"ok\":false}");
    return;
  }

  if (method == L"vault.remove")
  {
    bool ok = false;
    #ifdef Z7_PWFREE
    ok = NPwFree::Vault_Remove(params.GetStr(L"password"));
    #endif
    _impl->Sink->SendRpcReply(id, true, ok ? L"{\"ok\":true}" : L"{\"ok\":false}");
    return;
  }

  if (method == L"vault.import")
  {
    unsigned added = 0;
    #ifdef Z7_PWFREE
    added = NPwFree::Vault_ImportText(params.GetStr(L"text"));
    #endif
    UString res = L"{\"added\":";
    res += NModernJson::UInt64ToW(added);
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"vault.export")
  {
    UString text;
    #ifdef Z7_PWFREE
    NPwFree::Vault_ExportText(text);
    #endif
    UString res = L"{\"text\":";
    NModernJson::AppendEscapedW(res, text);
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"win11menu.status" || method == L"shell.registerClassicMenu" ||
      method == L"shell.unregisterClassicMenu")
  {
    if (method != L"win11menu.status")
    {
      const LONG result = SetClassicMenuForUser(method == L"shell.registerClassicMenu");
      if (result != ERROR_SUCCESS)
      {
        _impl->Sink->SendRpcReply(id, false, DescribeWin32Error(L"Cannot change classic menu registration", (DWORD)result));
        return;
      }
    }
    const bool sparse = IsWin11SparseRegistered();
    const bool classic = IsClassicMenuRegistered();
    UString res = L"{\"registered\":";
    res += sparse ? L"true" : L"false";
    res += L",\"available\":";
    res += HasWin11SparseFiles() ? L"true" : L"false";
    res += L",\"classicRegistered\":";
    res += classic ? L"true" : L"false";
    res += L",\"activeChannel\":";
    NModernJson::AppendEscapedW(res, sparse ? L"sparse" : (classic ? L"classic" : L"none"));
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"win11menu.register" || method == L"win11menu.unregister")
  {
    const bool isReg = (method == L"win11menu.register");
    const UString dir = GetModuleDirWithSlash();
    const UString ps1 = dir + L"register-win11-menu.ps1";
    if (::GetFileAttributesW(ps1) == INVALID_FILE_ATTRIBUTES)
    {
      _impl->Sink->SendRpcReply(id, false, L"Win11 menu registration script not found");
      return;
    }
    UString args = L"-NoProfile -ExecutionPolicy Bypass -File \"";
    args += ps1;
    args += isReg ? L"\" -Register -InstallDir \"" : L"\" -Unregister -InstallDir \"";
    args += dir;
    args += L"\"";
    const HINSTANCE r = ::ShellExecuteW(_impl->Sink->GetOwnerHwnd(),
        isReg ? L"runas" : L"open",
        L"powershell.exe", args, dir, SW_HIDE);
    const bool ok = ((INT_PTR)r > 32);
    _impl->Sink->SendRpcReply(id, ok, ok ? L"{\"launched\":true}" : L"Failed to launch registration");
    return;
  }

  if (method == L"task.cancel")
  {
    const bool cancelled = _impl->CancelTask(params.GetStr(L"taskId"));
    _impl->Sink->SendRpcReply(id, true, cancelled ? L"{\"cancelled\":true}" : L"{\"cancelled\":false}");
    return;
  }

  if (method == L"archive.batchExtract")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"taskId", L"batch-1");
    arg->Str2 = params.GetStr(L"outDir");
    arg->Bool1 = params.GetBool(L"toSubfolder", true);
    arg->Bool2 = params.GetBool(L"deleteAfter", false);
    if (!ReadPostAction(params, arg->PostAction))
    {
      delete arg;
      _impl->Sink->SendRpcReply(id, false, L"Invalid extraction postAction");
      return;
    }
    arg->Bool4 = params.GetBool(L"motw", true);
    arg->Bool5 = params.GetBool(L"smartExtract", arg->Bool1);
    const NModernJson::CVal *arr = params.Get(L"paths");
    if (arr && arr->Type == NModernJson::kArray)
    {
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
        if (arr->Arr[i].Type == NModernJson::kString)
          arg->Vec1.Add(arr->Arr[i].StrVal);
    }
    LaunchTrackedTask(arg);
    return;
  }

  if (method == L"archive.readEntryBytes")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"fullPath");
    arg->Str2 = params.GetStr(L"encoding", L"auto");
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.dragOut")
  {
    UStringVector paths;
    const NModernJson::CVal *arr = params.Get(L"paths");
    if (arr && arr->Type == NModernJson::kArray)
    {
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
        if (arr->Arr[i].Type == NModernJson::kString)
          paths.Add(arr->Arr[i].StrVal);
    }
    const UString baseDir = params.GetStr(L"baseDir");
    _impl->HandleStartVirtualDrag(id, paths, baseDir);
    return;
  }

  if (method == L"tools.recoverPassword")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    arg->Str2 = params.GetStr(L"mode", L"digits");
    arg->Str3 = params.GetStr(L"dictText");
    arg->Int1 = params.GetInt(L"minLen", 1);
    arg->Int2 = params.GetInt(L"maxLen", 6);
    arg->Bool1 = (params.GetInt(L"timeoutSec", 15) >= 30);
    LaunchAsync(arg);
    return;
  }

  if (method == L"tools.repairZip")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    LaunchAsync(arg);
    return;
  }

  if (method == L"tools.defenderScan")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    LaunchAsync(arg);
    return;
  }

  if (method == L"tools.hash")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    LaunchAsync(arg);
    return;
  }

  if (method == L"tools.benchmark")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.addFiles" || method == L"archive.deleteItems")
  {
    const UString taskId = params.GetStr(L"taskId", L"edit-1");
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = taskId;
    const NModernJson::CVal *arr = params.Get(L"paths");
    if (arr && arr->Type == NModernJson::kArray)
    {
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
        if (arr->Arr[i].Type == NModernJson::kString)
          arg->Vec1.Add(arr->Arr[i].StrVal);
    }
    _impl->Sink->SendRpcReply(id, true, L"{\"started\":true}");
    LaunchAsync(arg);
    return;
  }

  if (method == L"community.sync")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.cancelOpen")
  {
    _impl->OpenCancelFlag.store(true);
    _impl->Sink->SendRpcReply(id, true, L"{\"ok\":true}");
    return;
  }

  if (method == L"archive.tryClipboard")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.unlockCloud" || method == L"archive.unlockLocal")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.open")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"path");
    arg->Str2 = params.GetStr(L"password");
    arg->Str3 = params.GetStr(L"codepage", L"auto");
    UString normalized = arg->Str3;
    if (!Impl::NormalizeCodepage(normalized))
    {
      delete arg;
      _impl->Sink->SendRpcReply(id, false, L"Invalid archive codepage");
      return;
    }
    arg->Bool1 = params.GetBool(L"saveToVault", false);
    arg->Bool2 = params.GetBool(L"skipContribute", false);
    LaunchAsync(arg);
    return;
  }

  if (method == L"archive.extract")
  {
    const UString taskId = params.GetStr(L"taskId", L"extract-1");
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = taskId;
    arg->Str2 = params.GetStr(L"outDir");
    arg->Str3 = params.GetStr(L"password");
    arg->Str4 = params.GetStr(L"overwriteMode", L"ask");
    arg->Str5 = params.GetStr(L"pathMode", L"full");
    arg->Bool1 = params.GetBool(L"toSubfolder", true);
    arg->Bool2 = params.GetBool(L"deleteAfter", false);
    if (!ReadPostAction(params, arg->PostAction))
    {
      delete arg;
      _impl->Sink->SendRpcReply(id, false, L"Invalid extraction postAction");
      return;
    }
    arg->Bool4 = params.GetBool(L"smartExtract", true);
    arg->Bool5 = params.GetBool(L"saveToVault", false);
    arg->Bool6 = params.GetBool(L"skipContribute", false);
    arg->Bool7 = params.GetBool(L"motw", true);
    const NModernJson::CVal *sel = params.Get(L"selectedPaths");
    if (sel)
    {
      if (sel->Type != NModernJson::kArray)
      {
        delete arg;
        _impl->Sink->SendRpcReply(id, false, L"Invalid extraction selection");
        return;
      }
      for (unsigned i = 0; i < sel->Arr.Size(); ++i)
      {
        if (sel->Arr[i].Type != NModernJson::kString || sel->Arr[i].StrVal.IsEmpty())
        {
          delete arg;
          _impl->Sink->SendRpcReply(id, false, L"Invalid extraction selection");
          return;
        }
        arg->Vec1.Add(sel->Arr[i].StrVal);
      }
    }
    LaunchTrackedTask(arg);
    return;
  }

  if (method == L"archive.test")
  {
    const UString taskId = params.GetStr(L"taskId", L"test-1");
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = taskId;
    LaunchTrackedTask(arg);
    return;
  }

  if (method == L"archive.preview")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = params.GetStr(L"fullPath");
    LaunchAsync(arg);
    return;
  }

  if (method == L"compress.checkConflict")
  {
    const UString path = params.GetStr(L"path");
    const bool hasVol = (ParseVolumeSizeBytes(params.GetStr(L"volumeSize")) >= 1024ULL);
    FString probeFs = us2fs(path);
    if (hasVol) probeFs += FTEXT(".001");
    NFind::CFileInfo fi;
    const bool exists = (!path.IsEmpty() && fi.Find(probeFs));
    UString suggested = path;
    UInt64 existSize = 0;
    if (exists)
    {
      existSize = fi.Size;
      FString ren = us2fs(path);
      if (AutoRenamePath(ren))
        suggested = fs2us(ren);
      if (hasVol)
      {
        UString baseU = path, extU;
        const int dotP = baseU.ReverseFind_Dot();
        const int slP = baseU.ReverseFind_PathSepar();
        if (dotP > slP + 1)
        {
          extU = baseU.Ptr((unsigned)dotP);
          baseU.DeleteFrom((unsigned)dotP);
        }
        for (unsigned n = 2; n < 10000; n++)
        {
          wchar_t nb[16];
          wsprintfW(nb, L" (%u)", n);
          UString cand = baseU; cand += nb; cand += extU;
          if (!NFind::DoesFileOrDirExist(us2fs(cand)) &&
              !NFind::DoesFileOrDirExist(us2fs(cand + L".001")))
          {
            suggested = cand;
            break;
          }
        }
      }
    }
    UString res = L"{\"exists\":";
    res += exists ? L"true" : L"false";
    res += L",\"suggestedPath\":";
    NModernJson::AppendEscapedW(res, suggested);
    res += L",\"existingSize\":";
    res += NModernJson::UInt64ToW(existSize);
    res += L"}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"archive.checkAddConflict")
  {
    UStringVector conflicts;
    const NModernJson::CVal *arr = params.Get(L"paths");
    if (arr && arr->Type == NModernJson::kArray)
    {
      ::EnterCriticalSection(&_impl->Cs);
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
      {
        if (arr->Arr[i].Type != NModernJson::kString) continue;
        UString p = arr->Arr[i].StrVal;
        const int sl = p.ReverseFind_PathSepar();
        UString leaf = (sl >= 0) ? p.Ptr((unsigned)(sl + 1)) : p;
        for (unsigned j = 0; j < _impl->Items.Size(); j++)
        {
          if (_impl->Items[j].FullPath.IsEqualTo_NoCase(leaf))
          {
            conflicts.Add(leaf);
            break;
          }
        }
      }
      ::LeaveCriticalSection(&_impl->Cs);
    }
    UString res = L"{\"hasConflict\":";
    res += conflicts.IsEmpty() ? L"false" : L"true";
    res += L",\"conflicts\":[";
    for (unsigned k = 0; k < conflicts.Size(); k++)
    {
      if (k > 0) res += L",";
      NModernJson::AppendEscapedW(res, conflicts[k]);
    }
    res += L"]}";
    _impl->Sink->SendRpcReply(id, true, res);
    return;
  }

  if (method == L"compress.start")
  {
    const UString taskId = params.GetStr(L"taskId", L"compress-1");
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    arg->Str1 = taskId;
    arg->Str2 = params.GetStr(L"outPath");
    arg->Str3 = params.GetStr(L"format", L"zip");
    arg->Str4 = params.GetStr(L"password");
    arg->Str5 = params.GetStr(L"method", L"auto");
    arg->Str6 = params.GetStr(L"solid", L"auto");
    arg->Str7 = params.GetStr(L"volumeSize");
    arg->Str8 = params.GetStr(L"dictSize", L"auto");
    arg->Str9 = params.GetStr(L"wordSize", L"auto");
    arg->Str10 = params.GetStr(L"encMethod", L"auto");
    arg->Str11 = params.GetStr(L"updateMode", L"add");
    arg->Str12 = params.GetStr(L"extraParams");
    arg->Int1 = params.GetInt(L"level", 5);
    arg->Int2 = params.GetInt(L"threads", 0);
    arg->Bool1 = params.GetBool(L"encryptNames", false);
    arg->Bool2 = params.GetBool(L"deleteAfter", false);
    arg->Bool3 = params.GetBool(L"skipContribute", false);
    arg->Bool4 = params.GetBool(L"sfx", false);
    arg->Bool5 = params.GetBool(L"overwriteExisting", false);
    const NModernJson::CVal *arr = params.Get(L"inputs");
    if (arr && arr->Type == NModernJson::kArray)
    {
      for (unsigned i = 0; i < arr->Arr.Size(); i++)
        if (arr->Arr[i].Type == NModernJson::kString)
          arg->Vec1.Add(arr->Arr[i].StrVal);
    }
    LaunchTrackedTask(arg);
    return;
  }

  if (method == L"update.check" || method == L"update.install")
  {
    CAsyncTaskArg *arg = new CAsyncTaskArg();
    arg->Svc = _impl;
    arg->Id = id;
    arg->Method = method;
    LaunchAsync(arg);
    return;
  }

  _impl->Sink->SendRpcReply(id, false, L"Unknown method");
}

} // namespace NModernApp
