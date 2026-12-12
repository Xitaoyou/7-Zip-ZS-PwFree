// ModernHost.cpp - Win32 Borderless Mica + WebView2 Host (ASCII-safe)

#include "StdAfx.h"

#include <Dwmapi.h>
#include <ObjIdl.h>
#include <ShlObj.h>
#include <ShObjIdl.h>
#include <ShellAPI.h>
#include <Shlwapi.h>
#include <CommDlg.h>
#include <Gdiplus.h>
#include <atomic>
#include <mutex>

#include "../../../../ThirdParty/WebView2/include/WebView2.h"

#include "../../../Common/MyCom.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/UTFConvert.h"

#include "../Common/AutoUpdate.h"
#include "ModernHost.h"
#include "ModernJson.h"
#include "ModernService.h"
#include "ModernTempPath.h"
#include "ModernUiRes.h"
#include "../FileManager/resourceGui.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_MAINWINDOW
#define DWMSBT_MAINWINDOW 2
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef SM_CXPADDEDBORDER
#define SM_CXPADDEDBORDER 92
#endif

// Minimal Vista+ IFileOpenDialog COM interfaces (independent of _WIN32_WINNT in StdAfx.h)
namespace {

static const GUID kCLSID_FileOpenDialog =
  { 0xDC1C5A9C, 0xE88A, 0x4DDE, { 0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7 } };
static const GUID kIID_IFileOpenDialog =
  { 0xD57C7288, 0xD4AD, 0x4768, { 0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60 } };

static const DWORD kFOS_PICKFOLDERS      = 0x00000020;
static const DWORD kFOS_FORCEFILESYSTEM  = 0x00000040;
static const DWORD kFOS_ALLOWMULTISELECT = 0x00000200;
static const DWORD kFOS_NOCHANGEDIR      = 0x00000008;
static const DWORD kSIGDN_FILESYSPATH    = 0x80058000;

struct IMinShellItem : public IUnknown
{
  virtual HRESULT STDMETHODCALLTYPE BindToHandler(IBindCtx *, REFGUID, REFIID, void **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParent(IMinShellItem **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDisplayName(DWORD sigdnName, LPWSTR *ppszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAttributes(DWORD, DWORD *) = 0;
  virtual HRESULT STDMETHODCALLTYPE Compare(IMinShellItem *, DWORD, int *) = 0;
};

struct IMinShellItemArray : public IUnknown
{
  virtual HRESULT STDMETHODCALLTYPE BindToHandler(IBindCtx *, REFGUID, REFIID, void **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyStore(DWORD, REFIID, void **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyDescriptionList(const void *, REFIID, void **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAttributes(DWORD, DWORD, DWORD *) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCount(DWORD *pdwNumItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetItemAt(DWORD dwIndex, IMinShellItem **ppsi) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumItems(void **) = 0;
};

struct IMinFileOpenDialog : public IUnknown
{
  // IModalWindow
  virtual HRESULT STDMETHODCALLTYPE Show(HWND hwndOwner) = 0;
  // IFileDialog
  virtual HRESULT STDMETHODCALLTYPE SetFileTypes(UINT, const void *) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFileTypeIndex(UINT) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFileTypeIndex(UINT *) = 0;
  virtual HRESULT STDMETHODCALLTYPE Advise(void *, DWORD *) = 0;
  virtual HRESULT STDMETHODCALLTYPE Unadvise(DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOptions(DWORD fos) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOptions(DWORD *pfos) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultFolder(IMinShellItem *) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFolder(IMinShellItem *) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFolder(IMinShellItem **) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCurrentSelection(IMinShellItem **) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFileName(LPCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFileName(LPWSTR *) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetTitle(LPCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOkButtonLabel(LPCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFileNameLabel(LPCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResult(IMinShellItem **) = 0;
  virtual HRESULT STDMETHODCALLTYPE AddPlace(IMinShellItem *, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultExtension(LPCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close(HRESULT) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetClientGuid(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClearClientData() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFilter(void *) = 0;
  // IFileOpenDialog
  virtual HRESULT STDMETHODCALLTYPE GetResults(IMinShellItemArray **ppenum) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSelectedItems(IMinShellItemArray **ppsai) = 0;
};

} // namespace

namespace NModernApp {

namespace {

const wchar_t * const kWndClass = L"UnlockZip_Modern_Host_Wnd";
const wchar_t * const kAppOrigin = L"https://app.unlockzip.local/";
const wchar_t * const kIconOrigin = L"https://icon.unlockzip.local/";

bool IsAppUri(const wchar_t *uri)
{
  return uri && wcsncmp(uri, kAppOrigin, wcslen(kAppOrigin)) == 0;
}

void OpenExternalWebUri(const wchar_t *uri)
{
  if (uri && !IsAppUri(uri) &&
      (wcsncmp(uri, L"https://", 8) == 0 || wcsncmp(uri, L"http://", 7) == 0))
    ::ShellExecuteW(NULL, L"open", uri, NULL, NULL, SW_SHOWNORMAL);
}
const UINT WM_APP_POST_JSON = WM_APP + 101;
const UINT WM_APP_DO_DRAG_DROP = WM_APP + 102;
const UINT WM_APP_DO_VIRTUAL_DRAG = WM_APP + 103;
const ULONG_PTR kCopyDataOpenPath = 0x555A4950; // 'UZIP'

class CSimpleDropSource Z7_final : public IDropSource
{
  LONG _ref;
public:
  CSimpleDropSource(): _ref(1) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) Z7_override
  {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDropSource)
    {
      *ppv = static_cast<IDropSource *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() Z7_override { return (ULONG)::InterlockedIncrement(&_ref); }
  ULONG STDMETHODCALLTYPE Release() Z7_override
  {
    const LONG r = ::InterlockedDecrement(&_ref);
    if (r == 0) delete this;
    return (ULONG)r;
  }
  HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState) Z7_override
  {
    if (fEscapePressed) return DRAGDROP_S_CANCEL;
    if ((grfKeyState & MK_LBUTTON) == 0) return DRAGDROP_S_DROP;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) Z7_override
  {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }
};

class CDropFilesDataObject Z7_final : public IDataObject
{
  LONG _ref;
  UStringVector _paths;

  HGLOBAL BuildHDrop() const
  {
    size_t chars = 1; // double-NUL terminator
    for (unsigned i = 0; i < _paths.Size(); i++)
      chars += _paths[i].Len() + 1;
    const size_t totalBytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
    HGLOBAL hMem = ::GlobalAlloc(GHND | GMEM_SHARE, totalBytes);
    if (!hMem) return NULL;
    void *ptr = ::GlobalLock(hMem);
    if (ptr)
    {
      DROPFILES *df = (DROPFILES *)ptr;
      df->pFiles = sizeof(DROPFILES);
      df->fWide = TRUE;
      wchar_t *dst = (wchar_t *)((Byte *)ptr + sizeof(DROPFILES));
      for (unsigned i = 0; i < _paths.Size(); i++)
      {
        const size_t n = _paths[i].Len() + 1;
        memcpy(dst, (const wchar_t *)_paths[i], n * sizeof(wchar_t));
        dst += n;
      }
      *dst = 0;
      ::GlobalUnlock(hMem);
    }
    return hMem;
  }
public:
  explicit CDropFilesDataObject(const UStringVector &paths): _ref(1), _paths(paths) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) Z7_override
  {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDataObject)
    {
      *ppv = static_cast<IDataObject *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() Z7_override { return (ULONG)::InterlockedIncrement(&_ref); }
  ULONG STDMETHODCALLTYPE Release() Z7_override
  {
    const LONG r = ::InterlockedDecrement(&_ref);
    if (r == 0) delete this;
    return (ULONG)r;
  }
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *fmt, STGMEDIUM *med) Z7_override
  {
    if (!fmt || !med) return E_INVALIDARG;
    if (fmt->cfFormat != CF_HDROP || (fmt->tymed & TYMED_HGLOBAL) == 0)
      return DV_E_FORMATETC;
    HGLOBAL h = BuildHDrop();
    if (!h) return E_OUTOFMEMORY;
    med->tymed = TYMED_HGLOBAL;
    med->hGlobal = h;
    med->pUnkForRelease = NULL;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) Z7_override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *fmt) Z7_override
  {
    if (!fmt) return E_INVALIDARG;
    return (fmt->cfFormat == CF_HDROP && (fmt->tymed & TYMED_HGLOBAL) != 0) ? S_OK : DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) Z7_override
  {
    if (out) out->ptd = NULL;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) Z7_override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC **ppenum) Z7_override
  {
    if (!ppenum) return E_POINTER;
    *ppenum = NULL;
    if (dwDirection != DATADIR_GET) return E_NOTIMPL;
    FORMATETC fe = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    return ::SHCreateStdEnumFmtEtc(1, &fe, ppenum);
  }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
};

class CVirtualDropDataObject Z7_final : public IDataObject
{
  LONG _ref;
  HWND _ownerHwnd;
  CObjectVector<NModernApp::CVirtualDragItem> _items;
  NModernApp::IVirtualDragProvider *_provider;
  CLIPFORMAT _cfFileDesc;
  CLIPFORMAT _cfFileCont;
  CLIPFORMAT _cfPrefEffect;
  bool _triedExtract;
  bool _extractOk;
  NWindows::NFile::NDir::CTempDir _temp;
  UString _tempDir;

  bool EnsureExtracted()
  {
    if (_triedExtract) return _extractOk;
    _triedExtract = true;
    if (!CreateTemporaryDirectory(_temp, FTEXT("UnlockZipDrag"), _tempDir))
      return false;
    if (_provider && _provider->ExtractToTemp(_tempDir, _ownerHwnd) == S_OK)
      _extractOk = true;
    return _extractOk;
  }

public:
  CVirtualDropDataObject(HWND ownerHwnd, const CObjectVector<NModernApp::CVirtualDragItem> &items,
      NModernApp::IVirtualDragProvider *provider)
    : _ref(1), _ownerHwnd(ownerHwnd), _items(items), _provider(provider),
      _triedExtract(false), _extractOk(false)
  {
    _cfFileDesc = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    _cfFileCont = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    _cfPrefEffect = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
  }
  bool ExtractionFailed() const { return _triedExtract && !_extractOk; }

  ~CVirtualDropDataObject()
  {
    delete _provider;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) Z7_override
  {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDataObject)
    {
      *ppv = static_cast<IDataObject *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() Z7_override { return (ULONG)::InterlockedIncrement(&_ref); }
  ULONG STDMETHODCALLTYPE Release() Z7_override
  {
    const LONG r = ::InterlockedDecrement(&_ref);
    if (r == 0) delete this;
    return (ULONG)r;
  }

  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *fmt, STGMEDIUM *med) Z7_override
  {
    if (!fmt || !med) return E_INVALIDARG;
    ZeroMemory(med, sizeof(*med));
    if (fmt->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;

    if (fmt->cfFormat == _cfFileDesc && (fmt->tymed & TYMED_HGLOBAL) != 0)
    {
      const unsigned n = _items.Size();
      if (n == 0) return E_UNEXPECTED;
      const size_t sz = sizeof(FILEGROUPDESCRIPTORW) + (size_t)(n - 1) * sizeof(FILEDESCRIPTORW);
      HGLOBAL hMem = ::GlobalAlloc(GHND | GMEM_SHARE, sz);
      if (!hMem) return E_OUTOFMEMORY;
      FILEGROUPDESCRIPTORW *fgd = (FILEGROUPDESCRIPTORW *)::GlobalLock(hMem);
      if (!fgd) { ::GlobalFree(hMem); return E_OUTOFMEMORY; }
      fgd->cItems = n;
      for (unsigned i = 0; i < n; i++)
      {
        FILEDESCRIPTORW &fd = fgd->fgd[i];
        fd.dwFlags = FD_ATTRIBUTES | FD_FILESIZE | FD_PROGRESSUI;
        fd.dwFileAttributes = _items[i].IsDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        fd.nFileSizeHigh = (DWORD)(_items[i].Size >> 32);
        fd.nFileSizeLow = (DWORD)(_items[i].Size & 0xFFFFFFFFu);
        wcsncpy_s(fd.cFileName, MAX_PATH, _items[i].RelPath, _TRUNCATE);
      }
      ::GlobalUnlock(hMem);
      med->tymed = TYMED_HGLOBAL;
      med->hGlobal = hMem;
      med->pUnkForRelease = NULL;
      return S_OK;
    }

    if (fmt->cfFormat == _cfFileCont && (fmt->tymed & TYMED_ISTREAM) != 0)
    {
      if (fmt->lindex < 0 || (unsigned)fmt->lindex >= _items.Size() || _items[(unsigned)fmt->lindex].IsDir)
        return DV_E_LINDEX;
      if (!EnsureExtracted())
        return E_FAIL;
      CValidatedTemporaryFile file;
      if (!file.Open(_tempDir, _items[(unsigned)fmt->lindex].RelPath))
        return E_ACCESSDENIED;
      IStream *stm = NULL;
      const HRESULT hr = ::SHCreateStreamOnFileEx(file.Path, STGM_READ | STGM_SHARE_DENY_WRITE,
          FILE_ATTRIBUTE_NORMAL, FALSE, NULL, &stm);
      if (FAILED(hr) || !stm) return E_FAIL;
      med->tymed = TYMED_ISTREAM;
      med->pstm = stm;
      // Keep the staging directory alive until the receiver releases the stream.
      AddRef();
      med->pUnkForRelease = static_cast<IDataObject *>(this);
      return S_OK;
    }

    if (fmt->cfFormat == _cfPrefEffect && (fmt->tymed & TYMED_HGLOBAL) != 0)
    {
      HGLOBAL hMem = ::GlobalAlloc(GHND | GMEM_SHARE, sizeof(DWORD));
      if (!hMem) return E_OUTOFMEMORY;
      DWORD *pdw = (DWORD *)::GlobalLock(hMem);
      if (pdw) { *pdw = DROPEFFECT_COPY; ::GlobalUnlock(hMem); }
      med->tymed = TYMED_HGLOBAL;
      med->hGlobal = hMem;
      med->pUnkForRelease = NULL;
      return S_OK;
    }

    return DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) Z7_override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *fmt) Z7_override
  {
    if (!fmt) return E_INVALIDARG;
    if (fmt->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    if (fmt->cfFormat == _cfFileDesc && (fmt->tymed & TYMED_HGLOBAL) != 0) return S_OK;
    if (fmt->cfFormat == _cfFileCont && (fmt->tymed & TYMED_ISTREAM) != 0) return S_OK;
    if (fmt->cfFormat == _cfPrefEffect && (fmt->tymed & TYMED_HGLOBAL) != 0) return S_OK;
    return DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) Z7_override
  {
    if (out) out->ptd = NULL;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) Z7_override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC **ppenum) Z7_override
  {
    if (!ppenum) return E_POINTER;
    *ppenum = NULL;
    if (dwDirection != DATADIR_GET) return E_NOTIMPL;
    FORMATETC fes[3] = {
      { _cfFileDesc, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL },
      { _cfFileCont, NULL, DVASPECT_CONTENT, -1, TYMED_ISTREAM },
      { _cfPrefEffect, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }
    };
    return ::SHCreateStdEnumFmtEtc(3, fes, ppenum);
  }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) Z7_override { return OLE_E_ADVISENOTSUPPORTED; }
};

struct CVirtualDragPayload
{
  CObjectVector<NModernApp::CVirtualDragItem> Items;
  UStringVector EntryPaths;
  NModernApp::IVirtualDragProvider *Provider;
};

struct CIconCacheItem
{
  UString Ext;
  CByteBuffer PngData;
};

static bool IsSystemDarkMode()
{
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      0, KEY_READ, &hKey) == ERROR_SUCCESS)
  {
    DWORD val = 1, sz = sizeof(val);
    const LONG rc = ::RegQueryValueExW(hKey, L"AppsUseLightTheme", NULL, NULL, (LPBYTE)&val, &sz);
    ::RegCloseKey(hKey);
    if (rc == ERROR_SUCCESS)
      return val == 0;
  }
  return false;
}

static UString ReadInitialThemeMode()
{
  HKEY hKey = NULL;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
      L"Software\\7-Zip-Zstandard\\UnlockZip",
      0, KEY_READ, &hKey) == ERROR_SUCCESS)
  {
    wchar_t buf[64];
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    const LONG rc = ::RegQueryValueExW(hKey, L"Theme", NULL, &type, (LPBYTE)buf, &sz);
    ::RegCloseKey(hKey);
    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
    {
      buf[63] = 0;
      return UString(buf);
    }
  }
  return UString(L"system");
}

static bool ResolveDarkMode(const UString &themeMode)
{
  if (themeMode == L"dark") return true;
  if (themeMode == L"light") return false;
  return IsSystemDarkMode();
}

static void ApplyMicaAndDarkMode(HWND hwnd, bool isDark)
{
  const BOOL darkVal = isDark ? TRUE : FALSE;
  ::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkVal, sizeof(darkVal));

  const MARGINS margins = { -1, -1, -1, -1 };
  ::DwmExtendFrameIntoClientArea(hwnd, &margins);

  const DWORD backdrop = DWMSBT_MAINWINDOW;
  ::DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
}

static bool FindPngEncoderClsid(CLSID &outClsid)
{
  UINT num = 0, size = 0;
  Gdiplus::GetImageEncodersSize(&num, &size);
  if (size == 0)
    return false;
  CByteBuffer buf(size);
  Gdiplus::ImageCodecInfo *info = (Gdiplus::ImageCodecInfo *)(void *)buf;
  if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok)
    return false;
  for (UINT i = 0; i < num; i++)
  {
    if (info[i].MimeType && wcscmp(info[i].MimeType, L"image/png") == 0)
    {
      outClsid = info[i].Clsid;
      return true;
    }
  }
  return false;
}

static bool IconToPngBytes(HICON hIcon, CByteBuffer &outPng)
{
  if (!hIcon)
    return false;
  CLSID pngClsid;
  if (!FindPngEncoderClsid(pngClsid))
    return false;

  ICONINFO ii;
  ZeroMemory(&ii, sizeof(ii));
  if (!::GetIconInfo(hIcon, &ii))
    return false;

  BITMAP bm;
  ZeroMemory(&bm, sizeof(bm));
  ::GetObjectW(ii.hbmColor ? ii.hbmColor : ii.hbmMask, sizeof(bm), &bm);
  const int w = (bm.bmWidth > 0) ? bm.bmWidth : 16;
  const int h = (bm.bmHeight > 0) ? (ii.hbmColor ? bm.bmHeight : bm.bmHeight / 2) : 16;

  BITMAPINFO bmi;
  ZeroMemory(&bmi, sizeof(bmi));
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h; // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void *bits = NULL;
  HDC hdcScreen = ::GetDC(NULL);
  HBITMAP hDib = ::CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
  bool ok = false;
  if (hDib && bits)
  {
    ZeroMemory(bits, (size_t)w * (size_t)h * 4);
    HDC hdcMem = ::CreateCompatibleDC(hdcScreen);
    HGDIOBJ old = ::SelectObject(hdcMem, hDib);
    ::DrawIconEx(hdcMem, 0, 0, hIcon, w, h, 0, NULL, DI_NORMAL);
    ::SelectObject(hdcMem, old);
    ::DeleteDC(hdcMem);

    Gdiplus::Bitmap gdipBmp(w, h, w * 4, PixelFormat32bppARGB, (BYTE *)bits);
    IStream *memStream = NULL;
    if (SUCCEEDED(::CreateStreamOnHGlobal(NULL, TRUE, &memStream)) && memStream)
    {
      if (gdipBmp.Save(memStream, &pngClsid, NULL) == Gdiplus::Ok)
      {
        STATSTG st;
        if (SUCCEEDED(memStream->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > 0 && st.cbSize.QuadPart < (1u << 20))
        {
          const size_t sz = (size_t)st.cbSize.QuadPart;
          outPng.Alloc(sz);
          LARGE_INTEGER liZero;
          liZero.QuadPart = 0;
          memStream->Seek(liZero, STREAM_SEEK_SET, NULL);
          ULONG readBytes = 0;
          if (SUCCEEDED(memStream->Read((void *)outPng, (ULONG)sz, &readBytes)) && readBytes == sz)
            ok = true;
        }
      }
      memStream->Release();
    }
  }
  if (hDib) ::DeleteObject(hDib);
  if (hdcScreen) ::ReleaseDC(NULL, hdcScreen);
  if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
  if (ii.hbmMask) ::DeleteObject(ii.hbmMask);
  return ok;
}

template<typename TInterface, typename TArg1, typename TArg2, typename TFunc>
class CWv2Callback2 Z7_final : public TInterface
{
  LONG _ref;
  TFunc _fn;
public:
  explicit CWv2Callback2(TFunc fn): _ref(1), _fn(fn) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) Z7_override
  {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == __uuidof(TInterface))
    {
      *ppv = static_cast<TInterface *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() Z7_override { return (ULONG)::InterlockedIncrement(&_ref); }
  ULONG STDMETHODCALLTYPE Release() Z7_override
  {
    const LONG r = ::InterlockedDecrement(&_ref);
    if (r == 0) delete this;
    return (ULONG)r;
  }
  HRESULT STDMETHODCALLTYPE Invoke(TArg1 a1, TArg2 a2) Z7_override
  {
    return _fn(a1, a2);
  }
};

template<typename TInterface, typename TArg1, typename TArg2, typename TFunc>
TInterface *MakeCallback2(TFunc fn)
{
  return new CWv2Callback2<TInterface, TArg1, TArg2, TFunc>(fn);
}

class CModernHostWindow Z7_final : public IModernEventSink
{
public:
  std::atomic<HWND> Hwnd;
  std::mutex PostedMessagesMutex;
  HINSTANCE HInst;
  UString InitialMode;
  UStringVector InitialPaths;
  UString ThemeMode;
  ICoreWebView2Controller *Controller;
  ICoreWebView2 *WebView;
  CRITICAL_SECTION IconCs;
  CObjectVector<CIconCacheItem> IconCache;
  CModernService *Service;
  bool NavReady;

  CModernHostWindow(HINSTANCE hInst, const UString &initMode, const UStringVector &initPaths)
    : Hwnd(NULL), HInst(hInst), InitialMode(initMode), InitialPaths(initPaths), ThemeMode(ReadInitialThemeMode()),
      Controller(NULL), WebView(NULL), Service(NULL), NavReady(false)
  {
    ::InitializeCriticalSection(&IconCs);
    Service = new CModernService(this);
  }

  ~CModernHostWindow()
  {
    delete Service;
    Service = NULL;
    if (WebView) { WebView->Release(); WebView = NULL; }
    if (Controller) { Controller->Close(); Controller->Release(); Controller = NULL; }
    ::DeleteCriticalSection(&IconCs);
  }

  void SendRpcReply(Int64 id, bool ok, const UString &resultOrErrJson) Z7_override
  {
    PostRpcReply(id, ok, resultOrErrJson);
  }

  void SendEvent(const wchar_t *eventName, const UString &payloadJson) Z7_override
  {
    PostEvent(eventName, payloadJson);
  }

  HWND GetOwnerHwnd() const Z7_override { return Hwnd; }

  void SetDarkMode(bool isDark) Z7_override
  {
    if (Hwnd)
      ApplyMicaAndDarkMode(Hwnd, isDark);
  }

  void StartDragOutFiles(const UStringVector &filePaths) Z7_override
  {
    std::lock_guard<std::mutex> lock(PostedMessagesMutex);
    const HWND hwnd = Hwnd.load();
    if (!hwnd || filePaths.IsEmpty()) return;
    UStringVector *copy = new UStringVector(filePaths);
    if (!::PostMessageW(hwnd, WM_APP_DO_DRAG_DROP, 0, (LPARAM)copy))
      delete copy;
  }

  bool StartVirtualDrag(const CObjectVector<NModernApp::CVirtualDragItem> &items,
      const UStringVector &entryPaths, NModernApp::IVirtualDragProvider *provider) Z7_override
  {
    std::lock_guard<std::mutex> lock(PostedMessagesMutex);
    const HWND hwnd = Hwnd.load();
    if (!hwnd || items.IsEmpty() || !provider) { delete provider; return false; }
    CVirtualDragPayload *p = new CVirtualDragPayload();
    p->Items = items;
    p->EntryPaths = entryPaths;
    p->Provider = provider;
    if (!::PostMessageW(hwnd, WM_APP_DO_VIRTUAL_DRAG, 0, (LPARAM)p))
    {
      delete p->Provider;
      delete p;
      return false;
    }
    return true;
  }

  void PostJsonToJs(const UString &json)
  {
    std::lock_guard<std::mutex> lock(PostedMessagesMutex);
    const HWND hwnd = Hwnd.load();
    if (!hwnd) return;
    UString *copy = new UString(json);
    if (!::PostMessageW(hwnd, WM_APP_POST_JSON, 0, (LPARAM)copy))
      delete copy;
  }

  void PostEvent(const wchar_t *eventName, const UString &payloadJsonObj)
  {
    UString msg = L"{\"event\":";
    NModernJson::AppendEscapedW(msg, eventName);
    msg += L",\"payload\":";
    msg += payloadJsonObj;
    msg += L"}";
    PostJsonToJs(msg);
  }

  void PostRpcReply(Int64 id, bool ok, const UString &resultOrErrJson)
  {
    UString msg = L"{\"id\":";
    msg += NModernJson::Int64ToW(id);
    if (ok)
    {
      msg += L",\"ok\":true,\"result\":";
      msg += resultOrErrJson;
    }
    else
    {
      msg += L",\"ok\":false,\"error\":";
      NModernJson::AppendEscapedW(msg, resultOrErrJson);
    }
    msg += L"}";
    PostJsonToJs(msg);
  }

  bool GetCachedIconPng(const UString &extKey, CByteBuffer &outPng)
  {
    ::EnterCriticalSection(&IconCs);
    for (unsigned i = 0; i < IconCache.Size(); i++)
    {
      if (IconCache[i].Ext == extKey)
      {
        outPng = IconCache[i].PngData;
        ::LeaveCriticalSection(&IconCs);
        return outPng.Size() > 0;
      }
    }
    ::LeaveCriticalSection(&IconCs);

    UString probe = L"file";
    DWORD attrs = FILE_ATTRIBUTE_NORMAL;
    if (extKey == L"__dir__")
    {
      probe = L"folder";
      attrs = FILE_ATTRIBUTE_DIRECTORY;
    }
    else if (!extKey.IsEmpty() && extKey != L"__file__")
    {
      probe += L".";
      probe += extKey;
    }

    SHFILEINFOW sfi;
    ZeroMemory(&sfi, sizeof(sfi));
    if (!::SHGetFileInfoW(probe, attrs, &sfi, sizeof(sfi),
        SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES) || !sfi.hIcon)
      return false;

    const bool ok = IconToPngBytes(sfi.hIcon, outPng);
    ::DestroyIcon(sfi.hIcon);
    if (ok)
    {
      ::EnterCriticalSection(&IconCs);
      if (IconCache.Size() < 512)
      {
        CIconCacheItem &item = IconCache.AddNew();
        item.Ext = extKey;
        item.PngData = outPng;
      }
      ::LeaveCriticalSection(&IconCs);
    }
    return ok;
  }

  HRESULT OnWebResourceRequested(ICoreWebView2 * /*sender*/, ICoreWebView2WebResourceRequestedEventArgs *args)
  {
    if (!args || !WebView) return S_OK;
    ICoreWebView2WebResourceRequest *req = NULL;
    if (FAILED(args->get_Request(&req)) || !req) return S_OK;

    LPWSTR uriRaw = NULL;
    req->get_Uri(&uriRaw);
    req->Release();
    if (!uriRaw) return S_OK;
    UString uri(uriRaw);
    ::CoTaskMemFree(uriRaw);

    ICoreWebView2Environment *env = NULL;
    ICoreWebView2_2 *wv2 = NULL;
    if (SUCCEEDED(WebView->QueryInterface(IID_PPV_ARGS(&wv2))) && wv2)
    {
      wv2->get_Environment(&env);
      wv2->Release();
    }
    if (!env) return S_OK;

    if (uri.IsPrefixedBy(kAppOrigin))
    {
      HRSRC hRes = ::FindResourceW(HInst, MAKEINTRESOURCEW(IDR_MODERN_UI_HTML), RT_RCDATA);
      if (hRes)
      {
        HGLOBAL hMem = ::LoadResource(HInst, hRes);
        const DWORD sz = ::SizeofResource(HInst, hRes);
        const void *ptr = hMem ? ::LockResource(hMem) : NULL;
        if (ptr && sz > 0)
        {
          IStream *stream = ::SHCreateMemStream((const BYTE *)ptr, sz);
          if (stream)
          {
            ICoreWebView2WebResourceResponse *resp = NULL;
            if (SUCCEEDED(env->CreateWebResourceResponse(stream, 200, L"OK",
                L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &resp)) && resp)
            {
              args->put_Response(resp);
              resp->Release();
            }
            stream->Release();
          }
        }
      }
    }
    else if (uri.IsPrefixedBy(kIconOrigin))
    {
      UString ext = uri.Ptr((unsigned)wcslen(kIconOrigin));
      const int qPos = ext.Find(L'?');
      if (qPos >= 0) ext.DeleteFrom((unsigned)qPos);
      ext.MakeLower_Ascii();
      CByteBuffer png;
      if (GetCachedIconPng(ext, png) && png.Size() > 0)
      {
        IStream *stream = ::SHCreateMemStream((const BYTE *)png, (UINT)png.Size());
        if (stream)
        {
          ICoreWebView2WebResourceResponse *resp = NULL;
          if (SUCCEEDED(env->CreateWebResourceResponse(stream, 200, L"OK",
              L"Content-Type: image/png\r\nCache-Control: max-age=86400", &resp)) && resp)
          {
            args->put_Response(resp);
            resp->Release();
          }
          stream->Release();
        }
      }
    }

    env->Release();
    return S_OK;
  }

  void HandleRpcMessage(const wchar_t *jsonStr)
  {
    NModernJson::CParser parser;
    NModernJson::CVal root;
    if (!parser.Parse(jsonStr, (unsigned)wcslen(jsonStr), root) || root.Type != NModernJson::kObject)
      return;

    const Int64 id = root.GetInt(L"id", 0);
    const UString method = root.GetStr(L"method");

    if (method == L"window.drag")
    {
      ::ReleaseCapture();
      ::SendMessageW(Hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
      if (id) PostRpcReply(id, true, L"{}");
      return;
    }
    if (method == L"window.minimize")
    {
      ::ShowWindow(Hwnd, SW_MINIMIZE);
      if (id) PostRpcReply(id, true, L"{}");
      return;
    }
    if (method == L"window.maximize")
    {
      WINDOWPLACEMENT wp;
      wp.length = sizeof(wp);
      ::GetWindowPlacement(Hwnd, &wp);
      ::ShowWindow(Hwnd, (wp.showCmd == SW_MAXIMIZE) ? SW_RESTORE : SW_MAXIMIZE);
      if (id) PostRpcReply(id, true, L"{}");
      return;
    }
    if (method == L"window.close")
    {
      ::PostMessageW(Hwnd, WM_CLOSE, 0, 0);
      if (id) PostRpcReply(id, true, L"{}");
      return;
    }
    if (method == L"window.setTheme")
    {
      const NModernJson::CVal *params = root.Get(L"params");
      ThemeMode = params ? params->GetStr(L"theme", L"system") : UString(L"system");
      ApplyMicaAndDarkMode(Hwnd, ResolveDarkMode(ThemeMode));
      if (id) PostRpcReply(id, true, L"{}");
      return;
    }
    if (method == L"app.ping")
    {
      PostRpcReply(id, true, L"{\"version\":\"" + UString(NAutoUpdate::GetCurrentVersionStr()) + L"\"}");
      return;
    }
    if (method == L"app.takeInitialLaunch")
    {
      UString mode = InitialMode.IsEmpty() ? UString(L"auto") : InitialMode;
      UStringVector paths = InitialPaths;
      InitialMode.Empty();
      InitialPaths.Clear();
      UString res = L"{\"mode\":";
      NModernJson::AppendEscapedW(res, mode);
      res += L",\"paths\":[";
      for (unsigned i = 0; i < paths.Size(); i++)
      {
        if (i > 0) res += L",";
        NModernJson::AppendEscapedW(res, paths[i]);
      }
      res += L"]}";
      PostRpcReply(id, true, res);
      return;
    }
    if (method == L"app.takeInitialPath")
    {
      UString p;
      if (!InitialPaths.IsEmpty())
      {
        p = InitialPaths[0];
        InitialPaths.Clear();
      }
      InitialMode.Empty();
      UString res = L"{\"path\":";
      if (!p.IsEmpty())
        NModernJson::AppendEscapedW(res, p);
      else
        res += L"null";
      res += L"}";
      PostRpcReply(id, true, res);
      return;
    }
    if (method == L"dialog.openArchive")
    {
      wchar_t buf[MAX_PATH * 4];
      buf[0] = 0;
      OPENFILENAMEW ofn;
      ZeroMemory(&ofn, sizeof(ofn));
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = Hwnd;
      ofn.lpstrFilter = L"Archives (*.zip;*.7z;*.rar;*.tar;*.gz;*.xz;*.zst)\0*.zip;*.7z;*.rar;*.tar;*.gz;*.xz;*.zst;*.bz2;*.iso;*.cab\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = buf;
      ofn.nMaxFile = Z7_ARRAY_SIZE(buf);
      ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
      if (::GetOpenFileNameW(&ofn))
      {
        UString res = L"{\"path\":";
        NModernJson::AppendEscapedW(res, buf);
        res += L"}";
        PostRpcReply(id, true, res);
      }
      else
      {
        PostRpcReply(id, true, L"{\"path\":null}");
      }
      return;
    }

    if (method == L"dialog.selectFolder" || method == L"dialog.openFolders")
    {
      const bool multi = (method == L"dialog.openFolders");
      UStringVector picked;
      IMinFileOpenDialog *pDlg = NULL;
      if (SUCCEEDED(::CoCreateInstance(kCLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, kIID_IFileOpenDialog, (void **)&pDlg)) && pDlg)
      {
        DWORD opts = 0;
        if (SUCCEEDED(pDlg->GetOptions(&opts)))
        {
          opts |= kFOS_PICKFOLDERS | kFOS_FORCEFILESYSTEM | kFOS_NOCHANGEDIR;
          if (multi)
            opts |= kFOS_ALLOWMULTISELECT;
          pDlg->SetOptions(opts);
        }
        if (SUCCEEDED(pDlg->Show(Hwnd)))
        {
          IMinShellItemArray *pItems = NULL;
          if (SUCCEEDED(pDlg->GetResults(&pItems)) && pItems)
          {
            DWORD count = 0;
            if (SUCCEEDED(pItems->GetCount(&count)))
            {
              for (DWORD i = 0; i < count; i++)
              {
                IMinShellItem *pItem = NULL;
                if (SUCCEEDED(pItems->GetItemAt(i, &pItem)) && pItem)
                {
                  LPWSTR pszPath = NULL;
                  if (SUCCEEDED(pItem->GetDisplayName(kSIGDN_FILESYSPATH, &pszPath)) && pszPath)
                  {
                    if (pszPath[0])
                      picked.Add(pszPath);
                    ::CoTaskMemFree(pszPath);
                  }
                  pItem->Release();
                }
              }
            }
            pItems->Release();
          }
        }
        pDlg->Release();
      }
      if (multi)
      {
        UString res = L"{\"paths\":[";
        for (unsigned i = 0; i < picked.Size(); i++)
        {
          if (i > 0) res += L",";
          NModernJson::AppendEscapedW(res, picked[i]);
        }
        res += L"]}";
        PostRpcReply(id, true, res);
      }
      else
      {
        UString res = L"{\"path\":";
        if (!picked.IsEmpty())
          NModernJson::AppendEscapedW(res, picked[0]);
        else
          res += L"null";
        res += L"}";
        PostRpcReply(id, true, res);
      }
      return;
    }

    if (method == L"dialog.openFiles")
    {
      CByteBuffer buf(sizeof(wchar_t) * 32768);
      wchar_t *wbuf = (wchar_t *)(void *)buf;
      wbuf[0] = 0;
      OPENFILENAMEW ofn;
      ZeroMemory(&ofn, sizeof(ofn));
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = Hwnd;
      ofn.lpstrFilter = L"All Files (*.*)\0*.*\0";
      ofn.lpstrFile = wbuf;
      ofn.nMaxFile = 32768;
      ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_NOCHANGEDIR;
      if (::GetOpenFileNameW(&ofn))
      {
        UString res = L"{\"paths\":[";
        const wchar_t *p = wbuf;
        const UString dir(p);
        p += wcslen(p) + 1;
        if (*p == 0)
        {
          NModernJson::AppendEscapedW(res, dir);
        }
        else
        {
          bool first = true;
          while (*p)
          {
            if (!first) res += L",";
            first = false;
            UString full = dir;
            if (!full.IsEmpty() && full.Back() != L'\\') full += L'\\';
            full += p;
            NModernJson::AppendEscapedW(res, full);
            p += wcslen(p) + 1;
          }
        }
        res += L"]}";
        PostRpcReply(id, true, res);
      }
      else
      {
        PostRpcReply(id, true, L"{\"paths\":[]}");
      }
      return;
    }

    if (Service)
    {
      const NModernJson::CVal *params = root.Get(L"params");
      NModernJson::CVal emptyObj;
      Service->Dispatch(id, method, params ? *params : emptyObj);
      return;
    }

    PostRpcReply(id, false, L"Unknown method");
  }

  void OnControllerCreated(HRESULT hr, ICoreWebView2Controller *ctrl)
  {
    if (FAILED(hr) || !ctrl) return;
    Controller = ctrl;
    Controller->AddRef();
    Controller->get_CoreWebView2(&WebView);

    ICoreWebView2Controller2 *ctrl2 = NULL;
    if (SUCCEEDED(Controller->QueryInterface(IID_PPV_ARGS(&ctrl2))) && ctrl2)
    {
      COREWEBVIEW2_COLOR trans = { 0, 0, 0, 0 };
      ctrl2->put_DefaultBackgroundColor(trans);
      ctrl2->Release();
    }

    // Enable WebView2 external drop so files AND folders arrive via postMessageWithAdditionalObjects -> ICoreWebView2File::get_Path()
    ICoreWebView2Controller4 *ctrl4 = NULL;
    if (SUCCEEDED(Controller->QueryInterface(IID_PPV_ARGS(&ctrl4))) && ctrl4)
    {
      ctrl4->put_AllowExternalDrop(TRUE);
      ctrl4->Release();
    }

    RECT rc;
    ::GetClientRect(Hwnd, &rc);
    Controller->put_Bounds(rc);

    if (!WebView) return;

    ICoreWebView2Settings *settings = NULL;
    if (SUCCEEDED(WebView->get_Settings(&settings)) && settings)
    {
      settings->put_AreDefaultContextMenusEnabled(FALSE);
      settings->put_IsStatusBarEnabled(FALSE);
      settings->put_IsZoomControlEnabled(FALSE);
      settings->Release();
    }

    if (FAILED(WebView->AddWebResourceRequestedFilter(
        L"https://app.unlockzip.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)))
      return;
    WebView->AddWebResourceRequestedFilter(L"https://icon.unlockzip.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

    EventRegistrationToken tok;
    auto *resCb = MakeCallback2<ICoreWebView2WebResourceRequestedEventHandler,
        ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *>(
      [this](ICoreWebView2 *s, ICoreWebView2WebResourceRequestedEventArgs *a) -> HRESULT {
        return OnWebResourceRequested(s, a);
      });
    const HRESULT resourceRegistration = WebView->add_WebResourceRequested(resCb, &tok);
    resCb->Release();
    if (FAILED(resourceRegistration))
      return;

    auto *navigation = MakeCallback2<ICoreWebView2NavigationStartingEventHandler,
        ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>(
      [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) -> HRESULT {
        LPWSTR uri = NULL;
        const bool allowed = SUCCEEDED(a->get_Uri(&uri)) && IsAppUri(uri);
        if (!allowed)
        {
          a->put_Cancel(TRUE);
          BOOL userInitiated = FALSE, redirected = TRUE;
          if (SUCCEEDED(a->get_IsUserInitiated(&userInitiated)) && userInitiated &&
              SUCCEEDED(a->get_IsRedirected(&redirected)) && !redirected)
            OpenExternalWebUri(uri);
        }
        ::CoTaskMemFree(uri);
        return S_OK;
      });
    const HRESULT navRegistration = WebView->add_NavigationStarting(navigation, &tok);
    navigation->Release();
    if (FAILED(navRegistration))
      return;

    auto *frameNavigation = MakeCallback2<ICoreWebView2NavigationStartingEventHandler,
        ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>(
      [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) -> HRESULT {
        LPWSTR uri = NULL;
        if (FAILED(a->get_Uri(&uri)) || !IsAppUri(uri))
          a->put_Cancel(TRUE);
        ::CoTaskMemFree(uri);
        return S_OK;
      });
    const HRESULT frameRegistration = WebView->add_FrameNavigationStarting(frameNavigation, &tok);
    frameNavigation->Release();
    if (FAILED(frameRegistration))
      return;

    auto *newWindow = MakeCallback2<ICoreWebView2NewWindowRequestedEventHandler,
        ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>(
      [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *a) -> HRESULT {
        a->put_Handled(TRUE);
        BOOL userInitiated = FALSE;
        LPWSTR uri = NULL;
        if (SUCCEEDED(a->get_IsUserInitiated(&userInitiated)) && userInitiated &&
            SUCCEEDED(a->get_Uri(&uri)))
          OpenExternalWebUri(uri);
        ::CoTaskMemFree(uri);
        return S_OK;
      });
    const HRESULT newWindowRegistration = WebView->add_NewWindowRequested(newWindow, &tok);
    newWindow->Release();
    if (FAILED(newWindowRegistration))
      return;

    auto *msgCb = MakeCallback2<ICoreWebView2WebMessageReceivedEventHandler,
        ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *>(
      [this](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *a) -> HRESULT {
        LPWSTR source = NULL;
        const bool trusted = SUCCEEDED(a->get_Source(&source)) && IsAppUri(source);
        ::CoTaskMemFree(source);
        if (!trusted)
          return S_OK;

        ICoreWebView2WebMessageReceivedEventArgs2 *args2 = NULL;
        if (SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&args2))) && args2)
        {
          ICoreWebView2ObjectCollectionView *objs = NULL;
          if (SUCCEEDED(args2->get_AdditionalObjects(&objs)) && objs)
          {
            UINT32 count = 0;
            if (SUCCEEDED(objs->get_Count(&count)) && count > 0)
            {
              UString payload = L"{\"paths\":[";
              unsigned added = 0;
              for (UINT32 i = 0; i < count; i++)
              {
                IUnknown *unk = NULL;
                if (SUCCEEDED(objs->GetValueAtIndex(i, &unk)) && unk)
                {
                  ICoreWebView2File *wvFile = NULL;
                  if (SUCCEEDED(unk->QueryInterface(IID_PPV_ARGS(&wvFile))) && wvFile)
                  {
                    LPWSTR path = NULL;
                    if (SUCCEEDED(wvFile->get_Path(&path)) && path)
                    {
                      if (path[0])
                      {
                        if (added > 0) payload += L",";
                        NModernJson::AppendEscapedW(payload, path);
                        added++;
                      }
                      ::CoTaskMemFree(path);
                    }
                    wvFile->Release();
                  }
                  unk->Release();
                }
              }
              payload += L"]}";
              objs->Release();
              args2->Release();
              if (added > 0)
                PostEvent(L"app.filesDropped", payload);
              return S_OK;
            }
            objs->Release();
          }
          args2->Release();
        }
        LPWSTR msg = NULL;
        if (SUCCEEDED(a->get_WebMessageAsJson(&msg)) && msg)
        {
          HandleRpcMessage(msg);
          ::CoTaskMemFree(msg);
        }
        return S_OK;
      });
    WebView->add_WebMessageReceived(msgCb, &tok);
    msgCb->Release();

    auto *navCb = MakeCallback2<ICoreWebView2NavigationCompletedEventHandler,
        ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *>(
      [this](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
        NavReady = true;
        return S_OK;
      });
    WebView->add_NavigationCompleted(navCb, &tok);
    navCb->Release();

    WebView->Navigate(L"https://app.unlockzip.local/index.html");
  }

  void InitWebView2()
  {
    wchar_t userData[MAX_PATH];
    userData[0] = 0;
    if (::SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, userData) == S_OK)
      wcscat_s(userData, MAX_PATH, L"\\UnlockZip\\WebView2");

    auto *envCb = MakeCallback2<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        HRESULT, ICoreWebView2Environment *>(
      [this](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT {
        if (FAILED(hr) || !env)
        {
          ::MessageBoxW(Hwnd,
            L"WebView2 Runtime is required. Please install Microsoft Edge WebView2 Runtime.",
            L"UnlockZip", MB_ICONERROR);
          return S_OK;
        }
        auto *ctrlCb = MakeCallback2<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            HRESULT, ICoreWebView2Controller *>(
          [this](HRESULT hr2, ICoreWebView2Controller *ctrl) -> HRESULT {
            OnControllerCreated(hr2, ctrl);
            return S_OK;
          });
        env->CreateCoreWebView2Controller(Hwnd, ctrlCb);
        ctrlCb->Release();
        return S_OK;
      });

    const HRESULT hr = ::CreateCoreWebView2EnvironmentWithOptions(NULL, userData[0] ? userData : NULL, NULL, envCb);
    envCb->Release();
    if (FAILED(hr))
    {
      ::MessageBoxW(Hwnd,
        L"Failed to initialize WebView2 environment.",
        L"UnlockZip", MB_ICONERROR);
    }
  }

  LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
  {
    switch (msg)
    {
      case WM_GETMINMAXINFO:
      {
        MINMAXINFO *mmi = (MINMAXINFO *)lParam;
        if (mmi)
        {
          mmi->ptMinTrackSize.x = 680;
          mmi->ptMinTrackSize.y = 460;
        }
        return 0;
      }
      case WM_NCCALCSIZE:
      {
        if (wParam == TRUE)
        {
          NCCALCSIZE_PARAMS *ncp = (NCCALCSIZE_PARAMS *)lParam;
          if (::IsZoomed(Hwnd))
          {
            HMONITOR hMon = ::MonitorFromWindow(Hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            mi.cbSize = sizeof(mi);
            if (::GetMonitorInfoW(hMon, &mi))
              ncp->rgrc[0] = mi.rcWork;
          }
          else
          {
            // Keep invisible Win10/11 outer resize handles on left/right/bottom
            // while removing the top caption bar completely (0px top frame).
            const int pad = ::GetSystemMetrics(SM_CXPADDEDBORDER);
            const int fx = ::GetSystemMetrics(SM_CXSIZEFRAME) + pad;
            const int fy = ::GetSystemMetrics(SM_CYSIZEFRAME) + pad;
            ncp->rgrc[0].left   += fx;
            ncp->rgrc[0].right  -= fx;
            ncp->rgrc[0].bottom -= fy;
          }
          return 0;
        }
        break;
      }
      case WM_NCHITTEST:
      {
        POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
        RECT wr;
        ::GetWindowRect(Hwnd, &wr);
        const int border = 6;
        const bool left = pt.x < wr.left + border;
        const bool right = pt.x >= wr.right - border;
        const bool top = pt.y < wr.top + border;
        const bool bottom = pt.y >= wr.bottom - border;
        if (!::IsZoomed(Hwnd))
        {
          if (top && left) return HTTOPLEFT;
          if (top && right) return HTTOPRIGHT;
          if (bottom && left) return HTBOTTOMLEFT;
          if (bottom && right) return HTBOTTOMRIGHT;
          if (left) return HTLEFT;
          if (right) return HTRIGHT;
          if (top) return HTTOP;
          if (bottom) return HTBOTTOM;
        }
        return HTCLIENT;
      }
      case WM_SIZE:
      {
        if (Controller)
        {
          RECT rc;
          ::GetClientRect(Hwnd, &rc);
          Controller->put_Bounds(rc);
        }
        return 0;
      }
      case WM_MOVE:
      case WM_MOVING:
      {
        if (Controller)
          Controller->NotifyParentWindowPositionChanged();
        break;
      }
      case WM_DPICHANGED:
      {
        const RECT *suggested = (const RECT *)lParam;
        if (suggested)
        {
          ::SetWindowPos(Hwnd, NULL,
              suggested->left, suggested->top,
              suggested->right - suggested->left,
              suggested->bottom - suggested->top,
              SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (Controller)
        {
          RECT rc;
          ::GetClientRect(Hwnd, &rc);
          Controller->put_Bounds(rc);
        }
        return 0;
      }
      case WM_DROPFILES:
      {
        HDROP hDrop = (HDROP)wParam;
        const UINT count = ::DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
        if (count > 0)
        {
          UString payload = L"{\"paths\":[";
          for (UINT i = 0; i < count; i++)
          {
            wchar_t pathBuf[MAX_PATH * 2];
            pathBuf[0] = 0;
            ::DragQueryFileW(hDrop, i, pathBuf, Z7_ARRAY_SIZE(pathBuf));
            if (i > 0) payload += L",";
            NModernJson::AppendEscapedW(payload, pathBuf);
          }
          payload += L"]}";
          PostEvent(L"app.filesDropped", payload);
        }
        ::DragFinish(hDrop);
        return 0;
      }
      case WM_COPYDATA:
      {
        const COPYDATASTRUCT *cds = (const COPYDATASTRUCT *)lParam;
        if (cds && cds->dwData == kCopyDataOpenPath && cds->lpData &&
            cds->cbData >= sizeof(wchar_t) && cds->cbData <= (1u << 20) &&
            cds->cbData % sizeof(wchar_t) == 0)
        {
          const wchar_t *data = (const wchar_t *)cds->lpData;
          unsigned len = cds->cbData / sizeof(wchar_t);
          if (data[len - 1] == 0) --len;
          if (len == 0 || wmemchr(data, 0, len)) return FALSE;
          UString p;
          p.SetFrom(data, len);
          if (p[0] == L'{')
          {
            NModernJson::CParser parser;
            NModernJson::CVal request;
            if (!parser.Parse(p, p.Len(), request) || request.Type != NModernJson::kObject)
              return FALSE;
            if (NavReady)
              PostEvent(L"app.launchRequest", p);
          }
          else
          {
            if (!NavReady)
            {
              InitialMode = L"auto";
              InitialPaths.Clear();
              InitialPaths.Add(p);
            }
            else
            {
              UString payload = L"{\"paths\":[";
              NModernJson::AppendEscapedW(payload, p);
              payload += L"]}";
              PostEvent(L"app.filesDropped", payload);
            }
          }
          if (::IsIconic(Hwnd))
            ::ShowWindow(Hwnd, SW_RESTORE);
          ::SetForegroundWindow(Hwnd);
          return TRUE;
        }
        break;
      }
      case WM_APP_POST_JSON:
      {
        UString *json = (UString *)lParam;
        if (json)
        {
          if (WebView)
            WebView->PostWebMessageAsJson(*json);
          delete json;
        }
        return 0;
      }
      case WM_APP_DO_VIRTUAL_DRAG:
      {
        CVirtualDragPayload *p = (CVirtualDragPayload *)lParam;
        if (p)
        {
          if (!p->Items.IsEmpty() && p->Provider)
          {
            ::ReleaseCapture();
            CVirtualDropDataObject *dataObj = new CVirtualDropDataObject(Hwnd, p->Items, p->Provider);
            p->Provider = NULL;
            IDropSource *dropSrc = new CSimpleDropSource();
            DWORD effect = DROPEFFECT_NONE;
            const HRESULT result = ::DoDragDrop(dataObj, dropSrc, DROPEFFECT_COPY, &effect);
            const wchar_t *error = NULL;
            if (dataObj->ExtractionFailed())
              error = L"Could not extract the dragged entries.";
            else if (result == DRAGDROP_S_CANCEL || effect == DROPEFFECT_NONE)
              error = L"Drag was cancelled or the destination declined the transfer.";
            else if (result != DRAGDROP_S_DROP)
              error = L"The drag could not complete.";
            NModernApp::SendDragOutResult(*this, p->EntryPaths, error);
            dropSrc->Release();
            dataObj->Release();
          }
          delete p->Provider;
          delete p;
        }
        return 0;
      }
      case WM_SETTINGCHANGE:
      {
        if (ThemeMode == L"system")
          ApplyMicaAndDarkMode(Hwnd, IsSystemDarkMode());
        break;
      }
      case WM_DESTROY:
      {
        HWND hwnd;
        {
          std::lock_guard<std::mutex> lock(PostedMessagesMutex);
          hwnd = Hwnd.exchange(NULL);
        }
        MSG queued;
        while (::PeekMessageW(&queued, hwnd, WM_APP_POST_JSON, WM_APP_DO_VIRTUAL_DRAG, PM_REMOVE))
        {
          if (queued.message == WM_QUIT)
          {
            ::PostQuitMessage((int)queued.wParam);
            return 0;
          }
          if (queued.message == WM_APP_POST_JSON)
            delete reinterpret_cast<UString *>(queued.lParam);
          else if (queued.message == WM_APP_DO_DRAG_DROP)
            delete reinterpret_cast<UStringVector *>(queued.lParam);
          else if (queued.message == WM_APP_DO_VIRTUAL_DRAG)
          {
            CVirtualDragPayload *payload = reinterpret_cast<CVirtualDragPayload *>(queued.lParam);
            if (payload)
            {
              delete payload->Provider;
              delete payload;
            }
          }
        }
        ::PostQuitMessage(0);
        return 0;
      }
    }
    return ::DefWindowProcW(Hwnd, msg, wParam, lParam);
  }

  static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
  {
    CModernHostWindow *self = NULL;
    if (msg == WM_NCCREATE)
    {
      const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lParam;
      self = (CModernHostWindow *)cs->lpCreateParams;
      self->Hwnd = hwnd;
      ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    }
    else
    {
      self = (CModernHostWindow *)::GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self)
      return self->HandleMessage(msg, wParam, lParam);
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
  }
};

} // namespace

int RunModernApp(HINSTANCE hInstance, const UString &initialMode, const UStringVector &initialPaths, int nCmdShow)
{
  HWND existing = ::FindWindowW(kWndClass, NULL);
  if (existing)
  {
    if (!initialPaths.IsEmpty())
    {
      UString payload = L"{\"mode\":";
      NModernJson::AppendEscapedW(payload, initialMode.IsEmpty() ? UString(L"auto") : initialMode);
      payload += L",\"paths\":[";
      for (unsigned i = 0; i < initialPaths.Size(); i++)
      {
        if (i > 0) payload += L",";
        NModernJson::AppendEscapedW(payload, initialPaths[i]);
      }
      payload += L"]}";
      COPYDATASTRUCT cds;
      cds.dwData = kCopyDataOpenPath;
      cds.cbData = (DWORD)((payload.Len() + 1) * sizeof(wchar_t));
      cds.lpData = (PVOID)(const wchar_t *)payload;
      ::SendMessageW(existing, WM_COPYDATA, 0, (LPARAM)&cds);
    }
    else
    {
      if (::IsIconic(existing))
        ::ShowWindow(existing, SW_RESTORE);
      ::SetForegroundWindow(existing);
    }
    return 0;
  }

  Gdiplus::GdiplusStartupInput gdipInput;
  ULONG_PTR gdipToken = 0;
  Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, NULL);

  WNDCLASSEXW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = CModernHostWindow::StaticWndProc;
  wc.hInstance = hInstance;
  wc.hIcon = ::LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_ICON));
  wc.hCursor = ::LoadCursorW(NULL, IDC_ARROW);
  wc.lpszClassName = kWndClass;
  ::RegisterClassExW(&wc);

  CModernHostWindow host(hInstance, initialMode, initialPaths);

  UINT dpi = 96;
  {
    HDC hdc = ::GetDC(NULL);
    if (hdc)
    {
      const int logX = ::GetDeviceCaps(hdc, LOGPIXELSX);
      if (logX > 0) dpi = (UINT)logX;
      ::ReleaseDC(NULL, hdc);
    }
  }
  const int w = ::MulDiv(960, (int)dpi, 96);
  const int h = ::MulDiv(640, (int)dpi, 96);
  const int sx = ::GetSystemMetrics(SM_CXSCREEN);
  const int sy = ::GetSystemMetrics(SM_CYSCREEN);
  const int x = (sx > w) ? (sx - w) / 2 : 0;
  const int y = (sy > h) ? (sy - h) / 2 : 0;

  HWND hwnd = ::CreateWindowExW(
      WS_EX_APPWINDOW,
      kWndClass,
      L"UnlockZip",
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
      x, y, w, h,
      NULL, NULL, hInstance, &host);

  if (!hwnd)
  {
    if (gdipToken) Gdiplus::GdiplusShutdown(gdipToken);
    return 1;
  }

  ApplyMicaAndDarkMode(hwnd, ResolveDarkMode(host.ThemeMode));
  ::SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  ::DragAcceptFiles(hwnd, TRUE);
  {
    typedef BOOL (WINAPI *PFN_ChangeWindowMessageFilterEx)(HWND, UINT, DWORD, void *);
    HMODULE hUser = ::GetModuleHandleW(L"user32.dll");
    if (hUser)
    {
      PFN_ChangeWindowMessageFilterEx pfn =
          (PFN_ChangeWindowMessageFilterEx)(void *)::GetProcAddress(hUser, "ChangeWindowMessageFilterEx");
      if (pfn)
      {
        pfn(hwnd, WM_DROPFILES, 1 /* MSGFLT_ALLOW */, NULL);
        pfn(hwnd, WM_COPYDATA, 1 /* MSGFLT_ALLOW */, NULL);
        pfn(hwnd, 0x0049 /* WM_COPYGLOBALDATA */, 1 /* MSGFLT_ALLOW */, NULL);
      }
    }
  }
  ::ShowWindow(hwnd, nCmdShow ? nCmdShow : SW_SHOWNORMAL);
  ::UpdateWindow(hwnd);

  host.InitWebView2();

  MSG msg;
  while (::GetMessageW(&msg, NULL, 0, 0))
  {
    ::TranslateMessage(&msg);
    ::DispatchMessageW(&msg);
  }

  if (gdipToken)
    Gdiplus::GdiplusShutdown(gdipToken);
  return (int)msg.wParam;
}

int RunModernApp(HINSTANCE hInstance, const UString &initialPath, int nCmdShow)
{
  UStringVector paths;
  if (!initialPath.IsEmpty())
    paths.Add(initialPath);
  return RunModernApp(hInstance, UString(L"auto"), paths, nCmdShow);
}

} // namespace NModernApp
