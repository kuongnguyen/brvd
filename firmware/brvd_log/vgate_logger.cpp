#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "vgate_logger.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "wear_levelling.h"

namespace brvd::log {
namespace {

constexpr char kTag[] = "BRVD_LOG";
constexpr char kPartitionLabel[] = "brvd_log";
constexpr char kMountPath[] = "/logs";
constexpr std::size_t kRingCapacity = 16384;
constexpr std::size_t kMaxFileBytes = 256 * 1024;
constexpr unsigned kMaxKeptFiles = 12;

SemaphoreHandle_t g_file_mutex = nullptr;
portMUX_TYPE g_ring_mux = portMUX_INITIALIZER_UNLOCKED;

char* g_ring = nullptr;
std::size_t g_ring_head = 0;
std::size_t g_ring_tail = 0;
std::size_t g_ring_used = 0;
std::uint32_t g_ring_dropped = 0;

std::atomic<StorageState> g_state{StorageState::Unavailable};
wl_handle_t g_wl_handle = WL_INVALID_HANDLE;
tinyusb_msc_storage_handle_t g_msc_storage = nullptr;
vprintf_like_t g_prev_vprintf = nullptr;

FILE* g_file = nullptr;
unsigned g_file_index = 0;
std::size_t g_file_bytes = 0;
bool g_initialized = false;

bool contains_ci(const char* haystack, const char* needle) {
    if (!haystack || !needle || !*needle) return false;
    const std::size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        std::size_t i = 0;
        while (i < nlen && p[i] &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
                   std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

// Strip ANSI color escape sequences (\x1b[...m) so log files are clean plain text on PC.
std::size_t strip_ansi(const char* src, std::size_t src_len, char* dst, std::size_t dst_cap) {
    std::size_t out = 0;
    for (std::size_t i = 0; i < src_len && out + 1 < dst_cap; ++i) {
        if (src[i] == '\x1b' && i + 1 < src_len && src[i + 1] == '[') {
            i += 2;
            while (i < src_len && src[i] != 'm' && src[i] != '\n') ++i;
            continue;
        }
        dst[out++] = src[i];
    }
    dst[out] = '\0';
    return out;
}

// Keep Vgate BLE, ELM327, Live OBD, and storage logs; skip simulated playback, idle SIM heartbeat, and noisy per-write NimBLE traces.
bool should_record_line(const char* line) {
    if (!line || !*line) return false;
    if (std::strstr(line, "SIM S")) return false;
    if (std::strstr(line, "Timing_us ")) return false;
    if (std::strstr(line, "Heartbeat ") && std::strstr(line, "mode=SIM")) return false;
    if (std::strstr(line, "GATT procedure initiated: write") || std::strstr(line, "att_handle=14 len=")) return false;
    if (std::strstr(line, "BRVD_BLE") || std::strstr(line, "BRVD_WIFI") || std::strstr(line, "BRVD_LOG") ||
        std::strstr(line, "brvd_ux5") || std::strstr(line, "NimBLE")) {
        return true;
    }
    return false;
}

// Privacy rule: VIN (Mode 09 PID 02 / response 49 02) must never be persisted to flash.
// Skip the leading ESP-IDF timestamp "I (349021) " so uptime digits like "4902" do not false-positive.
bool contains_vin_payload(const char* line) {
    if (!line) return false;
    const char* body = line;
    if (const char* close = std::strstr(line, ") ")) {
        if (close - line < 18) body = close + 2;
    }
    return contains_ci(body, "49 02") || contains_ci(body, "4902") || contains_ci(body, "0902");
}

void ring_push(const char* data, std::size_t len) {
    if (!g_ring || len == 0) return;
    portENTER_CRITICAL(&g_ring_mux);
    if (len > kRingCapacity - g_ring_used) {
        ++g_ring_dropped;
    } else {
        for (std::size_t i = 0; i < len; ++i) {
            g_ring[g_ring_head] = data[i];
            g_ring_head = (g_ring_head + 1) % kRingCapacity;
        }
        g_ring_used += len;
    }
    portEXIT_CRITICAL(&g_ring_mux);
}

std::size_t ring_pop(char* out, std::size_t max_len) {
    if (!g_ring || max_len == 0) return 0;
    std::size_t count = 0;
    portENTER_CRITICAL(&g_ring_mux);
    count = std::min(max_len, g_ring_used);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = g_ring[g_ring_tail];
        g_ring_tail = (g_ring_tail + 1) % kRingCapacity;
    }
    g_ring_used -= count;
    portEXIT_CRITICAL(&g_ring_mux);
    return count;
}

bool parse_log_index(const char* name, unsigned& index) {
    if (!name || std::strncmp(name, "vgate_", 6) != 0) return false;
    const char* p = name + 6;
    if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
    char* end = nullptr;
    const unsigned long val = std::strtoul(p, &end, 10);
    if (!end || std::strcmp(end, ".log") != 0) return false;
    index = static_cast<unsigned>(val);
    return true;
}

void prune_old_files_locked() {
    DIR* dir = opendir(kMountPath);
    if (!dir) return;
    unsigned indices[64]{};
    std::size_t count = 0;
    while (auto* ent = readdir(dir)) {
        unsigned idx = 0;
        if (parse_log_index(ent->d_name, idx) && count < 64) {
            indices[count++] = idx;
        }
    }
    closedir(dir);
    if (count <= kMaxKeptFiles) return;
    std::sort(indices, indices + count);
    const std::size_t to_remove = count - kMaxKeptFiles;
    for (std::size_t i = 0; i < to_remove; ++i) {
        char path[64];
        std::snprintf(path, sizeof(path), "%s/vgate_%03u.log", kMountPath, indices[i]);
        unlink(path);
    }
}

unsigned find_next_index_locked() {
    DIR* dir = opendir(kMountPath);
    if (!dir) return 1;
    unsigned max_idx = 0;
    while (auto* ent = readdir(dir)) {
        unsigned idx = 0;
        if (parse_log_index(ent->d_name, idx) && idx > max_idx) max_idx = idx;
    }
    closedir(dir);
    return max_idx + 1;
}

void sync_file_locked() {
    if (g_file) {
        std::fflush(g_file);
        ::fsync(fileno(g_file));
    }
}

void close_file_locked() {
    if (g_file) {
        sync_file_locked();
        std::fclose(g_file);
        g_file = nullptr;
    }
}

bool open_next_file_locked() {
    close_file_locked();
    if (g_state.load() != StorageState::Recording) return false;
    if (g_file_index == 0) g_file_index = find_next_index_locked();
    else ++g_file_index;
    prune_old_files_locked();
    char path[64];
    std::snprintf(path, sizeof(path), "%s/vgate_%03u.log", kMountPath, g_file_index);
    g_file = std::fopen(path, "a");
    if (!g_file) return false;
    g_file_bytes = 0;
    const unsigned long long ms = static_cast<unsigned long long>(esp_timer_get_time() / 1000);
    char header[128];
    const int n = std::snprintf(header, sizeof(header),
                                "=== BRVD VGATE LOG #%03u (uptime_ms=%llu, VIN redacted) ===\n",
                                g_file_index, ms);
    if (n > 0) {
        const std::size_t wrote = std::fwrite(header, 1, static_cast<std::size_t>(n), g_file);
        g_file_bytes += wrote;
        sync_file_locked();
    }
    return true;
}

bool ensure_current_file_locked() {
    if (g_file) return true;
    if (g_state.load() != StorageState::Recording) return false;
    if (g_file_index == 0 || g_file_bytes >= kMaxFileBytes) {
        return open_next_file_locked();
    }
    char path[64];
    std::snprintf(path, sizeof(path), "%s/vgate_%03u.log", kMountPath, g_file_index);
    g_file = std::fopen(path, "a");
    return g_file != nullptr;
}

bool drain_ring_locked(char* chunk, std::size_t chunk_cap) {
    bool wrote_any = false;
    for (;;) {
        const std::size_t got = ring_pop(chunk, chunk_cap);
        if (got == 0) break;
        if (g_file_index == 0 || g_file_bytes + got > kMaxFileBytes) {
            if (!open_next_file_locked()) return false;
        } else if (!ensure_current_file_locked()) {
            return false;
        }
        const std::size_t wrote = std::fwrite(chunk, 1, got, g_file);
        g_file_bytes += wrote;
        wrote_any = true;
    }
    return wrote_any;
}

void on_msc_event(tinyusb_msc_storage_handle_t handle, tinyusb_msc_event_t* event, void*) {
    if (!event) return;
    switch (event->id) {
    case TINYUSB_MSC_EVENT_MOUNT_START:
        if (event->mount_point == TINYUSB_MSC_STORAGE_MOUNT_USB) {
            // Host PC is claiming the USB drive: close open FATFS file immediately so unmount succeeds cleanly.
            g_state.store(StorageState::UsbMounted);
            if (g_file_mutex && xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                close_file_locked();
                xSemaphoreGive(g_file_mutex);
            }
        }
        break;
    case TINYUSB_MSC_EVENT_MOUNT_COMPLETE:
        if (event->mount_point == TINYUSB_MSC_STORAGE_MOUNT_APP) {
            g_state.store(StorageState::Recording);
        } else {
            g_state.store(StorageState::UsbMounted);
        }
        break;
    case TINYUSB_MSC_EVENT_FORMAT_REQUIRED:
        if (handle) {
            (void)tinyusb_msc_format_storage(handle);
        }
        break;
    case TINYUSB_MSC_EVENT_MOUNT_FAILED:
    case TINYUSB_MSC_EVENT_FORMAT_FAILED:
        g_state.store(StorageState::Unavailable);
        break;
    }
}

int log_vprintf_hook(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    const int ret = g_prev_vprintf ? g_prev_vprintf(fmt, args) : std::vprintf(fmt, args);

    if (g_ring && g_state.load() != StorageState::Unavailable) {
        char raw[320];
        const int n = std::vsnprintf(raw, sizeof(raw), fmt, copy);
        if (n > 0) {
            const std::size_t raw_len = std::min<std::size_t>(static_cast<std::size_t>(n), sizeof(raw) - 1);
            char clean[320];
            const std::size_t clean_len = strip_ansi(raw, raw_len, clean, sizeof(clean));
            if (clean_len > 0 && should_record_line(clean)) {
                if (contains_vin_payload(clean)) {
                    static constexpr char kRedacted[] = "[BRVD_LOG] [VIN_REDACTED]\n";
                    ring_push(kRedacted, sizeof(kRedacted) - 1);
                } else {
                    ring_push(clean, clean_len);
                }
            }
        }
    }
    va_end(copy);
    return ret;
}

void writer_task(void*) {
    char chunk[1024];
    std::int64_t last_flush_ms = 0;
    bool dirty = false;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (g_state.load() != StorageState::Recording) continue;

        const std::size_t got = ring_pop(chunk, sizeof(chunk));
        if (got == 0 && !dirty) continue;

        if (xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
            if (g_state.load() == StorageState::Recording) {
                if (got > 0) {
                    if (g_file_index == 0 || g_file_bytes + got > kMaxFileBytes) {
                        open_next_file_locked();
                    } else {
                        ensure_current_file_locked();
                    }
                    if (g_file) {
                        const std::size_t wrote = std::fwrite(chunk, 1, got, g_file);
                        g_file_bytes += wrote;
                        dirty = true;
                    }
                }
                const std::int64_t now_ms = esp_timer_get_time() / 1000;
                if (dirty && g_file && (now_ms - last_flush_ms >= 10000)) {
                    sync_file_locked();
                    last_flush_ms = now_ms;
                    dirty = false;
                }
            }
            xSemaphoreGive(g_file_mutex);
        }
    }
}

} // namespace

bool init() {
    if (g_initialized) return g_state.load() != StorageState::Unavailable;
    g_initialized = true;

    g_file_mutex = xSemaphoreCreateMutex();
    g_ring = static_cast<char*>(heap_caps_malloc(kRingCapacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!g_ring) g_ring = static_cast<char*>(std::malloc(kRingCapacity));
    if (!g_file_mutex || !g_ring) {
        ESP_LOGE(kTag, "Logger allocation failed");
        return false;
    }

    const esp_partition_t* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, kPartitionLabel);
    if (!part) {
        ESP_LOGE(kTag, "Partition '%s' not found", kPartitionLabel);
        return false;
    }

    esp_err_t err = wl_mount(part, &g_wl_handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "wl_mount failed: %s", esp_err_to_name(err));
        return false;
    }

    tinyusb_config_t tusb_cfg{};
    tusb_cfg.port = TINYUSB_PORT_DEFAULT_HS;
    tusb_cfg.phy.vbus_monitor_io = -1;
    tusb_cfg.task.size = TINYUSB_DEFAULT_TASK_SIZE;
    tusb_cfg.task.priority = TINYUSB_DEFAULT_TASK_PRIO;
    tusb_cfg.task.xCoreID = TINYUSB_DEFAULT_TASK_AFFINITY;
    err = tinyusb_driver_install(&tusb_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "tinyusb_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }

    tinyusb_msc_driver_config_t msc_drv_cfg{};
    msc_drv_cfg.callback = on_msc_event;
    err = tinyusb_msc_install_driver(&msc_drv_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "tinyusb_msc_install_driver failed: %s", esp_err_to_name(err));
        return false;
    }

    tinyusb_msc_storage_config_t storage_cfg{};
    storage_cfg.medium.wl_handle = g_wl_handle;
    storage_cfg.fat_fs.base_path = const_cast<char*>(kMountPath);
    storage_cfg.fat_fs.config.max_files = 4;
    storage_cfg.fat_fs.config.format_if_mount_failed = true;
    storage_cfg.fat_fs.config.allocation_unit_size = CONFIG_WL_SECTOR_SIZE;
    storage_cfg.fat_fs.do_not_format = false;
    storage_cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_APP;

    err = tinyusb_msc_new_storage_spiflash(&storage_cfg, &g_msc_storage);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "tinyusb_msc_new_storage_spiflash failed: %s", esp_err_to_name(err));
        return false;
    }

    g_state.store(StorageState::Recording);
    if (xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        open_next_file_locked();
        xSemaphoreGive(g_file_mutex);
    }

    g_prev_vprintf = esp_log_set_vprintf(log_vprintf_hook);
    xTaskCreate(writer_task, "vgate_log", 4096, nullptr, 2, nullptr);
    ESP_LOGI(kTag, "VGATE_LOGGER READY path=%s size=%lu KB usb_msc=HS_OTG",
             kMountPath, static_cast<unsigned long>(part->size / 1024));
    return true;
}

void write_line(const char* tag, const char* message) {
    if (!g_ring || !message) return;
    if (contains_vin_payload(message)) return;
    const unsigned long long ms = static_cast<unsigned long long>(esp_timer_get_time() / 1000);
    char line[256];
    const int n = std::snprintf(line, sizeof(line), "[%llu] %s: %s\n", ms, tag ? tag : "VGATE", message);
    if (n > 0) ring_push(line, std::min<std::size_t>(static_cast<std::size_t>(n), sizeof(line) - 1));
}

void flush() {
    if (!g_file_mutex || g_state.load() != StorageState::Recording) return;
    if (xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (g_state.load() == StorageState::Recording) {
            char chunk[512];
            drain_ring_locked(chunk, sizeof(chunk));
            sync_file_locked();
        }
        xSemaphoreGive(g_file_mutex);
    }
}

bool save_now() {
    if (!g_file_mutex || g_state.load() != StorageState::Recording) return false;
    if (xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) return false;
    bool ok = false;
    if (g_state.load() == StorageState::Recording) {
        char chunk[512];
        drain_ring_locked(chunk, sizeof(chunk));
        if (ensure_current_file_locked() && g_file) {
            const unsigned long long ms = static_cast<unsigned long long>(esp_timer_get_time() / 1000);
            char marker[96];
            const int n = std::snprintf(marker, sizeof(marker),
                                        "[%llu] BRVD_LOG: MANUAL_SAVE_FLUSH file=vgate_%03u.log\n",
                                        ms, g_file_index);
            if (n > 0) {
                g_file_bytes += std::fwrite(marker, 1, static_cast<std::size_t>(n), g_file);
            }
            close_file_locked();
            ok = true;
        }
    }
    xSemaphoreGive(g_file_mutex);
    return ok;
}

StorageState state() { return g_state.load(); }

namespace {
constexpr char kJourneysPath[] = "/logs/journeys.csv";
constexpr char kJourneysTemp[] = "/logs/journeys.new";
constexpr char kHealthLogPath[] = "/logs/health.csv";
struct FileLock {
    bool held{false};
    FileLock() { held = g_file_mutex && g_state.load() == StorageState::Recording &&
                        xSemaphoreTake(g_file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE; }
    ~FileLock() { if (held) xSemaphoreGive(g_file_mutex); }
    // The USB claim can arrive while we wait for the mutex.
    bool ok() const { return held && g_state.load() == StorageState::Recording; }
};
}

bool journeys_append(const char* data, unsigned length) {
    if (!data || length == 0) return false;
    FileLock lock;
    if (!lock.ok()) return false;
    FILE* file = std::fopen(kJourneysPath, "a");
    if (!file) return false;
    const bool wrote = std::fwrite(data, 1, length, file) == length;
    const bool closed = std::fclose(file) == 0;     // close flushes to the wear-levelled FAT
    return wrote && closed;
}

int journeys_load(void (*callback)(void*, const char*), void* context) {
    if (!callback) return -1;
    FileLock lock;
    if (!lock.ok()) return -1;
    FILE* file = std::fopen(kJourneysPath, "r");
    if (!file) return 0;                            // mounted but no history yet
    char line[160];
    int lines = 0;
    while (std::fgets(line, sizeof line, file)) {
        std::size_t n = std::strlen(line);
        if (n == sizeof line - 1 && line[n - 1] != '\n') {   // over-long line: skip the rest of it
            int ch;
            while ((ch = std::fgetc(file)) != EOF && ch != '\n') {}
            continue;
        }
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
        if (n == 0) continue;
        callback(context, line);
        ++lines;
    }
    std::fclose(file);
    return lines;
}

bool journeys_rewrite(const char* data, unsigned length) {
    if (!data) return false;
    FileLock lock;
    if (!lock.ok()) return false;
    FILE* file = std::fopen(kJourneysTemp, "w");
    if (!file) return false;
    const bool wrote = length == 0 || std::fwrite(data, 1, length, file) == length;
    const bool closed = std::fclose(file) == 0;
    if (!wrote || !closed) { unlink(kJourneysTemp); return false; }
    unlink(kJourneysPath);
    return std::rename(kJourneysTemp, kJourneysPath) == 0;
}

bool health_log_append(const char* header, const char* data, unsigned length) {
    if (!data || length == 0) return false;
    FileLock lock;
    if (!lock.ok()) return false;
    struct stat st{};
    const bool need_header = header && *header && (stat(kHealthLogPath, &st) != 0 || st.st_size == 0);
    FILE* file = std::fopen(kHealthLogPath, "a");
    if (!file) return false;
    bool ok = true;
    if (need_header) {
        const std::size_t hlen = std::strlen(header);
        ok = std::fwrite(header, 1, hlen, file) == hlen;
    }
    if (ok) ok = std::fwrite(data, 1, length, file) == length;
    const bool closed = std::fclose(file) == 0;
    return ok && closed;
}

int health_log_load(void (*callback)(void*, const char*), void* context) {
    if (!callback) return -1;
    FileLock lock;
    if (!lock.ok()) return -1;
    FILE* file = std::fopen(kHealthLogPath, "r");
    if (!file) return 0;
    char line[256];
    int lines = 0;
    while (std::fgets(line, sizeof line, file)) {
        std::size_t n = std::strlen(line);
        if (n == sizeof line - 1 && line[n - 1] != '\n') {
            int ch;
            while ((ch = std::fgetc(file)) != EOF && ch != '\n') {}
            continue;
        }
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
        if (n < 3 || std::strncmp(line, "H1,", 3) != 0) continue;
        callback(context, line);
        ++lines;
    }
    std::fclose(file);
    return lines;
}

const char* state_label() {
    switch (g_state.load()) {
    case StorageState::Recording: return "Internal 6MB";
    case StorageState::UsbMounted: return "USB PC Mode";
    default: return "Not connected";
    }
}

} // namespace brvd::log
