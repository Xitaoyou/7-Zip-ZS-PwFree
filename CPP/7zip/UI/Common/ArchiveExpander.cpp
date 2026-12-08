// ArchiveExpander.cpp - Evihcra-inspired standard ZIP/DEFLATE archive expansion (ASCII-safe)

#include "StdAfx.h"

#include "../../../../C/7zCrc.h"
#include "../../../Common/MyBuffer.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileFind.h"
#include "../../../Windows/FileIO.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/Thread.h"

#ifdef Z7_EXPANDER_HEADLESS
struct CProgressSync
{
  void Set_NumFilesTotal(UInt64) {}
  void Set_NumBytesTotal(UInt64) {}
  void Set_Status(const UString &) {}
  void Set_FilePath(const wchar_t *, bool = false) {}
  void Set_NumFilesCur(UInt64) {}
  HRESULT Set_NumBytesCur(UInt64) { return S_OK; }
  void Set_Pos(UInt64) {}
  HRESULT CheckStop() { return S_OK; }
};
class CProgressDialog
{
public:
  CProgressSync Sync;
  int IconID;
  void ProcessWasFinished() {}
  void Create(const UString &, NWindows::CThread &, HWND) {}
};
#else
#include "../FileManager/ProgressDialog2.h"
#endif
#include "ArchiveExpander.h"
#include "UiLang.h"

using namespace NWindows;
using namespace NFile;

namespace NArchiveExpander {

namespace {

struct CInputEntry
{
  FString FullPath;
  AString ZipNameUtf8;
  UInt64 Size;
  bool IsDir;
  UInt16 DosTime;
  UInt16 DosDate;
};

struct CWrittenEntry
{
  AString ZipNameUtf8;
  UInt32 Crc32;
  UInt64 CompSize;
  UInt64 UncompSize;
  UInt64 LocalHeaderOffset;
  UInt16 DosTime;
  UInt16 DosDate;
  bool IsDir;
};

static AString ToUtf8(const UString &s)
{
  AString out;
  const int need = ::WideCharToMultiByte(CP_UTF8, 0, s, (int)s.Len(), NULL, 0, NULL, NULL);
  if (need > 0)
  {
    char *buf = out.GetBuf((unsigned)need);
    ::WideCharToMultiByte(CP_UTF8, 0, s, (int)s.Len(), buf, need, NULL, NULL);
    out.ReleaseBuf_SetEnd((unsigned)need);
  }
  return out;
}

static void FileTimeToDos(const FILETIME &ft, UInt16 &dosTime, UInt16 &dosDate)
{
  FILETIME localFt;
  if (!::FileTimeToLocalFileTime(&ft, &localFt) || !::FileTimeToDosDateTime(&localFt, &dosDate, &dosTime))
  {
    dosDate = 0x5821;
    dosTime = 0;
  }
}

static void CollectDirRecursive(const FString &dirPath, const UString &relPrefix,
    CObjectVector<CInputEntry> &entries, UInt64 &totalBytes)
{
  NFind::CEnumerator enumerator;
  FString prefix = dirPath;
  NName::NormalizeDirPathPrefix(prefix);
  enumerator.SetDirPrefix(prefix);
  NFind::CFileInfo fi;
  while (enumerator.Next(fi))
  {
    if (fi.IsDots())
      continue;
    UString rel = relPrefix;
    if (!rel.IsEmpty() && rel.Back() != L'/')
      rel += L'/';
    rel += fs2us(fi.Name);

    if (fi.IsDir())
    {
      CInputEntry &e = entries.AddNew();
      e.FullPath = prefix + fi.Name;
      e.ZipNameUtf8 = ToUtf8(rel + L"/");
      e.Size = 0;
      e.IsDir = true;
      FileTimeToDos(fi.MTime, e.DosTime, e.DosDate);
      CollectDirRecursive(e.FullPath, rel, entries, totalBytes);
    }
    else
    {
      CInputEntry &e = entries.AddNew();
      e.FullPath = prefix + fi.Name;
      e.ZipNameUtf8 = ToUtf8(rel);
      e.Size = fi.Size;
      e.IsDir = false;
      FileTimeToDos(fi.MTime, e.DosTime, e.DosDate);
      totalBytes += fi.Size;
    }
  }
}

static void CollectCensorEntries(const NWildcard::CCensor &censor,
    CObjectVector<CInputEntry> &entries, UInt64 &totalBytes)
{
  totalBytes = 0;
  FOR_VECTOR (p, censor.Pairs)
  {
    const NWildcard::CPair &pair = censor.Pairs[p];
    FOR_VECTOR (i, pair.Head.IncludeItems)
    {
      const NWildcard::CItem &item = pair.Head.IncludeItems[i];
      if (item.PathParts.IsEmpty())
        continue;
      UString rel;
      FOR_VECTOR (k, item.PathParts)
      {
        if (k > 0) rel += L'/';
        rel += item.PathParts[k];
      }
      FString full = pair.Prefix + us2fs(rel);
      NFind::CFileInfo fi;
      if (!fi.Find(full))
        continue;
      if (fi.IsDir())
      {
        CInputEntry &e = entries.AddNew();
        e.FullPath = full;
        e.ZipNameUtf8 = ToUtf8(rel + L"/");
        e.Size = 0;
        e.IsDir = true;
        FileTimeToDos(fi.MTime, e.DosTime, e.DosDate);
        CollectDirRecursive(full, rel, entries, totalBytes);
      }
      else
      {
        CInputEntry &e = entries.AddNew();
        e.FullPath = full;
        e.ZipNameUtf8 = ToUtf8(rel);
        e.Size = fi.Size;
        e.IsDir = false;
        FileTimeToDos(fi.MTime, e.DosTime, e.DosDate);
        totalBytes += fi.Size;
      }
    }
  }
}

// Bit-level LSB-first writer for RFC 1951 DEFLATE streams
class CDeflateBitWriter
{
  NIO::COutFile &_out;
  CByteBuffer _buf;
  size_t _bufPos;
  UInt32 _bitBuf;
  unsigned _bitCount;
  UInt64 _bytesWritten;

  bool FlushBuf()
  {
    if (_bufPos == 0)
      return true;
    if (!_out.WriteFull(_buf, _bufPos))
      return false;
    _bytesWritten += _bufPos;
    _bufPos = 0;
    return true;
  }

public:
  explicit CDeflateBitWriter(NIO::COutFile &out):
    _out(out), _buf(65536), _bufPos(0), _bitBuf(0), _bitCount(0), _bytesWritten(0) {}

  UInt64 BytesWritten() const { return _bytesWritten + _bufPos; }

  bool WriteByte(Byte b)
  {
    if (_bufPos >= _buf.Size() && !FlushBuf())
      return false;
    _buf[_bufPos++] = b;
    return true;
  }

  bool WriteBits(UInt32 val, unsigned nbits)
  {
    _bitBuf |= (val << _bitCount);
    _bitCount += nbits;
    while (_bitCount >= 8)
    {
      if (!WriteByte((Byte)(_bitBuf & 0xFF)))
        return false;
      _bitBuf >>= 8;
      _bitCount -= 8;
    }
    return true;
  }

  bool FlushBits()
  {
    if (_bitCount > 0)
    {
      if (!WriteByte((Byte)(_bitBuf & 0xFF)))
        return false;
      _bitBuf = 0;
      _bitCount = 0;
    }
    return FlushBuf();
  }
};

static UInt32 ReverseBits(UInt32 v, unsigned len)
{
  UInt32 r = 0;
  for (unsigned i = 0; i < len; i++)
  {
    r = (r << 1) | (v & 1u);
    v >>= 1;
  }
  return r;
}

// Precomputed Kraft-complete RFC 1951 Dynamic Huffman tables:
//   CL (19):      13 codes @ len 4,  6 codes @ len 5  (13/16 + 6/32 = 1.0)
//   LitLen (286): 226 codes @ len 8, 60 codes @ len 9 (226/256 + 60/512 = 1.0)
//   Dist (30):    2 codes @ len 4,   28 codes @ len 5 (2/16 + 28/32 = 1.0)
struct CExpanderTables
{
  Byte ClLen[19];
  UInt32 ClCode[19]; // bit-reversed for LSB-first WriteBits

  Byte LitLen[286];
  UInt32 LitCode[286];

  Byte DistLen[30];
  UInt32 DistCode[30];

  CExpanderTables()
  {
    for (unsigned i = 0; i < 19; i++)
      ClLen[i] = (i < 13) ? 4 : 5;
    BuildCodes(ClLen, 19, ClCode);

    for (unsigned i = 0; i < 286; i++)
      LitLen[i] = (i < 226) ? 8 : 9;
    BuildCodes(LitLen, 286, LitCode);

    for (unsigned i = 0; i < 30; i++)
      DistLen[i] = (i < 2) ? 4 : 5;
    BuildCodes(DistLen, 30, DistCode);
  }

  static void BuildCodes(const Byte *lens, unsigned count, UInt32 *outRev)
  {
    unsigned blCount[16] = { 0 };
    for (unsigned i = 0; i < count; i++)
      blCount[lens[i]]++;
    UInt32 nextCode[16] = { 0 };
    UInt32 code = 0;
    for (unsigned bits = 1; bits <= 15; bits++)
    {
      code = (code + blCount[bits - 1]) << 1;
      nextCode[bits] = code;
    }
    for (unsigned i = 0; i < count; i++)
    {
      const unsigned len = lens[i];
      outRev[i] = ReverseBits(nextCode[len]++, len);
    }
  }
};

static const CExpanderTables &GetTables()
{
  static CExpanderTables t;
  return t;
}

static const unsigned kClOrder[19] = {
  16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
};

static bool WriteDynamicBlockHeader(CDeflateBitWriter &bw, bool isFinal)
{
  const CExpanderTables &t = GetTables();
  if (!bw.WriteBits(isFinal ? 1u : 0u, 1)) return false;
  if (!bw.WriteBits(2u, 2)) return false;       // BTYPE = 10 (Dynamic Huffman)
  if (!bw.WriteBits(29u, 5)) return false;      // HLIT = 286 - 257 = 29
  if (!bw.WriteBits(29u, 5)) return false;      // HDIST = 30 - 1 = 29
  if (!bw.WriteBits(15u, 4)) return false;      // HCLEN = 19 - 4 = 15

  for (unsigned i = 0; i < 19; i++)
  {
    if (!bw.WriteBits(t.ClLen[kClOrder[i]], 3))
      return false;
  }
  for (unsigned i = 0; i < 286; i++)
  {
    const unsigned sym = t.LitLen[i];
    if (!bw.WriteBits(t.ClCode[sym], t.ClLen[sym]))
      return false;
  }
  for (unsigned i = 0; i < 30; i++)
  {
    const unsigned sym = t.DistLen[i];
    if (!bw.WriteBits(t.ClCode[sym], t.ClLen[sym]))
      return false;
  }
  return true;
}

static void WriteLe16(Byte *p, UInt16 v) { p[0] = (Byte)v; p[1] = (Byte)(v >> 8); }
static void WriteLe32(Byte *p, UInt32 v)
{
  p[0] = (Byte)v; p[1] = (Byte)(v >> 8); p[2] = (Byte)(v >> 16); p[3] = (Byte)(v >> 24);
}
static void WriteLe64(Byte *p, UInt64 v)
{
  WriteLe32(p, (UInt32)v);
  WriteLe32(p + 4, (UInt32)(v >> 32));
}

static bool WriteAll(NIO::COutFile &out, const void *data, size_t size)
{
  return out.WriteFull(data, size);
}

class CExpandThread : public CProgressDialog
{
public:
  const NWildcard::CCensor *Censor;
  UString OutZipPath;
  UInt32 TargetPercent;
  IExpandProgressCallback *Cb;
  bool Headless;
  HRESULT Result;

  CExpandThread(): Censor(NULL), TargetPercent(300), Cb(NULL), Headless(false), Result(S_OK) {}

  HRESULT StartAndWait(HWND hwndParent)
  {
#ifdef Z7_EXPANDER_HEADLESS
    (void)hwndParent;
    Result = Run();
    return Result;
#else
    if (Headless)
    {
      (void)hwndParent;
      Result = Run();
      return Result;
    }
    NWindows::CThread thread;
    const WRes wres = thread.Create(ThreadProc, this);
    if (wres != 0)
      return HRESULT_FROM_WIN32(wres);
    const UString title = NUiLang::Tr(L"Expanding Archive", L"\x6B63\x5728\x751F\x6210\x81A8\x80C0\x538B\x7F29\x5305");
    Create(title, thread, hwndParent);
    return Result;
#endif
  }

private:
  static THREAD_FUNC_DECL ThreadProc(void *p)
  {
    CExpandThread *self = (CExpandThread *)p;
    self->Result = self->Run();
    self->ProcessWasFinished();
    return 0;
  }

  HRESULT Run()
  {
    CObjectVector<CInputEntry> entries;
    UInt64 totalBytes = 0;
    CollectCensorEntries(*Censor, entries, totalBytes);

    Sync.Set_NumFilesTotal(entries.Size());
    Sync.Set_NumBytesTotal(totalBytes);
    Sync.Set_Status(NUiLang::Tr(L"Expanding", L"\x6B63\x5728\x81A8\x80C0\x538B\x7F29"));

    // ~209 bytes overhead per Dynamic Huffman block
    unsigned blockPayloadSize = 1;
    if (TargetPercent < 20000)
    {
      const double overheadRatio = ((double)TargetPercent / 100.0) - 1.06;
      if (overheadRatio > 0.01)
      {
        const double k = 209.0 / overheadRatio;
        blockPayloadSize = (k < 1.0) ? 1u : (k > 32768.0 ? 32768u : (unsigned)(k + 0.5));
      }
    }

    FString outFs = us2fs(OutZipPath);
    FString tempFs = outFs + FTEXT(".tmp");
    NIO::COutFile out;
    if (!out.Create_ALWAYS(tempFs))
      return HRESULT_FROM_WIN32(::GetLastError());

    CObjectVector<CWrittenEntry> written;
    UInt64 curOffset = 0;
    UInt64 processedBytes = 0;
    const CExpanderTables &t = GetTables();

    CByteBuffer ioBuf(65536);

    FOR_VECTOR (idx, entries)
    {
      RINOK(Sync.CheckStop());
      const CInputEntry &inEntry = entries[idx];
      Sync.Set_FilePath(fs2us(inEntry.FullPath), inEntry.IsDir);
      Sync.Set_NumFilesCur(idx + 1);

      CWrittenEntry &we = written.AddNew();
      we.ZipNameUtf8 = inEntry.ZipNameUtf8;
      we.DosTime = inEntry.DosTime;
      we.DosDate = inEntry.DosDate;
      we.IsDir = inEntry.IsDir;
      we.LocalHeaderOffset = curOffset;
      we.Crc32 = CRC_INIT_VAL;
      we.CompSize = 0;
      we.UncompSize = inEntry.Size;

      const UInt16 nameLen = (UInt16)we.ZipNameUtf8.Len();
      const UInt16 flags = 0x0800 | (inEntry.IsDir ? 0 : 0x0008); // UTF-8 | Data Descriptor

      Byte lfh[30];
      memset(lfh, 0, sizeof(lfh));
      WriteLe32(lfh + 0, 0x04034B50u);
      WriteLe16(lfh + 4, 20);
      WriteLe16(lfh + 6, flags);
      WriteLe16(lfh + 8, inEntry.IsDir ? 0 : 8); // Store for dir, Deflate for file
      WriteLe16(lfh + 10, we.DosTime);
      WriteLe16(lfh + 12, we.DosDate);
      WriteLe16(lfh + 26, nameLen);

      if (!WriteAll(out, lfh, 30) || !WriteAll(out, (const char *)we.ZipNameUtf8, nameLen))
      {
        out.Close();
        NDir::DeleteFileAlways(tempFs);
        return HRESULT_FROM_WIN32(::GetLastError());
      }
      curOffset += 30 + nameLen;

      if (!inEntry.IsDir)
      {
        NIO::CInFile inFile;
        if (!inFile.Open(inEntry.FullPath))
        {
          out.Close();
          NDir::DeleteFileAlways(tempFs);
          return HRESULT_FROM_WIN32(::GetLastError());
        }

        CDeflateBitWriter bw(out);
        UInt64 rem = inEntry.Size;
        if (rem == 0)
        {
          // Empty file: single final fixed block with EOB
          bw.WriteBits(1u, 1);
          bw.WriteBits(1u, 2);
          bw.WriteBits(0u, 7);
        }
        else
        {
          while (rem > 0)
          {
            RINOK(Sync.CheckStop());
            const UInt32 chunk = (rem > ioBuf.Size()) ? (UInt32)ioBuf.Size() : (UInt32)rem;
            UInt32 readGot = 0;
            if (!inFile.Read(ioBuf, chunk, readGot) || readGot == 0)
              break;
            we.Crc32 = CrcUpdate(we.Crc32, ioBuf, readGot);

            size_t pos = 0;
            while (pos < readGot)
            {
              const size_t take = ((readGot - pos) > blockPayloadSize) ? blockPayloadSize : (readGot - pos);
              const bool isLastChunk = (rem - readGot == 0) && (pos + take == readGot);
              if (!WriteDynamicBlockHeader(bw, isLastChunk))
              {
                out.Close();
                NDir::DeleteFileAlways(tempFs);
                return E_FAIL;
              }
              for (size_t b = 0; b < take; b++)
              {
                const Byte val = ioBuf[pos + b];
                bw.WriteBits(t.LitCode[val], t.LitLen[val]);
              }
              bw.WriteBits(t.LitCode[256], t.LitLen[256]); // EOB
              pos += take;
            }
            rem -= readGot;
            processedBytes += readGot;
            if (Cb)
            {
              if (Cb->ShouldCancelExpand())
              {
                out.Close();
                NDir::DeleteFileAlways(tempFs);
                return E_ABORT;
              }
              Cb->OnExpandProgress(processedBytes, totalBytes, fs2us(inEntry.FullPath));
            }
            else
            {
              RINOK(Sync.Set_NumBytesCur(processedBytes));
            }
          }
        }
        if (!bw.FlushBits())
        {
          out.Close();
          NDir::DeleteFileAlways(tempFs);
          return HRESULT_FROM_WIN32(::GetLastError());
        }
        we.Crc32 = CRC_GET_DIGEST(we.Crc32);
        we.CompSize = bw.BytesWritten();
        curOffset += we.CompSize;

        // Write Data Descriptor (ZIP64 if sizes >= 4GB)
        const bool needZip64Dd = (we.CompSize >= 0xFFFFFFFFULL || we.UncompSize >= 0xFFFFFFFFULL);
        if (needZip64Dd)
        {
          Byte dd[24];
          WriteLe32(dd + 0, 0x08074B50u);
          WriteLe32(dd + 4, we.Crc32);
          WriteLe64(dd + 8, we.CompSize);
          WriteLe64(dd + 16, we.UncompSize);
          if (!WriteAll(out, dd, 24)) { out.Close(); NDir::DeleteFileAlways(tempFs); return E_FAIL; }
          curOffset += 24;
        }
        else
        {
          Byte dd[16];
          WriteLe32(dd + 0, 0x08074B50u);
          WriteLe32(dd + 4, we.Crc32);
          WriteLe32(dd + 8, (UInt32)we.CompSize);
          WriteLe32(dd + 12, (UInt32)we.UncompSize);
          if (!WriteAll(out, dd, 16)) { out.Close(); NDir::DeleteFileAlways(tempFs); return E_FAIL; }
          curOffset += 16;
        }
      }
      else
      {
        we.Crc32 = 0;
      }
    }

    // Central Directory
    const UInt64 cdOffset = curOffset;
    UInt64 cdSize = 0;

    FOR_VECTOR (i, written)
    {
      const CWrittenEntry &we = written[i];
      const bool z64Comp = (we.CompSize >= 0xFFFFFFFFULL);
      const bool z64Uncomp = (we.UncompSize >= 0xFFFFFFFFULL);
      const bool z64Off = (we.LocalHeaderOffset >= 0xFFFFFFFFULL);
      const bool needZ64Extra = z64Comp || z64Uncomp || z64Off;

      Byte z64Extra[28];
      UInt16 extraLen = 0;
      if (needZ64Extra)
      {
        UInt16 payloadLen = 0;
        if (z64Uncomp) { WriteLe64(z64Extra + 4 + payloadLen, we.UncompSize); payloadLen += 8; }
        if (z64Comp)   { WriteLe64(z64Extra + 4 + payloadLen, we.CompSize);   payloadLen += 8; }
        if (z64Off)    { WriteLe64(z64Extra + 4 + payloadLen, we.LocalHeaderOffset); payloadLen += 8; }
        WriteLe16(z64Extra + 0, 0x0001);
        WriteLe16(z64Extra + 2, payloadLen);
        extraLen = (UInt16)(4 + payloadLen);
      }

      const UInt16 nameLen = (UInt16)we.ZipNameUtf8.Len();
      const UInt16 flags = 0x0800 | (we.IsDir ? 0 : 0x0008);
      Byte cdh[46];
      memset(cdh, 0, sizeof(cdh));
      WriteLe32(cdh + 0, 0x02014B50u);
      WriteLe16(cdh + 4, (UInt16)((3u << 8) | (needZ64Extra ? 45u : 20u)));
      WriteLe16(cdh + 6, (UInt16)(needZ64Extra ? 45u : 20u));
      WriteLe16(cdh + 8, flags);
      WriteLe16(cdh + 10, we.IsDir ? 0 : 8);
      WriteLe16(cdh + 12, we.DosTime);
      WriteLe16(cdh + 14, we.DosDate);
      WriteLe32(cdh + 16, we.Crc32);
      WriteLe32(cdh + 20, z64Comp ? 0xFFFFFFFFu : (UInt32)we.CompSize);
      WriteLe32(cdh + 24, z64Uncomp ? 0xFFFFFFFFu : (UInt32)we.UncompSize);
      WriteLe16(cdh + 28, nameLen);
      WriteLe16(cdh + 30, extraLen);
      if (we.IsDir)
        WriteLe32(cdh + 38, 0x10u);
      WriteLe32(cdh + 42, z64Off ? 0xFFFFFFFFu : (UInt32)we.LocalHeaderOffset);

      if (!WriteAll(out, cdh, 46)
          || !WriteAll(out, (const char *)we.ZipNameUtf8, nameLen)
          || (extraLen > 0 && !WriteAll(out, z64Extra, extraLen)))
      {
        out.Close();
        NDir::DeleteFileAlways(tempFs);
        return E_FAIL;
      }
      cdSize += 46 + nameLen + extraLen;
    }

    const UInt64 numEntries = written.Size();
    const bool needZ64Eocd = (numEntries >= 0xFFFFu || cdSize >= 0xFFFFFFFFULL || cdOffset >= 0xFFFFFFFFULL);
    if (needZ64Eocd)
    {
      const UInt64 z64EocdOffset = cdOffset + cdSize;
      Byte z64Eocd[56];
      memset(z64Eocd, 0, sizeof(z64Eocd));
      WriteLe32(z64Eocd + 0, 0x06064B50u);
      WriteLe64(z64Eocd + 4, 44);
      WriteLe16(z64Eocd + 12, 45);
      WriteLe16(z64Eocd + 14, 45);
      WriteLe64(z64Eocd + 24, numEntries);
      WriteLe64(z64Eocd + 32, numEntries);
      WriteLe64(z64Eocd + 40, cdSize);
      WriteLe64(z64Eocd + 48, cdOffset);
      if (!WriteAll(out, z64Eocd, 56)) { out.Close(); NDir::DeleteFileAlways(tempFs); return E_FAIL; }

      Byte z64Loc[20];
      memset(z64Loc, 0, sizeof(z64Loc));
      WriteLe32(z64Loc + 0, 0x07064B50u);
      WriteLe64(z64Loc + 8, z64EocdOffset);
      WriteLe32(z64Loc + 16, 1);
      if (!WriteAll(out, z64Loc, 20)) { out.Close(); NDir::DeleteFileAlways(tempFs); return E_FAIL; }
    }

    Byte eocd[22];
    memset(eocd, 0, sizeof(eocd));
    WriteLe32(eocd + 0, 0x06054B50u);
    WriteLe16(eocd + 8, (numEntries >= 0xFFFFu) ? 0xFFFFu : (UInt16)numEntries);
    WriteLe16(eocd + 10, (numEntries >= 0xFFFFu) ? 0xFFFFu : (UInt16)numEntries);
    WriteLe32(eocd + 12, (cdSize >= 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (UInt32)cdSize);
    WriteLe32(eocd + 16, (cdOffset >= 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (UInt32)cdOffset);
    if (!WriteAll(out, eocd, 22)) { out.Close(); NDir::DeleteFileAlways(tempFs); return E_FAIL; }

    out.Close();
    NDir::DeleteFileAlways(outFs);
    if (!NDir::MyMoveFile(tempFs, outFs))
    {
      NDir::DeleteFileAlways(tempFs);
      return HRESULT_FROM_WIN32(::GetLastError());
    }
    return S_OK;
  }
};

} // namespace

HRESULT ExpandToZipWithProgress(
    const NWildcard::CCensor &censor,
    const UString &outZipPath,
    UInt32 targetPercent,
    HWND hwndParent)
{
  CExpandThread worker;
  worker.Censor = &censor;
  worker.OutZipPath = outZipPath;
  worker.TargetPercent = targetPercent;
  worker.IconID = 1;
  return worker.StartAndWait(hwndParent);
}

HRESULT ExpandToZipDirect(
    const NWildcard::CCensor &censor,
    const UString &outZipPath,
    UInt32 targetPercent,
    IExpandProgressCallback *cb)
{
  CExpandThread worker;
  worker.Censor = &censor;
  worker.OutZipPath = outZipPath;
  worker.TargetPercent = targetPercent;
  worker.Cb = cb;
  worker.Headless = true;
  return worker.StartAndWait(NULL);
}

} // namespace NArchiveExpander
