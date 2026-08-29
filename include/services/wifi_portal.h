#pragma once

#include "services/unifi_client.h"

namespace services {

bool portalConnect();
void portalLoop();
void portalUpdateTelemetry(const UnifiSnapshot& snapshot);
bool portalConsumeSettingsChanged();
bool portalConsumeRefreshRequest();
bool portalConsumeUpdateRequest();
void portalSetUpdaterStatus(const String& status);
void portalResetAndReboot();

}  // namespace services
