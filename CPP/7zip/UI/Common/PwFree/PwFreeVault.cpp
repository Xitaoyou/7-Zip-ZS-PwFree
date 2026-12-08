// PwFreeVault.cpp - Personal DPAPI-encrypted password vault (ASCII-safe)

#include "../../../../Common/Common.h"
#include "PwFreeVault.h"

#ifdef _WIN32
#include <Windows.h>
#include <ShlObj.h>
#endif

#include "../../../../Common/MyBuffer.h"
#include "../../../../Common/UTFConvert.h"
#include "../../../../Windows/FileDir.h"
#include "../../../../Windows/FileIO.h"
#include "../../../../Windows/Synchronization.h"

namespace NPwFree {

namespace {

static NWindows::NSynchronization::CCriticalSection g_VaultCs;

#ifdef _WIN32

struct MY_DATA_BLOB
{
  DWORD cbData;
  BYTE *pbData;
};

typedef BOOL (WINAPI *PFN_CryptProtectData)(
    MY_DATA_BLOB *pDataIn,
    LPCWSTR szDataDescr,
    MY_DATA_BLOB *pOptionalEntropy,
    PVOID pvReserved,
    PVOID pPromptStruct,
    DWORD dwFlags,
    MY_DATA_BLOB *pDataOut);

typedef BOOL (WINAPI *PFN_CryptUnprotectData)(
    MY_DATA_BLOB *pDataIn,
    LPWSTR *ppszDataDescr,
    MY_DATA_BLOB *pOptionalEntropy,
    PVOID pvReserved,
    PVOID pPromptStruct,
    DWORD dwFlags,
    MY_DATA_BLOB *pDataOut);

static bool DpapiProtect(const Byte *src, size_t len, CByteBuffer &dst)
{
  HMODULE hCrypt = ::LoadLibraryW(L"crypt32.dll");
  if (!hCrypt) return false;
  PFN_CryptProtectData pfn = (PFN_CryptProtectData)(void *)::GetProcAddress(hCrypt, "CryptProtectData");
  bool ok = false;
  if (pfn)
  {
    MY_DATA_BLOB inBlob;
    inBlob.cbData = (DWORD)len;
    inBlob.pbData = const_cast<BYTE *>(src);
    MY_DATA_BLOB outBlob;
    outBlob.cbData = 0;
    outBlob.pbData = NULL;
    // CRYPTPROTECT_UI_FORBIDDEN = 0x1
    if (pfn(&inBlob, L"UnlockZipVault", NULL, NULL, NULL, 0x1, &outBlob) && outBlob.pbData)
    {
      dst.CopyFrom(outBlob.pbData, outBlob.cbData);
      ::LocalFree(outBlob.pbData);
      ok = true;
    }
  }
  ::FreeLibrary(hCrypt);
  return ok;
}

static bool DpapiUnprotect(const Byte *src, size_t len, CByteBuffer &dst)
{
  HMODULE hCrypt = ::LoadLibraryW(L"crypt32.dll");
  if (!hCrypt) return false;
  PFN_CryptUnprotectData pfn = (PFN_CryptUnprotectData)(void *)::GetProcAddress(hCrypt, "CryptUnprotectData");
  bool ok = false;
  if (pfn)
  {
    MY_DATA_BLOB inBlob;
    inBlob.cbData = (DWORD)len;
    inBlob.pbData = const_cast<BYTE *>(src);
    MY_DATA_BLOB outBlob;
    outBlob.cbData = 0;
    outBlob.pbData = NULL;
    if (pfn(&inBlob, NULL, NULL, NULL, NULL, 0x1, &outBlob) && outBlob.pbData)
    {
      dst.CopyFrom(outBlob.pbData, outBlob.cbData);
      ::LocalFree(outBlob.pbData);
      ok = true;
    }
  }
  ::FreeLibrary(hCrypt);
  return ok;
}

static FString GetVaultPath(bool ensureDir)
{
  wchar_t base[MAX_PATH];
  base[0] = 0;
  if (::SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, base) != S_OK || !base[0])
    ::SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, base);
  UString dir(base);
  if (!dir.IsEmpty() && dir.Back() != L'\\')
    dir += L'\\';
  dir += L"UnlockZip";
  if (ensureDir)
    NWindows::NFile::NDir::CreateComplexDir(us2fs(dir));
  dir += L"\\personal_vault.dat";
  return us2fs(dir);
}

#else

static FString GetVaultPath(bool)
{
  return FString();
}

#endif

static UString SanitizeField(UString s)
{
  s.Replace(L'\r', L' ');
  s.Replace(L'\n', L' ');
  s.Replace(L'\t', L' ');
  return s;
}

static bool LoadUnlocked(CObjectVector<CVaultEntry> &out)
{
  out.Clear();
#ifndef _WIN32
  return true;
#else
  const FString path = GetVaultPath(false);
  NWindows::NFile::NIO::CInFile f;
  if (!f.Open(path))
    return true;
  UInt64 sz = 0;
  if (!f.GetLength(sz) || sz == 0 || sz > (16ULL << 20))
    return true;
  CByteBuffer enc((size_t)sz);
  size_t processed = 0;
  if (!f.ReadFull((void *)enc, (size_t)sz, processed) || processed != (size_t)sz)
    return false;

  CByteBuffer plain;
  if (!DpapiUnprotect((const Byte *)enc, enc.Size(), plain))
    return false;

  AString utf8;
  utf8.SetFrom_CalcLen((const char *)(const Byte *)plain, (unsigned)plain.Size());
  UString text;
  ConvertUTF8ToUnicode(utf8, text);

  unsigned start = 0;
  const unsigned len = text.Len();
  while (start < len)
  {
    int nl = text.Find(L'\n', start);
    unsigned end = (nl >= 0) ? (unsigned)nl : len;
    UString line = text.Mid(start, end - start);
    if (!line.IsEmpty() && line.Back() == L'\r')
      line.DeleteBack();
    if (!line.IsEmpty())
    {
      const int tab = line.Find(L'\t');
      CVaultEntry &e = out.AddNew();
      if (tab >= 0)
      {
        e.Password = line.Left((unsigned)tab);
        e.Note = line.Ptr((unsigned)(tab + 1));
      }
      else
      {
        e.Password = line;
      }
    }
    start = end + 1;
  }
  return true;
#endif
}

static bool SaveUnlocked(const CObjectVector<CVaultEntry> &entries)
{
#ifndef _WIN32
  UNUSED_VAR(entries);
  return false;
#else
  UString text;
  for (unsigned i = 0; i < entries.Size(); i++)
  {
    const UString pw = SanitizeField(entries[i].Password);
    if (pw.IsEmpty())
      continue;
    text += pw;
    const UString note = SanitizeField(entries[i].Note);
    if (!note.IsEmpty())
    {
      text += L'\t';
      text += note;
    }
    text += L'\n';
  }

  AString utf8;
  ConvertUnicodeToUTF8(text, utf8);

  CByteBuffer enc;
  if (utf8.Len() > 0)
  {
    if (!DpapiProtect((const Byte *)(const char *)utf8, utf8.Len(), enc))
      return false;
  }

  const FString path = GetVaultPath(true);
  NWindows::NFile::NIO::COutFile f;
  if (!f.Create_ALWAYS(path))
    return false;
  if (enc.Size() > 0)
  {
    if (!f.WriteFull((const Byte *)enc, enc.Size()))
      return false;
  }
  return true;
#endif
}

} // namespace

bool Vault_List(CObjectVector<CVaultEntry> &out)
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_VaultCs);
  return LoadUnlocked(out);
}

bool Vault_Add(const UString &password, const UString &note)
{
  const UString cleanPw = SanitizeField(password);
  if (cleanPw.IsEmpty())
    return false;
  const UString cleanNote = SanitizeField(note);

  NWindows::NSynchronization::CCriticalSectionLock lock(g_VaultCs);
  CObjectVector<CVaultEntry> entries;
  LoadUnlocked(entries);
  for (unsigned i = 0; i < entries.Size(); i++)
  {
    if (entries[i].Password == cleanPw)
    {
      if (!cleanNote.IsEmpty())
        entries[i].Note = cleanNote;
      return SaveUnlocked(entries);
    }
  }
  // Insert newest at top for quick access
  CVaultEntry e;
  e.Password = cleanPw;
  e.Note = cleanNote;
  entries.Insert(0, e);
  return SaveUnlocked(entries);
}

bool Vault_Remove(const UString &password)
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_VaultCs);
  CObjectVector<CVaultEntry> entries;
  LoadUnlocked(entries);
  bool changed = false;
  for (unsigned i = entries.Size(); i > 0; i--)
  {
    if (entries[i - 1].Password == password)
    {
      entries.Delete(i - 1);
      changed = true;
    }
  }
  return changed ? SaveUnlocked(entries) : true;
}

unsigned Vault_ImportText(const UString &rawText)
{
  NWindows::NSynchronization::CCriticalSectionLock lock(g_VaultCs);
  CObjectVector<CVaultEntry> entries;
  LoadUnlocked(entries);

  unsigned added = 0;
  unsigned start = 0;
  const unsigned len = rawText.Len();
  while (start < len)
  {
    int nl = rawText.Find(L'\n', start);
    unsigned end = (nl >= 0) ? (unsigned)nl : len;
    UString line = rawText.Mid(start, end - start);
    line.Trim();
    if (!line.IsEmpty())
    {
      const int tab = line.Find(L'\t');
      UString pw = (tab >= 0) ? line.Left((unsigned)tab) : line;
      UString note = (tab >= 0) ? line.Ptr((unsigned)(tab + 1)) : UString();
      pw = SanitizeField(pw);
      note = SanitizeField(note);
      if (!pw.IsEmpty())
      {
        bool exists = false;
        for (unsigned i = 0; i < entries.Size(); i++)
        {
          if (entries[i].Password == pw)
          {
            exists = true;
            break;
          }
        }
        if (!exists)
        {
          CVaultEntry &e = entries.AddNew();
          e.Password = pw;
          e.Note = note;
          added++;
        }
      }
    }
    start = end + 1;
  }
  if (added > 0)
    SaveUnlocked(entries);
  return added;
}

void Vault_ExportText(UString &outText)
{
  outText.Empty();
  NWindows::NSynchronization::CCriticalSectionLock lock(g_VaultCs);
  CObjectVector<CVaultEntry> entries;
  LoadUnlocked(entries);
  for (unsigned i = 0; i < entries.Size(); i++)
  {
    outText += entries[i].Password;
    if (!entries[i].Note.IsEmpty())
    {
      outText += L'\t';
      outText += entries[i].Note;
    }
    outText += L"\r\n";
  }
}

} // namespace NPwFree
