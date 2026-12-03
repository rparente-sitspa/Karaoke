#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace karaoke::net {

// Una scheda di rete come la vede Windows, ridotta a quello che serve per scegliere l'IP da
// mostrare (spec pc-control-panel, "Indirizzo IP del PC"; design D8).
struct AdapterInfo {
    std::string id;            // GUID della scheda, "{...}"
    std::string description;   // es. "Intel(R) Wi-Fi 6 AX201"
    std::string friendlyName;  // es. "Wi-Fi"
    std::uint32_t ifType = 0;  // IF_TYPE_*: 6 = Ethernet, 71 = Wi-Fi
    bool up = false;
    bool hasGateway = false;
    std::uint32_t metric = 0;  // metrica IPv4: più bassa = preferita
    std::vector<std::string> ipv4;
};

// Sceglie la scheda principale: attiva, con gateway predefinito, Ethernet o Wi-Fi, non virtuale
// né VPN; a parità, la metrica più bassa e poi il Wi-Fi/Ethernet fisico. Funzione pura, testabile.
std::optional<AdapterInfo> choosePrimaryAdapter(const std::vector<AdapterInfo>& adapters);

// Riconosce dal nome le schede virtuali e le VPN più comuni (Hyper-V, VirtualBox, VMware, WSL,
// TAP/TUN, WireGuard, Tailscale, ZeroTier, Cisco, Fortinet, …).
bool looksVirtual(const AdapterInfo& a);

// Schede del PC (GetAdaptersAddresses).
std::vector<AdapterInfo> listAdapters();

struct PrimaryNetwork {
    std::string ip;       // vuoto = nessuna rete
    std::string adapter;  // nome della scheda, es. "Wi-Fi"
    std::string adapterId;
};
PrimaryNetwork primaryNetwork();

// true se la rete della scheda indicata è classificata "Pubblica" (INetworkListManager); se la
// scheda non è nota, guarda tutte le reti connesse. nullopt se non si riesce a saperlo. Richiede
// COM inizializzato sul thread chiamante.
std::optional<bool> isPublicNetwork(const std::string& adapterId);

}  // namespace karaoke::net
