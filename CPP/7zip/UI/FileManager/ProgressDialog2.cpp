// ProgressDialog2.cpp

#include "StdAfx.h"

#ifdef Z7_OLD_WIN_SDK
#include <ShlGuid.h>
#endif

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/Clipboard.h"
#include "../../../Windows/ErrorMsg.h"

#include "../GUI/ExtractRes.h"

#include "LangUtils.h"

#include "DialogSize.h"
#include "ProgressDialog2.h"
#include "ProgressDialog2Res.h"

#ifndef Z7_SFX
#include "ModernTheme.h"
#include "ModernWin32Style.h"
#include "TaskCancelEvent.h"
#include "../Common/UiLang.h"
#endif

#ifdef ZIP7_DARKMODE
#include "../../../../DarkMode/lib/include/Darkmodelib.h"
#endif

using namespace NWindows;

extern HINSTANCE g_hInstance;
extern bool g_DisableUserQuestions;

static const UINT_PTR kTimerID = 3;
#ifndef Z7_SFX
static const UINT_PTR kAnimTimerID = 4;
#endif

static const UINT kCloseMessage = WM_APP + 1;
// we can't use WM_USER, since WM_USER can be used by standard Windows procedure for Dialog

static const UINT kTimerElapse =
  #ifdef UNDER_CE
  500
  #elif !defined(Z7_SFX)
  33
  #else
  200
  #endif
  ;

static const UINT kCreateDelay =
  #ifdef UNDER_CE
  2500
  #elif !defined(Z7_SFX)
  180
  #else
  500
  #endif
  ;

static const DWORD kPauseSleepTime = 100;

#ifdef Z7_LANG

static const UInt32 kLangIDs[] =
{
  IDT_PROGRESS_ELAPSED,
  IDT_PROGRESS_REMAINING,
  IDT_PROGRESS_TOTAL,
  IDT_PROGRESS_SPEED,
  IDT_PROGRESS_PROCESSED,
  IDT_PROGRESS_RATIO,
  IDT_PROGRESS_ERRORS,
  IDB_PROGRESS_BACKGROUND,
  IDB_PAUSE
};

static const UInt32 kLangIDs_Colon[] =
{
  IDT_PROGRESS_PACKED,
  IDT_PROGRESS_FILES
};

#endif


#define UNDEFINED_VAL         ((UInt64)(Int64)-1)
#define INIT_AS_UNDEFINED(v)  v = UNDEFINED_VAL;
#define IS_UNDEFINED_VAL(v)   ((v) == UNDEFINED_VAL)
#define IS_DEFINED_VAL(v)     ((v) != UNDEFINED_VAL)

CProgressSync::CProgressSync():
    _stopped(false),
    _paused(false),
    _filesProgressMode(false),
    _isDir(false),
    _totalBytes(UNDEFINED_VAL), _completedBytes(0),
    _totalFiles(UNDEFINED_VAL), _curFiles(0),
    _inSize(UNDEFINED_VAL),
    _outSize(UNDEFINED_VAL)
    {}

#ifndef Z7_SFX
class CParentTaskCancellation
{
  HANDLE _event;

public:
  CParentTaskCancellation(): _event(NULL)
  {
    wchar_t name[96];
    const DWORD size = ::GetEnvironmentVariableW(kTaskCancelEnv, name, Z7_ARRAY_SIZE(name));
    if (size && size < Z7_ARRAY_SIZE(name))
      _event = ::OpenEventW(SYNCHRONIZE, FALSE, name);
  }
  ~CParentTaskCancellation() { if (_event) ::CloseHandle(_event); }
  bool IsCancelled() const { return _event && ::WaitForSingleObject(_event, 0) == WAIT_OBJECT_0; }
};

static bool ParentCancelledTask()
{
  static const CParentTaskCancellation cancellation;
  return cancellation.IsCancelled();
}
#define CHECK_PARENT_STOP if (ParentCancelledTask()) return E_ABORT;
#else
#define CHECK_PARENT_STOP
#endif

#define CHECK_STOP  CHECK_PARENT_STOP if (_stopped) return E_ABORT; if (!_paused) return S_OK;
#define CRITICAL_LOCK NSynchronization::CCriticalSectionLock lock(_cs);

bool CProgressSync::Get_Paused()
{
  CRITICAL_LOCK
  return _paused;
}

HRESULT CProgressSync::CheckStop()
{
  for (;;)
  {
    {
      CRITICAL_LOCK
      CHECK_STOP
    }
    ::Sleep(kPauseSleepTime);
  }
}

void CProgressSync::Clear_Stop_Status()
{
  CRITICAL_LOCK
  if (_stopped)
    _stopped = false;
}

HRESULT CProgressSync::ScanProgress(UInt64 numFiles, UInt64 totalSize, const FString &fileName, bool isDir)
{
  {
    CRITICAL_LOCK
    _totalFiles = numFiles;
    _totalBytes = totalSize;
    _filePath = fs2us(fileName);
    _isDir = isDir;
    // _completedBytes = 0;
    CHECK_STOP
  }
  return CheckStop();
}

HRESULT CProgressSync::Set_NumFilesTotal(UInt64 val)
{
  {
    CRITICAL_LOCK
    _totalFiles = val;
    CHECK_STOP
  }
  return CheckStop();
}

void CProgressSync::Set_NumBytesTotal(UInt64 val)
{
  CRITICAL_LOCK
  _totalBytes = val;
}

void CProgressSync::Set_NumFilesCur(UInt64 val)
{
  CRITICAL_LOCK
  _curFiles = val;
}

HRESULT CProgressSync::Set_NumBytesCur(const UInt64 *val)
{
  {
    CRITICAL_LOCK
    if (val)
      _completedBytes = *val;
    CHECK_STOP
  }
  return CheckStop();
}

HRESULT CProgressSync::Set_NumBytesCur(UInt64 val)
{
  {
    CRITICAL_LOCK
    _completedBytes = val;
    CHECK_STOP
  }
  return CheckStop();
}

void CProgressSync::Set_Ratio(const UInt64 *inSize, const UInt64 *outSize)
{
  CRITICAL_LOCK
  if (inSize)
    _inSize = *inSize;
  if (outSize)
    _outSize = *outSize;
}

void CProgressSync::Set_TitleFileName(const UString &fileName)
{
  CRITICAL_LOCK
  _titleFileName = fileName;
}

void CProgressSync::Set_Status(const UString &s)
{
  CRITICAL_LOCK
  _status = s;
}

HRESULT CProgressSync::Set_Status2(const UString &s, const wchar_t *path, bool isDir)
{
  {
    CRITICAL_LOCK
    _status = s;
    if (path)
      _filePath = path;
    else
      _filePath.Empty();
    _isDir = isDir;
  }
  return CheckStop();
}

void CProgressSync::Set_FilePath(const wchar_t *path, bool isDir)
{
  CRITICAL_LOCK
  if (path)
    _filePath = path;
  else
    _filePath.Empty();
  _isDir = isDir;
}


void CProgressSync::AddError_Message(const wchar_t *message)
{
  CRITICAL_LOCK
  Messages.Add(message);
}

void CProgressSync::AddError_Message_Name(const wchar_t *message, const wchar_t *name)
{
  UString s;
  if (name && *name != 0)
    s += name;
  if (message && *message != 0)
  {
    if (!s.IsEmpty())
      s.Add_LF();
    s += message;
    if (!s.IsEmpty() && s.Back() == L'\n')
      s.DeleteBack();
  }
  AddError_Message(s);
}

void CProgressSync::AddError_Code_Name(HRESULT systemError, const wchar_t *name)
{
  UString s = NError::MyFormatMessage(systemError);
  if (systemError == 0)
    s = "Error";
  AddError_Message_Name(s, name);
}

CProgressDialog::CProgressDialog():
    _isDir(false),
    _wasCreated(false),
    _needClose(false),
    _errorsWereDisplayed(false),
    _waitCloseByCancelButton(false),
    _cancelWasPressed(false),
    _inCancelMessageBox(false),
    _externalCloseMessageWasReceived(false),
    _background(false),
    _completedSuccess(false),
    #ifndef Z7_SFX
    _modernDark(false),
    _detailsExpanded(false),
    _closingFade(false),
    _openTick(0),
    _closeFadeTick(0),
    _animFrac(0.0f),
    _shimmerPos(0.0f),
    _hoverBtn(0),
    _pressedBtn(0),
    #endif
    WaitMode(false),
    MessagesDisplayed(false),
    CompressingMode(true),
    ShowCompressionInfo(true),
    StayOnComplete(false),
    _numPostedMessages(0),
    _numAutoSizeMessages(0),
    _numMessages(0),
    _timer(0),
    IconID(-1),
    MainWindow(NULL)
{

  if (_dialogCreatedEvent.Create() != S_OK)
    throw 1334987;
  if (_createDialogEvent.Create() != S_OK)
    throw 1334987;
  // #ifdef __ITaskbarList3_INTERFACE_DEFINED__
  CoCreateInstance(CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, IID_ITaskbarList3, (void**)&_taskbarList);
  if (_taskbarList)
    _taskbarList->HrInit();
  // #endif
}

#ifndef Z7_SFX

CProgressDialog::~CProgressDialog()
{
  // #ifdef __ITaskbarList3_INTERFACE_DEFINED__
  SetTaskbarProgressState(TBPF_NOPROGRESS);
  // #endif
  AddToTitle(L"");
}
void CProgressDialog::AddToTitle(LPCWSTR s)
{
  if (MainWindow)
  {
    CWindow window(MainWindow);
    window.SetText((UString)s + MainTitle);
  }
}

#endif


void CProgressDialog::SetTaskbarProgressState()
{
  // #ifdef __ITaskbarList3_INTERFACE_DEFINED__
  if (_taskbarList && _hwndForTaskbar)
  {
    TBPFLAG tbpFlags;
    if (Sync.Get_Paused())
      tbpFlags = TBPF_PAUSED;
    else
      tbpFlags = _errorsWereDisplayed ? TBPF_ERROR: TBPF_NORMAL;
    SetTaskbarProgressState(tbpFlags);
  }
  // #endif
}

static const unsigned kTitleFileNameSizeLimit = 36;
static const unsigned kCurrentFileNameSizeLimit = 82;

static void ReduceString(UString &s, unsigned size)
{
  if (s.Len() <= size)
    return;
  s.Delete(size / 2, s.Len() - size);
  s.Insert(size / 2, L" ... ");
}

void CProgressDialog::EnableErrorsControls(bool enable)
{
  #ifdef Z7_SFX
  ShowItem_Bool(IDT_PROGRESS_ERRORS, enable);
  ShowItem_Bool(IDT_PROGRESS_ERRORS_VAL, enable);
  ShowItem_Bool(IDL_PROGRESS_MESSAGES, enable);
  #else
  ShowItem_Bool(IDL_PROGRESS_MESSAGES, enable);
  if (enable)
  {
    const int dpi = NModernWin32::GetDpiForWnd(*this);
    RECT wr;
    if (::GetWindowRect(*this, &wr))
    {
      const int minH = NModernWin32::ScalePx(340, dpi);
      if (wr.bottom - wr.top < minH)
      {
        ::SetWindowPos(*this, NULL, 0, 0, wr.right - wr.left, minH,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ComputeModernLayout(wr.right - wr.left, minH, dpi);
      }
    }
    ::ShowWindow(_messageList, SW_SHOW);
    ::InvalidateRect(*this, NULL, FALSE);
  }
  #endif
}

bool CProgressDialog::OnInit()
{
  _hwndForTaskbar = MainWindow;
  if (!_hwndForTaskbar)
    _hwndForTaskbar = GetParent();
  if (!_hwndForTaskbar)
    _hwndForTaskbar = *this;

  INIT_AS_UNDEFINED(_progressBar_Range)
  INIT_AS_UNDEFINED(_progressBar_Pos)

  INIT_AS_UNDEFINED(_prevPercentValue)
  INIT_AS_UNDEFINED(_prevElapsedSec)
  INIT_AS_UNDEFINED(_prevRemainingSec)

  INIT_AS_UNDEFINED(_prevSpeed)
  _prevSpeed_MoveBits = 0;
  
  _prevTime = ::GetTickCount();
  _elapsedTime = 0;

  INIT_AS_UNDEFINED(_totalBytes_Prev)
  INIT_AS_UNDEFINED(_processed_Prev)
  INIT_AS_UNDEFINED(_packed_Prev)
  INIT_AS_UNDEFINED(_ratio_Prev)
  
  _filesStr_Prev.Empty();
  _filesTotStr_Prev.Empty();

  m_ProgressBar.Attach(GetItem(IDC_PROGRESS1));
  _messageList.Attach(GetItem(IDL_PROGRESS_MESSAGES));
  _messageList.SetUnicodeFormat();
  _messageList.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT);

  _wasCreated = true;
  _dialogCreatedEvent.Set();

  #ifdef Z7_LANG
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  LangSetDlgItems_Colon(*this, kLangIDs_Colon, Z7_ARRAY_SIZE(kLangIDs_Colon));
  #endif

  CWindow window(GetItem(IDB_PROGRESS_BACKGROUND));
  window.GetText(_background_String);
  _backgrounded_String = _background_String;
  _backgrounded_String.RemoveChar(L'&');

  window = GetItem(IDB_PAUSE);
  window.GetText(_pause_String);

  LangString(IDS_PROGRESS_FOREGROUND, _foreground_String);
  LangString(IDS_CONTINUE, _continue_String);
  LangString(IDS_PROGRESS_PAUSED, _paused_String);

  SetText(_title);
  SetPauseText();
  SetPriorityText();

  _messageList.InsertColumn(0, L"", 40);
  _messageList.InsertColumn(1, L"", 460);
  _messageList.SetColumnWidthAuto(0);
  _messageList.SetColumnWidthAuto(1);

  EnableErrorsControls(false);

  GetItemSizes(IDCANCEL, _buttonSizeX, _buttonSizeY);
  _numReduceSymbols = kCurrentFileNameSizeLimit;
  NormalizeSize(true);

  if (!ShowCompressionInfo)
  {
    HideItem(IDT_PROGRESS_PACKED);
    HideItem(IDT_PROGRESS_PACKED_VAL);
    HideItem(IDT_PROGRESS_RATIO);
    HideItem(IDT_PROGRESS_RATIO_VAL);
  }

  if (IconID >= 0)
  {
    HICON icon = LoadIcon(g_hInstance, MAKEINTRESOURCE(IconID));
    // SetIcon(ICON_SMALL, icon);
    SetIcon(ICON_BIG, icon);
  }

  #ifndef Z7_SFX
  {
    NModernWin32::EnsureGdiPlus();
    _modernDark = NModernWin32::ResolveDarkMode();
    _detailsExpanded = false;
    _closingFade = false;
    _openTick = ::GetTickCount();
    _closeFadeTick = 0;
    _animFrac = 0.0f;
    _shimmerPos = 0.0f;
    _hoverBtn = 0;
    _pressedBtn = 0;

    // Borderless rounded Win11 Mica chrome + layered alpha for smooth fade-in / fade-out
    LONG_PTR st = ::GetWindowLongPtrW(*this, GWL_STYLE);
    st &= ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME);
    st |= WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
    ::SetWindowLongPtrW(*this, GWL_STYLE, st);
    LONG_PTR ex = ::GetWindowLongPtrW(*this, GWL_EXSTYLE);
    ex |= WS_EX_LAYERED;
    ::SetWindowLongPtrW(*this, GWL_EXSTYLE, ex);
    ::SetLayeredWindowAttributes(*this, 0, 0, LWA_ALPHA);
    NModernWin32::ApplyWin11Frame(*this, _modernDark);

    const UINT hideIds[] = {
      IDT_PROGRESS_ELAPSED,   IDT_PROGRESS_ELAPSED_VAL,
      IDT_PROGRESS_REMAINING, IDT_PROGRESS_REMAINING_VAL,
      IDT_PROGRESS_FILES,     IDT_PROGRESS_FILES_VAL,
      IDT_PROGRESS_FILES_TOTAL,
      IDT_PROGRESS_ERRORS,    IDT_PROGRESS_ERRORS_VAL,
      IDT_PROGRESS_TOTAL,     IDT_PROGRESS_TOTAL_VAL,
      IDT_PROGRESS_SPEED,     IDT_PROGRESS_SPEED_VAL,
      IDT_PROGRESS_PROCESSED, IDT_PROGRESS_PROCESSED_VAL,
      IDT_PROGRESS_PACKED,    IDT_PROGRESS_PACKED_VAL,
      IDT_PROGRESS_RATIO,     IDT_PROGRESS_RATIO_VAL,
      IDT_PROGRESS_STATUS,    IDT_PROGRESS_FILE_NAME,
      IDC_PROGRESS1,
      IDB_PROGRESS_BACKGROUND, IDB_PAUSE, IDCANCEL
    };
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(hideIds); i++)
      HideItem((int)hideIds[i]);

    const int dpi = NModernWin32::GetDpiForWnd(*this);
    const int w = NModernWin32::ScalePx(468, dpi);
    const int h = NModernWin32::ScalePx(232, dpi);
    RECT workArea = { 0, 0, 1280, 800 };
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int x = workArea.left + (workArea.right - workArea.left - w) / 2;
    int y = workArea.top + (workArea.bottom - workArea.top - h) / 2;
    HWND parent = GetParent();
    if (parent && ::IsWindowVisible(parent))
    {
      RECT pr;
      if (::GetWindowRect(parent, &pr))
      {
        x = pr.left + (pr.right - pr.left - w) / 2;
        y = pr.top + (pr.bottom - pr.top - h) / 2;
      }
    }
    ::SetWindowPos(*this, NULL, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
    ComputeModernLayout(w, h, dpi);
    SetTimer(kAnimTimerID, 16); // 60fps silky animation timer
  }
  #endif

  _timer = SetTimer(kTimerID, kTimerElapse);
  #ifdef UNDER_CE
  Foreground();
  #endif

  CheckNeedClose();

  SetTaskbarProgressState();

  return CModalDialog::OnInit();
}

static const UINT kIDs[] =
{
  IDT_PROGRESS_ELAPSED,   IDT_PROGRESS_ELAPSED_VAL,
  IDT_PROGRESS_REMAINING, IDT_PROGRESS_REMAINING_VAL,
  IDT_PROGRESS_FILES,     IDT_PROGRESS_FILES_VAL,
  0,                      IDT_PROGRESS_FILES_TOTAL,
  IDT_PROGRESS_ERRORS,    IDT_PROGRESS_ERRORS_VAL,
  
  IDT_PROGRESS_TOTAL,     IDT_PROGRESS_TOTAL_VAL,
  IDT_PROGRESS_SPEED,     IDT_PROGRESS_SPEED_VAL,
  IDT_PROGRESS_PROCESSED, IDT_PROGRESS_PROCESSED_VAL,
  IDT_PROGRESS_PACKED,    IDT_PROGRESS_PACKED_VAL,
  IDT_PROGRESS_RATIO,     IDT_PROGRESS_RATIO_VAL
};

bool CProgressDialog::OnSize(WPARAM /* wParam */, int xSize, int ySize)
{
  #ifndef Z7_SFX
  {
    const int dpi = NModernWin32::GetDpiForWnd(*this);
    ComputeModernLayout(xSize, ySize, dpi);
    const int pad = NModernWin32::ScalePx(20, dpi);
    const int msgTop = NModernWin32::ScalePx(224, dpi);
    const int btnH = NModernWin32::ScalePx(30, dpi);
    const int msgH = ySize - pad - btnH - NModernWin32::ScalePx(12, dpi) - msgTop;
    if (msgH > 20 && _errorsWereDisplayed)
      _messageList.Move(pad, msgTop, xSize - pad * 2, msgH);
    ::InvalidateRect(*this, NULL, FALSE);
    return false;
  }
  #else
  int sY;
  int sStep;
  int mx, my;
  {
    RECT r;
    GetClientRectOfItem(IDT_PROGRESS_ELAPSED, r);
    mx = r.left;
    my = r.top;
    sY = RECT_SIZE_Y(r);
    GetClientRectOfItem(IDT_PROGRESS_REMAINING, r);
    sStep = r.top - my;
  }

  InvalidateRect(NULL);

  const int xSizeClient = xSize - mx * 2;

  {
    unsigned i;
    for (i = 800; i > 40; i = i * 9 / 10)
      if (Units_To_Pixels_X((int)i) <= xSizeClient)
        break;
    _numReduceSymbols = i / 4;
  }

  int yPos = ySize - my - _buttonSizeY;

  ChangeSubWindowSizeX(GetItem(IDT_PROGRESS_STATUS), xSize - mx * 2);
  ChangeSubWindowSizeX(GetItem(IDT_PROGRESS_FILE_NAME), xSize - mx * 2);
  ChangeSubWindowSizeX(GetItem(IDC_PROGRESS1), xSize - mx * 2);

  int bSizeX = _buttonSizeX;
  int mx2 = mx;
  for (;; mx2--)
  {
    const int bSize2 = bSizeX * 3 + mx2 * 2;
    if (bSize2 <= xSizeClient)
      break;
    if (mx2 < 5)
    {
      bSizeX = (xSizeClient - mx2 * 2) / 3;
      break;
    }
  }
  if (bSizeX < 2)
    bSizeX = 2;

  {
    RECT r;
    GetClientRectOfItem(IDL_PROGRESS_MESSAGES, r);
    const int y = r.top;
    int ySize2 = yPos - my - y;
    const int kMinYSize = _buttonSizeY + _buttonSizeY * 3 / 4;
    int xx = xSize - mx * 2;
    if (ySize2 < kMinYSize)
    {
      ySize2 = kMinYSize;
      if (xx > bSizeX * 2)
        xx -= bSizeX;
    }

    _messageList.Move(mx, y, xx, ySize2);
  }

  {
    int xPos = xSize - mx;
    xPos -= bSizeX;
    MoveItem(IDCANCEL, xPos, yPos, bSizeX, _buttonSizeY);
    xPos -= (mx2 + bSizeX);
    MoveItem(IDB_PAUSE, xPos, yPos, bSizeX, _buttonSizeY);
    xPos -= (mx2 + bSizeX);
    MoveItem(IDB_PROGRESS_BACKGROUND, xPos, yPos, bSizeX, _buttonSizeY);
  }

  int valueSize;
  int labelSize;
  int padSize;

  labelSize = Units_To_Pixels_X(MY_PROGRESS_LABEL_UNITS_MIN);
  valueSize = Units_To_Pixels_X(MY_PROGRESS_VAL_UNITS);
  padSize = Units_To_Pixels_X(MY_PROGRESS_PAD_UNITS);
  const int requiredSize = (labelSize + valueSize) * 2 + padSize;

  int gSize;
  {
    if (requiredSize < xSizeClient)
    {
      const int incr = (xSizeClient - requiredSize) / 3;
      labelSize += incr;
    }
    else
      labelSize = (xSizeClient - valueSize * 2 - padSize) / 2;
    if (labelSize < 0)
      labelSize = 0;

    gSize = labelSize + valueSize;
    padSize = xSizeClient - gSize * 2;
  }

  labelSize = gSize - valueSize;

  yPos = my;
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kIDs); i += 2)
  {
    int x = mx;
    const unsigned kNumColumn1Items = 5 * 2;
    if (i >= kNumColumn1Items)
    {
      if (i == kNumColumn1Items)
        yPos = my;
      x = mx + gSize + padSize;
    }
    if (kIDs[i] != 0)
    MoveItem(kIDs[i], x, yPos, labelSize, sY);
    MoveItem(kIDs[i + 1], x + labelSize, yPos, valueSize, sY);
    yPos += sStep;
  }
  return false;
  #endif
}

void CProgressDialog::OnCancel() { Sync.Set_Stopped(true); }
void CProgressDialog::OnOK() { }

void CProgressDialog::SetProgressRange(UInt64 range)
{
  if (range == _progressBar_Range)
    return;
  _progressBar_Range = range;
  INIT_AS_UNDEFINED(_progressBar_Pos)
  _progressConv.Init(range);
  m_ProgressBar.SetRange32(0, _progressConv.Count(range));
}

void CProgressDialog::SetProgressPos(UInt64 pos)
{
  if (pos >= _progressBar_Range ||
      pos <= _progressBar_Pos ||
      pos - _progressBar_Pos >= (_progressBar_Range >> 10))
  {
    m_ProgressBar.SetPos(_progressConv.Count(pos));
    // #ifdef __ITaskbarList3_INTERFACE_DEFINED__
    if (_taskbarList && _hwndForTaskbar)
      _taskbarList->SetProgressValue(_hwndForTaskbar, pos, _progressBar_Range);
    // #endif
    _progressBar_Pos = pos;
  }
}

#define UINT_TO_STR_2(val) { s[0] = (wchar_t)('0' + (val) / 10); s[1] = (wchar_t)('0' + (val) % 10); s += 2; }

void GetTimeString(UInt64 timeValue, wchar_t *s);
void GetTimeString(UInt64 timeValue, wchar_t *s)
{
  UInt64 hours = timeValue / 3600;
  UInt32 seconds = (UInt32)(timeValue - hours * 3600);
  UInt32 minutes = seconds / 60;
  seconds %= 60;
  if (hours > 99)
  {
    ConvertUInt64ToString(hours, s);
    for (; *s != 0; s++);
  }
  else
  {
    UInt32 hours32 = (UInt32)hours;
    UINT_TO_STR_2(hours32)
  }
  *s++ = ':'; UINT_TO_STR_2(minutes)
  *s++ = ':'; UINT_TO_STR_2(seconds)
  *s = 0;
}

static void ConvertSizeToString(UInt64 v, wchar_t *s)
{
  Byte c = 0;
       if (v >= ((UInt64)100000 << 20)) { v >>= 30; c = 'G'; }
  else if (v >= ((UInt64)100000 << 10)) { v >>= 20; c = 'M'; }
  else if (v >= ((UInt64)100000 <<  0)) { v >>= 10; c = 'K'; }
  ConvertUInt64ToString(v, s);
  if (c != 0)
  {
    s += MyStringLen(s);
    *s++ = ' ';
    *s++ = c;
    *s++ = 'B';
    *s++ = 0;
  }
}

void CProgressDialog::ShowSize(unsigned id, UInt64 val, UInt64 &prev)
{
  if (val == prev)
    return;
  prev = val;
  wchar_t s[40];
  s[0] = 0;
  if (IS_DEFINED_VAL(val))
    ConvertSizeToString(val, s);
  SetItemText(id, s);
}

static void GetChangedString(const UString &newStr, UString &prevStr, bool &hasChanged)
{
  hasChanged = !(prevStr == newStr);
  if (hasChanged)
    prevStr = newStr;
}

static unsigned GetPower32(UInt32 val)
{
  const unsigned kStart = 32;
  UInt32 mask = ((UInt32)1 << (kStart - 1));
  for (unsigned i = kStart;; i--)
  {
    if (i == 0 || (val & mask) != 0)
      return i;
    mask >>= 1;
  }
}

static unsigned GetPower64(UInt64 val)
{
  UInt32 high = (UInt32)(val >> 32);
  if (high == 0)
    return GetPower32((UInt32)val);
  return GetPower32(high) + 32;
}

static UInt64 MyMultAndDiv(UInt64 mult1, UInt64 mult2, UInt64 divider)
{
  unsigned pow1 = GetPower64(mult1);
  unsigned pow2 = GetPower64(mult2);
  while (pow1 + pow2 > 64)
  {
    if (pow1 > pow2) { pow1--; mult1 >>= 1; }
    else             { pow2--; mult2 >>= 1; }
    divider >>= 1;
  }
  UInt64 res = mult1 * mult2;
  if (divider != 0)
    res /= divider;
  return res;
}

void CProgressDialog::UpdateStatInfo(bool showAll)
{
  UInt64 total, completed, totalFiles, completedFiles, inSize, outSize;
  bool filesProgressMode;

  bool titleFileName_Changed;
  bool curFilePath_Changed;
  bool status_Changed;
  unsigned numErrors;
  {
    NSynchronization::CCriticalSectionLock lock(Sync._cs);
    total = Sync._totalBytes;
    completed = Sync._completedBytes;
    totalFiles = Sync._totalFiles;
    completedFiles = Sync._curFiles;
    inSize = Sync._inSize;
    outSize = Sync._outSize;
    filesProgressMode = Sync._filesProgressMode;

    GetChangedString(Sync._titleFileName, _titleFileName, titleFileName_Changed);
    GetChangedString(Sync._filePath, _filePath, curFilePath_Changed);
    GetChangedString(Sync._status, _status, status_Changed);
    if (_isDir != Sync._isDir)
    {
      curFilePath_Changed = true;
      _isDir = Sync._isDir;
    }
    numErrors = Sync.Messages.Size();
  }

  UInt32 curTime = ::GetTickCount();

  const UInt64 progressTotal = filesProgressMode ? totalFiles : total;
  const UInt64 progressCompleted = filesProgressMode ? completedFiles : completed;
  {
    if (IS_UNDEFINED_VAL(progressTotal))
    {
      // SetPos(0);
      // SetRange(progressCompleted);
    }
    else
    {
      if (_progressBar_Pos != 0 || progressCompleted != 0 ||
          (_progressBar_Range == 0 && progressTotal != 0))
      {
        SetProgressRange(progressTotal);
        SetProgressPos(progressCompleted);
      }
    }
  }

  ShowSize(IDT_PROGRESS_TOTAL_VAL, total, _totalBytes_Prev);

  _elapsedTime += (curTime - _prevTime);
  _prevTime = curTime;
  UInt64 elapsedSec = _elapsedTime / 1000;
  bool elapsedChanged = false;
  if (elapsedSec != _prevElapsedSec)
  {
    _prevElapsedSec = elapsedSec;
    elapsedChanged = true;
    wchar_t s[40];
    GetTimeString(elapsedSec, s);
    SetItemText(IDT_PROGRESS_ELAPSED_VAL, s);
  }

  bool needSetTitle = false;
  if (elapsedChanged || showAll)
  {
    if (numErrors > _numPostedMessages)
    {
      UpdateMessagesDialog();
      wchar_t s[32];
      ConvertUInt64ToString(numErrors, s);
      SetItemText(IDT_PROGRESS_ERRORS_VAL, s);
      if (!_errorsWereDisplayed)
      {
        _errorsWereDisplayed = true;
        EnableErrorsControls(true);
        SetTaskbarProgressState();
      }
    }

    if (progressCompleted != 0)
    {
      if (IS_UNDEFINED_VAL(progressTotal))
      {
        if (IS_DEFINED_VAL(_prevRemainingSec))
        {
          INIT_AS_UNDEFINED(_prevRemainingSec)
          SetItemText(IDT_PROGRESS_REMAINING_VAL, L"");
        }
      }
      else
      {
        UInt64 remainingTime = 0;
        if (progressCompleted < progressTotal)
          remainingTime = MyMultAndDiv(_elapsedTime, progressTotal - progressCompleted, progressCompleted);
        UInt64 remainingSec = remainingTime / 1000;
        if (remainingSec != _prevRemainingSec)
        {
          _prevRemainingSec = remainingSec;
          wchar_t s[40];
          GetTimeString(remainingSec, s);
          SetItemText(IDT_PROGRESS_REMAINING_VAL, s);
        }
      }
      {
        const UInt64 elapsedTime = (_elapsedTime == 0) ? 1 : _elapsedTime;
        // 22.02: progressCompleted can be for number of files
        UInt64 v = (completed * 1000) / elapsedTime;
        Byte c = 0;
        unsigned moveBits = 0;
             if (v >= ((UInt64)10000 << 10)) { moveBits = 20; c = 'M'; }
        else if (v >= ((UInt64)10000 <<  0)) { moveBits = 10; c = 'K'; }
        v >>= moveBits;
        if (moveBits != _prevSpeed_MoveBits || v != _prevSpeed)
        {
          _prevSpeed_MoveBits = moveBits;
          _prevSpeed = v;
          wchar_t s[40];
          ConvertUInt64ToString(v, s);
          unsigned pos = MyStringLen(s);
          s[pos++] = ' ';
          if (moveBits != 0)
            s[pos++] = c;
          s[pos++] = 'B';
          s[pos++] = '/';
          s[pos++] = 's';
          s[pos++] = 0;
          SetItemText(IDT_PROGRESS_SPEED_VAL, s);
        }
      }
    }

    {
      UInt64 percent = 0;
      {
        if (IS_DEFINED_VAL(progressTotal))
        {
          percent = progressCompleted * 100;
          if (progressTotal != 0)
            percent /= progressTotal;
        }
      }
      if (percent != _prevPercentValue)
      {
        _prevPercentValue = percent;
        needSetTitle = true;
      }
    }
    
    {
      wchar_t s[64];
      
      ConvertUInt64ToString(completedFiles, s);
      if (_filesStr_Prev != s)
      {
        _filesStr_Prev = s;
        SetItemText(IDT_PROGRESS_FILES_VAL, s);
      }
      
      s[0] = 0;
      if (IS_DEFINED_VAL(totalFiles))
      {
        MyStringCopy(s, L" / ");
        ConvertUInt64ToString(totalFiles, s + MyStringLen(s));
      }
      if (_filesTotStr_Prev != s)
      {
        _filesTotStr_Prev = s;
        SetItemText(IDT_PROGRESS_FILES_TOTAL, s);
      }
    }
    
    const UInt64 packSize   = CompressingMode ? outSize : inSize;
    const UInt64 unpackSize = CompressingMode ? inSize : outSize;

    if (IS_UNDEFINED_VAL(unpackSize) &&
        IS_UNDEFINED_VAL(packSize))
    {
      ShowSize(IDT_PROGRESS_PROCESSED_VAL, completed, _processed_Prev);
      ShowSize(IDT_PROGRESS_PACKED_VAL, UNDEFINED_VAL, _packed_Prev);
    }
    else
    {
      ShowSize(IDT_PROGRESS_PROCESSED_VAL, unpackSize, _processed_Prev);
      ShowSize(IDT_PROGRESS_PACKED_VAL, packSize, _packed_Prev);
      
      if (IS_DEFINED_VAL(packSize) &&
          IS_DEFINED_VAL(unpackSize) &&
          unpackSize != 0)
      {
        wchar_t s[32];
        const UInt64 ratio = packSize * 100 / unpackSize;
        if (_ratio_Prev != ratio)
        {
          _ratio_Prev = ratio;
          wchar_t *dest = ConvertUInt64ToString(ratio, s);
          dest[0] = '%';
          dest[1] = 0;
          SetItemText(IDT_PROGRESS_RATIO_VAL, s);
        }
      }
    }
  }

  if (needSetTitle || titleFileName_Changed)
    SetTitleText();

  if (status_Changed)
  {
    UString s = _status;
    ReduceString(s, _numReduceSymbols);
    SetItemText(IDT_PROGRESS_STATUS, s);
  }

  if (curFilePath_Changed)
  {
    UString s1, s2;
    if (_isDir)
      s1 = _filePath;
    else
    {
      int slashPos = _filePath.ReverseFind_PathSepar();
      if (slashPos >= 0)
      {
        s1.SetFrom(_filePath, (unsigned)(slashPos + 1));
        s2 = _filePath.Ptr((unsigned)(slashPos + 1));
      }
      else
        s2 = _filePath;
    }
    ReduceString(s1, _numReduceSymbols);
    ReduceString(s2, _numReduceSymbols);
    s1.Add_LF();
    s1 += s2;
    SetItemText(IDT_PROGRESS_FILE_NAME, s1);
  }

  #ifndef Z7_SFX
  {
    // Update percent smoothly on every 33ms tick and repaint upper Bandizip canvas.
    if (IS_DEFINED_VAL(progressTotal) && progressTotal != 0)
    {
      const UInt64 pct = (progressCompleted >= progressTotal)
          ? 100u : (progressCompleted * 100u / progressTotal);
      if (pct != _prevPercentValue)
      {
        _prevPercentValue = pct;
        SetTitleText();
      }
    }
    RECT rc;
    if (::GetClientRect(*this, &rc))
    {
      const UINT dpi = NModernUI::GetDpiForHwnd(*this);
      rc.bottom = NModernUI::ScaleDip(122, dpi);
      ::InvalidateRect(*this, &rc, FALSE);
    }
  }
  #endif
}

bool CProgressDialog::OnTimer(WPARAM timerID, LPARAM /* callback */)
{
  #ifndef Z7_SFX
  if (timerID == kAnimTimerID)
  {
    const DWORD now = ::GetTickCount();
    // Smooth fade-in over 120ms
    if (!_closingFade)
    {
      const DWORD dt = now - _openTick;
      BYTE alpha = (dt >= 120) ? 255 : (BYTE)((dt * 255) / 120);
      ::SetLayeredWindowAttributes(*this, 0, alpha, LWA_ALPHA);
    }
    else
    {
      // 250ms emerald completion hold + 150ms smooth fade-out
      const DWORD dt = now - _closeFadeTick;
      if (dt >= 400)
      {
        KillTimer(kAnimTimerID);
        End(0);
        return true;
      }
      if (dt > 250)
      {
        BYTE alpha = (BYTE)(255 - ((dt - 250) * 255) / 150);
        ::SetLayeredWindowAttributes(*this, 0, alpha, LWA_ALPHA);
      }
      else
      {
        ::SetLayeredWindowAttributes(*this, 0, 255, LWA_ALPHA);
      }
    }

    float target = 0.0f;
    if (_completedSuccess || _closingFade)
      target = 1.0f;
    else if (IS_DEFINED_VAL(_progressBar_Range) && _progressBar_Range > 0 && IS_DEFINED_VAL(_progressBar_Pos))
      target = (float)((double)_progressBar_Pos / (double)_progressBar_Range);
    else if (IS_DEFINED_VAL(_prevPercentValue))
      target = (float)((double)_prevPercentValue / 100.0);
    if (target < 0.0f) target = 0.0f;
    if (target > 1.0f) target = 1.0f;

    _animFrac += (target - _animFrac) * 0.22f;
    if (target == 1.0f && _animFrac > 0.992f) _animFrac = 1.0f;

    if (!Sync.Get_Paused() && !_completedSuccess && !_closingFade)
    {
      _shimmerPos += 0.025f;
      if (_shimmerPos > 1.6f) _shimmerPos = -0.6f;
    }

    ::InvalidateRect(*this, NULL, FALSE);
    return true;
  }
  #else
  (void)timerID;
  #endif
  if (Sync.Get_Paused())
    return true;
  CheckNeedClose();
  UpdateStatInfo(false);
  return true;
}

struct CWaitCursor
{
  HCURSOR _waitCursor;
  HCURSOR _oldCursor;
  CWaitCursor()
  {
    _waitCursor = LoadCursor(NULL, IDC_WAIT);
    if (_waitCursor != NULL)
      _oldCursor = SetCursor(_waitCursor);
  }
  ~CWaitCursor()
  {
    if (_waitCursor != NULL)
      SetCursor(_oldCursor);
  }
};

INT_PTR CProgressDialog::Create(const UString &title, NWindows::CThread &thread, HWND wndParent)
{
  INT_PTR res = 0;
  try
  {
    if (WaitMode)
    {
      CWaitCursor waitCursor;
      HANDLE h[] = { thread, _createDialogEvent };
      
      const DWORD res2 = WaitForMultipleObjects(Z7_ARRAY_SIZE(h), h, FALSE, kCreateDelay);
      if (res2 == WAIT_OBJECT_0 && !Sync.ThereIsMessage())
        return 0;
    }
    _title = title;
    BIG_DIALOG_SIZE(360, 192);
    res = CModalDialog::Create(SIZED_DIALOG(IDD_PROGRESS), wndParent);
  }
  catch(...)
  {
    _wasCreated = true;
    _dialogCreatedEvent.Set();
  }
  thread.Wait_Close();
  if (!MessagesDisplayed)
  if (!g_DisableUserQuestions)
  {
#ifdef ZIP7_DARKMODE
    dmlib::darkMessageBoxW(wndParent, L"Progress Error", L"7-Zip", MB_ICONERROR);
#else
    MessageBoxW(wndParent, L"Progress Error", L"7-Zip", MB_ICONERROR);
#endif
  }
  return res;
}

bool CProgressDialog::OnExternalCloseMessage()
{
  // it doesn't work if there is MessageBox.
  // #ifdef __ITaskbarList3_INTERFACE_DEFINED__
  SetTaskbarProgressState(TBPF_NOPROGRESS);
  // #endif
  // AddToTitle(L"Finished ");
  // SetText(L"Finished2 ");

  UpdateStatInfo(true);
  
  SetItemText(IDCANCEL, LangString(IDS_CLOSE));
  ::SendMessage(GetItem(IDCANCEL), BM_SETSTYLE, BS_DEFPUSHBUTTON, MAKELPARAM(TRUE, 0));
  HideItem(IDB_PROGRESS_BACKGROUND);
  HideItem(IDB_PAUSE);

  ProcessWasFinished_GuiVirt();

  bool thereAreMessages;
  CProgressFinalMessage fm;
  {
    NSynchronization::CCriticalSectionLock lock(Sync._cs);
    thereAreMessages = !Sync.Messages.IsEmpty();
    fm = Sync.FinalMessage;
  }

  if (!fm.ErrorMessage.Message.IsEmpty())
  {
    MessagesDisplayed = true;
    if (fm.ErrorMessage.Title.IsEmpty())
      fm.ErrorMessage.Title = "UnlockZip";
    if (!g_DisableUserQuestions)
    { 
#ifdef ZIP7_DARKMODE
      dmlib::darkMessageBoxW(*this, fm.ErrorMessage.Message, fm.ErrorMessage.Title, MB_ICONERROR);
#else
      MessageBoxW(*this, fm.ErrorMessage.Message, fm.ErrorMessage.Title, MB_ICONERROR);
#endif
    }
  }
  else if (!thereAreMessages)
  {
    MessagesDisplayed = true;

    if (!fm.OkMessage.Message.IsEmpty())
    {
      if (fm.OkMessage.Title.IsEmpty())
        fm.OkMessage.Title = "UnlockZip";
      if (!g_DisableUserQuestions)
      {
#ifdef ZIP7_DARKMODE
        dmlib::darkMessageBoxW(*this, fm.OkMessage.Message, fm.OkMessage.Title, MB_OK);
#else
        MessageBoxW(*this, fm.OkMessage.Message, fm.OkMessage.Title, MB_OK);
#endif
      }
    }
    #ifndef Z7_SFX
    else if (StayOnComplete && !_cancelWasPressed && !CompressingMode)
    {
      _completedSuccess = true;
      _prevPercentValue = 100u;
      if (IS_DEFINED_VAL(_progressBar_Range) && _progressBar_Range > 0)
        _progressBar_Pos = _progressBar_Range;
      _status = NUiLang::Tr(L"Extraction complete", L"\x89E3\x538B\x5B8C\x6210");
      SetText(_status);
      _waitCloseByCancelButton = true;
      if (!CompleteOpenDir.IsEmpty())
      {
        ShowItem_Bool(IDB_PAUSE, true);
        SetItemText(IDB_PAUSE, NUiLang::Tr(L"Open Folder", L"\x6253\x5F00\x76EE\x5F55"));
      }
      ::InvalidateRect(*this, NULL, TRUE);
      return true;
    }
    #endif
  }

  if (!g_DisableUserQuestions)
  if (thereAreMessages && !_cancelWasPressed)
  {
    _waitCloseByCancelButton = true;
    UpdateMessagesDialog();
    return true;
  }

  #ifndef Z7_SFX
  if (!_cancelWasPressed && !thereAreMessages && fm.ErrorMessage.Message.IsEmpty() && fm.OkMessage.Message.IsEmpty())
  {
    _completedSuccess = true;
    _prevPercentValue = 100u;
    _animFrac = 1.0f;
    _closingFade = true;
    _closeFadeTick = ::GetTickCount();
    ::InvalidateRect(*this, NULL, FALSE);
    return true;
  }
  #endif
  End(0);
  return true;
}

#ifndef Z7_SFX
void CProgressDialog::ComputeModernLayout(int w, int h, int dpi)
{
  const int pad = NModernWin32::ScalePx(20, dpi);
  const int topBtn = NModernWin32::ScalePx(28, dpi);
  const int topY = NModernWin32::ScalePx(10, dpi);
  _rcClose = { w - pad - topBtn, topY, w - pad, topY + topBtn };
  _rcMin   = { _rcClose.left - NModernWin32::ScalePx(4, dpi) - topBtn, topY, _rcClose.left - NModernWin32::ScalePx(4, dpi), topY + topBtn };

  const int btnH = NModernWin32::ScalePx(30, dpi);
  const int btnY = h - NModernWin32::ScalePx(18, dpi) - btnH;
  const int gap = NModernWin32::ScalePx(8, dpi);
  const int bCancelW = NModernWin32::ScalePx(72, dpi);
  const int bPauseW  = NModernWin32::ScalePx(74, dpi);
  const int bBgW     = NModernWin32::ScalePx(68, dpi);
  const int bDetW    = NModernWin32::ScalePx(76, dpi);

  _rcCancel  = { w - pad - bCancelW, btnY, w - pad, btnY + btnH };
  _rcPause   = { _rcCancel.left - gap - bPauseW, btnY, _rcCancel.left - gap, btnY + btnH };
  _rcBg      = { _rcPause.left - gap - bBgW, btnY, _rcPause.left - gap, btnY + btnH };
  _rcDetails = { pad, btnY, pad + bDetW, btnY + btnH };
}

int CProgressDialog::HitTestModernBtn(int x, int y) const
{
  POINT pt = { x, y };
  if (::PtInRect(&_rcClose, pt)) return 2;
  if (::PtInRect(&_rcMin, pt)) return 1;
  if (::PtInRect(&_rcDetails, pt)) return 3;
  if (!_completedSuccess && !_closingFade && ::PtInRect(&_rcBg, pt)) return 4;
  if (!_closingFade && ::PtInRect(&_rcPause, pt)) return 5;
  if (!_closingFade && ::PtInRect(&_rcCancel, pt)) return 6;
  return 0;
}

void CProgressDialog::ResizeForDetails()
{
  const int dpi = NModernWin32::GetDpiForWnd(*this);
  RECT wr;
  if (!::GetWindowRect(*this, &wr)) return;
  const int w = wr.right - wr.left;
  const int h = NModernWin32::ScalePx(_detailsExpanded ? 310 : 232, dpi);
  ::SetWindowPos(*this, NULL, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
  ComputeModernLayout(w, h, dpi);
  ::InvalidateRect(*this, NULL, FALSE);
}
#endif

bool CProgressDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
    #ifndef Z7_SFX
    case WM_ERASEBKGND:
      return true;

    case WM_NCHITTEST:
    {
      POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
      ::ScreenToClient(*this, &pt);
      const int dpi = NModernWin32::GetDpiForWnd(*this);
      if (pt.y < NModernWin32::ScalePx(46, dpi) && HitTestModernBtn(pt.x, pt.y) == 0)
      {
        ::SetWindowLongPtrW(*this, DWLP_MSGRESULT, HTCAPTION);
        return true;
      }
      return false;
    }

    case WM_MOUSEMOVE:
    {
      const int x = (int)(short)LOWORD(lParam);
      const int y = (int)(short)HIWORD(lParam);
      const int hit = HitTestModernBtn(x, y);
      if (hit != _hoverBtn)
      {
        _hoverBtn = hit;
        ::InvalidateRect(*this, NULL, FALSE);
      }
      TRACKMOUSEEVENT tme;
      tme.cbSize = sizeof(tme);
      tme.dwFlags = TME_LEAVE;
      tme.hwndTrack = *this;
      tme.dwHoverTime = 0;
      ::TrackMouseEvent(&tme);
      return true;
    }

    case WM_MOUSELEAVE:
    {
      if (_hoverBtn != 0 || _pressedBtn != 0)
      {
        _hoverBtn = 0;
        _pressedBtn = 0;
        ::InvalidateRect(*this, NULL, FALSE);
      }
      return true;
    }

    case WM_LBUTTONDOWN:
    {
      const int x = (int)(short)LOWORD(lParam);
      const int y = (int)(short)HIWORD(lParam);
      _pressedBtn = HitTestModernBtn(x, y);
      if (_pressedBtn != 0)
      {
        ::SetCapture(*this);
        ::InvalidateRect(*this, NULL, FALSE);
        return true;
      }
      return false;
    }

    case WM_LBUTTONUP:
    {
      const int was = _pressedBtn;
      _pressedBtn = 0;
      if (::GetCapture() == *this) ::ReleaseCapture();
      const int x = (int)(short)LOWORD(lParam);
      const int y = (int)(short)HIWORD(lParam);
      const int hit = HitTestModernBtn(x, y);
      ::InvalidateRect(*this, NULL, FALSE);
      if (was != 0 && was == hit)
      {
        if (hit == 1) ::ShowWindow(*this, SW_MINIMIZE);
        else if (hit == 2 || hit == 6) OnButtonClicked(IDCANCEL, NULL);
        else if (hit == 3) { _detailsExpanded = !_detailsExpanded; ResizeForDetails(); }
        else if (hit == 4) OnPriorityButton();
        else if (hit == 5) OnPauseButton();
        return true;
      }
      return false;
    }

    case WM_PAINT:
    {
      PAINTSTRUCT ps;
      HDC hdc = ::BeginPaint(*this, &ps);
      RECT rc;
      ::GetClientRect(*this, &rc);
      const int W = rc.right;
      const int H = rc.bottom;
      if (W > 0 && H > 0)
      {
        const int dpi = NModernWin32::GetDpiForWnd(*this);
        const NModernWin32::CThemePalette pal = NModernWin32::GetPalette(_modernDark);
        const int pad = NModernWin32::ScalePx(20, dpi);

        Gdiplus::Bitmap bmp(W, H, PixelFormat32bppPARGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        g.Clear(pal.Bg);
        Gdiplus::Pen outerPen(pal.Border, 1.0f);
        NModernWin32::DrawRoundRect(g, 0.5f, 0.5f, (float)(W - 1), (float)(H - 1), (float)NModernWin32::ScalePx(10, dpi), outerPen);

        Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
        Gdiplus::Font titleFont(&ff, (float)NModernWin32::ScalePx(13, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font pctFont(&ff, (float)NModernWin32::ScalePx(24, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fileFont(&ff, (float)NModernWin32::ScalePx(12, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font lblFont(&ff, (float)NModernWin32::ScalePx(10, dpi), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font valFont(&ff, (float)NModernWin32::ScalePx(12, dpi), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        const float badgeS = (float)NModernWin32::ScalePx(20, dpi);
        NModernWin32::DrawBrandBadge(g, (float)pad, (float)NModernWin32::ScalePx(14, dpi), badgeS);

        UString topTitle = !_status.IsEmpty() ? _status : _title;
        if (_completedSuccess || _closingFade)
          topTitle = L"\x2713  \x5DF2\x5B8C\x6210";
        else
        {
          if (topTitle == L"Adding" || topTitle == L"Compressing")
            topTitle = L"\x6B63\x5728\x9AD8\x901F\x538B\x7F29";
          else if (topTitle == L"Extracting")
            topTitle = L"\x6B63\x5728\x9AD8\x901F\x89E3\x538B";
          else if (topTitle == L"Testing")
            topTitle = L"\x6B63\x5728\x6821\x9A8C\x5B8C\x6574\x6027";
          else if (topTitle == L"Deleting")
            topTitle = L"\x6B63\x5728\x66F4\x65B0\x538B\x7F29\x5305";
          if (Sync.Get_Paused())
            topTitle += L"  \x00B7  \x5DF2\x6682\x505C";
        }
        Gdiplus::SolidBrush primaryBr(pal.TextPrimary);
        Gdiplus::RectF titleRc((float)(pad + NModernWin32::ScalePx(28, dpi)), (float)NModernWin32::ScalePx(10, dpi),
            (float)(_rcMin.left - pad - NModernWin32::ScalePx(36, dpi)), (float)NModernWin32::ScalePx(28, dpi));
        g.DrawString(topTitle, -1, &titleFont, titleRc, &sfLeft, &primaryBr);

        auto drawChromeBtn = [&](const RECT &brc, bool isClose, bool hov) {
          if (hov)
          {
            Gdiplus::SolidBrush hb(isClose ? Gdiplus::Color(220, 232, 17, 35) : pal.SurfaceHover);
            NModernWin32::FillRoundRect(g, (float)brc.left, (float)brc.top, (float)(brc.right - brc.left),
                (float)(brc.bottom - brc.top), (float)NModernWin32::ScalePx(6, dpi), hb);
          }
          Gdiplus::Pen ip(isClose && hov ? Gdiplus::Color(255, 255, 255, 255) : pal.TextSecondary, 1.4f);
          const float cx = (brc.left + brc.right) * 0.5f;
          const float cy = (brc.top + brc.bottom) * 0.5f;
          const float hs = (float)NModernWin32::ScalePx(4, dpi);
          if (isClose)
          {
            g.DrawLine(&ip, cx - hs, cy - hs, cx + hs, cy + hs);
            g.DrawLine(&ip, cx + hs, cy - hs, cx - hs, cy + hs);
          }
          else
          {
            g.DrawLine(&ip, cx - hs, cy, cx + hs, cy);
          }
        };
        drawChromeBtn(_rcMin, false, _hoverBtn == 1);
        drawChromeBtn(_rcClose, true, _hoverBtn == 2);

        const int heroY = NModernWin32::ScalePx(50, dpi);
        const int heroH = NModernWin32::ScalePx(32, dpi);
        const wchar_t *curFile = (_completedSuccess || _closingFade)
            ? L"\x6240\x6709\x6587\x4EF6\x5DF2\x5904\x7406\x5B8C\x6BD5"
            : (_filePath.IsEmpty() ? L"\x6B63\x5728\x51C6\x5907..." : (const wchar_t *)_filePath);
        Gdiplus::SolidBrush secBr(pal.TextSecondary);
        g.DrawString(curFile, -1, &fileFont,
            Gdiplus::RectF((float)pad, (float)heroY, (float)(W - pad * 2 - NModernWin32::ScalePx(92, dpi)), (float)heroH),
            &sfLeft, &secBr);

        wchar_t pctBuf[32];
        const UInt64 pctVal = (_completedSuccess || _closingFade) ? 100u : (IS_DEFINED_VAL(_prevPercentValue) ? _prevPercentValue : 0u);
        wsprintfW(pctBuf, L"%I64u%%", pctVal);
        Gdiplus::Color pctColor = _errorsWereDisplayed ? pal.Danger
            : ((_completedSuccess || _closingFade) ? pal.Success
            : (Sync.Get_Paused() ? pal.Warning : pal.Accent));
        Gdiplus::SolidBrush pctBr(pctColor);
        g.DrawString(pctBuf, -1, &pctFont,
            Gdiplus::RectF((float)(W - pad - NModernWin32::ScalePx(96, dpi)), (float)(heroY - NModernWin32::ScalePx(3, dpi)),
                (float)NModernWin32::ScalePx(96, dpi), (float)(heroH + NModernWin32::ScalePx(4, dpi))),
            &sfRight, &pctBr);

        const float barX = (float)pad;
        const float barY = (float)NModernWin32::ScalePx(90, dpi);
        const float barW = (float)(W - pad * 2);
        const float barH = (float)NModernWin32::ScalePx(9, dpi);
        const float barR = barH * 0.5f;

        Gdiplus::SolidBrush trackBr(pal.TrackBg);
        NModernWin32::FillRoundRect(g, barX, barY, barW, barH, barR, trackBr);

        const float fillW = barW * _animFrac;
        if (fillW >= 2.0f)
        {
          const float effW = (fillW < barH) ? barH : fillW;
          Gdiplus::Color c1 = pal.Accent;
          Gdiplus::Color c2(255, 56, 189, 248);
          if (_errorsWereDisplayed) { c1 = pal.Danger; c2 = pal.Danger; }
          else if (_completedSuccess || _closingFade) { c1 = pal.Success; c2 = Gdiplus::Color(255, 52, 211, 153); }
          else if (Sync.Get_Paused()) { c1 = pal.Warning; c2 = Gdiplus::Color(255, 251, 191, 36); }

          Gdiplus::LinearGradientBrush fbr(Gdiplus::PointF(barX, barY), Gdiplus::PointF(barX + effW, barY), c1, c2);
          NModernWin32::FillRoundRect(g, barX, barY, effW, barH, barR, fbr);

          if (!_completedSuccess && !_closingFade && !Sync.Get_Paused() && effW > barH * 2.0f)
          {
            Gdiplus::GraphicsPath clipPath;
            NModernWin32::AddRoundRect(clipPath, barX, barY, effW, barH, barR);
            g.SetClip(&clipPath);
            const float shimW = barW * 0.28f;
            const float shimX = barX + _shimmerPos * effW - shimW * 0.5f;
            Gdiplus::LinearGradientBrush sbr(
                Gdiplus::PointF(shimX, barY), Gdiplus::PointF(shimX + shimW, barY),
                Gdiplus::Color(0, 255, 255, 255), Gdiplus::Color(0, 255, 255, 255));
            Gdiplus::Color cols[3] = {
              Gdiplus::Color(0, 255, 255, 255),
              Gdiplus::Color(110, 255, 255, 255),
              Gdiplus::Color(0, 255, 255, 255)
            };
            Gdiplus::REAL pos[3] = { 0.0f, 0.5f, 1.0f };
            sbr.SetInterpolationColors(cols, pos, 3);
            g.FillRectangle(&sbr, shimX, barY, shimW, barH);
            g.ResetClip();
          }
        }

        const int cardY = NModernWin32::ScalePx(112, dpi);
        const int cardH = NModernWin32::ScalePx(52, dpi);
        const int cardGap = NModernWin32::ScalePx(10, dpi);
        const float availW = (float)(W - pad * 2 - cardGap * 2);
        const float cardWs[3] = { availW * 0.28f, availW * 0.28f, availW * 0.44f };
        const float cardR = (float)NModernWin32::ScalePx(10, dpi);

        UString spStr = L"--";
        if (IS_DEFINED_VAL(_prevSpeed) && _prevSpeed > 0)
        {
          wchar_t sp[48];
          if (_prevSpeed_MoveBits == 20) wsprintfW(sp, L"%I64u MB/s", _prevSpeed);
          else if (_prevSpeed_MoveBits == 10) wsprintfW(sp, L"%I64u KB/s", _prevSpeed);
          else wsprintfW(sp, L"%I64u B/s", _prevSpeed);
          spStr = sp;
        }
        UString remStr = (_completedSuccess || _closingFade) ? L"00:00"
            : (IS_DEFINED_VAL(_prevRemainingSec) ? NModernWin32::FormatTimeShort(_prevRemainingSec) : L"--:--");
        UString szStr = L"--";
        if (IS_DEFINED_VAL(_processed_Prev) && IS_DEFINED_VAL(_totalBytes_Prev) && _totalBytes_Prev > 0)
          szStr = NModernWin32::FormatBytesShort(_processed_Prev) + L" / " + NModernWin32::FormatBytesShort(_totalBytes_Prev);
        else if (IS_DEFINED_VAL(_processed_Prev))
          szStr = NModernWin32::FormatBytesShort(_processed_Prev);

        const wchar_t *mLabels[3] = { L"\x901F\x5EA6", L"\x5269\x4F59\x65F6\x95F4", L"\x5DF2\x5904\x7406" };
        const wchar_t *mVals[3]   = { spStr, remStr, szStr };
        Gdiplus::SolidBrush cardBr(pal.Surface);
        Gdiplus::Pen cardPen(pal.Border, 1.0f);
        Gdiplus::SolidBrush mutBr(pal.TextMuted);

        float cx = (float)pad;
        for (int ci = 0; ci < 3; ci++)
        {
          const float cardW = cardWs[ci];
          NModernWin32::FillRoundRect(g, cx, (float)cardY, cardW, (float)cardH, cardR, cardBr);
          NModernWin32::DrawRoundRect(g, cx + 0.5f, (float)cardY + 0.5f, cardW - 1.0f, (float)cardH - 1.0f, cardR, cardPen);
          const float ip = (float)NModernWin32::ScalePx(10, dpi);
          g.DrawString(mLabels[ci], -1, &lblFont,
              Gdiplus::RectF(cx + ip, (float)(cardY + NModernWin32::ScalePx(7, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(15, dpi)),
              &sfLeft, &mutBr);
          g.DrawString(mVals[ci], -1, &valFont,
              Gdiplus::RectF(cx + ip, (float)(cardY + NModernWin32::ScalePx(24, dpi)), cardW - ip * 2, (float)NModernWin32::ScalePx(20, dpi)),
              &sfLeft, &primaryBr);
          cx += cardW + cardGap;
        }

        if (_detailsExpanded)
        {
          const int detY = cardY + cardH + NModernWin32::ScalePx(10, dpi);
          const int detH = NModernWin32::ScalePx(68, dpi);
          NModernWin32::FillRoundRect(g, (float)pad, (float)detY, (float)(W - pad * 2), (float)detH, cardR, cardBr);
          NModernWin32::DrawRoundRect(g, (float)pad + 0.5f, (float)detY + 0.5f, (float)(W - pad * 2) - 1.0f, (float)detH - 1.0f, cardR, cardPen);

          UString elStr = IS_DEFINED_VAL(_prevElapsedSec) ? NModernWin32::FormatTimeShort(_prevElapsedSec) : L"00:00";
          UString flStr = _filesStr_Prev.IsEmpty() ? L"0" : _filesStr_Prev;
          if (!_filesTotStr_Prev.IsEmpty()) { flStr += L" / "; flStr += _filesTotStr_Prev; }
          UString ratStr = IS_DEFINED_VAL(_ratio_Prev) ? NModernWin32::FormatBytesShort(_packed_Prev) : L"--";

          UString line1 = L"\x5DF2\x7528\x65F6\x95F4\xFF1A" + elStr + L"    \x00B7    \x6587\x4EF6\x6570\xFF1A" + flStr;
          UString line2 = L"\x538B\x7F29\x540E\x4F53\x79EF\xFF1A" + ratStr + (_errorsWereDisplayed ? L"    \x00B7    \x5B58\x5728\x8B66\x544A/\x9519\x8BEF" : L"    \x00B7    \x72B6\x6001\x6B63\x5E38");
          const float ip = (float)NModernWin32::ScalePx(12, dpi);
          g.DrawString(line1, -1, &fileFont,
              Gdiplus::RectF((float)pad + ip, (float)(detY + NModernWin32::ScalePx(10, dpi)), (float)(W - pad * 2) - ip * 2, (float)NModernWin32::ScalePx(22, dpi)),
              &sfLeft, &secBr);
          g.DrawString(line2, -1, &fileFont,
              Gdiplus::RectF((float)pad + ip, (float)(detY + NModernWin32::ScalePx(36, dpi)), (float)(W - pad * 2) - ip * 2, (float)NModernWin32::ScalePx(22, dpi)),
              &sfLeft, &mutBr);
        }

        const float bFont = (float)NModernWin32::ScalePx(12, dpi);
        NModernWin32::DrawPillButton(g, _rcDetails,
            _detailsExpanded ? L"\x6536\x8D77 \x25B4" : L"\x8BE6\x60C5 \x25BE",
            pal, 0, _hoverBtn == 3, _pressedBtn == 3, bFont);
        if (!_completedSuccess && !_closingFade)
        {
          NModernWin32::DrawPillButton(g, _rcBg,
              _background ? L"\x524D\x53F0" : L"\x540E\x53F0",
              pal, 0, _hoverBtn == 4, _pressedBtn == 4, bFont);
          NModernWin32::DrawPillButton(g, _rcPause,
              Sync.Get_Paused() ? L"\x7EE7\x7EED" : L"\x6682\x505C",
              pal, Sync.Get_Paused() ? 1 : 0, _hoverBtn == 5, _pressedBtn == 5, bFont);
          NModernWin32::DrawPillButton(g, _rcCancel,
              L"\x53D6\x6D88",
              pal, 2, _hoverBtn == 6, _pressedBtn == 6, bFont);
        }
        else
        {
          NModernWin32::DrawPillButton(g, _rcCancel,
              L"\x5173\x95ED",
              pal, 1, _hoverBtn == 6, _pressedBtn == 6, bFont);
        }

        Gdiplus::Graphics screenG(hdc);
        screenG.DrawImage(&bmp, 0, 0);
      }
      ::EndPaint(*this, &ps);
      return true;
    }
    #endif

    case kCloseMessage:
    {
      if (_timer)
      {
        /* 21.03 : KillTimer(kTimerID) instead of KillTimer(_timer).
           But (_timer == kTimerID) in Win10. So it worked too */
        KillTimer(kTimerID);
        _timer = 0;
      }
      if (_inCancelMessageBox)
      {
        /* if user is in MessageBox(), we will call OnExternalCloseMessage()
           later, when MessageBox() will be closed */
        _externalCloseMessageWasReceived = true;
        break;
      }
      return OnExternalCloseMessage();
    }
    /*
    case WM_SETTEXT:
    {
      if (_timer == 0)
        return true;
      break;
    }
    */
  }
  return CModalDialog::OnMessage(message, wParam, lParam);
}

void CProgressDialog::SetTitleText()
{
  UString s;
  if (Sync.Get_Paused())
  {
    s += _paused_String;
    s.Add_Space();
  }
  if (IS_DEFINED_VAL(_prevPercentValue))
  {
    s.Add_UInt64(_prevPercentValue);
    s.Add_Char('%');
  }
  if (_background)
  {
    s.Add_Space();
    s += _backgrounded_String;
  }

  s.Add_Space();
  #ifndef Z7_SFX
  {
    unsigned len = s.Len();
    s += MainAddTitle;
    AddToTitle(s);
    s.DeleteFrom(len);
  }
  #endif

  s += _title;
  if (!_titleFileName.IsEmpty())
  {
    UString fileName = _titleFileName;
    ReduceString(fileName, kTitleFileNameSizeLimit);
    s.Add_Space();
    s += fileName;
  }
  SetText(s);
}

void CProgressDialog::SetPauseText()
{
  SetItemText(IDB_PAUSE, Sync.Get_Paused() ? _continue_String : _pause_String);
  SetTitleText();
}

void CProgressDialog::OnPauseButton()
{
  bool paused = !Sync.Get_Paused();
  Sync.Set_Paused(paused);
  UInt32 curTime = ::GetTickCount();
  if (paused)
    _elapsedTime += (curTime - _prevTime);
  SetTaskbarProgressState();
  _prevTime = curTime;
  SetPauseText();
}

void CProgressDialog::SetPriorityText()
{
  SetItemText(IDB_PROGRESS_BACKGROUND, _background ?
      _foreground_String :
      _background_String);
  SetTitleText();
}

void CProgressDialog::OnPriorityButton()
{
  _background = !_background;
  #ifndef UNDER_CE
  SetPriorityClass(GetCurrentProcess(), _background ? IDLE_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
  #endif
  SetPriorityText();
}

void CProgressDialog::AddMessageDirect(LPCWSTR message, bool needNumber)
{
  wchar_t sz[16];
  sz[0] = 0;
  if (needNumber)
    ConvertUInt32ToString(_numMessages + 1, sz);
  const unsigned itemIndex = _messageStrings.Size(); // _messageList.GetItemCount();
  if (_messageList.InsertItem(itemIndex, sz) == (int)itemIndex)
  {
    _messageList.SetSubItem(itemIndex, 1, message);
    _messageStrings.Add(message);
  }
}

void CProgressDialog::AddMessage(LPCWSTR message)
{
  UString s = message;
  bool needNumber = true;
  while (!s.IsEmpty())
  {
    const int pos = s.Find(L'\n');
    if (pos < 0)
      break;
    AddMessageDirect(s.Left((unsigned)pos), needNumber);
    needNumber = false;
    s.DeleteFrontal((unsigned)pos + 1);
  }
  AddMessageDirect(s, needNumber);
  _numMessages++;
}

static unsigned GetNumDigits(unsigned val)
{
  unsigned i = 0;
  for (;;)
  {
    i++;
    val /= 10;
    if (val == 0)
      return i;
  }
}

void CProgressDialog::UpdateMessagesDialog()
{
  UStringVector messages;
  {
    NSynchronization::CCriticalSectionLock lock(Sync._cs);
    const unsigned num = Sync.Messages.Size();
    if (num > _numPostedMessages)
    {
      messages.ClearAndReserve(num - _numPostedMessages);
      for (unsigned i = _numPostedMessages; i < num; i++)
        messages.AddInReserved(Sync.Messages[i]);
      _numPostedMessages = num;
    }
  }
  if (!messages.IsEmpty())
  {
    FOR_VECTOR (i, messages)
      AddMessage(messages[i]);
    // SetColumnWidthAuto() can be slow for big number of files.
    if (_numPostedMessages < 1000000 || _numAutoSizeMessages < 100)
    if (_numAutoSizeMessages < 100 ||
        GetNumDigits(_numPostedMessages) >
        GetNumDigits(_numAutoSizeMessages))
    {
      _messageList.SetColumnWidthAuto(0);
      _messageList.SetColumnWidthAuto(1);
      _numAutoSizeMessages = _numPostedMessages;
    }
  }
}


bool CProgressDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  switch (buttonID)
  {
    // case IDOK: // if IDCANCEL is not DEFPUSHBUTTON
    case IDCANCEL:
    {
      if (_waitCloseByCancelButton)
      {
        MessagesDisplayed = true;
        End(IDCLOSE);
        break;
      }
      
      if (_cancelWasPressed)
        return true;
        
      const bool paused = Sync.Get_Paused();
      
      if (!paused)
      {
        OnPauseButton();
      }

      _inCancelMessageBox = true;
#ifdef ZIP7_DARKMODE
      const int res = dmlib::darkMessageBoxW(*this, LangString(IDS_PROGRESS_ASK_CANCEL), _title, MB_YESNOCANCEL);
#else
      const int res = ::MessageBoxW(*this, LangString(IDS_PROGRESS_ASK_CANCEL), _title, MB_YESNOCANCEL);
#endif
      _inCancelMessageBox = false;
      if (res == IDYES)
        _cancelWasPressed = true;
      
      if (!paused)
      {
        OnPauseButton();
      }

      if (_externalCloseMessageWasReceived)
      {
        /* we have received kCloseMessage while we were in MessageBoxW().
           so we call OnExternalCloseMessage() here.
           it can show MessageBox and it can close dialog */
        OnExternalCloseMessage();
        return true;
      }

      if (!_cancelWasPressed)
        return true;

      MessagesDisplayed = true;
      // we will call Sync.Set_Stopped(true) in OnButtonClicked() : OnCancel()
      break;
    }

    case IDB_PAUSE:
      #ifndef Z7_SFX
      if (_completedSuccess)
      {
        if (!CompleteOpenDir.IsEmpty())
        {
          UString clean = CompleteOpenDir;
          while (clean.Len() > 3 && (clean.Back() == L'\\' || clean.Back() == L'/'))
            clean.DeleteBack();
          ::ShellExecuteW(NULL, L"open", clean, NULL, NULL, SW_SHOWNORMAL);
        }
        MessagesDisplayed = true;
        End(IDCLOSE);
        return true;
      }
      #endif
      OnPauseButton();
      return true;
    case IDB_PROGRESS_BACKGROUND:
      OnPriorityButton();
      return true;
  }
  return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
}

void CProgressDialog::CheckNeedClose()
{
  if (_needClose)
  {
    PostMsg(kCloseMessage);
    _needClose = false;
  }
}

void CProgressDialog::ProcessWasFinished()
{
  // Set Window title here.
  if (!WaitMode)
    WaitCreating();
  
  if (_wasCreated)
    PostMsg(kCloseMessage);
  else
    _needClose = true;
}


bool CProgressDialog::OnNotify(UINT /* controlID */, LPNMHDR header)
{
  if (header->hwndFrom != _messageList)
    return false;
  switch (header->code)
  {
    case LVN_KEYDOWN:
    {
      LPNMLVKEYDOWN keyDownInfo = LPNMLVKEYDOWN(header);
      switch (keyDownInfo->wVKey)
      {
        case 'A':
        {
          if (IsKeyDown(VK_CONTROL))
          {
            _messageList.SelectAll();
            return true;
          }
          break;
        }
        case VK_INSERT:
        case 'C':
        {
          if (IsKeyDown(VK_CONTROL))
          {
            CopyToClipboard();
            return true;
          }
          break;
        }
      }
    }
  }
  return false;
}


static void ListView_GetSelected(NControl::CListView &listView, CUIntVector &vector)
{
  vector.Clear();
  int index = -1;
  for (;;)
  {
    index = listView.GetNextSelectedItem(index);
    if (index < 0)
      break;
    vector.Add((unsigned)index);
  }
}


void CProgressDialog::CopyToClipboard()
{
  CUIntVector indexes;
  ListView_GetSelected(_messageList, indexes);
  UString s;
  unsigned numIndexes = indexes.Size();
  if (numIndexes == 0)
    numIndexes = (unsigned)_messageList.GetItemCount();
  
  for (unsigned i = 0; i < numIndexes; i++)
  {
    const unsigned index = (i < indexes.Size() ? indexes[i] : i);
    // s.Add_UInt32(index);
    // s += ": ";
    s += _messageStrings[index];
    {
      s +=
        #ifdef _WIN32
          "\r\n"
        #else
          "\n"
        #endif
        ;
    }
  }
  
  ClipboardSetText(*this, s);
}


static THREAD_FUNC_DECL MyThreadFunction(void *param)
{
  CProgressThreadVirt *p = (CProgressThreadVirt *)param;
  try
  {
    p->Process();
    p->ThreadFinishedOK = true;
  }
  catch (...) { p->Result = E_FAIL; }
  return 0;
}


HRESULT CProgressThreadVirt::Create(const UString &title, HWND parentWindow)
{
  NWindows::CThread thread;
  const WRes wres = thread.Create(MyThreadFunction, this);
  if (wres != 0)
    return HRESULT_FROM_WIN32(wres);
  CProgressDialog::Create(title, thread, parentWindow);
  return S_OK;
}

static void AddMessageToString(UString &dest, const UString &src)
{
  if (!src.IsEmpty())
  {
    if (!dest.IsEmpty())
      dest.Add_LF();
    dest += src;
  }
}

void CProgressThreadVirt::Process()
{
  CProgressCloser closer(*this);
  UString m;
  try { Result = ProcessVirt(); }
  catch(const wchar_t *s) { m = s; }
  catch(const UString &s) { m = s; }
  catch(const char *s) { m = GetUnicodeString(s); }
  catch(int v)
  {
    m = "Error #";
    m.Add_UInt32((unsigned)v);
  }
  catch(...) { m = "Error"; }
  if (Result != E_ABORT)
  {
    if (m.IsEmpty() && Result != S_OK)
      m = HResultToMessage(Result);
  }
  AddMessageToString(m, FinalMessage.ErrorMessage.Message);

  {
    FOR_VECTOR(i, ErrorPaths)
    {
      if (i >= 32)
        break;
      AddMessageToString(m, fs2us(ErrorPaths[i]));
    }
  }

  CProgressSync &sync = Sync;
  NSynchronization::CCriticalSectionLock lock(sync._cs);
  if (m.IsEmpty())
  {
    if (!FinalMessage.OkMessage.Message.IsEmpty())
      sync.FinalMessage.OkMessage = FinalMessage.OkMessage;
  }
  else
  {
    sync.FinalMessage.ErrorMessage.Message = m;
    if (Result == S_OK)
      Result = E_FAIL;
  }
}

UString HResultToMessage(HRESULT errorCode)
{
  if (errorCode == E_OUTOFMEMORY)
    return LangString(IDS_MEM_ERROR);
  else
    return NError::MyFormatMessage(errorCode);
}
