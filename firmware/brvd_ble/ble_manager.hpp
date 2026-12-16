#pragma once
#include "device_manager.hpp"

brvd::bluetooth::Discovery brvd_ble_discovery();

brvd::bluetooth::ConnectionTransport& brvd_ble_gatt_transport();

bool brvd_ble_start();
