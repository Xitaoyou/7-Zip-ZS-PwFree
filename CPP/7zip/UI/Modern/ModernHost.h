// ModernHost.h - Win32 Borderless Mica + WebView2 Host (ASCII-safe)

#ifndef ZIP7_INC_MODERN_HOST_H
#define ZIP7_INC_MODERN_HOST_H

#include "../../../Common/MyString.h"

namespace NModernApp {

// Launch the modern WebView2 UnlockZip application.
// initialPath may be empty (opens Drag-and-Drop Workbench) or an archive/file path.
int RunModernApp(HINSTANCE hInstance, const UString &initialPath, int nCmdShow);

} // namespace NModernApp

#endif
