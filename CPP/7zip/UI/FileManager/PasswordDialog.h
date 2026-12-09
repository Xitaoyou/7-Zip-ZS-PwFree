// PasswordDialog.h

#ifndef ZIP7_INC_PASSWORD_DIALOG_H
#define ZIP7_INC_PASSWORD_DIALOG_H

#include "../../../Windows/Control/Dialog.h"
#include "../../../Windows/Control/Edit.h"

#include "PasswordDialogRes.h"

class CPasswordDialog: public NWindows::NControl::CModalDialog
{
  NWindows::NControl::CEdit _passwordEdit;
  #ifndef Z7_SFX
  bool _modernDark;
  HBRUSH _editBrush;
  HFONT _editFont;
  UString _clipPw;
  // Unlock worker state (1=cloud, 2=local)
  int _unlockBusy;
  volatile long _unlockCancel;
  UString _inlineStatus;
  bool _inlineOk;
  int _hoverBtn;   // 0=none, 1=close, 2=eye, 3=vault, 4=clip, 5=cloud, 6=local, 7=recover, 8=cancel, 9=ok
  int _pressedBtn;
  RECT _rcClose, _rcInputBox, _rcEye, _rcVault, _rcClip;
  RECT _rcCloud, _rcLocal, _rcRecover, _rcStatus, _rcCancel, _rcOk;
  void ComputeLayout(int w, int h, int dpi);
  int HitTestBtn(int x, int y) const;
  void ShowVaultMenu();
  void StartAsyncUnlock(int mode);
  void LaunchRecoveryTool();
  virtual bool OnMessage(UINT message, WPARAM wParam, LPARAM lParam) Z7_override;
  virtual bool OnDestroy() Z7_override;
  #endif

  virtual void OnOK() Z7_override;
  virtual bool OnInit() Z7_override;
  virtual bool OnButtonClicked(unsigned buttonID, HWND buttonHWND) Z7_override;
  void SetTextSpec();
  void ReadControls();
public:
  UString ArchivePath;
  UString Password;
  bool ShowPassword;
  
  CPasswordDialog():
    #ifndef Z7_SFX
    _modernDark(false), _editBrush(NULL), _editFont(NULL),
    _unlockBusy(0), _unlockCancel(0), _inlineOk(false),
    _hoverBtn(0), _pressedBtn(0),
    #endif
    ShowPassword(false) {}
  INT_PTR Create(HWND parentWindow = NULL) { return CModalDialog::Create(IDD_PASSWORD, parentWindow); }
};

#endif
