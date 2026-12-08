// FM.cpp - UnlockZip v3.0 Modern Entry Point (ASCII-safe)

#include "StdAfx.h"

#include <ShellAPI.h>
#include <Shlwapi.h>

#include "../../../../C/Compiler.h"
#include "../../../../C/Alloc.h"
#include "../../../../C/DllSecur.h"
#include "../../../../C/7zCrc.h"

#include "../../../Common/StringConvert.h"
#include "../../../Common/StringToInt.h"

#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/MemoryLock.h"
#include "../../../Windows/NtCheck.h"
#include "../../../Windows/SecurityUtils.h"
#include "../../../Windows/System.h"

#include "resource.h"

#include "../Modern/ModernHost.h"
#include "LangUtils.h"
#include "RegistryUtils.h"
#include "StringUtils.h"

using namespace NWindows;

extern bool g_DisableUserQuestions;
bool g_DisableUserQuestions;

extern bool g_RAM_Size_Defined;
bool g_RAM_Size_Defined;

extern bool g_LargePagesMode;
bool g_LargePagesMode = false;

extern size_t g_RAM_Size;
size_t g_RAM_Size;

extern HINSTANCE g_hInstance;
HINSTANCE g_hInstance;

HWND g_HWND;
bool g_SymLink_Supported = true;
bool g_IsSmallScreen = false;

static UString g_MainPath;

void FreeGlobalCodecs();

static void SetMemoryLock()
{
  if (ReadLockMemoryEnable())
    NSecurity::EnablePrivilege_LockMemory();
}

static void ErrorMessage(const char *s)
{
  MessageBoxA(NULL, s, "UnlockZip", MB_ICONERROR | MB_OK);
}

#define NT_CHECK_FAIL_ACTION ErrorMessage("Unsupported Windows version"); return 1;

static void EnablePerMonitorDpiAwareness()
{
  typedef BOOL (WINAPI *PFN_SetProcessDpiAwarenessContext)(HANDLE);
  typedef BOOL (WINAPI *PFN_SetProcessDPIAware)(void);
  HMODULE hUser = ::GetModuleHandleW(L"user32.dll");
  if (hUser)
  {
    PFN_SetProcessDpiAwarenessContext pfn =
        (PFN_SetProcessDpiAwarenessContext)(void *)::GetProcAddress(hUser, "SetProcessDpiAwarenessContext");
    if (pfn && pfn((HANDLE)(INT_PTR)-4)) // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
      return;
    PFN_SetProcessDPIAware pfnOld =
        (PFN_SetProcessDPIAware)(void *)::GetProcAddress(hUser, "SetProcessDPIAware");
    if (pfnOld)
      pfnOld();
  }
}

static int WINAPI WinMain2(int nCmdShow)
{
  EnablePerMonitorDpiAwareness();
  g_RAM_Size_Defined = NSystem::GetRamSize(g_RAM_Size);
  NT_CHECK
  CrcGenerateTable();

  #ifdef Z7_LARGE_PAGES
  z7_LargePage_Set(0, 0, 0);
  #endif

  #ifdef Z7_LANG
  LoadLangOneTime();
  #endif

  OleInitialize(NULL);

  int argc = 0;
  LPWSTR *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
  if (argv)
  {
    for (int i = 1; i < argc; i++)
    {
      if (argv[i] && argv[i][0] && argv[i][0] != L'-')
      {
        g_MainPath = argv[i];
        break;
      }
    }
    ::LocalFree(argv);
  }

  SetMemoryLock();

  const int res = NModernApp::RunModernApp(g_hInstance, g_MainPath, nCmdShow);
  FreeGlobalCodecs();
  g_HWND = NULL;
  OleUninitialize();
  return res;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
  g_hInstance = hInstance;
  try
  {
    return WinMain2(nCmdShow);
  }
  catch (const UString &s)
  {
    MessageBoxW(NULL, s, L"UnlockZip", MB_ICONERROR);
    return 1;
  }
  catch (const char *s)
  {
    ErrorMessage(s);
    return 1;
  }
  catch (...)
  {
    ErrorMessage("Unexpected error");
    return 1;
  }
}
