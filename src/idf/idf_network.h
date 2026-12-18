#pragma once

#include "idf_wifi.h"
#if defined(M5STACK_COREP4X)
#include "p4x_network.h"
#endif

// Shared HTTP/OTA checks. Keep Wi-Fi association status specific to the station.
inline bool launcherNetworkReady() {
#if defined(M5STACK_COREP4X)
    if (p4xEthernetReady()) return true;
#endif
    return launcherWifiIsConnected();
}

inline std::string launcherNetworkMac() {
#if defined(M5STACK_COREP4X)
    if (p4xEthernetReady() || !hostedWifiAvailable) return p4xEthernetMac();
#endif
    return launcherWifiMac();
}
