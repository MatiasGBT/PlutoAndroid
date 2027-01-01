// nn::socket, nn::ssl, nn::nifm and nn::nsd: there is no network. The libraries initialize, as
// on a console without a connection; anything that would need one fails with an error.
#include <arpa/inet.h>
#include <errno.h>
#include <time.h>

#include "unavailable.h"

namespace {

// main uses Linux numbers for these errors, the same as bionic.
thread_local int last_error;

int64_t no_network(const char *name) {
    static std::atomic<bool> logged;
    if (!logged.exchange(true)) recomp_log("not available: network (%s)", name);
    last_error = ENETDOWN;
    return -1;
}

void pause_ms(int64_t ms) {
    timespec t = {ms / 1000, ms % 1000 * 1'000'000};
    nanosleep(&t, nullptr);
}

}  // namespace

// recv and send return 64 bits; the others, the lower 32.
#define NO_NETWORK(NAME, READABLE) \
    extern "C" int64_t hle_##NAME() { return no_network(READABLE); }

NO_NETWORK(_ZN2nn6socket10GetSockOptEiNS0_5LevelENS0_6OptionEPvPj, "GetSockOpt")
NO_NETWORK(_ZN2nn6socket10SetSockOptEiNS0_5LevelENS0_6OptionEPKvj, "SetSockOpt")
NO_NETWORK(_ZN2nn6socket4BindEiPKNS0_8SockAddrEj, "Bind")
NO_NETWORK(_ZN2nn6socket4RecvEiPvmNS0_7MsgFlagE, "Recv")
NO_NETWORK(_ZN2nn6socket4SendEiPKvmNS0_7MsgFlagE, "Send")
NO_NETWORK(_ZN2nn6socket5CloseEi, "Close")
NO_NETWORK(_ZN2nn6socket5FcntlEiNS0_12FcntlCommandEz, "Fcntl")
NO_NETWORK(_ZN2nn6socket6AcceptEiPNS0_8SockAddrEPj, "Accept")
NO_NETWORK(_ZN2nn6socket6ListenEii, "Listen")
NO_NETWORK(_ZN2nn6socket6SelectEiPNS0_5FdSetES2_S2_PNS0_7TimeValE, "Select")
NO_NETWORK(_ZN2nn6socket6SocketENS0_6FamilyENS0_4TypeENS0_8ProtocolE, "Socket")
NO_NETWORK(_ZN2nn6socket7ConnectEiPKNS0_8SockAddrEj, "Connect")
NO_NETWORK(_ZN2nn6socket8ShutdownEiNS0_14ShutdownMethodE, "Shutdown")
NO_NETWORK(nnsocketBind, "Bind")
NO_NETWORK(nnsocketClose, "Close")
NO_NETWORK(nnsocketConnect, "Connect")
NO_NETWORK(nnsocketFcntl, "Fcntl")
NO_NETWORK(nnsocketGetPeerName, "GetPeerName")
NO_NETWORK(nnsocketGetSockName, "GetSockName")
NO_NETWORK(nnsocketGetSockOpt, "GetSockOpt")
NO_NETWORK(nnsocketRecv, "Recv")
NO_NETWORK(nnsocketResolverGetOption, "ResolverGetOption")
NO_NETWORK(nnsocketResolverSetOption, "ResolverSetOption")
NO_NETWORK(nnsocketSend, "Send")
NO_NETWORK(nnsocketSetSockOpt, "SetSockOpt")
NO_NETWORK(nnsocketSocket, "Socket")

extern "C" {

uint32_t hle__ZN2nn6socket10InitializeERKNS0_6ConfigE() { return 0; }
int hle__ZN2nn6socket12GetLastErrorEv() { return last_error; }
int hle_nnsocketGetLastErrno() { return last_error; }
void hle_nnsocketSetLastErrno(int error) { last_error = error; }
uint32_t hle__ZN2nn6socket9InetHtonlEj(uint32_t value) { return htonl(value); }
uint16_t hle__ZN2nn6socket9InetHtonsEt(uint16_t value) { return htons(value); }
uint16_t hle_nnsocketInetHtons(uint16_t value) { return htons(value); }
uint16_t hle_nnsocketInetNtohs(uint16_t value) { return ntohs(value); }

// Any result other than 0 is an error for main.
int hle__ZN2nn6socket11GetAddrInfoEPKcS2_PKNS0_8AddrInfoEPPS3_() { return no_network("GetAddrInfo"); }
void hle__ZN2nn6socket12FreeAddrInfoEPNS0_8AddrInfoE(void *) {}  // GetAddrInfo never gives a list
void *hle_nnsocketGetHostByNameWithOptions() {
    no_network("GetHostByName");
    return nullptr;
}

// libcurl also uses it to sleep, with no descriptors.
int hle_nnsocketPoll(void *, uint64_t count, int timeout) {
    if (count) return no_network("Poll");
    if (timeout > 0) pause_ms(timeout);
    return 0;
}

uint32_t hle__ZN2nn4nifm10InitializeEv() { return 0; }
bool hle__ZN2nn4nifm18IsNetworkAvailableEv() {
    LOG_UNAVAILABLE("network (nifm)");
    return false;
}
void hle__ZN2nn4nifm20SubmitNetworkRequestEv() {}
void hle__ZN2nn4nifm20CancelNetworkRequestEv() {}
void hle__ZN2nn4nifm27SubmitNetworkRequestAndWaitEv() {}
// "The user solved it, try again".
bool hle__ZN2nn4nifm31HandleNetworkRequestErrorResultEv() { return false; }
// A thread of main asks this in a loop that only yields. The answer never changes, so the
// wait keeps that thread from using a whole core. main does not hold its lock here.
bool hle__ZN2nn4nifm22IsNetworkRequestOnHoldEv() {
    pause_ms(100);
    return false;
}

uint32_t hle_nnsslInitialize() { return 0; }
uint32_t hle_nnsslFinalize() { return 0; }

}  // extern "C"

UNAVAILABLE(_ZN2nn4nifm22GetCurrentProxySettingEPNS0_12ProxySettingE, "nifm::GetCurrentProxySetting")
UNAVAILABLE(_ZN2nn3nsd9ResolveExEPNS0_4FqdnERKS1_, "nsd::ResolveEx")
UNAVAILABLE(_ZN2nn3ssl7Context6CreateENS1_10SslVersionE, "ssl::Context::Create")
UNAVAILABLE(_ZN2nn3ssl10Connection19GetVerifyCertErrorsEPNS_6ResultEPjS4_j, "ssl::GetVerifyCertErrors")
UNAVAILABLE(_ZN2nn3ssl10Connection19SetServerCertBufferEPcj, "ssl::SetServerCertBuffer")
UNAVAILABLE(nnsslConnectionCreate, "nnsslConnectionCreate")
UNAVAILABLE(nnsslConnectionDestroy, "nnsslConnectionDestroy")
UNAVAILABLE(nnsslConnectionDoHandshakeWithCertBuffer, "nnsslConnectionDoHandshakeWithCertBuffer")
UNAVAILABLE(nnsslConnectionGetConnectionId, "nnsslConnectionGetConnectionId")
UNAVAILABLE(nnsslConnectionGetVerifyCertError, "nnsslConnectionGetVerifyCertError")
UNAVAILABLE(nnsslConnectionPeek, "nnsslConnectionPeek")
UNAVAILABLE(nnsslConnectionPending, "nnsslConnectionPending")
UNAVAILABLE(nnsslConnectionRead, "nnsslConnectionRead")
UNAVAILABLE(nnsslConnectionSetHostName, "nnsslConnectionSetHostName")
UNAVAILABLE(nnsslConnectionSetIoMode, "nnsslConnectionSetIoMode")
UNAVAILABLE(nnsslConnectionSetOption, "nnsslConnectionSetOption")
UNAVAILABLE(nnsslConnectionSetSessionCacheMode, "nnsslConnectionSetSessionCacheMode")
UNAVAILABLE(nnsslConnectionSetSocketDescriptor, "nnsslConnectionSetSocketDescriptor")
UNAVAILABLE(nnsslConnectionSetVerifyOption, "nnsslConnectionSetVerifyOption")
UNAVAILABLE(nnsslConnectionWrite, "nnsslConnectionWrite")
UNAVAILABLE(nnsslContextDestroy, "nnsslContextDestroy")
UNAVAILABLE(nnsslContextGetContextId, "nnsslContextGetContextId")
