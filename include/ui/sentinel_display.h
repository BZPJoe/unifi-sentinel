#pragma once

#include "services/unifi_client.h"

namespace ui {

void sentinelDisplayBegin();
void sentinelDisplaySetConnectivity(bool wifiConnected, bool apiConfigured);
void sentinelDisplaySetLatencyWarning(uint16_t latencyMs);
void sentinelDisplaySetSnapshot(const services::UnifiSnapshot& snapshot);
void sentinelDisplayAnimate();

}  // namespace ui
