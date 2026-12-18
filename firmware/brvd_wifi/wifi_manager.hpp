#pragma once
#include "network_manager.hpp"

brvd::wifi::Discovery brvd_wifi_discovery();
brvd::wifi::StationTransport& brvd_wifi_station_transport();
brvd::wifi::CredentialStore& brvd_wifi_credential_store();
bool brvd_wifi_start();

// Pure UTC -> UTC+7 (ICT, "YYYY-MM-DD HH:MM") formatter; exposed for deterministic host tests.
void brvd_wifi_format_ict_time(std::int64_t utc_epoch_seconds, char* out, std::size_t size);
