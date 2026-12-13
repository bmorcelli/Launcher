#pragma once
#include "p4x_ethernet.h"

void p4xNetworkSetup();
bool p4xEnableWifi();
enum class P4xLink { Offline, Ethernet, Station, AccessPoint };
P4xLink p4xChooseNetwork(bool webUi);
void p4xWebUi();
