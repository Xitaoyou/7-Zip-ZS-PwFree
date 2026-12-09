// ModernHost.h - Win32 Borderless Mica + WebView2 Host (ASCII-safe)

#ifndef ZIP7_INC_MODERN_HOST_H
#define ZIP7_INC_MODERN_HOST_H

#include "../../../Common/MyString.h"
#include "../../../Common/MyVector.h"

namespace NModernApp {

// Launch the modern WebView2 UnlockZip application.
// initialMode may be "auto", "compress", or "extract-to".
int RunModernApp(HINSTANCE hInstance, const UString &initialMode, const UStringVector &initialPaths, int nCmdShow);

// Convenience single-path overload.
int RunModernApp(HINSTANCE hInstance, const UString &initialPath, int nCmdShow);

} // namespace NModernApp

#endif
