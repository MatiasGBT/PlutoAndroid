// nn::account, nn::oe, nn::err, nn::web and nn::swkbd: one fixed local user without an online
// account, and no system dialogs.
#include <string.h>

#include "game_menu.h"
#include "os_sync.h"
#include "unavailable.h"

namespace {

struct Uid { uint64_t value[2]; };
struct UserHandle { uint64_t value[3]; };
constexpr Uid kUser = {{0x1, 0x68616465735F7031}};
constexpr UserHandle kHandle = {{1, 0, 0}};

// nn::settings::LanguageCode: the code itself, in 8 bytes.
char g_language[8] = "en-US";
OsEvent g_notifications = {1, 0, {}, 0, 0};

}  // namespace

bool recomp_set_language(const char *code) {
    if (!*code || strlen(code) >= sizeof g_language) {
        recomp_log("invalid language: %s", code);
        return false;
    }
    strncpy(g_language, code, sizeof g_language);
    return true;
}

const char *recomp_language() { return g_language; }

extern "C" {
void hle__ZN2nn7account10InitializeEv() {}
bool hle__ZN2nn7account22TryOpenPreselectedUserEPNS0_10UserHandleE(UserHandle *handle) {
    *handle = kHandle;
    return true;
}
uint32_t hle__ZN2nn7account17GetLastOpenedUserEPNS0_3UidE(Uid *user) {
    *user = kUser;
    return 0;
}
uint32_t hle__ZN2nn7account12ListAllUsersEPiPNS0_3UidEi(int *count, Uid *users, int limit) {
    *count = limit > 0;
    if (limit > 0) users[0] = kUser;
    return 0;
}
uint32_t hle__ZN2nn7account8OpenUserEPNS0_10UserHandleERKNS0_3UidE(UserHandle *handle, const Uid *user) {
    if (memcmp(user, &kUser, sizeof kUser)) os_fatal("account: OpenUser on an unknown user");
    *handle = kHandle;
    return 0;
}
void hle__ZN2nn7account9CloseUserERKNS0_10UserHandleE(const UserHandle *) {}
uint32_t hle__ZN2nn7account32IsNetworkServiceAccountAvailableEPbRKNS0_10UserHandleE(bool *available,
                                                                                    const UserHandle *) {
    *available = false;
    return 0;
}
// An AsyncContext only means something after a request is accepted, and none is.
void hle__ZN2nn7account12AsyncContextC1Ev(void *) {}
void hle__ZN2nn7account12AsyncContextD1Ev(void *) {}
void hle__ZN2nn7account12AsyncContext14GetSystemEventEPNS_2os11SystemEventE() {
    os_fatal("account: GetSystemEvent without a request");
}
void hle__ZN2nn7account12AsyncContext9GetResultEv() { os_fatal("account: GetResult without a request"); }

void hle__ZN2nn2oe10InitializeEv() { game_menu_start(); }
uint64_t hle__ZN2nn2oe18GetDesiredLanguageEv() {
    uint64_t code;
    memcpy(&code, g_language, sizeof code);
    return code;
}
// Clock speeds of the console: nothing to do here.
void hle__ZN2nn2oe15SetCpuBoostModeENS0_12CpuBoostModeE(int) {}
void hle__ZN2nn2oe27SetPerformanceConfigurationENS0_15PerformanceModeEi(int, int) {}
// The runtime sends no messages yet, whether they are enabled or not.
void hle__ZN2nn2oe28SetResumeNotificationEnabledEb(bool) {}
void hle__ZN2nn2oe42SetOperationModeChangedNotificationEnabledEb(bool) {}
OsEvent *hle__ZN2nn2oe27GetNotificationMessageEventEv() { return &g_notifications; }
bool hle__ZN2nn2oe25TryPopNotificationMessageEPj(uint32_t *) { return false; }

void hle__ZN2nn3err9ShowErrorENS_6ResultE(uint32_t result) {
    recomp_log("the game shows the system error %u-%u (%#x)", result & 0x1FF, result >> 9 & 0x1FFF, result);
}

// The arguments are not read: the page is never shown. main asks for the reason even so.
void hle__ZN2nn3web14ShowWebPageArgC1EPKc(void *, const char *) {}
void hle__ZN2nn3web14ShowWebPageArg14SetCallbackUrlEPKc(void *, const char *) {}
void hle__ZN2nn3web14ShowWebPageArg18SetCallbackableUrlEPKc(void *, const char *) {}
void hle__ZN2nn3web18WebPageReturnValueC1Ev(void *) {}
int hle__ZNK2nn3web18WebPageReturnValue16GetWebExitReasonEv(const void *) { return 1; }  // closed by the user
uint64_t hle__ZNK2nn3web18WebPageReturnValue14GetLastUrlSizeEv(const void *) { return 0; }
const char *hle__ZNK2nn3web18WebPageReturnValue10GetLastUrlEv(const void *) { return ""; }

struct KeyboardString {
    char *text;
    uint64_t size;
};
void hle__ZN2nn5swkbd10MakePresetEPNS0_14KeyboardConfigENS0_6PresetE(void *, int) {}
uint64_t hle__ZN2nn5swkbd25GetRequiredWorkBufferSizeEb(bool) { return 0x1000; }
uint64_t hle__ZN2nn5swkbd27GetRequiredStringBufferSizeEv() { return 0x1000; }
// main reads the text before looking at the result, so it has to be a valid string.
uint32_t hle__ZN2nn5swkbd12ShowKeyboardEPNS0_6StringERKNS0_15ShowKeyboardArgE(KeyboardString *out, const void *) {
    LOG_UNAVAILABLE("swkbd::ShowKeyboard");
    if (out->text && out->size) out->text[0] = 0;
    return kUnavailable;
}

}  // extern "C"

UNAVAILABLE(_ZN2nn7account36EnsureNetworkServiceAccountAvailableERKNS0_10UserHandleE,
            "account::EnsureNetworkServiceAccountAvailable")
UNAVAILABLE(_ZN2nn7account37LoadNetworkServiceAccountIdTokenCacheEPmPcmRKNS0_10UserHandleE,
            "account::LoadNetworkServiceAccountIdTokenCache")
UNAVAILABLE(_ZN2nn7account44EnsureNetworkServiceAccountIdTokenCacheAsyncEPNS0_12AsyncContextERKNS0_10UserHandleE,
            "account::EnsureNetworkServiceAccountIdTokenCacheAsync")
UNAVAILABLE(_ZN2nn3web11ShowWebPageEPNS0_18WebPageReturnValueERKNS0_14ShowWebPageArgE, "web::ShowWebPage")
