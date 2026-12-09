// OverwriteDialog.h

#ifndef ZIP7_INC_OVERWRITE_DIALOG_H
#define ZIP7_INC_OVERWRITE_DIALOG_H

#include "../../../Windows/Control/Dialog.h"

#include "DialogSize.h"
#include "OverwriteDialogRes.h"

namespace NOverwriteDialog
{
  struct CFileInfo
  {
    bool Size_IsDefined;
    bool Time_IsDefined;
    bool Is_FileSystemFile;
    UInt64 Size;
    FILETIME Time;
    UString Path;

    void SetTime(const FILETIME &t)
    {
      Time = t;
      Time_IsDefined = true;
    }
    
    void SetTime2(const FILETIME *t)
    {
      if (!t)
        Time_IsDefined = false;
      else
        SetTime(*t);
    }

    void SetSize(UInt64 size)
    {
      Size = size;
      Size_IsDefined = true;
    }

    void SetSize2(const UInt64 *size)
    {
      if (!size)
        Size_IsDefined = false;
      else
        SetSize(*size);
    }

    CFileInfo():
      Size_IsDefined(false),
      Time_IsDefined(false),
      Is_FileSystemFile(false)
      {}
  };
}

class COverwriteDialog: public NWindows::NControl::CModalDialog
{
#ifdef UNDER_CE
  bool _isBig;
#endif

  void SetItemIcon(unsigned iconID, HICON hIcon);
  void SetFileInfoControl(const NOverwriteDialog::CFileInfo &fileInfo, unsigned textID, unsigned iconID, unsigned iconID_2);
  #ifndef Z7_SFX
  bool _modernDark;
  int _hoverBtn;   // 0=none, 1=close, 2=yesAll, 3=yes, 4=no, 5=noAll, 6=rename, 7=cancel
  int _pressedBtn;
  RECT _rcClose, _rcYesAll, _rcYes, _rcNo, _rcNoAll, _rcRename, _rcCancel;
  void ComputeModernLayout(int w, int h, int dpi);
  int HitTestModernBtn(int x, int y) const;
  virtual bool OnMessage(UINT message, WPARAM wParam, LPARAM lParam) Z7_override;
  #endif
  virtual bool OnInit() Z7_override;
  virtual bool OnDestroy() Z7_override;
  virtual bool OnButtonClicked(unsigned buttonID, HWND buttonHWND) Z7_override;
  void ReduceString(UString &s);

public:
  bool ShowExtraButtons;
  bool DefaultButton_is_NO;
  bool ArchiveConflictMode;
  NOverwriteDialog::CFileInfo OldFileInfo;
  NOverwriteDialog::CFileInfo NewFileInfo;

  COverwriteDialog():
    #ifndef Z7_SFX
    _modernDark(false), _hoverBtn(0), _pressedBtn(0),
    #endif
    ShowExtraButtons(true), DefaultButton_is_NO(false), ArchiveConflictMode(false) {}

  INT_PTR Create(HWND parent = NULL)
  {
#ifdef UNDER_CE
    BIG_DIALOG_SIZE(280, 200);
    _isBig = isBig;
#endif
    return CModalDialog::Create(SIZED_DIALOG(IDD_OVERWRITE), parent);
  }
};

#endif
