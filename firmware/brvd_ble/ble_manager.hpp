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
