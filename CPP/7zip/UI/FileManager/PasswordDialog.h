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
  bool _background;
  UInt64 _unlockGeneration;
  std::shared_ptr<std::atomic<bool> > _unlockCancel;
  std::shared_ptr<CPasswordUnlockRequest> _unlockRequest;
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
#ifndef Z7_SFX
  HWND PlacementOwner = NULL;
  const std::atomic<bool> *CancelFlag = NULL;
#endif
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
    _background(false), _unlockGeneration(0),
    #endif
    ShowPassword(false), SaveToVault(false), SkipContribute(false), UnlockedFromCloud(false) {}
  INT_PTR Create(HWND parentWindow = NULL) { return CModalDialog::Create(IDD_PASSWORD, parentWindow); }
};

#endif
