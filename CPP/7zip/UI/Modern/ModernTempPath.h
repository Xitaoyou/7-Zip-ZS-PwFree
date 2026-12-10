// ModernTempPath.h

#ifndef ZIP7_INC_MODERN_TEMP_PATH_H
#define ZIP7_INC_MODERN_TEMP_PATH_H

#include <memory>
#include <vector>

#include "../../../Common/StringConvert.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/Handle.h"

namespace NModernApp {

inline bool SplitTemporaryRelativePath(UString path, UStringVector &parts)
{
  parts.Clear();
  path.Replace(L'/', L'\\');
  unsigned start = 0;
  for (unsigned end = 0; end <= path.Len(); ++end)
  {
    if (end < path.Len() && path[end] != L'\\')
    {
      const wchar_t c = path[end];
      if (c < 32 || wcschr(L":*?\"<>|", c))
        return false;
      continue;
    }
    if (end == start || path[end - 1] == L'.' || path[end - 1] == L' ')
      return false;
    parts.Add(path.Mid(start, end - start));
    start = end + 1;
  }
  return !parts.IsEmpty();
}

inline bool CreateTemporaryDirectory(NWindows::NFile::NDir::CTempDir &dir,
    CFSTR prefix, UString &path)
{
  if (!dir.Create(prefix))
    return false;
  path = fs2us(dir.GetPath());
  const DWORD attrs = ::GetFileAttributesW(path);
  if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
    return false;
  NWindows::NFile::NName::NormalizeDirPathPrefix(path);
  return true;
}

// Keep each component open without FILE_SHARE_DELETE until the consumer opens
// the checked file. Open reparse points themselves so they can be rejected.
class CValidatedTemporaryFile
{
  std::vector<std::unique_ptr<NWindows::CHandle> > _handles;

  bool OpenComponent(const UString &path, bool isDir)
  {
    const HANDLE handle = ::CreateFileW(path, FILE_READ_ATTRIBUTES,
        isDir ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ,
        NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE)
      return false;
    std::unique_ptr<NWindows::CHandle> owned(new NWindows::CHandle);
    owned->Attach(handle);
    BY_HANDLE_FILE_INFORMATION info;
    if (!::GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != isDir ||
        (!isDir && info.nNumberOfLinks != 1))
      return false;
    _handles.push_back(std::move(owned));
    return true;
  }

  static bool GetFinalPath(HANDLE handle, UString &path)
  {
    const DWORD size = ::GetFinalPathNameByHandleW(handle, NULL, 0, FILE_NAME_NORMALIZED);
    if (!size)
      return false;
    const DWORD len = ::GetFinalPathNameByHandleW(handle, path.GetBuf(size), size, FILE_NAME_NORMALIZED);
    if (!len || len >= size)
      return false;
    path.ReleaseBuf_SetEnd(len);
    return true;
  }

public:
  UString Path;

  bool Open(const UString &root, const UString &relative)
  {
    UStringVector parts;
    if (!SplitTemporaryRelativePath(relative, parts))
      return false;

    Path = root;
    if (!Path.IsEmpty() && Path.Back() == L'\\')
      Path.DeleteBack();
    if (!OpenComponent(Path, true))
      return false;
    for (unsigned i = 0; i < parts.Size(); ++i)
    {
      Path += L'\\';
      Path += parts[i];
      if (!OpenComponent(Path, i + 1 < parts.Size()))
        return false;
    }

    UString rootFinal, fileFinal;
    if (!GetFinalPath(*_handles.front(), rootFinal) || !GetFinalPath(*_handles.back(), fileFinal))
      return false;
    rootFinal += L'\\';
    return fileFinal.Len() > rootFinal.Len() &&
        ::CompareStringOrdinal(fileFinal, rootFinal.Len(), rootFinal, rootFinal.Len(), TRUE) == CSTR_EQUAL;
  }
};

} // namespace NModernApp

#endif
