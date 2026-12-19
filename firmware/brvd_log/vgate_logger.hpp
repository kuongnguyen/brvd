#pragma once
// Persistent Vgate BLE/ELM327/OBD logger backed by a 4 MB FATFS wear-levelled flash partition
// ("brvd_log") and exposed to a PC as a USB Mass Storage drive over ESP32-P4 High-Speed USB OTG.
// VIN payloads (Mode 09 PID 02 / "49 02") are never written to flash.

namespace brvd::log {

enum class StorageState {
    Unavailable,
    Recording,      // Mounted locally by ESP32 at /logs; accepting Vgate/BLE/LIVE logs
    UsbMounted,     // Claimed by PC host over USB Mass Storage; local writes paused safely
};

// Mounts wear-levelled FATFS on "brvd_log", starts TinyUSB MSC on the High-Speed USB OTG port,
// creates a new session log file, and installs the ESP_LOG vprintf hook.
// Safe to call once at boot; returns false if flash/USB init fails (app continues normally).
bool init();

// Explicit formatted log entry written directly to the current Vgate session file (if mounted).
void write_line(const char* tag, const char* message);

// Flushes buffered log lines and fsyncs FAT metadata to flash (also called periodically by writer_task).
void flush();

// Drains all queued ring-buffer logs to flash, writes a manual-save marker, fsyncs, and closes the active
// FAT file handle so cutting vehicle/USB power immediately afterwards preserves 100% of log bytes.
// Subsequent runtime logs automatically reopen the current session file if power remains on.
bool save_now();

// Current storage state for Settings UI / diagnostics.
StorageState state();
const char* state_label();

// Journeys history (/logs/journeys.csv): plain text, one record per line (format owned by brvd/journeys.hpp).
// All calls fail (false / -1) while the storage is not mounted locally, e.g. when a PC owns the USB drive.
// Appends are flushed and closed on every call. VIN is never part of these records.
bool journeys_append(const char* data, unsigned length);
// Calls `callback` for every line (no newline). Returns the number of lines, or -1 when unavailable.
int journeys_load(void (*callback)(void* context, const char* line), void* context);
// Replaces the whole file (compaction): written to a temporary file first.
bool journeys_rewrite(const char* data, unsigned length);

// Manual Health snapshot log (/logs/health.csv): writes header once on a new file, appends one CSV line, flushes and closes.
// Fails safely (returns false) when storage is unavailable or claimed by a PC over USB Mass Storage. VIN is never written.
bool health_log_append(const char* header, const char* data, unsigned length);

// Calls `callback` for every H1 data line (skips CSV header and blank lines). Returns line count, or -1 when unavailable.
int health_log_load(void (*callback)(void* context, const char* line), void* context);

} // namespace brvd::log
