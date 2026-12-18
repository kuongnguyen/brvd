#pragma once
#include "device_manager.hpp"
#include "elm_init.hpp"
#include "brvd/obd.hpp"

brvd::bluetooth::Discovery brvd_ble_discovery();

brvd::bluetooth::ConnectionTransport& brvd_ble_gatt_transport();

brvd::IObdTransport& brvd_ble_obd_transport();

brvd::bluetooth::ElmInitInfo brvd_ble_elm_info();

bool brvd_ble_init_nvs();

brvd::bluetooth::PeerStore& brvd_ble_peer_store();

bool brvd_ble_start();

brvd::bluetooth::PhoneTimeControl brvd_ble_phone_time_control();
brvd::bluetooth::PhoneTimeStatus brvd_ble_phone_time_status();
bool brvd_ble_start_phone_sync(bool manual_pairing);
void brvd_ble_stop_phone_sync();
void brvd_ble_forget_phone();
void brvd_ble_phone_sync_tick(std::uint32_t now_ms);

// Pure BLE Current Time Service (0x2A2B, local ICT UTC+7) -> UTC epoch parser & formatter; exposed for host tests.
bool brvd_ble_parse_cts_time(const std::uint8_t* data, std::size_t len, std::int64_t& out_utc_epoch);
void brvd_ble_format_ict_time(std::int64_t utc_epoch_seconds, char* out, std::size_t size);

