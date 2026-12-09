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
  int _hoverBtn;   // 0=none, 1=close, 2=eye, 3=clip, 4=cancel, 5=ok
  int _pressedBtn;
  RECT _rcClose, _rcInputBox, _rcEye, _rcClip, _rcCancel, _rcOk;
  void ComputeLayout(int w, int h, int dpi);
  int HitTestBtn(int x, int y) const;
  virtual bool OnMessage(UINT message, WPARAM wParam, LPARAM lParam) Z7_override;
  virtual bool OnDestroy() Z7_override;
  #endif

  virtual void OnOK() Z7_override;
  virtual bool OnInit() Z7_override;
  virtual bool OnButtonClicked(unsigned buttonID, HWND buttonHWND) Z7_override;
  void SetTextSpec();
  void ReadControls();
public:
  UString Password;
  bool ShowPassword;
  
  CPasswordDialog():
    #ifndef Z7_SFX
    _modernDark(false), _editBrush(NULL), _editFont(NULL), _hoverBtn(0), _pressedBtn(0),
    #endif
    ShowPassword(false) {}
  INT_PTR Create(HWND parentWindow = NULL) { return CModalDialog::Create(IDD_PASSWORD, parentWindow); }
};

#endif
