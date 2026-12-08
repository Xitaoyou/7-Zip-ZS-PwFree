// FM.cpp - UnlockZip v3.0 Modern Entry Point (ASCII-safe)

#include "StdAfx.h"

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

static int WINAPI WinMain2(int nCmdShow)
{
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

  UString programString, commandsString;
  SplitStringToTwoStrings(GetCommandLineW(), programString, commandsString);
  commandsString.Trim();
  UString paramString, tailString;
  SplitStringToTwoStrings(commandsString, paramString, tailString);
  paramString.Trim();
  if (!paramString.IsEmpty())
    g_MainPath = paramString;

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
