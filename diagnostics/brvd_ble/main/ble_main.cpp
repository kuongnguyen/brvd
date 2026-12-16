#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_hosted_bt_host_stack.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"

static const char* TAG = "BRVD_BLE";

static void on_sync()
{
    ESP_LOGI(TAG, "NIMBLE_SYNC PASS");
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NIMBLE_RESET reason=%d", reason);
}

static void host_task(void*)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

extern "C" void app_main()
{
    ESP_LOGI(TAG, "BRVD P2.5.2 BLE DIAGNOSTIC");
    ESP_LOGI(TAG, "NO GATT CONNECTION / NO OBD REQUEST");

    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS_INIT FAIL: %s", esp_err_to_name(err));
        return;
    }

    esp_hosted_bt_host_stack_cfg_t bt =
        ESP_HOSTED_BT_HOST_STACK_CONFIG_DEFAULT();

    err = esp_hosted_bt_host_stack_setup(&bt);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HOSTED_SETUP FAIL: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "HOSTED_SETUP PASS");

    err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NIMBLE_INIT FAIL: %s", esp_err_to_name(err));
        return;
    }

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "NIMBLE_INIT PASS");
}
