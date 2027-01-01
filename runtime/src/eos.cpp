// Epic Online Services: main loads its module with nn::ro and then initializes it. The module
// is not converted; its functions are answered here, and initialization fails. main then has no
// platform, checks for it before most calls, and leaves its online features off.
#include <stddef.h>

#include "unavailable.h"

namespace {
constexpr uint32_t kSuccess = 0, kNoConnection = 1;  // EOS_EResult; main only compares with 0
}

#define EOS_FAILS(NAME) \
    extern "C" uint32_t hle_##NAME() { LOG_UNAVAILABLE(#NAME); return kNoConnection; }
// They report through a callback that will not come: there is no platform to run it.
#define EOS_NEVER_ENDS(NAME) \
    extern "C" uint64_t hle_##NAME() { LOG_UNAVAILABLE(#NAME); return 0; }
// Nothing to give: no interface, account, request or notification, and a status of "logged out".
#define EOS_NONE(NAME) extern "C" uint64_t hle_##NAME() { return 0; }

EOS_FAILS(EOS_Initialize)
EOS_FAILS(EOS_Shutdown)
EOS_FAILS(EOS_Logging_SetCallback)
EOS_FAILS(EOS_Logging_SetLogLevel)
EOS_FAILS(EOS_Auth_CopyUserAuthToken)
EOS_FAILS(EOS_PlayerDataStorage_CopyFileMetadataAtIndex)
EOS_FAILS(EOS_PlayerDataStorage_DeleteCache)
EOS_FAILS(EOS_PlayerDataStorageFileTransferRequest_CancelRequest)
EOS_FAILS(EOS_ProductUserId_ToString)

EOS_NEVER_ENDS(EOS_Platform_Create)
EOS_NEVER_ENDS(EOS_Auth_Login)
EOS_NEVER_ENDS(EOS_Auth_Logout)
EOS_NEVER_ENDS(EOS_Auth_DeletePersistentAuth)
EOS_NEVER_ENDS(EOS_Connect_Login)
EOS_NEVER_ENDS(EOS_Connect_CreateUser)
EOS_NEVER_ENDS(EOS_Connect_AddNotifyAuthExpiration)
EOS_NEVER_ENDS(EOS_PlayerDataStorage_QueryFileList)
EOS_NEVER_ENDS(EOS_PlayerDataStorage_DeleteFile)
EOS_NEVER_ENDS(EOS_PlayerDataStorage_ReadFile)
EOS_NEVER_ENDS(EOS_PlayerDataStorage_WriteFile)

EOS_NONE(EOS_Platform_GetAuthInterface)
EOS_NONE(EOS_Platform_GetConnectInterface)
EOS_NONE(EOS_Platform_GetPlayerDataStorageInterface)
EOS_NONE(EOS_Platform_Release)
EOS_NONE(EOS_Platform_Tick)
EOS_NONE(EOS_Auth_GetLoggedInAccountsCount)
EOS_NONE(EOS_Auth_GetLoggedInAccountByIndex)
EOS_NONE(EOS_Auth_GetLoginStatus)
EOS_NONE(EOS_Auth_Token_Release)
EOS_NONE(EOS_Connect_GetLoggedInUsersCount)
EOS_NONE(EOS_Connect_GetLoggedInUserByIndex)
EOS_NONE(EOS_Connect_GetLoginStatus)
EOS_NONE(EOS_Connect_RemoveNotifyAuthExpiration)
EOS_NONE(EOS_EpicAccountId_IsValid)
EOS_NONE(EOS_ProductUserId_IsValid)
EOS_NONE(EOS_PlayerDataStorageFileTransferRequest_Release)
EOS_NONE(EOS_PlayerDataStorage_FileMetadata_Release)

extern "C" {

const char *hle_EOS_EResult_ToString(uint32_t result) {
    return result == kSuccess ? "EOS_Success" : result == kNoConnection ? "EOS_NoConnection" : "EOS_UnknownError";
}
uint32_t hle_EOS_EResult_IsOperationComplete(uint32_t) { return true; }

// nn::ro. main aborts if these fail, so the module is accepted and never used.
uint32_t hle__ZN2nn2ro10InitializeEv() { return 0; }
void hle__ZN2nn2ro8FinalizeEv() {}
uint32_t hle__ZN2nn2ro18RegisterModuleInfoEPNS0_16RegistrationInfoEPKv(void *, const void *) { return 0; }
uint32_t hle__ZN2nn2ro20UnregisterModuleInfoEPNS0_16RegistrationInfoE(void *) { return 0; }
uint32_t hle__ZN2nn2ro13GetBufferSizeEPmPKv(uint64_t *size, const void *) {
    *size = 0;
    return 0;
}
uint32_t hle__ZN2nn2ro10LoadModuleEPNS0_6ModuleEPKvPvmib(void *, const void *, void *, uint64_t, int, bool) {
    recomp_log("ro: the Epic module is not loaded; the runtime answers for it");
    return 0;
}
uint32_t hle__ZN2nn2ro12UnloadModuleEPNS0_6ModuleE(void *) { return 0; }

}  // extern "C"
