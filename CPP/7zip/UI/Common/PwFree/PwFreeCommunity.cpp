// PwFreeCommunity.cpp - UnlockZip Community Incremental Password Vault (ASCII-safe)

#include "../../../../Common/Common.h"
#include "PwFreeCommunity.h"
#include "PwFreeHttp.h"
#include "PwFreeSettings.h"

#ifdef _WIN32
#include <Windows.h>
#include <ShlObj.h>
#include <winhttp.h>
#endif

#include <time.h>
#include "../../../../../C/Sha256.h"
#include "../../../../Common/IntToString.h"
#include "../../../../Common/MyBuffer.h"
#include "../../../../Common/UTFConvert.h"
#include "../../../../Windows/FileDir.h"
#include "../../../../Windows/FileIO.h"
#include "../../../../Windows/Registry.h"
#include "../../../../Windows/Synchronization.h"

namespace NPwFree {

namespace {

static const wchar_t * const kDefaultApiBase = L"https://unlockzip-pwvault.youxitao998.workers.dev";
static const wchar_t * const kRegKeyPwFree = L"Software\\7-Zip-Zstandard\\PwFree";
static NWindows::NSynchronization::CCriticalSection g_DeltaCs;
static UInt64 g_LastDeltaSyncTick = 0;

static UInt64 NowTickMs()
{
#ifdef _WIN32
  typedef ULONGLONG (WINAPI *PFN_GetTickCount64)(void);
  static PFN_GetTickCount64 pfn = (PFN_GetTickCount64)(void *)::GetProcAddress(
      ::GetModuleHandleW(L"kernel32.dll"), "GetTickCount64");
  if (pfn) return (UInt64)pfn();
  return (UInt64)::GetTickCount();
#else
  return 0;
#endif
}

static UString GetApiBaseUrl()
{
#ifdef _WIN32
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRegKeyPwFree, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
  {
    wchar_t buf[256] = {};
    DWORD sz = sizeof(buf), type = 0;
    const LONG rc = ::RegQueryValueExW(hKey, L"CommunityApiUrl", NULL, &type, (LPBYTE)buf, &sz);
    ::RegCloseKey(hKey);
    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0])
    {
      buf[255] = 0;
      UString s(buf);
      while (!s.IsEmpty() && s.Back() == L'/') s.DeleteBack();
      if (s.IsPrefixedBy(L"https://") && s.Len() > 8)
        return s;
      return UString();
    }
  }
#endif
  return UString(kDefaultApiBase);
}

static UInt64 ReadDeltaCursor()
{
#ifdef _WIN32
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRegKeyPwFree, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return 0;
  UInt64 val = 0;
  DWORD sz = sizeof(val);
  const LONG rc = ::RegQueryValueExW(hKey, L"CommunityDeltaCursor", NULL, NULL, (LPBYTE)&val, &sz);
  ::RegCloseKey(hKey);
  return (rc == ERROR_SUCCESS) ? val : 0;
#else
  return 0;
#endif
}

static void WriteDeltaCursor(UInt64 cursor)
{
#ifdef _WIN32
  HKEY hKey = NULL;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, kRegKeyPwFree, 0, NULL,
      REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
  {
    ::RegSetValueExW(hKey, L"CommunityDeltaCursor", 0, REG_QWORD, (const BYTE *)&cursor, sizeof(cursor));
    ::RegCloseKey(hKey);
  }
#else
  UNUSED_VAR(cursor);
#endif
}

static FString GetDeltaFilePath(bool ensureDir)
{
#ifdef _WIN32
  wchar_t base[MAX_PATH];
  base[0] = 0;
  if (::SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, base) != S_OK || !base[0])
    ::SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, base);
  UString dir(base);
  if (!dir.IsEmpty() && dir.Back() != L'\\') dir += L'\\';
  dir += L"UnlockZip";
  if (ensureDir)
    NWindows::NFile::NDir::CreateComplexDir(us2fs(dir));
  dir += L"\\community_delta.txt";
  return us2fs(dir);
#else
  UNUSED_VAR(ensureDir);
  return FString();
#endif
}

static void AppendJsonEscapedA(AString &dst, const AString &src)
{
  dst += '"';
  for (unsigned i = 0; i < src.Len(); i++)
  {
    const unsigned char c = (unsigned char)src[i];
    if (c == '"') dst += "\\\"";
    else if (c == '\\') dst += "\\\\";
    else if (c == '\b') dst += "\\b";
    else if (c == '\f') dst += "\\f";
    else if (c == '\n') dst += "\\n";
    else if (c == '\r') dst += "\\r";
    else if (c == '\t') dst += "\\t";
    else if (c >= 0x20) dst += (char)c;
  }
  dst += '"';
}

// Lightweight JSON string extractor starting at a quote position.
static bool ReadJsonStringAt(const char *s, size_t len, size_t &pos, AString &out)
{
  out.Empty();
  if (pos >= len || s[pos] != '"') return false;
  pos++;
  while (pos < len)
  {
    const char c = s[pos++];
    if (c == '"') return true;
    if (c == '\\')
    {
      if (pos >= len) return false;
      const char e = s[pos++];
      switch (e)
      {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u':
        {
          if (pos + 4 > len) return false;
          unsigned code = 0;
          for (int k = 0; k < 4; k++)
          {
            const char h = s[pos + k];
            unsigned v = 0;
            if (h >= '0' && h <= '9') v = (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') v = (unsigned)(10 + h - 'a');
            else if (h >= 'A' && h <= 'F') v = (unsigned)(10 + h - 'A');
            else return false;
            code = (code << 4) | v;
          }
          pos += 4;
          UString u;
          u += (wchar_t)code;
          AString utf8;
          ConvertUnicodeToUTF8(u, utf8);
          out += utf8;
          break;
        }
        default: out += e; break;
      }
    }
    else
    {
      out += c;
    }
  }
  return false;
}

static bool ExtractJsonStringField(const AString &obj, const char *fieldPattern, AString &outVal)
{
  const int idx = obj.Find(fieldPattern);
  if (idx < 0) return false;
  size_t pos = (size_t)idx + strlen(fieldPattern);
  const char *s = (const char *)obj;
  const size_t len = obj.Len();
  while (pos < len && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == ':')) pos++;
  return ReadJsonStringAt(s, len, pos, outVal);
}

static bool ExtractJsonUInt64Field(const AString &json, const char *fieldPattern, UInt64 &outVal)
{
  const int idx = json.Find(fieldPattern);
  if (idx < 0) return false;
  size_t pos = (size_t)idx + strlen(fieldPattern);
  const char *s = (const char *)json;
  const size_t len = json.Len();
  while (pos < len && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == ':')) pos++;
  if (pos >= len || s[pos] < '0' || s[pos] > '9') return false;
  UInt64 v = 0;
  while (pos < len && s[pos] >= '0' && s[pos] <= '9')
  {
    v = v * 10 + (unsigned)(s[pos] - '0');
    pos++;
  }
  outVal = v;
  return true;
}

#ifdef _WIN32
static const char * const kClientHmacKey = "uz-pwvault-v1-9f3c7a2e8b41d065e2c9a1b7";
static CObjectVector<AString> g_UploadedDedup;

static void HmacSha256Hex(const char *keyStr, const char *msgStr, size_t msgLen, AString &outHex)
{
  outHex.Empty();
  Byte kPad[64];
  memset(kPad, 0, sizeof(kPad));
  const size_t kLen = strlen(keyStr);
  if (kLen <= 64)
  {
    memcpy(kPad, keyStr, kLen);
  }
  else
  {
    CSha256 s;
    Sha256_Init(&s);
    Sha256_Update(&s, (const Byte *)keyStr, kLen);
    Sha256_Final(&s, kPad);
  }

  Byte iPad[64], oPad[64];
  for (unsigned i = 0; i < 64; i++)
  {
    iPad[i] = (Byte)(kPad[i] ^ 0x36u);
    oPad[i] = (Byte)(kPad[i] ^ 0x5cu);
  }

  Byte inner[SHA256_DIGEST_SIZE];
  CSha256 si;
  Sha256_Init(&si);
  Sha256_Update(&si, iPad, 64);
  Sha256_Update(&si, (const Byte *)msgStr, msgLen);
  Sha256_Final(&si, inner);

  Byte digest[SHA256_DIGEST_SIZE];
  CSha256 so;
  Sha256_Init(&so);
  Sha256_Update(&so, oPad, 64);
  Sha256_Update(&so, inner, SHA256_DIGEST_SIZE);
  Sha256_Final(&so, digest);

  static const char kHex[] = "0123456789abcdef";
  for (unsigned i = 0; i < SHA256_DIGEST_SIZE; i++)
  {
    outHex += kHex[(digest[i] >> 4) & 0xFu];
    outHex += kHex[digest[i] & 0xFu];
  }
}

static bool HttpPostJson(const UString &url, const AString &jsonBody, const UString &extraHeaders, UInt32 timeoutMs)
{
  URL_COMPONENTSW uc;
  ZeroMemory(&uc, sizeof(uc));
  uc.dwStructSize = sizeof(uc);
  wchar_t hostBuf[256];
  wchar_t pathBuf[512];
  uc.lpszHostName = hostBuf;
  uc.dwHostNameLength = Z7_ARRAY_SIZE(hostBuf);
  uc.lpszUrlPath = pathBuf;
  uc.dwUrlPathLength = Z7_ARRAY_SIZE(pathBuf);
  if (!::WinHttpCrackUrl(url, (DWORD)url.Len(), 0, &uc) ||
      uc.nScheme != INTERNET_SCHEME_HTTPS)
    return false;

  HINTERNET hSession = ::WinHttpOpen(L"UnlockZip/3.8", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) return false;
  ::WinHttpSetTimeouts(hSession, (int)timeoutMs, (int)timeoutMs, (int)timeoutMs, (int)timeoutMs);

  HINTERNET hConn = ::WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
  bool ok = false;
  if (hConn)
  {
    HINTERNET hReq = ::WinHttpOpenRequest(hConn, L"POST", pathBuf, NULL,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (hReq)
    {
      UString hdr(L"Content-Type: application/json; charset=utf-8\r\n");
      hdr += extraHeaders;
      DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
      if (::WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) &&
          GetSettings().CanUpload() &&
          ::WinHttpSendRequest(hReq, hdr, (DWORD)hdr.Len(),
          (LPVOID)(const char *)jsonBody, (DWORD)jsonBody.Len(), (DWORD)jsonBody.Len(), 0) &&
          ::WinHttpReceiveResponse(hReq, NULL))
      {
        DWORD status = 0, sz = sizeof(status);
        if (::WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX))
        {
          ok = (status >= 200 && status < 300);
        }
      }
      ::WinHttpCloseHandle(hReq);
    }
    ::WinHttpCloseHandle(hConn);
  }
  ::WinHttpCloseHandle(hSession);
  return ok;
}

struct CContribArg
{
  FString ArcPath;
  UString Password;
};

static DWORD WINAPI ContribThreadProc(LPVOID param)
{
  CContribArg *arg = (CContribArg *)param;
  if (arg)
  {
    AString hex64;
    UInt64 fileSize = 0;
    if (GetSettings().CanUpload() &&
        Community_ComputeFingerprint(arg->ArcPath, hex64, fileSize) && fileSize > 0)
    {
      AString pwUtf8;
      ConvertUnicodeToUTF8(arg->Password, pwUtf8);
      if (pwUtf8.Len() >= 1 && pwUtf8.Len() <= 64)
      {
        AString dedupKey = hex64 + ":" + pwUtf8;
        bool alreadySent = false;
        {
          NWindows::NSynchronization::CCriticalSectionLock lock(g_DeltaCs);
          for (unsigned di = 0; di < g_UploadedDedup.Size(); di++)
          {
            if (g_UploadedDedup[di] == dedupKey) { alreadySent = true; break; }
          }
          if (!alreadySent)
          {
            if (g_UploadedDedup.Size() >= 256) g_UploadedDedup.Delete(0);
            g_UploadedDedup.Add(dedupKey);
          }
        }
        if (!alreadySent)
        {
          char numBuf[32];
          ConvertUInt64ToString(fileSize, numBuf);
          const __int64 tsVal = (__int64)_time64(NULL);
          char tsBuf[32];
          ConvertInt64ToString(tsVal, tsBuf);

          AString sigMsg(tsBuf);
          sigMsg += ":";
          sigMsg += hex64;
          sigMsg += ":";
          sigMsg += numBuf;
          sigMsg += ":";
          sigMsg += pwUtf8;

          AString sigHex;
          HmacSha256Hex(kClientHmacKey, sigMsg, sigMsg.Len(), sigHex);

          UString extraHdr(L"X-UZ-Ts: ");
          for (const char *p = tsBuf; *p; p++) extraHdr += (wchar_t)(Byte)*p;
          extraHdr += L"\r\nX-UZ-Sig: ";
          for (unsigned si = 0; si < sigHex.Len(); si++) extraHdr += (wchar_t)(Byte)sigHex[si];
          extraHdr += L"\r\n";

          AString body("{\"fullHash\":\"");
          body += hex64;
          body += "\",\"fileSize\":";
          body += numBuf;
          body += ",\"password\":";
          AppendJsonEscapedA(body, pwUtf8);
          body += "}";

          UString url = GetApiBaseUrl();
          if (!url.IsEmpty())
          {
            url += L"/api/v1/contribute";
            HttpPostJson(url, body, extraHdr, 5000);
          }
        }
      }
    }
    arg->Password.Wipe_and_Empty();
    delete arg;
  }
  return 0;
}
#endif

} // namespace

bool Community_ComputeFingerprint(const FString &arcPath, AString &outHex64, UInt64 &outFileSize)
{
  outHex64.Empty();
  outFileSize = 0;

  NWindows::NFile::NIO::CInFile f;
  if (!f.Open(arcPath))
    return false;
  UInt64 sz = 0;
  if (!f.GetLength(sz) || sz == 0)
    return false;
  outFileSize = sz;

  CSha256 sha;
  Sha256_Init(&sha);

  // Feed 8-byte little-endian file size
  Byte szLe[8];
  for (unsigned i = 0; i < 8; i++)
    szLe[i] = (Byte)((sz >> (i * 8)) & 0xFFu);
  Sha256_Update(&sha, szLe, 8);

  // Feed up to first 64 KB
  const size_t headLen = (sz < 65536ULL) ? (size_t)sz : 65536u;
  CByteBuffer buf(headLen);
  size_t processed = 0;
  if (!f.ReadFull((void *)buf, headLen, processed) || processed == 0)
    return false;
  Sha256_Update(&sha, (const Byte *)buf, processed);

  // Feed up to last 4 KB if file is larger than 64 KB
  if (sz > 65536ULL)
  {
    const UInt64 tailStart = (sz > 4096ULL) ? (sz - 4096ULL) : 0ULL;
    const size_t tailLen = (size_t)(sz - tailStart);
    UInt64 newPos = 0;
    if (f.Seek((Int64)tailStart, FILE_BEGIN, newPos))
    {
      CByteBuffer tbuf(tailLen);
      size_t tproc = 0;
      if (f.ReadFull((void *)tbuf, tailLen, tproc) && tproc > 0)
        Sha256_Update(&sha, (const Byte *)tbuf, tproc);
    }
  }

  Byte digest[SHA256_DIGEST_SIZE];
  Sha256_Final(&sha, digest);

  static const char kHex[] = "0123456789abcdef";
  for (unsigned i = 0; i < SHA256_DIGEST_SIZE; i++)
  {
    outHex64 += kHex[(digest[i] >> 4) & 0xFu];
    outHex64 += kHex[digest[i] & 0xFu];
  }
  return true;
}

bool Community_LookupByPrefix(const FString &arcPath, CObjectVector<UString> &outPasswords)
{
  outPasswords.Clear();
  if (!GetSettings().CanUseCloud())
    return false;
  UString url = GetApiBaseUrl();
  if (url.IsEmpty())
    return false;
  AString fullHash;
  UInt64 fileSize = 0;
  if (!Community_ComputeFingerprint(arcPath, fullHash, fileSize) || fullHash.Len() < 6)
    return false;

  url += L"/api/v1/lookup?prefix=";
  for (unsigned i = 0; i < 6; i++)
    url += (wchar_t)fullHash[i];
  url += L"&size=";
  wchar_t szBuf[32];
  ConvertUInt64ToString(fileSize, szBuf);
  url += szBuf;

  AString resp;
  UString err;
  if (!GetSettings().CanUseCloud() ||
      NPwHttp::Get(url, 3000, resp, err, false) != S_OK || resp.IsEmpty())
    return false;

  // Parse items array: [{"hash":"...","password":"...","confirms":...}, ...]
  const int arrPos = resp.Find("\"items\"");
  if (arrPos < 0) return false;
  int pos = resp.Find('[', (unsigned)arrPos);
  if (pos < 0) return false;

  while (pos >= 0 && (unsigned)pos < resp.Len())
  {
    const int objStart = resp.Find('{', (unsigned)pos);
    if (objStart < 0) break;
    const int objEnd = resp.Find('}', (unsigned)objStart);
    if (objEnd < 0) break;
    const AString obj = resp.Mid((unsigned)objStart, (unsigned)(objEnd - objStart + 1));
    AString itemHash, itemPw;
    if (ExtractJsonStringField(obj, "\"hash\"", itemHash) &&
        ExtractJsonStringField(obj, "\"password\"", itemPw))
    {
      if (itemHash == fullHash && !itemPw.IsEmpty())
      {
        UString pwU;
        ConvertUTF8ToUnicode(itemPw, pwU);
        if (!pwU.IsEmpty())
          outPasswords.Add(pwU);
      }
    }
    pos = objEnd + 1;
  }
  return !outPasswords.IsEmpty();
}

unsigned Community_SyncDelta(bool forceNow, UInt64 *outCursor)
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_DeltaCs);
  const UInt64 now = NowTickMs();
  UInt64 cursor = ReadDeltaCursor();
  if (outCursor) *outCursor = cursor;
  if (!GetSettings().CanUseCloud())
    return 0;
  UString url = GetApiBaseUrl();
  if (url.IsEmpty())
    return 0;

  if (!forceNow && g_LastDeltaSyncTick != 0 && (now - g_LastDeltaSyncTick) < (10ULL * 60ULL * 1000ULL))
    return 0;
  g_LastDeltaSyncTick = now;

  url += L"/api/v1/dict/delta?since=";
  wchar_t curBuf[32];
  ConvertUInt64ToString(cursor, curBuf);
  url += curBuf;
  url += L"&limit=500";

  AString resp;
  UString err;
  if (NPwHttp::Get(url, 3500, resp, err, false) != S_OK || resp.IsEmpty())
    return 0;

  UInt64 nextCursor = cursor;
  ExtractJsonUInt64Field(resp, "\"nextCursor\"", nextCursor);

  CObjectVector<AString> newWords;
  const int arrPos = resp.Find("\"items\"");
  if (arrPos >= 0)
  {
    int pos = resp.Find('[', (unsigned)arrPos);
    while (pos >= 0 && (unsigned)pos < resp.Len())
    {
      const int objStart = resp.Find('{', (unsigned)pos);
      if (objStart < 0) break;
      const int objEnd = resp.Find('}', (unsigned)objStart);
      if (objEnd < 0) break;
      const AString obj = resp.Mid((unsigned)objStart, (unsigned)(objEnd - objStart + 1));
      AString pw;
      if (ExtractJsonStringField(obj, "\"password\"", pw) && !pw.IsEmpty())
        newWords.Add(pw);
      pos = objEnd + 1;
    }
  }

  if (!newWords.IsEmpty())
  {
    const FString path = GetDeltaFilePath(true);
    AString existing;
    {
      NWindows::NFile::NIO::CInFile inf;
      if (inf.Open(path))
      {
        UInt64 sz = 0;
        if (inf.GetLength(sz) && sz > 0 && sz < (16ULL << 20))
        {
          CByteBuffer buf((size_t)sz);
          size_t proc = 0;
          if (inf.ReadFull((void *)buf, (size_t)sz, proc) && proc > 0)
            existing.SetFrom_CalcLen((const char *)(const Byte *)buf, (unsigned)proc);
        }
      }
    }
    if (!existing.IsEmpty() && existing.Back() != '\n')
      existing += '\n';
    for (unsigned i = 0; i < newWords.Size(); i++)
    {
      existing += newWords[i];
      existing += '\n';
    }
    NWindows::NFile::NIO::COutFile outf;
    if (outf.Create_ALWAYS(path))
      outf.WriteFull((const Byte *)(const char *)existing, existing.Len());
  }

  if (nextCursor > cursor)
    WriteDeltaCursor(nextCursor);
  if (outCursor) *outCursor = nextCursor;
  return newWords.Size();
}

bool Community_LoadCachedDelta(CObjectVector<UString> &outPasswords)
{
  outPasswords.Clear();
  NWindows::NSynchronization::CCriticalSectionLock lock(g_DeltaCs);
  const FString path = GetDeltaFilePath(false);
  NWindows::NFile::NIO::CInFile f;
  if (!f.Open(path))
    return true;
  UInt64 sz = 0;
  if (!f.GetLength(sz) || sz == 0 || sz > (16ULL << 20))
    return true;
  CByteBuffer buf((size_t)sz);
  size_t proc = 0;
  if (!f.ReadFull((void *)buf, (size_t)sz, proc) || proc == 0)
    return false;

  AString text;
  text.SetFrom_CalcLen((const char *)(const Byte *)buf, (unsigned)proc);
  unsigned start = 0;
  const unsigned len = text.Len();
  while (start < len)
  {
    const int nl = text.Find('\n', start);
    const unsigned end = (nl >= 0) ? (unsigned)nl : len;
    AString line = text.Mid(start, end - start);
    if (!line.IsEmpty() && line.Back() == '\r')
      line.DeleteBack();
    if (!line.IsEmpty())
    {
      UString u;
      ConvertUTF8ToUnicode(line, u);
      if (!u.IsEmpty())
        outPasswords.Add(u);
    }
    start = end + 1;
  }
  return true;
}

void Community_ContributeAsync(const FString &arcPath, const UString &password)
{
#ifdef _WIN32
  if (arcPath.IsEmpty() || password.IsEmpty())
    return;
  CSettings st;
  st.Load();
  if (!st.CanUpload())
    return;

  CContribArg *arg = new CContribArg();
  arg->ArcPath = arcPath;
  arg->Password = password;
  HANDLE h = ::CreateThread(NULL, 0, ContribThreadProc, arg, 0, NULL);
  if (h)
    ::CloseHandle(h);
  else
    delete arg;
#else
  UNUSED_VAR(arcPath);
  UNUSED_VAR(password);
#endif
}

void Community_GetLocalStats(UInt64 &outCursor, unsigned &outCachedWords)
{
  outCursor = ReadDeltaCursor();
  CObjectVector<UString> list;
  Community_LoadCachedDelta(list);
  outCachedWords = list.Size();
}

} // namespace NPwFree
