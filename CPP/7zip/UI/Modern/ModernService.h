// ModernService.h - Async C++ Core Engine Service for WebView2 UI (ASCII-safe)

#ifndef ZIP7_INC_MODERN_SERVICE_H
#define ZIP7_INC_MODERN_SERVICE_H

#include <memory>

#include "../../../Common/MyString.h"
#include "ModernJson.h"

namespace NModernApp {

struct CVirtualDragItem
{
  UString RelPath;
  bool IsDir;
  UInt64 Size;
};

class IVirtualDragProvider
{
public:
  virtual ~IVirtualDragProvider() {}
  virtual HRESULT ExtractToTemp(const UString &outDir, HWND ownerHwnd) = 0;
};

class IModernEventSink
{
public:
  virtual ~IModernEventSink() {}
  virtual void SendRpcReply(Int64 id, bool ok, const UString &resultOrErrJson) = 0;
  virtual void SendEvent(const wchar_t *eventName, const UString &payloadJson) = 0;
  virtual HWND GetOwnerHwnd() const = 0;
  virtual void SetDarkMode(bool isDark) = 0;
  virtual void StartDragOutFiles(const UStringVector &filePaths) = 0;
  // Takes ownership of provider even when the drag cannot be queued.
  virtual bool StartVirtualDrag(const CObjectVector<CVirtualDragItem> &items,
      const UStringVector &entryPaths, IVirtualDragProvider *provider) = 0;
};

void SendDragOutResult(IModernEventSink &sink, const UStringVector &entryPaths, const wchar_t *error);

class CModernService
{
public:
  explicit CModernService(IModernEventSink *sink);
  ~CModernService();

  // Dispatches an RPC call asynchronously (or immediately for fast in-memory queries).
  void Dispatch(Int64 id, const UString &method, const NModernJson::CVal &params);

  struct Impl;
private:
  std::shared_ptr<Impl> _impl;

  CModernService(const CModernService &);
  CModernService &operator=(const CModernService &);
};

} // namespace NModernApp

#endif
