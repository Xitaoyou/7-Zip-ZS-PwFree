// FM.cpp - UnlockZip v3.0 Modern Entry Point (ASCII-safe)

#include "StdAfx.h"

#include <ShellAPI.h>
#include <Shlwapi.h>

#include "../../../../C/Compiler.h"
#include "../../../../C/Alloc.h"
#include "../../../../C/DllSecur.h"
#include "../../../../C/7zCrc.h"

#include "../../../Common/MyBuffer.h"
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

  UString launchMode = L"auto";
  UStringVector initialPaths;
  int argc = 0;
  LPWSTR *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
  if (argv)
  {
    for (int i = 1; i < argc; i++)
    {
      if (!argv[i] || !argv[i][0])
        continue;
      const UString arg(argv[i]);
      if (arg == L"--compress")
      {
        launchMode = L"compress";
        continue;
      }
      if (arg == L"--extract-to")
      {
        launchMode = L"extract-to";
        continue;
      }
      if (arg == L"--recover")
      {
        launchMode = L"recover";
        continue;
      }
      if (arg[0] == L'@')
      {
        const UString listPath = arg.Ptr(1);
        HANDLE hFile = ::CreateFileW(listPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE)
        {
          DWORD fsize = ::GetFileSize(hFile, NULL);
          if (fsize != INVALID_FILE_SIZE && fsize > 0 && fsize < 4 * 1024 * 1024)
          {
            CByteBuffer buf(fsize + 2);
            DWORD rd = 0;
            if (::ReadFile(hFile, (Byte *)buf, fsize, &rd, NULL) && rd > 0)
            {
              ((Byte *)buf)[rd] = 0;
              ((Byte *)buf)[rd + 1] = 0;
              UString content;
              const Byte *b = (const Byte *)buf;
              if (rd >= 2 && b[0] == 0xFF && b[1] == 0xFE)
              {
                content.SetFrom((const wchar_t *)(const void *)(b + 2), (unsigned)((rd - 2) / 2));
              }
              else
              {
                const char *s = (const char *)b;
                size_t len = rd;
                if (len >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) { s += 3; len -= 3; }
                const int wn = ::MultiByteToWideChar(CP_UTF8, 0, s, (int)len, NULL, 0);
                if (wn > 0)
                {
                  wchar_t *wptr = content.GetBuf((unsigned)wn);
                  ::MultiByteToWideChar(CP_UTF8, 0, s, (int)len, wptr, wn);
                  content.ReleaseBuf_SetLen((unsigned)wn);
                }
              }
              unsigned pos = 0;
              while (pos < content.Len())
              {
                unsigned end = pos;
                while (end < content.Len() && content[end] != L'\r' && content[end] != L'\n')
                  end++;
                UString line = content.Mid(pos, end - pos);
                line.Trim();
                if (!line.IsEmpty())
                  initialPaths.Add(line);
                pos = end + 1;
              }
            }
          }
          ::CloseHandle(hFile);
          if (listPath.Find(L"UnlockZip_ctx_") >= 0)
            ::DeleteFileW(listPath);
        }
        continue;
      }
      if (arg[0] != L'-')
      {
        initialPaths.Add(arg);
      }
    }
    ::LocalFree(argv);
  }
  if (!initialPaths.IsEmpty())
    g_MainPath = initialPaths[0];

  SetMemoryLock();

  const int res = NModernApp::RunModernApp(g_hInstance, launchMode, initialPaths, nCmdShow);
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
