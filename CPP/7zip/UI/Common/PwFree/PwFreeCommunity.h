// PwFreeCommunity.h - UnlockZip Community Incremental Password Vault (ASCII-safe)
// Supports: Content-based SHA-256 fingerprint, k-Anonymity 6-hex prefix lookup,
// cursor-based delta dictionary sync, and opt-in async password contribution.

#ifndef ZIP7_INC_PW_FREE_COMMUNITY_H
#define ZIP7_INC_PW_FREE_COMMUNITY_H

#include "../../../../Common/MyString.h"
#include "../../../../Common/MyVector.h"

namespace NPwFree {

// Computes a path/filename/timestamp-independent SHA-256 fingerprint of an archive.
bool Community_ComputeFingerprint(const FString &arcPath, AString &outHex64, UInt64 &outFileSize);

// k-Anonymity lookup: sends ONLY first 6 hex chars of SHA-256 + fileSize,
// filters exact hash matches locally.
bool Community_LookupByPrefix(const FString &arcPath, CObjectVector<UString> &outPasswords);

// Cursor-based incremental delta sync: pulls new community passwords since last cursor
// and appends them to %APPDATA%\UnlockZip\community_delta.txt.
unsigned Community_SyncDelta(bool forceNow, UInt64 *outCursor = NULL);

// Loads locally cached incremental community wordlist into 'outPasswords'.
bool Community_LoadCachedDelta(CObjectVector<UString> &outPasswords);

// Opt-in async contribution: if CommunityUpload is enabled in settings, spawns a
// detached background thread to upload (fullHash, fileSize, password). Never blocks.
void Community_ContributeAsync(const FString &arcPath, const UString &password);

// Returns current local delta cursor & cached wordlist count.
void Community_GetLocalStats(UInt64 &outCursor, unsigned &outCachedWords);

} // namespace NPwFree

#endif
