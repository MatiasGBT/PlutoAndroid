// Own program for network, account and services: what is missing has to say so.
#include "guest_libc.h"

namespace nn {
struct Result { uint32_t value; };
namespace socket {
struct SockAddr; struct AddrInfo; struct Config { char raw[64]; };
enum class Family : int {}; enum class Type : int {}; enum class Protocol : int {};
Result Initialize(const Config &);
int Socket(Family, Type, Protocol);
int Connect(int, const SockAddr *, uint32_t);
int GetLastError();
int GetAddrInfo(const char *, const char *, const AddrInfo *, AddrInfo **);
uint32_t InetHtonl(uint32_t);
uint16_t InetHtons(uint16_t);
}
namespace nifm {
Result Initialize();
bool IsNetworkAvailable();
bool IsNetworkRequestOnHold();
void SubmitNetworkRequestAndWait();
bool HandleNetworkRequestErrorResult();
}
namespace ssl {
struct Context { enum class SslVersion : int {}; Result Create(SslVersion); char raw[16]; };
}
namespace account {
struct Uid { uint64_t value[2]; };
struct UserHandle { uint64_t value[3]; };
void Initialize();
bool TryOpenPreselectedUser(UserHandle *);
Result GetLastOpenedUser(Uid *);
Result ListAllUsers(int *, Uid *, int);
Result OpenUser(UserHandle *, const Uid &);
Result IsNetworkServiceAccountAvailable(bool *, const UserHandle &);
Result EnsureNetworkServiceAccountAvailable(const UserHandle &);
}
namespace os { struct SystemEventType; bool TryWaitSystemEvent(SystemEventType *); }
namespace oe {
struct Language { char code[8]; };
Language GetDesiredLanguage();
os::SystemEventType *GetNotificationMessageEvent();
bool TryPopNotificationMessage(uint32_t *);
}
namespace ro {
struct Module;
Result GetBufferSize(uint64_t *, const void *);
Result LoadModule(Module *, const void *, void *, uint64_t, int, bool);
}
namespace swkbd {
struct String { char *text; uint64_t size; };
struct ShowKeyboardArg { char raw[0x500]; };
uint64_t GetRequiredStringBufferSize();
Result ShowKeyboard(String *, const ShowKeyboardArg &);
}
namespace web {
struct ShowWebPageArg { explicit ShowWebPageArg(const char *); char raw[0x2000]; };
struct WebPageReturnValue { WebPageReturnValue(); int GetWebExitReason() const; uint64_t GetLastUrlSize() const; char raw[0x2000]; };
Result ShowWebPage(WebPageReturnValue *, const ShowWebPageArg &);
}
namespace crypto::detail {
struct Sha1Impl { ~Sha1Impl(); void Initialize(); void Update(const void *, size_t); void GetHash(void *, size_t); char raw[0x68]; };
}
}  // namespace nn
extern "C" {
int nnsocketGetLastErrno();
void nnsocketSetLastErrno(int);
int nnsocketPoll(void *, uint64_t, int);
int64_t nnsocketRecv(int, void *, uint64_t, int);
void *nnsocketGetHostByNameWithOptions(const char *, void *, uint64_t);
uint32_t nnsslInitialize();
uint32_t nnsslContextGetContextId(void *, uint64_t *);
uint32_t EOS_Initialize(const void *);
void *EOS_Platform_Create(const void *);
void *EOS_Platform_GetAuthInterface(void *);
int EOS_Auth_GetLoggedInAccountsCount(void *);
const char *EOS_EResult_ToString(uint32_t);
}

EXPORT uint64_t check_no_network() {
    Checks check;
    nn::socket::Config config = {};
    check(!nn::socket::Initialize(config).value);
    check(nn::socket::Socket({}, {}, {}) == -1 && nn::socket::GetLastError() == 100);
    nnsocketSetLastErrno(0);
    check(nnsocketGetLastErrno() == 0);
    check(nnsocketRecv(3, nullptr, 0, 0) == -1 && nnsocketGetLastErrno() == 100);
    nn::socket::AddrInfo *list = nullptr;
    check(nn::socket::GetAddrInfo("host", "80", nullptr, &list) != 0 && !list);
    check(!nnsocketGetHostByNameWithOptions("host", nullptr, 0));
    check(nn::socket::InetHtonl(0x01020304) == 0x04030201 && nn::socket::InetHtons(0x0102) == 0x0201);
    check(nnsocketPoll(nullptr, 0, 5) == 0 && nnsocketPoll(&config, 1, 5) == -1);
    check(!nn::nifm::Initialize().value && !nn::nifm::IsNetworkAvailable() && !nn::nifm::IsNetworkRequestOnHold());
    nn::nifm::SubmitNetworkRequestAndWait();
    check(!nn::nifm::IsNetworkAvailable() && !nn::nifm::HandleNetworkRequestErrorResult());
    nn::ssl::Context context;
    uint64_t id = 0;
    check(!nnsslInitialize() && context.Create({}).value && nnsslContextGetContextId(&context, &id) && !id);
    return check.failed;
}

EXPORT uint64_t check_epic() {
    Checks check;
    uint64_t size = 1;
    check(!nn::ro::GetBufferSize(&size, nullptr).value && !nn::ro::LoadModule(nullptr, nullptr, nullptr, size, 1, false).value);
    uint32_t result = EOS_Initialize(nullptr);
    check(result && !strcmp(EOS_EResult_ToString(result), "EOS_NoConnection"));
    void *platform = EOS_Platform_Create(nullptr);
    check(!platform && !EOS_Platform_GetAuthInterface(platform) && !EOS_Auth_GetLoggedInAccountsCount(nullptr));
    return check.failed;
}

EXPORT uint64_t check_user() {
    Checks check;
    nn::account::UserHandle handle = {}, other = {};
    nn::account::Uid user = {}, listed[8] = {};
    int count = 0;
    nn::account::Initialize();
    check(nn::account::TryOpenPreselectedUser(&handle) && handle.value[0]);
    check(!nn::account::GetLastOpenedUser(&user).value && (user.value[0] | user.value[1]));
    check(!nn::account::ListAllUsers(&count, listed, 8).value && count == 1 && !memcmp(&user, listed, sizeof user));
    check(!nn::account::ListAllUsers(&count, listed, 0).value && count == 0);
    check(!nn::account::OpenUser(&other, user).value && !memcmp(&handle, &other, sizeof handle));
    bool online = true;
    check(!nn::account::IsNetworkServiceAccountAvailable(&online, handle).value && !online);
    check(nn::account::EnsureNetworkServiceAccountAvailable(handle).value);
    return check.failed;
}

EXPORT uint64_t check_system() {
    Checks check;
    check(!strcmp(nn::oe::GetDesiredLanguage().code, "es-419"));
    uint32_t message;
    check(!nn::os::TryWaitSystemEvent(nn::oe::GetNotificationMessageEvent()) && !nn::oe::TryPopNotificationMessage(&message));
    static char text[0x1000];
    text[0] = 'x';
    static nn::swkbd::ShowKeyboardArg keyboard;
    nn::swkbd::String string = {text, sizeof text};
    check(nn::swkbd::GetRequiredStringBufferSize() <= sizeof text);
    check(nn::swkbd::ShowKeyboard(&string, keyboard).value && !text[0]);
    nn::web::ShowWebPageArg page("https://example.invalid/");
    nn::web::WebPageReturnValue closed;
    check(nn::web::ShowWebPage(&closed, page).value && closed.GetWebExitReason() < 2 && !closed.GetLastUrlSize());
    return check.failed;
}

// Published examples of SHA-1, and lengths around the 64-byte block.
EXPORT uint64_t check_sha1() {
    Checks check;
    auto starts = [](const char *text, size_t size, size_t step, uint32_t expected) {
        nn::crypto::detail::Sha1Impl sha;
        uint8_t out[20];
        sha.Initialize();
        for (size_t at = 0; at < size; at += step) sha.Update(text + at, size - at < step ? size - at : step);
        sha.GetHash(out, 20);
        return (uint32_t{out[0]} << 24 | out[1] << 16 | out[2] << 8 | out[3]) == expected;
    };
    check(starts("", 0, 1, 0xDA39A3EE));
    check(starts("abc", 3, 3, 0xA9993E36));
    const char *longer = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(starts(longer, 56, 56, 0x84983E44) && starts(longer, 56, 7, 0x84983E44));
    static char many[1000];
    memset(many, 'a', sizeof many);
    check(starts(many, 55, 55, 0xC1C8BBDC) && starts(many, 64, 13, 0x0098BA82) && starts(many, 1000, 64, 0x291E9A6C));
    return check.failed;
}

EXPORT void abort_unknown_user() {
    nn::account::UserHandle handle;
    nn::account::OpenUser(&handle, {{5, 5}});
}
