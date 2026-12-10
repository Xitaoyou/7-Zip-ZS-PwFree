// PwFreeSettings.cpp

#include "PwFreeSettings.h"

#include "../../../../Common/Common.h"

#include "../../../../Windows/Registry.h"

using namespace NWindows;

static LPCTSTR const kKeyPath = TEXT("Software\\7-Zip-Zstandard\\PwFree");

static LPCTSTR const kVal_Enabled     = TEXT("Enabled");
static LPCTSTR const kVal_Onboarding  = TEXT("OnboardingCompleted");
static LPCTSTR const kVal_UseCloud    = TEXT("UseCloud");
static LPCTSTR const kVal_UseLocalDic = TEXT("UseLocalDict");
static LPCTSTR const kVal_ShowSource  = TEXT("ShowSource");
static LPCTSTR const kVal_HttpFallback = TEXT("AllowHttpFallback");
static LPCTSTR const kVal_CommunityUp  = TEXT("CommunityUpload");
static LPCTSTR const kVal_CloudBudget = TEXT("CloudBudgetMs");
static LPCTSTR const kVal_DictBudget  = TEXT("DictBudgetMs");
static LPCTSTR const kVal_MaskBudget  = TEXT("MaskBudgetMs");

namespace NPwFree {

CSettings::CSettings():
    Enabled(true),
    OnboardingCompleted(false),
    UseCloud(false),
    UseLocalDict(true),
    ShowSource(true),
    AllowHttpFallback(false),
    CommunityUpload(false),
    CloudBudgetMs(3000),
    DictBudgetMs(4000),
    // Off by default: a digits walk is only worth its time on a short numeric
    // password, and it would otherwise run for a minute on every archive the
    // other providers fail to open.
    MaskBudgetMs(0)
{
}

void CSettings::Load()
{
  NRegistry::CKey key;
  if (key.Open(HKEY_CURRENT_USER, kKeyPath, KEY_READ) != ERROR_SUCCESS)
    return;

  key.GetValue_bool_IfOk(kVal_Enabled, Enabled);
  if (key.GetValue_bool_IfOk(kVal_Onboarding, OnboardingCompleted) == ERROR_SUCCESS)
    key.GetValue_bool_IfOk(kVal_UseCloud, UseCloud);
  key.GetValue_bool_IfOk(kVal_UseLocalDic, UseLocalDict);
  key.GetValue_bool_IfOk(kVal_ShowSource, ShowSource);
  key.GetValue_bool_IfOk(kVal_HttpFallback, AllowHttpFallback);
  CommunityUpload = UseCloud;
  key.GetValue_bool_IfOk(kVal_CommunityUp, CommunityUpload);
  CommunityUpload = UseCloud && CommunityUpload;
  key.GetValue_UInt32_IfOk(kVal_CloudBudget, CloudBudgetMs);
  key.GetValue_UInt32_IfOk(kVal_DictBudget, DictBudgetMs);
  key.GetValue_UInt32_IfOk(kVal_MaskBudget, MaskBudgetMs);
}

void CSettings::Save() const
{
  NRegistry::CKey key;
  if (key.Create(HKEY_CURRENT_USER, kKeyPath) != ERROR_SUCCESS)
    return;

  key.SetValue(kVal_Enabled, Enabled);
  if (!OnboardingCompleted)
    key.SetValue(kVal_Onboarding, false);
  key.SetValue(kVal_UseCloud, UseCloud);
  key.SetValue(kVal_UseLocalDic, UseLocalDict);
  key.SetValue(kVal_ShowSource, ShowSource);
  key.SetValue(kVal_HttpFallback, AllowHttpFallback);
  key.SetValue(kVal_CommunityUp, UseCloud && CommunityUpload);
  if (OnboardingCompleted)
    key.SetValue(kVal_Onboarding, true);
  key.SetValue(kVal_CloudBudget, CloudBudgetMs);
  key.SetValue(kVal_DictBudget, DictBudgetMs);
  key.SetValue(kVal_MaskBudget, MaskBudgetMs);
}

CSettings GetSettings()
{
  CSettings s;
  s.Load();
  return s;
}

bool IsEnabled()
{
  CSettings s;
  s.Load();
  return s.Enabled;
}

void SetEnabled(bool enable)
{
  CSettings s;
  s.Load();
  s.Enabled = enable;
  s.Save();
}

}
