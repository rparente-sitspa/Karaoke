#include "net/network_info.hpp"

// clang-format off
#include <winsock2.h>
// clang-format on
#include <iphlpapi.h>
#include <netlistmgr.h>
#include <wrl/client.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <cctype>

#include "util/log.hpp"

namespace karaoke::net {

namespace {

constexpr std::uint32_t kIfEthernet = 6;
constexpr std::uint32_t kIfWifi = 71;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

}  // namespace

bool looksVirtual(const AdapterInfo& a) {
    static constexpr std::array kWords = {
        "virtual",  "hyper-v", "vmware",  "virtualbox", "vethernet", "wsl",
        "tap-",     "tap ",    "tun",     "wireguard",  "wintun",    "tailscale",
        "zerotier", "vpn",     "cisco",   "anyconnect", "fortinet",  "openvpn",
        "nordlynx", "pangp",   "juniper", "loopback",   "bluetooth", "npcap"};
    const std::string text = lower(a.description + " " + a.friendlyName);
    return std::any_of(kWords.begin(), kWords.end(),
                       [&](const char* w) { return text.find(w) != std::string::npos; });
}

std::optional<AdapterInfo> choosePrimaryAdapter(const std::vector<AdapterInfo>& adapters) {
    std::optional<AdapterInfo> best;
    for (const auto& a : adapters) {
        if (!a.up || !a.hasGateway || a.ipv4.empty())
            continue;
        if (a.ifType != kIfEthernet && a.ifType != kIfWifi)
            continue;
        if (looksVirtual(a))
            continue;
        if (!best || a.metric < best->metric)
            best = a;
    }
    return best;
}

std::vector<AdapterInfo> listAdapters() {
    std::vector<AdapterInfo> out;
    ULONG size = 16 * 1024;
    std::vector<std::uint8_t> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_INET,
                                  GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST |
                                      GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()),
                                  &size);
    }
    if (rc != NO_ERROR)
        return out;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        AdapterInfo info;
        info.id = a->AdapterName;
        info.description = util::toUtf8(a->Description ? a->Description : L"");
        info.friendlyName = util::toUtf8(a->FriendlyName ? a->FriendlyName : L"");
        info.ifType = a->IfType;
        info.up = a->OperStatus == IfOperStatusUp;
        info.hasGateway = a->FirstGatewayAddress != nullptr;
        info.metric = a->Ipv4Metric;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            if (u->Address.lpSockaddr->sa_family != AF_INET)
                continue;
            char text[INET_ADDRSTRLEN] = {};
            const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
            inet_ntop(AF_INET, &sin->sin_addr, text, sizeof text);
            const std::string ip = text;
            if (ip.rfind("169.254.", 0) == 0)
                continue;  // indirizzo automatico senza DHCP
            info.ipv4.push_back(ip);
        }
        out.push_back(std::move(info));
    }
    return out;
}

PrimaryNetwork primaryNetwork() {
    PrimaryNetwork n;
    if (const auto a = choosePrimaryAdapter(listAdapters())) {
        n.ip = a->ipv4.front();
        n.adapter = a->friendlyName;
        n.adapterId = a->id;
    }
    return n;
}

std::optional<bool> isPublicNetwork(const std::string& adapterId) {
    using Microsoft::WRL::ComPtr;
    ComPtr<INetworkListManager> nlm;
    if (FAILED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&nlm))))
        return std::nullopt;
    ComPtr<IEnumNetworkConnections> connections;
    if (FAILED(nlm->GetNetworkConnections(&connections)))
        return std::nullopt;

    std::optional<bool> forAdapter;
    bool anyPublic = false;
    bool anyConnected = false;
    for (;;) {
        ComPtr<INetworkConnection> c;
        ULONG fetched = 0;
        if (connections->Next(1, &c, &fetched) != S_OK || fetched == 0)
            break;
        VARIANT_BOOL connected = VARIANT_FALSE;
        c->get_IsConnected(&connected);
        if (!connected)
            continue;
        ComPtr<INetwork> network;
        if (FAILED(c->GetNetwork(&network)))
            continue;
        NLM_NETWORK_CATEGORY category{};
        if (FAILED(network->GetCategory(&category)))
            continue;
        const bool isPublic = category == NLM_NETWORK_CATEGORY_PUBLIC;
        anyConnected = true;
        anyPublic = anyPublic || isPublic;

        GUID guid{};
        if (SUCCEEDED(c->GetAdapterId(&guid))) {
            wchar_t text[64] = {};
            StringFromGUID2(guid, text, 64);
            if (_wcsicmp(text, std::wstring(adapterId.begin(), adapterId.end()).c_str()) == 0)
                forAdapter = isPublic;
        }
    }
    if (forAdapter)
        return forAdapter;
    if (anyConnected)
        return anyPublic;
    return std::nullopt;
}

}  // namespace karaoke::net
