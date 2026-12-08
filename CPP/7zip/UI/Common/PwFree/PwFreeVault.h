// PwFreeVault.h - Personal DPAPI-encrypted password vault (ASCII-safe)

#ifndef ZIP7_INC_PW_FREE_VAULT_H
#define ZIP7_INC_PW_FREE_VAULT_H

#include "../../../../Common/MyString.h"
#include "../../../../Common/MyVector.h"

namespace NPwFree {

struct CVaultEntry
{
  UString Password;
  UString Note;
};

bool Vault_List(CObjectVector<CVaultEntry> &out);
bool Vault_Add(const UString &password, const UString &note);
bool Vault_Remove(const UString &password);
unsigned Vault_ImportText(const UString &rawText);
void Vault_ExportText(UString &outText);

} // namespace NPwFree

#endif
