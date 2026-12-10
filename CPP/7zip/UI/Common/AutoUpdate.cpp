// AutoUpdate.cpp - Lightweight async GitHub Release auto-updater (ASCII-safe)

#include "StdAfx.h"

#include <ShellAPI.h>
#include <WinHttp.h>

#include "AutoUpdate.h"
#include "UiLang.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/UTFConvert.h"
#include "../../../Windows/FileDir.h"
#include "../Modern/ModernJson.h"

namespace NAutoUpdate {

namespace {

const wchar_t * const kRegKeyPath = L"Software\\7-Zip-Zstandard\\UnlockZip";
const unsigned kCurMajor = 3;
const unsigned kCurMinor = 8;
const unsigned kCurPatch = 8;
const wchar_t * const kCurVersionStr = L"v3.8.8";

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

const wchar_t * const kApiHost = L"api.github.com";
const wchar_t * const kApiPath = L"/repos/Xitaoyou/7-Zip-ZS-PwFree/releases/latest";
const wchar_t * const kReleasePage = L"https://github.com/Xitaoyou/7-Zip-ZS-PwFree/releases/latest";

typedef HINTERNET (WINAPI *PFN_WinHttpOpen)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET (WINAPI *PFN_WinHttpConnect)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET (WINAPI *PFN_WinHttpOpenRequest)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL (WINAPI *PFN_WinHttpSendRequest)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *PFN_WinHttpReceiveResponse)(HINTERNET, LPVOID);
typedef BOOL (WINAPI *PFN_WinHttpQueryHeaders)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
typedef BOOL (WINAPI *PFN_WinHttpSetOption)(HINTERNET, DWORD, LPVOID, DWORD);
typedef BOOL (WINAPI *PFN_WinHttpReadData)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL (WINAPI *PFN_WinHttpCloseHandle)(HINTERNET);
typedef BOOL (WINAPI *PFN_WinHttpSetTimeouts)(HINTERNET, int, int, int, int);
typedef BOOL (WINAPI *PFN_WinHttpCrackUrl)(LPCWSTR, DWORD, DWORD, LPURL_COMPONENTS);

struct CWinHttpApi
{
  HMODULE Dll;
  PFN_WinHttpOpen pOpen;
  PFN_WinHttpConnect pConnect;
  PFN_WinHttpOpenRequest pOpenRequest;
  PFN_WinHttpSendRequest pSendRequest;
  PFN_WinHttpReceiveResponse pReceiveResponse;
  PFN_WinHttpQueryHeaders pQueryHeaders;
  PFN_WinHttpSetOption pSetOption;
  PFN_WinHttpReadData pReadData;
  PFN_WinHttpCloseHandle pClose;
  PFN_WinHttpSetTimeouts pSetTimeouts;
  PFN_WinHttpCrackUrl pCrackUrl;

  bool Load()
  {
    Dll = ::LoadLibraryW(L"winhttp.dll");
    if (!Dll)
      return false;
    pOpen = (PFN_WinHttpOpen)(void *)::GetProcAddress(Dll, "WinHttpOpen");
    pConnect = (PFN_WinHttpConnect)(void *)::GetProcAddress(Dll, "WinHttpConnect");
    pOpenRequest = (PFN_WinHttpOpenRequest)(void *)::GetProcAddress(Dll, "WinHttpOpenRequest");
    pSendRequest = (PFN_WinHttpSendRequest)(void *)::GetProcAddress(Dll, "WinHttpSendRequest");
    pReceiveResponse = (PFN_WinHttpReceiveResponse)(void *)::GetProcAddress(Dll, "WinHttpReceiveResponse");
    pQueryHeaders = (PFN_WinHttpQueryHeaders)(void *)::GetProcAddress(Dll, "WinHttpQueryHeaders");
    pSetOption = (PFN_WinHttpSetOption)(void *)::GetProcAddress(Dll, "WinHttpSetOption");
    pReadData = (PFN_WinHttpReadData)(void *)::GetProcAddress(Dll, "WinHttpReadData");
    pClose = (PFN_WinHttpCloseHandle)(void *)::GetProcAddress(Dll, "WinHttpCloseHandle");
    pSetTimeouts = (PFN_WinHttpSetTimeouts)(void *)::GetProcAddress(Dll, "WinHttpSetTimeouts");
    pCrackUrl = (PFN_WinHttpCrackUrl)(void *)::GetProcAddress(Dll, "WinHttpCrackUrl");
    return pOpen && pConnect && pOpenRequest && pSendRequest
        && pReceiveResponse && pQueryHeaders && pSetOption && pReadData && pClose
        && pCrackUrl && pSetTimeouts;
  }

  ~CWinHttpApi()
  {
    if (Dll)
      ::FreeLibrary(Dll);
  }
};

struct CUpdateResult
{
  bool ManualCheck;
  bool FetchOk;
  bool HasUpdate;
  UString LatestTag;
  UString DownloadUrl;

  CUpdateResult(): ManualCheck(false), FetchOk(false), HasUpdate(false) {}
};

struct CThreadArg
{
  HWND HwndNotify;
  bool ManualCheck;
};

const wchar_t * const kReleaseAssetPrefix =
    L"/Xitaoyou/7-Zip-ZS-PwFree/releases/download/";

struct CUpdateUrl
{
  UString Host;
  UString PathAndQuery;

  bool Parse(CWinHttpApi &api, const UString &url)
  {
    for (unsigned i = 0; i < url.Len(); ++i)
      if (url[i] <= L' ' || url[i] == L'\\' || url[i] == L'#')
        return false;

    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = uc.dwUrlPathLength = uc.dwExtraInfoLength = (DWORD)-1;
    uc.dwUserNameLength = uc.dwPasswordLength = (DWORD)-1;
    if (!api.pCrackUrl(url, url.Len(), 0, &uc) ||
        uc.nScheme != INTERNET_SCHEME_HTTPS || uc.nPort != INTERNET_DEFAULT_HTTPS_PORT ||
        uc.dwUserNameLength || uc.dwPasswordLength || !uc.dwHostNameLength || !uc.dwUrlPathLength)
      return false;
    Host.SetFrom(uc.lpszHostName, uc.dwHostNameLength);
    PathAndQuery.SetFrom(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength)
      PathAndQuery.AddFrom(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    return true;
  }

  bool IsReleaseAsset() const
  {
    if (Host.IsEqualTo_NoCase(L"objects.githubusercontent.com") ||
        Host.IsEqualTo_NoCase(L"release-assets.githubusercontent.com"))
      return true;
    if (!Host.IsEqualTo_NoCase(L"github.com") || !PathAndQuery.IsPrefixedBy(kReleaseAssetPrefix))
      return false;

    // The repository route has exactly two more components: the tag and asset.
    const UString tail = PathAndQuery.Ptr((unsigned)wcslen(kReleaseAssetPrefix));
    const int slash = tail.Find(L'/');
    if (slash <= 0 || (unsigned)(slash + 1) >= tail.Len() ||
        tail.Find(L'/', (unsigned)slash + 1) >= 0)
      return false;
    for (unsigned i = 0; i < tail.Len(); ++i)
    {
      const wchar_t c = tail[i];
      if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
            (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' ||
            c == L'_' || c == L'/'))
        return false;
    }
    const UString tag = tail.Left((unsigned)slash);
    const UString name = tail.Ptr((unsigned)slash + 1);
    return tag != L"." && tag != L".." && name != L"." && name != L"..";
  }
};

struct CHttpHandle
{
  CWinHttpApi &Api;
  HINTERNET Handle;
  CHttpHandle(CWinHttpApi &api, HINTERNET handle): Api(api), Handle(handle) {}
  ~CHttpHandle() { if (Handle) Api.pClose(Handle); }
};

static HINTERNET OpenHttpSession(CWinHttpApi &api)
{
  HINTERNET session = api.pOpen(L"UnlockZip/2.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session)
    session = api.pOpen(L"UnlockZip/2.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  return session;
}

template <class Write>
bool HttpGet(CWinHttpApi &api, HINTERNET session, const CUpdateUrl &url,
    const wchar_t *headers, Write write, UString &redirect)
{
  CHttpHandle connect(api, api.pConnect(session, url.Host, INTERNET_DEFAULT_HTTPS_PORT, 0));
  if (!connect.Handle)
    return false;
  CHttpHandle request(api, api.pOpenRequest(connect.Handle, L"GET", url.PathAndQuery,
      NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
  if (!request.Handle)
    return false;

  DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  if (!api.pSetOption(request.Handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
      !api.pSendRequest(request.Handle, headers, headers ? (DWORD)-1 : 0,
          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !api.pReceiveResponse(request.Handle, NULL))
    return false;

  DWORD status = 0;
  DWORD size = sizeof(status);
  if (!api.pQueryHeaders(request.Handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
      WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
    return false;

  if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
  {
    wchar_t location[4096];
    size = sizeof(location);
    if (api.pQueryHeaders(request.Handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
        location, &size, WINHTTP_NO_HEADER_INDEX))
      redirect = location;
    return false;
  }
  if (status != 200)
    return false;

  char chunk[32 * 1024];
  for (;;)
  {
    DWORD got = 0;
    if (!api.pReadData(request.Handle, chunk, sizeof(chunk), &got))
      return false;
    if (!got)
      return true;
    if (!write(chunk, got))
      return false;
  }
}

bool HttpDownloadFile(CWinHttpApi &api, UString url, NWindows::NFile::NIO::COutFile &output)
{
  CHttpHandle session(api, OpenHttpSession(api));
  if (!session.Handle || !api.pSetTimeouts(session.Handle, 8000, 8000, 10000, 30000))
    return false;

  size_t written = 0;
  for (unsigned hop = 0; hop < 5; ++hop)
  {
    CUpdateUrl parts;
    if (!parts.Parse(api, url) || !parts.IsReleaseAsset())
      return false;
    UString redirect;
    const bool success = HttpGet(api, session.Handle, parts, NULL,
        [&](const char *bytes, DWORD size) {
          const size_t maxBytes = (size_t)256 << 20;
          if (size > maxBytes - written || !output.WriteFull(bytes, size))
            return false;
          written += size;
          return true;
        }, redirect);
    if (success)
      return written >= 100 * 1024;
    if (redirect.IsEmpty())
      return false;
    url = redirect;
  }
  return false;
}

bool ParseVersionTuple(const char *tag, unsigned &maj, unsigned &min, unsigned &pat)
{
  if (!tag)
    return false;
  if (*tag == 'v' || *tag == 'V')
    tag++;
  maj = min = pat = 0;
  unsigned parts[3] = { 0, 0, 0 };
  unsigned idx = 0;
  bool anyDigit = false;
  for (const char *p = tag; *p && idx < 3; p++)
  {
    if (*p >= '0' && *p <= '9')
    {
      parts[idx] = parts[idx] * 10 + (unsigned)(*p - '0');
      anyDigit = true;
    }
    else if (*p == '.')
    {
      idx++;
    }
    else
    {
      break;
    }
  }
  if (!anyDigit)
    return false;
  maj = parts[0];
  min = parts[1];
  pat = parts[2];
  return true;
}

bool IsNewerVersion(unsigned maj, unsigned min, unsigned pat)
{
  if (maj != kCurMajor) return maj > kCurMajor;
  if (min != kCurMinor) return min > kCurMinor;
  return pat > kCurPatch;
}

static void PerformUpdateCheckCore(bool &fetchOk, bool &hasUpdate, UString &latestTag, UString &downloadUrl)
{
  fetchOk = false;
  hasUpdate = false;
  latestTag.Empty();
  downloadUrl.Empty();

  CWinHttpApi api;
  if (!api.Load())
    return;
  CHttpHandle session(api, OpenHttpSession(api));
  if (!session.Handle || !api.pSetTimeouts(session.Handle, 6000, 6000, 8000, 15000))
    return;

  CUpdateUrl endpoint;
  endpoint.Host = kApiHost;
  endpoint.PathAndQuery = kApiPath;
  AString json;
  UString redirect;
  if (!HttpGet(api, session.Handle, endpoint, L"Accept: application/vnd.github+json\r\n",
      [&](const char *bytes, DWORD size) {
        if (size > 512 * 1024 - json.Len())
          return false;
        json.AddFrom(bytes, size);
        return true;
      }, redirect))
    return;

  UString jsonW;
  NModernJson::CParser parser;
  NModernJson::CVal release;
  if (!ConvertUTF8ToUnicode(json, jsonW) ||
      !parser.Parse(jsonW, jsonW.Len(), release) || release.Type != NModernJson::kObject)
    return;
  latestTag = release.GetStr(L"tag_name");
  if (latestTag.IsEmpty() || latestTag.Len() > 64)
    return;
  AString tag;
  ConvertUnicodeToUTF8(latestTag, tag);
  unsigned maj = 0, min = 0, pat = 0;
  if (!ParseVersionTuple(tag, maj, min, pat))
    return;

  fetchOk = true;
  if (!IsNewerVersion(maj, min, pat))
    return;

  const NModernJson::CVal *assets = release.Get(L"assets");
  if (!assets || assets->Type != NModernJson::kArray)
    return;
  const wchar_t * const setupName = L"UnlockZip-x64-setup.exe";
  const UString expectedPath = UString(kReleaseAssetPrefix) + latestTag + L"/" + setupName;
  for (unsigned i = 0; i < assets->Arr.Size(); ++i)
  {
    const NModernJson::CVal &asset = assets->Arr[i];
    if (asset.GetStr(L"name") != setupName)
      continue;
    const UString url = asset.GetStr(L"browser_download_url");
    CUpdateUrl parts;
    if (!parts.Parse(api, url) || !parts.IsReleaseAsset() ||
        (parts.Host.IsEqualTo_NoCase(L"github.com") && parts.PathAndQuery != expectedPath))
      continue;
    downloadUrl = url;
    hasUpdate = true;
    return;
  }
}

DWORD WINAPI UpdateCheckThread(LPVOID param)
{
  CThreadArg *arg = (CThreadArg *)param;
  const HWND hwndNotify = arg->HwndNotify;
  const bool manualCheck = arg->ManualCheck;
  delete arg;

  CUpdateResult *res = new CUpdateResult();
  res->ManualCheck = manualCheck;
  PerformUpdateCheckCore(res->FetchOk, res->HasUpdate, res->LatestTag, res->DownloadUrl);

  // Record check timestamp
  {
    HKEY hKey = NULL;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, kRegKeyPath, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
      FILETIME ft;
      ::GetSystemTimeAsFileTime(&ft);
      ULARGE_INTEGER uli;
      uli.LowPart = ft.dwLowDateTime;
      uli.HighPart = ft.dwHighDateTime;
      const DWORD nowHours = (DWORD)(uli.QuadPart / 36000000000ULL);
      ::RegSetValueExW(hKey, L"LastUpdateCheckHours", 0, REG_DWORD,
          (const BYTE *)&nowHours, sizeof(nowHours));
      ::RegCloseKey(hKey);
    }
  }

  if (::IsWindow(hwndNotify) && (manualCheck || res->HasUpdate))
  {
    if (!::PostMessageW(hwndNotify, kMsgUpdateCheckResult, 0, (LPARAM)res))
      delete res;
  }
  else
  {
    delete res;
  }
  return 0;
}

static bool DownloadAndRunCore(const UString &downloadUrl)
{
  using namespace NWindows::NFile;
  if (downloadUrl.IsEmpty())
    return false;

  NDir::CTempDir dir;
  if (!dir.Create(FTEXT("UnlockZipUpdate")))
    return false;
  const FString setupPath = dir.GetPath() + FTEXT("\\UnlockZip-setup.exe");
  NIO::COutFile setup;
  CWinHttpApi api;
  if (!api.Load() || !setup.Create_NEW(setupPath) ||
      !HttpDownloadFile(api, downloadUrl, setup) || !setup.Close())
    return false;

  if ((INT_PTR)::ShellExecuteW(NULL, L"open", fs2us(setupPath), NULL, NULL, SW_SHOWNORMAL) <= 32)
    return false;
  dir.DisableDeleting();
  return true;
}

} // namespace

bool IsAutoUpdateEnabled()
{
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRegKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return true; // Enabled by default
  DWORD val = 1;
  DWORD sz = sizeof(val);
  const LONG r = ::RegQueryValueExW(hKey, L"AutoCheckUpdate", NULL, NULL, (LPBYTE)&val, &sz);
  ::RegCloseKey(hKey);
  if (r != ERROR_SUCCESS)
    return true;
  return val != 0;
}

void SetAutoUpdateEnabled(bool enabled)
{
  HKEY hKey = NULL;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, kRegKeyPath, 0, NULL,
      REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
  {
    const DWORD val = enabled ? 1u : 0u;
    ::RegSetValueExW(hKey, L"AutoCheckUpdate", 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
    ::RegCloseKey(hKey);
  }
}

void StartUpdateCheckAsync(HWND hwndNotify, bool manualCheck)
{
  if (!hwndNotify)
    return;

  if (!manualCheck)
  {
    if (!IsAutoUpdateEnabled())
      return;

    // Throttle automatic checks to once every 24 hours
    HKEY hKey = NULL;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRegKeyPath, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
      DWORD lastHours = 0;
      DWORD sz = sizeof(lastHours);
      const LONG r = ::RegQueryValueExW(hKey, L"LastUpdateCheckHours", NULL, NULL, (LPBYTE)&lastHours, &sz);
      ::RegCloseKey(hKey);
      if (r == ERROR_SUCCESS)
      {
        FILETIME ft;
        ::GetSystemTimeAsFileTime(&ft);
        ULARGE_INTEGER uli;
        uli.LowPart = ft.dwLowDateTime;
        uli.HighPart = ft.dwHighDateTime;
        const DWORD nowHours = (DWORD)(uli.QuadPart / 36000000000ULL);
        if (nowHours >= lastHours && (nowHours - lastHours) < 24u)
          return;
      }
    }
  }

  CThreadArg *arg = new CThreadArg();
  arg->HwndNotify = hwndNotify;
  arg->ManualCheck = manualCheck;
  HANDLE hThread = ::CreateThread(NULL, 0, UpdateCheckThread, arg, 0, NULL);
  if (hThread)
    ::CloseHandle(hThread);
  else
    delete arg;
}

void HandleUpdateCheckResult(HWND hwndParent, LPARAM lParam)
{
  CUpdateResult *res = (CUpdateResult *)lParam;
  if (!res)
    return;

  const wchar_t *title = NUiLang::Tr(L"UnlockZip Update", L"UnlockZip \x66F4\x65B0");

  if (!res->FetchOk)
  {
    if (res->ManualCheck)
    {
      ::MessageBoxW(hwndParent,
          NUiLang::Tr(
              L"Failed to check for updates. Please check your network connection.",
              L"\x68C0\x67E5\x66F4\x65B0\x5931\x8D25\xFF0C\x8BF7\x68C0\x67E5\x7F51\x7EDC\x8FDE\x63A5\x540E\x91CD\x8BD5\x3002"),
          title, MB_ICONWARNING | MB_OK);
    }
    delete res;
    return;
  }

  if (!res->HasUpdate)
  {
    if (res->ManualCheck)
    {
      wchar_t msg[256];
      wsprintfW(msg,
          NUiLang::Tr(
              L"UnlockZip is already up to date (%s).",
              L"\x5F53\x524D\x5DF2\x662F\x6700\x65B0\x7248\x672C (%s)\x3002"),
          kCurVersionStr);
      ::MessageBoxW(hwndParent, msg, title, MB_ICONINFORMATION | MB_OK);
    }
    delete res;
    return;
  }

  wchar_t prompt[512];
  wsprintfW(prompt,
      NUiLang::Tr(
          L"A new version of UnlockZip (%s) is available (current: %s).\n\nDownload and install now?",
          L"\x53D1\x73B0 UnlockZip \x65B0\x7248\x672C %s\xFF08\x5F53\x524D\x7248\x672C %s\xFF09\x3002\n\n\x662F\x5426\x7ACB\x5373\x4E0B\x8F7D\x5E76\x5B89\x88C5\x66F4\x65B0\xFF1F"),
      (const wchar_t *)res->LatestTag, kCurVersionStr);

  if (::MessageBoxW(hwndParent, prompt, title, MB_ICONQUESTION | MB_YESNO) == IDYES)
  {
    if (DownloadAndRunUpdate(res->DownloadUrl))
    {
      if (hwndParent)
        ::PostMessageW(hwndParent, WM_CLOSE, 0, 0);
    }
  }

  delete res;
}

void CheckUpdateSync(CUpdateCheckInfo &info)
{
  info.CurrentVersion = kCurVersionStr;
  PerformUpdateCheckCore(info.FetchOk, info.HasUpdate, info.LatestVersion, info.DownloadUrl);
}

bool DownloadAndRunUpdate(const UString &downloadUrl)
{
  if (downloadUrl.IsEmpty())
    return false;
  if (DownloadAndRunCore(downloadUrl))
    return true;
  ::ShellExecuteW(NULL, L"open", kReleasePage, NULL, NULL, SW_SHOWNORMAL);
  return false;
}

const wchar_t *GetCurrentVersionStr()
{
  return kCurVersionStr;
}

} // namespace NAutoUpdate
