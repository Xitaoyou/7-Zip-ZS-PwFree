// ArchiveExpander.h - Evihcra-inspired standard ZIP/DEFLATE archive expansion (ASCII-safe)

#ifndef ZIP7_INC_ARCHIVE_EXPANDER_H
#define ZIP7_INC_ARCHIVE_EXPANDER_H

#include "../../../Common/MyWindows.h"
#include "../../../Common/MyString.h"
#include "../../../Common/Wildcard.h"

namespace NArchiveExpander {

// Level item data values stored in CompressDialog's m_Level ComboBox
static const LPARAM kLevelExpand2x   = 1002;
static const LPARAM kLevelExpand3x   = 1003;
static const LPARAM kLevelExpand5x   = 1005;
static const LPARAM kLevelExpand10x  = 1010;
static const LPARAM kLevelExpandMax  = 1999;

inline bool IsExpandLevel(UInt32 level)
{
  return level >= (UInt32)kLevelExpand2x && level <= (UInt32)kLevelExpandMax;
}

// Converts CompressDialog level value into target percentage (200, 300, 500, 1000, or 20000 for Max)
inline UInt32 LevelToTargetPercent(UInt32 level)
{
  switch (level)
  {
    case kLevelExpand2x:  return 200;
    case kLevelExpand3x:  return 300;
    case kLevelExpand5x:  return 500;
    case kLevelExpand10x: return 1000;
    case kLevelExpandMax: return 20000;
    default: return 0;
  }
}

// Expands all items in censor into a 100% standard ZIP/ZIP64 archive using
// RFC 1951 Kraft-complete Dynamic Huffman DEFLATE blocks.
// Shows the Bandizip-style CProgressDialog during expansion.
HRESULT ExpandToZipWithProgress(
    const NWildcard::CCensor &censor,
    const UString &outZipPath,
    UInt32 targetPercent,
    HWND hwndParent);

struct IExpandProgressCallback
{
  virtual void OnExpandProgress(UInt64 completedBytes, UInt64 totalBytes, const wchar_t *currentFile) = 0;
  virtual bool ShouldCancelExpand() = 0;
};

HRESULT ExpandToZipDirect(
    const NWildcard::CCensor &censor,
    const UString &outZipPath,
    UInt32 targetPercent,
    IExpandProgressCallback *cb);

} // namespace NArchiveExpander

#endif
