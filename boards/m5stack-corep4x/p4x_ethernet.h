#pragma once

#include <string>

// Start queues PHY initialization. Ready requires a live link and an IPv4 lease.
bool p4xEthernetStart();
bool p4xEthernetReady();
std::string p4xEthernetIp();
std::string p4xEthernetMac();
