// PasswordDialog.h

#ifndef ZIP7_INC_PASSWORD_DIALOG_H
#define ZIP7_INC_PASSWORD_DIALOG_H

#include "../../../Windows/Control/Dialog.h"
#include "../../../Windows/Control/Edit.h"

#include "PasswordDialogRes.h"

#ifndef Z7_SFX
#include <atomic>
#include <memory>

struct CPasswordUnlockRequest;
#endif

class CPasswordDialog: public NWindows::NControl::CModalDialog
{
  NWindows::NControl::CEdit _passwordEdit;
  #ifndef Z7_SFX
  bool _modernDark;
  HBRUSH _editBrush;
  HFONT _editFont;
  int _unlockBusy;
  UInt64 _unlockGeneration;
  std::shared_ptr<std::atomic<bool> > _unlockCancel;
  std::shared_ptr<CPasswordUnlockRequest> _unlockRequest;
  UString _inlineStatus;
  bool _inlineOk;
  bool _advOpen;
  bool _communityEnabled;
  int _hoverBtn;   // 0=none, 1=close, 2=eye, 3=vault, 5=cloud, 6=local, 7=recover, 8=cancel, 9=ok, 10=adv, 11=saveVault, 12=skipContrib
  int _pressedBtn;
  RECT _rcClose, _rcInputBox, _rcEye, _rcVault;
  RECT _rcCloud, _rcLocal, _rcRecover, _rcStatus, _rcAdvToggle, _rcSaveVault, _rcSkipContrib, _rcCancel, _rcOk;
  void ComputeLayout(int w, int h, int dpi);
  void ToggleAdvanced();
  int HitTestBtn(int x, int y) const;
  void ShowVaultMenu();
  void StartAsyncUnlock(int mode);
  void CancelAsyncUnlock();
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
  bool SaveToVault;
  bool SkipContribute;
  bool UnlockedFromCloud;

  #ifndef Z7_SFX
  static bool TryClipboardUnlock(const FString &arcPath, UString &outPw);
  static void HandlePostUnlock(const FString &arcPath, const UString &pw, bool saveToVault, bool skipContribute, bool unlockedFromCloud);
  #endif
  
  CPasswordDialog():
    #ifndef Z7_SFX
    _modernDark(false), _editBrush(NULL), _editFont(NULL),
    _unlockBusy(0), _unlockGeneration(0), _inlineOk(false), _advOpen(false), _communityEnabled(false),
    _hoverBtn(0), _pressedBtn(0),
    #endif
    ShowPassword(false), SaveToVault(false), SkipContribute(false), UnlockedFromCloud(false) {}
  INT_PTR Create(HWND parentWindow = NULL) { return CModalDialog::Create(IDD_PASSWORD, parentWindow); }
};

#endif
