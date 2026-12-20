#include "sync_client.hpp"
#include "vgate_logger.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_err.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#include "nvs.h"

namespace brvd::sync {
namespace {

constexpr char kTag[] = "BRVD_SYNC";
constexpr char kNvsNs[] = "brvd_sync";
constexpr char kKeyToken[] = "token";
constexpr char kKeyLanUrl[] = "lan_url";
constexpr char kKeyWanUrl[] = "wan_url";
constexpr char kKeyLastTrip[] = "last_trip";
constexpr char kKeyLastHealth[] = "last_h";
constexpr char kKeyPendingOta[] = "ota_pend";
constexpr char kKeyWebCfg[] = "web_cfg";
constexpr std::uint32_t kWebCfgMagic = 0xB4D00002u;

struct WebCfgBlob {
    std::uint32_t magic;
    WebConfig cfg;
};

constexpr char kDefaultLanUrl[] = "http://192.168.1.11:2205";
constexpr char kDefaultWanUrl[] = "https://brvd.cuong.win";
constexpr std::uint32_t kSyncIntervalMs = 120000;   // 2 min background sync when parked on Wi-Fi
constexpr std::uint32_t kRetryIntervalMs = 20000;
constexpr std::size_t kMaxOtaBytes = 3 * 1024 * 1024;
constexpr std::size_t kOtaChunkSize = 4096;

portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t g_task = nullptr;

Status g_status{};
VehicleSnapshot g_vehicle{};
WebConfig g_web_cfg{};
bool g_wifi_connected = false;
bool g_parked = true;
bool g_usb_busy = false;
bool g_req_sync = false;
bool g_req_ota = false;
bool g_boot_report_needed = false;
std::uint32_t g_last_sync_attempt = 0;

char g_token[96]{};
char g_lan_url[96]{};
char g_wan_url[96]{};
std::uint32_t g_last_trip_id = 0;
std::uint32_t g_last_health_idx = 0;
char g_active_base[96]{};
char g_ota_sha256[65]{};
std::uint32_t g_ota_size = 0;

void copy_str(char* dst, std::size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::snprintf(dst, cap, "%s", src);
}

void set_label(State st, const char* text) {
    portENTER_CRITICAL(&g_lock);
    g_status.state = st;
    copy_str(g_status.label, sizeof(g_status.label), text);
    portEXIT_CRITICAL(&g_lock);
}

void load_config() {
    copy_str(g_lan_url, sizeof(g_lan_url), kDefaultLanUrl);
    copy_str(g_wan_url, sizeof(g_wan_url), kDefaultWanUrl);
    g_token[0] = '\0';

    nvs_handle_t h{};
    if (nvs_open(kNvsNs, NVS_READONLY, &h) == ESP_OK) {
        std::size_t len = sizeof(g_token);
        if (nvs_get_str(h, kKeyToken, g_token, &len) != ESP_OK) g_token[0] = '\0';
        len = sizeof(g_lan_url);
        if (nvs_get_str(h, kKeyLanUrl, g_lan_url, &len) != ESP_OK || !g_lan_url[0]) {
            copy_str(g_lan_url, sizeof(g_lan_url), kDefaultLanUrl);
        }
        len = sizeof(g_wan_url);
        if (nvs_get_str(h, kKeyWanUrl, g_wan_url, &len) != ESP_OK || !g_wan_url[0]) {
            copy_str(g_wan_url, sizeof(g_wan_url), kDefaultWanUrl);
        }
        (void)nvs_get_u32(h, kKeyLastTrip, &g_last_trip_id);
        (void)nvs_get_u32(h, kKeyLastHealth, &g_last_health_idx);
        std::uint8_t pend = 0;
        if (nvs_get_u8(h, kKeyPendingOta, &pend) == ESP_OK && pend == 1) {
            g_boot_report_needed = true;
        }
        WebCfgBlob blob{};
        std::size_t blob_len = sizeof(blob);
        if (nvs_get_blob(h, kKeyWebCfg, &blob, &blob_len) == ESP_OK &&
            blob_len == sizeof(blob) && blob.magic == kWebCfgMagic && blob.cfg.valid) {
            portENTER_CRITICAL(&g_lock);
            g_web_cfg = blob.cfg;
            portEXIT_CRITICAL(&g_lock);
        }
        nvs_close(h);
    }

    const esp_partition_t* running = esp_ota_get_running_partition();
    portENTER_CRITICAL(&g_lock);
    g_status.last_synced_trip_id = g_last_trip_id;
    copy_str(g_status.slot, sizeof(g_status.slot), running ? running->label : "ota_0");
    portEXIT_CRITICAL(&g_lock);
}

void save_str(const char* key, const char* value) {
    nvs_handle_t h{};
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_str(h, key, value) == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
}

void save_u32(const char* key, std::uint32_t value) {
    nvs_handle_t h{};
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_u32(h, key, value) == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
}

void save_pending_ota(std::uint8_t val) {
    nvs_handle_t h{};
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_u8(h, kKeyPendingOta, val) == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
}

void save_web_cfg(const WebConfig& cfg) {
    WebCfgBlob blob{kWebCfgMagic, cfg};
    nvs_handle_t h{};
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_set_blob(h, kKeyWebCfg, &blob, sizeof(blob)) == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
}

// ---- Minimal JSON helpers (no extra dependency) -----------------------------------------------
void json_append_escaped(std::string& out, const char* s) {
    out.push_back('"');
    for (; s && *s; ++s) {
        if (*s == '"' || *s == '\\') { out.push_back('\\'); out.push_back(*s); }
        else if (*s != '\r' && *s != '\n') out.push_back(*s);
    }
    out.push_back('"');
}

bool json_get_bool(const std::string& body, const char* key, bool& out) {
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    while (++pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) {}
    if (body.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (body.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool json_get_u32(const std::string& body, const char* key, std::uint32_t& out) {
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    while (++pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) {}
    if (pos >= body.size() || body[pos] < '0' || body[pos] > '9') return false;
    out = static_cast<std::uint32_t>(std::strtoul(body.c_str() + pos, nullptr, 10));
    return true;
}

bool json_get_str(const std::string& body, const char* key, char* out, std::size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    pos = body.find('"', pos + 1);
    if (pos == std::string::npos) return false;
    ++pos;
    std::size_t o = 0;
    while (pos < body.size() && body[pos] != '"' && o + 1 < cap) {
        if (body[pos] == '\\' && pos + 1 < body.size()) ++pos;
        out[o++] = body[pos++];
    }
    out[o] = '\0';
    return true;
}

bool json_get_i32(const std::string& body, const char* key, std::int32_t& out) {
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    while (++pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) {}
    if (pos >= body.size() || (body[pos] != '-' && (body[pos] < '0' || body[pos] > '9'))) return false;
    out = static_cast<std::int32_t>(std::strtol(body.c_str() + pos, nullptr, 10));
    return true;
}

bool json_get_float(const std::string& body, const char* key, float& out) {
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = body.find(needle);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    while (++pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) {}
    if (pos >= body.size() || (body[pos] != '-' && (body[pos] < '0' || body[pos] > '9'))) return false;
    out = std::strtof(body.c_str() + pos, nullptr);
    return true;
}

bool parse_vehicle_config(const std::string& resp, WebConfig& out) {
    const auto key_pos = resp.find("\"vehicle_config\"");
    if (key_pos == std::string::npos) return false;
    const auto obj_start = resp.find('{', key_pos + 16);
    if (obj_start == std::string::npos) return false;
    // Track nested braces so trip_names object inside vehicle_config is included safely.
    int depth = 0;
    std::size_t obj_end = obj_start;
    bool in_str = false;
    for (; obj_end < resp.size(); ++obj_end) {
        const char ch = resp[obj_end];
        if (ch == '"' && (obj_end == 0 || resp[obj_end - 1] != '\\')) in_str = !in_str;
        if (in_str) continue;
        if (ch == '{') ++depth;
        else if (ch == '}') {
            --depth;
            if (depth == 0) break;
        }
    }
    if (depth != 0) return false;
    const std::string sub = resp.substr(obj_start, obj_end - obj_start + 1);

    WebConfig cfg{};
    cfg.valid = true;
    (void)json_get_u32(sub, "base_odo_km", cfg.base_odo_km);
    (void)json_get_u32(sub, "total_odo_km", cfg.total_odo_km);
    float k_val = 1.0f;
    if (json_get_float(sub, "fuel_factor_k", k_val) && k_val >= 0.2f && k_val <= 3.0f) cfg.fuel_factor_k = k_val;
    (void)json_get_u32(sub, "fuel_price_vnd", cfg.fuel_price_vnd);

    std::int32_t tmp_i32 = -9999;
    if (json_get_str(sub, "inspection_due", cfg.inspection_due, sizeof(cfg.inspection_due)) && cfg.inspection_due[0]) {
        if (json_get_i32(sub, "inspection_days", tmp_i32) && tmp_i32 > -5000 && tmp_i32 < 5000) {
            cfg.has_inspection_due = true;
            cfg.inspection_days = static_cast<std::int16_t>(tmp_i32);
        }
    }
    tmp_i32 = -9999;
    if (json_get_str(sub, "insurance_due", cfg.insurance_due, sizeof(cfg.insurance_due)) && cfg.insurance_due[0]) {
        if (json_get_i32(sub, "insurance_days", tmp_i32) && tmp_i32 > -5000 && tmp_i32 < 5000) {
            cfg.has_insurance_due = true;
            cfg.insurance_days = static_cast<std::int16_t>(tmp_i32);
        }
    }
    if (cfg.total_odo_km > 0) {
        std::int32_t o_rem = 0, t_rem = 0;
        std::uint32_t o_pct = 0, t_pct = 0;
        if (json_get_i32(sub, "oil_rem_km", o_rem) && json_get_u32(sub, "oil_pct", o_pct) &&
            json_get_i32(sub, "tire_rem_km", t_rem) && json_get_u32(sub, "tire_pct", t_pct)) {
            cfg.has_maint = true;
            cfg.oil_rem_km = o_rem;
            cfg.oil_pct = static_cast<std::uint8_t>(std::min<std::uint32_t>(o_pct, 100));
            cfg.tire_rem_km = t_rem;
            cfg.tire_pct = static_cast<std::uint8_t>(std::min<std::uint32_t>(t_pct, 100));
        }
    }

    // Parse "trip_names":{"1":"Nha - Crescent","2":"..."}
    const auto tn_pos = sub.find("\"trip_names\"");
    if (tn_pos != std::string::npos) {
        const auto tn_start = sub.find('{', tn_pos + 12);
        const auto tn_end = tn_start != std::string::npos ? sub.find('}', tn_start + 1) : std::string::npos;
        if (tn_start != std::string::npos && tn_end != std::string::npos) {
            std::size_t p = tn_start + 1;
            while (p < tn_end && cfg.trip_name_count < 8) {
                const auto k1 = sub.find('"', p);
                if (k1 == std::string::npos || k1 >= tn_end) break;
                const auto k2 = sub.find('"', k1 + 1);
                if (k2 == std::string::npos || k2 >= tn_end) break;
                const std::uint32_t id = static_cast<std::uint32_t>(std::strtoul(sub.c_str() + k1 + 1, nullptr, 10));
                const auto colon = sub.find(':', k2 + 1);
                const auto v1 = colon != std::string::npos ? sub.find('"', colon + 1) : std::string::npos;
                if (v1 == std::string::npos || v1 >= tn_end) break;
                auto& entry = cfg.trip_names[cfg.trip_name_count];
                entry.id = id;
                std::size_t o = 0;
                std::size_t vp = v1 + 1;
                while (vp < tn_end && sub[vp] != '"' && o + 1 < sizeof(entry.name)) {
                    if (sub[vp] == '\\' && vp + 1 < tn_end) ++vp;
                    entry.name[o++] = sub[vp++];
                }
                entry.name[o] = '\0';
                if (id > 0 && entry.name[0] != '\0') ++cfg.trip_name_count;
                p = (vp < tn_end) ? vp + 1 : tn_end;
            }
        }
    }

    out = cfg;
    return true;
}

bool is_https(const char* url) {
    return url && std::strncmp(url, "https://", 8) == 0;
}

int http_post_json(const char* url, const std::string& payload, int timeout_ms, std::string& resp_out) {
    resp_out.clear();
    esp_http_client_config_t cfg{};
    cfg.url = url;
    cfg.method = HTTP_METHOD_POST;
    cfg.timeout_ms = timeout_ms;
    cfg.buffer_size = 1024;
    cfg.buffer_size_tx = 1024;
    if (is_https(url)) cfg.crt_bundle_attach = esp_crt_bundle_attach;

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "X-BRVD-Token", g_token);

    esp_err_t err = esp_http_client_open(client, static_cast<int>(payload.size()));
    int status_code = -1;
    if (err == ESP_OK) {
        const int wrote = esp_http_client_write(client, payload.data(), static_cast<int>(payload.size()));
        if (wrote == static_cast<int>(payload.size())) {
            (void)esp_http_client_fetch_headers(client);
            status_code = esp_http_client_get_status_code(client);
            char buf[256];
            int r = 0;
            while (resp_out.size() < 4096 && (r = esp_http_client_read(client, buf, sizeof(buf))) > 0) {
                resp_out.append(buf, static_cast<std::size_t>(r));
            }
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    return status_code;
}

void report_ota_status(const char* version, const char* event, const char* detail) {
    if (!g_active_base[0] || !g_token[0]) return;
    char url[160];
    std::snprintf(url, sizeof(url), "%s/api/v1/ota/status", g_active_base);
    const esp_partition_t* running = esp_ota_get_running_partition();
    std::string body = "{\"version\":";
    json_append_escaped(body, version);
    body += ",\"event\":";
    json_append_escaped(body, event);
    body += ",\"detail\":";
    json_append_escaped(body, detail);
    body += ",\"slot\":";
    json_append_escaped(body, running ? running->label : "ota_0");
    body += "}";
    std::string resp;
    (void)http_post_json(url, body, 4000, resp);
}

bool do_ingest_once() {
    struct TripCtx {
        std::string json;
        std::uint32_t min_id;
        std::uint32_t max_seen;
        unsigned count;
    } tctx{"", g_last_trip_id, g_last_trip_id, 0};

    (void)brvd::log::journeys_load([](void* user, const char* line) {
        auto* ctx = static_cast<TripCtx*>(user);
        if (!line || std::strncmp(line, "J1,", 3) != 0 || ctx->count >= 40) return;
        const std::uint32_t id = static_cast<std::uint32_t>(std::strtoul(line + 3, nullptr, 10));
        if (id == 0 || id < ctx->min_id) return;
        if (ctx->count > 0) ctx->json.push_back(',');
        json_append_escaped(ctx->json, line);
        if (id > ctx->max_seen) ctx->max_seen = id;
        ++ctx->count;
    }, &tctx);

    struct HealthCtx {
        std::string json;
        std::uint32_t skip;
        std::uint32_t seen;
        unsigned count;
    } hctx{"", g_last_health_idx, 0, 0};

    (void)brvd::log::health_log_load([](void* user, const char* line) {
        auto* ctx = static_cast<HealthCtx*>(user);
        const std::uint32_t idx = ctx->seen++;
        if (idx < ctx->skip || ctx->count >= 16) return;
        if (ctx->count > 0) ctx->json.push_back(',');
        json_append_escaped(ctx->json, line);
        ++ctx->count;
    }, &hctx);

    const esp_app_desc_t* app = esp_app_get_description();
    const esp_partition_t* running = esp_ota_get_running_partition();
    const char* src = "wifi";

    auto build_payload = [&](const char* source_label) {
        VehicleSnapshot vs{};
        portENTER_CRITICAL(&g_lock);
        vs = g_vehicle;
        portEXIT_CRITICAL(&g_lock);

        std::string p = "{\"version\":";
        json_append_escaped(p, app ? app->version : "0.0.0");
        p += ",\"slot\":";
        json_append_escaped(p, running ? running->label : "ota_0");
        p += ",\"source\":";
        json_append_escaped(p, source_label);
        p += ",\"trips\":[";
        p += tctx.json;
        p += "],\"health\":[";
        p += hctx.json;
        p += "]";
        if (vs.valid_mask != 0) {
            char vbuf[160]{};
            std::size_t vo = 0;
            bool first = true;
            auto add_f = [&](std::uint8_t bit, const char* key, float val, int dec) {
                if ((vs.valid_mask & bit) == 0 || vo >= sizeof(vbuf) - 16) return;
                vo += static_cast<std::size_t>(std::snprintf(
                    vbuf + vo, sizeof(vbuf) - vo, "%s\"%s\":%.*f", first ? "" : ",", key, dec, static_cast<double>(val)));
                first = false;
            };
            add_f(1u << 0, "coolant_c", vs.coolant_c, 0);
            add_f(1u << 1, "voltage_v", vs.voltage_v, 1);
            add_f(1u << 2, "load_pct", vs.load_pct, 0);
            add_f(1u << 3, "iat_c", vs.iat_c, 0);
            add_f(1u << 4, "map_kpa", vs.map_kpa, 0);
            add_f(1u << 5, "baro_kpa", vs.baro_kpa, 0);
            add_f(1u << 6, "throttle_pct", vs.throttle_pct, 0);
            if (!first) {
                p += ",\"vehicle\":{";
                p += vbuf;
                p += "}";
            }
        }
        p += "}";
        return p;
    };

    // LAN-first (fast plain HTTP on mayhome 192.168.1.11:2205), fallback to Cloudflare Tunnel HTTPS.
    char url[160];
    std::string resp;
    std::snprintf(url, sizeof(url), "%s/api/v1/ingest", g_lan_url);
    int code = http_post_json(url, build_payload("lan"), 2500, resp);
    bool used_lan = false;
    if (code == 200) {
        used_lan = true;
        copy_str(g_active_base, sizeof(g_active_base), g_lan_url);
    } else {
        std::snprintf(url, sizeof(url), "%s/api/v1/ingest", g_wan_url);
        src = "tunnel";
        code = http_post_json(url, build_payload(src), 8000, resp);
        if (code == 200) {
            copy_str(g_active_base, sizeof(g_active_base), g_wan_url);
        }
    }

    if (code != 200) {
        ESP_LOGW(kTag, "Ingest failed code=%d", code);
        set_label(State::Error, code == 401 ? "Auth error" : "Offline");
        return false;
    }

    if (tctx.max_seen > g_last_trip_id) {
        g_last_trip_id = tctx.max_seen;
        save_u32(kKeyLastTrip, g_last_trip_id);
    }
    if (hctx.count > 0) {
        g_last_health_idx = hctx.skip + hctx.count;
        save_u32(kKeyLastHealth, g_last_health_idx);
    }

    bool ota_avail = false;
    char ota_mode[24]{};
    char ota_ver[32]{};
    char ota_sha[65]{};
    std::uint32_t ota_sz = 0;
    (void)json_get_bool(resp, "ota_available", ota_avail);
    (void)json_get_str(resp, "ota_mode", ota_mode, sizeof(ota_mode));
    (void)json_get_str(resp, "ota_version", ota_ver, sizeof(ota_ver));
    (void)json_get_str(resp, "ota_sha256", ota_sha, sizeof(ota_sha));
    (void)json_get_u32(resp, "ota_size", ota_sz);

    const bool auto_push = std::strcmp(ota_mode, "auto_push") == 0;
    copy_str(g_ota_sha256, sizeof(g_ota_sha256), ota_sha);
    g_ota_size = ota_sz;

    WebConfig parsed_cfg{};
    if (parse_vehicle_config(resp, parsed_cfg)) {
        portENTER_CRITICAL(&g_lock);
        g_web_cfg = parsed_cfg;
        portEXIT_CRITICAL(&g_lock);
        save_web_cfg(parsed_cfg);
        ESP_LOGI(kTag, "WebConfig updated odo=%lu k=%.3f price=%lu trips=%u",
                 static_cast<unsigned long>(parsed_cfg.total_odo_km),
                 static_cast<double>(parsed_cfg.fuel_factor_k),
                 static_cast<unsigned long>(parsed_cfg.fuel_price_vnd),
                 static_cast<unsigned>(parsed_cfg.trip_name_count));
    }

    portENTER_CRITICAL(&g_lock);
    g_status.using_lan = used_lan;
    g_status.last_synced_trip_id = g_last_trip_id;
    g_status.ota_available = ota_avail && ota_ver[0] != '\0';
    g_status.ota_auto_push = auto_push;
    copy_str(g_status.ota_version, sizeof(g_status.ota_version), ota_ver);
    g_status.state = g_status.ota_available ? State::OtaAvailable : State::Synced;
    if (g_status.ota_available) {
        std::snprintf(g_status.label, sizeof(g_status.label), "OTA %.22s", ota_ver);
    } else {
        std::snprintf(g_status.label, sizeof(g_status.label), used_lan ? "LAN OK" : "Tunnel OK");
    }
    portEXIT_CRITICAL(&g_lock);

    ESP_LOGI(kTag, "Sync OK via %s trips=%u health=%u ota=%s(%s)",
             used_lan ? "LAN" : "Tunnel", tctx.count, hctx.count,
             ota_avail ? ota_ver : "none", auto_push ? "auto" : "confirm");
    return true;
}

bool perform_ota() {
    Status st = status();
    if (!st.ota_available || !g_active_base[0] || g_ota_size == 0 || g_ota_size > kMaxOtaBytes) {
        return false;
    }
    if (!g_parked || g_usb_busy) {
        ESP_LOGW(kTag, "OTA deferred: parked=%d usb_busy=%d", g_parked ? 1 : 0, g_usb_busy ? 1 : 0);
        return false;
    }

    const esp_partition_t* update_part = esp_ota_get_next_update_partition(nullptr);
    if (!update_part || update_part->size < g_ota_size) {
        set_label(State::OtaFailed, "No OTA slot");
        return false;
    }

    char url[160];
    std::snprintf(url, sizeof(url), "%s/api/v1/ota/firmware", g_active_base);
    ESP_LOGI(kTag, "Starting OTA %s -> %s (%lu bytes) from %s",
             st.ota_version, update_part->label, static_cast<unsigned long>(g_ota_size), url);
    report_ota_status(st.ota_version, "downloading", update_part->label);
    set_label(State::OtaDownloading, "OTA 0%");

    esp_http_client_config_t cfg{};
    cfg.url = url;
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = 15000;
    cfg.buffer_size = kOtaChunkSize;
    if (is_https(url)) cfg.crt_bundle_attach = esp_crt_bundle_attach;

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) { set_label(State::OtaFailed, "HTTP init"); return false; }
    esp_http_client_set_header(client, "X-BRVD-Token", g_token);

    bool ok = false;
    esp_ota_handle_t ota_handle = 0;
    (void)psa_crypto_init();
    psa_hash_operation_t sha_op = PSA_HASH_OPERATION_INIT;
    const bool sha_ready = (psa_hash_setup(&sha_op, PSA_ALG_SHA_256) == PSA_SUCCESS);

    if (sha_ready && esp_http_client_open(client, 0) == ESP_OK) {
        const int64_t content_len = esp_http_client_fetch_headers(client);
        const int http_code = esp_http_client_get_status_code(client);
        if (http_code == 200 && content_len > 0 && static_cast<std::size_t>(content_len) <= update_part->size &&
            esp_ota_begin(update_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle) == ESP_OK) {
            auto* chunk = static_cast<unsigned char*>(std::malloc(kOtaChunkSize));
            if (chunk) {
                std::size_t received = 0;
                int last_pct = -1;
                bool io_ok = true;
                for (;;) {
                    const int r = esp_http_client_read(client, reinterpret_cast<char*>(chunk), kOtaChunkSize);
                    if (r < 0) { io_ok = false; break; }
                    if (r == 0) break;
                    if (esp_ota_write(ota_handle, chunk, static_cast<std::size_t>(r)) != ESP_OK) {
                        io_ok = false;
                        break;
                    }
                    (void)psa_hash_update(&sha_op, chunk, static_cast<std::size_t>(r));
                    received += static_cast<std::size_t>(r);
                    const int pct = static_cast<int>((received * 100) / static_cast<std::size_t>(content_len));
                    if (pct >= last_pct + 5 || pct == 100) {
                        last_pct = pct;
                        char lbl[24];
                        std::snprintf(lbl, sizeof(lbl), "OTA %d%%", pct);
                        portENTER_CRITICAL(&g_lock);
                        g_status.ota_progress_pct = static_cast<std::uint8_t>(std::min(pct, 100));
                        copy_str(g_status.label, sizeof(g_status.label), lbl);
                        portEXIT_CRITICAL(&g_lock);
                    }
                }
                std::free(chunk);

                if (io_ok && received == static_cast<std::size_t>(content_len)) {
                    set_label(State::OtaVerifying, "Verify SHA");
                    unsigned char digest[32]{};
                    std::size_t digest_len = 0;
                    const bool sha_done = (psa_hash_finish(&sha_op, digest, sizeof(digest), &digest_len) == PSA_SUCCESS && digest_len == 32);
                    char hex[65]{};
                    for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);

                    bool sha_ok = sha_done && ((g_ota_sha256[0] == '\0') || (std::strncmp(hex, g_ota_sha256, 64) == 0));
                    if (sha_ok && esp_ota_end(ota_handle) == ESP_OK && esp_ota_set_boot_partition(update_part) == ESP_OK) {
                        ota_handle = 0;
                        ok = true;
                    } else {
                        ESP_LOGE(kTag, "OTA verify failed sha_ok=%d expected=%.12s got=%.12s", sha_ok ? 1 : 0, g_ota_sha256, hex);
                    }
                }
            }
            if (!ok && ota_handle) esp_ota_abort(ota_handle);
        }
        esp_http_client_close(client);
    }

    (void)psa_hash_abort(&sha_op);
    esp_http_client_cleanup(client);

    if (!ok) {
        report_ota_status(st.ota_version, "failed", "download_or_sha_error");
        set_label(State::OtaFailed, "OTA Failed");
        return false;
    }

    save_pending_ota(1);
    report_ota_status(st.ota_version, "rebooting", update_part->label);
    ESP_LOGI(kTag, "OTA complete; rebooting into %s", update_part->label);
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
    return true;
}

void handle_serial_command(const char* line) {
    if (!line) return;
    if (std::strncmp(line, "BRVD_SET_TOKEN ", 15) == 0) {
        const char* tok = line + 15;
        std::size_t len = std::strlen(tok);
        if (len < 16 || len >= sizeof(g_token)) {
            ESP_LOGW(kTag, "SYNC_TOKEN INVALID length=%zu", len);
            return;
        }
        save_str(kKeyToken, tok);
        copy_str(g_token, sizeof(g_token), tok);
        set_label(State::Idle, "Token OK");
        portENTER_CRITICAL(&g_lock);
        g_req_sync = true;
        portEXIT_CRITICAL(&g_lock);
        g_last_sync_attempt = 0;
        ESP_LOGI(kTag, "SYNC_TOKEN SAVED len=%zu", len);
    } else if (std::strncmp(line, "BRVD_CLEAR_TOKEN", 16) == 0) {
        nvs_handle_t h{};
        if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
            (void)nvs_erase_key(h, kKeyToken);
            (void)nvs_commit(h);
            nvs_close(h);
        }
        g_token[0] = '\0';
        set_label(State::NoToken, "No token");
        ESP_LOGI(kTag, "SYNC_TOKEN CLEARED");
    } else if (std::strncmp(line, "BRVD_SYNC_NOW", 13) == 0) {
        portENTER_CRITICAL(&g_lock);
        g_req_sync = true;
        portEXIT_CRITICAL(&g_lock);
        g_last_sync_attempt = 0;
        ESP_LOGI(kTag, "SYNC_NOW QUEUED");
    } else if (std::strncmp(line, "BRVD_SYNC_STATUS", 16) == 0) {
        const Status st = status();
        ESP_LOGI(kTag, "SYNC_STATUS token=%s label=%s last_trip=%lu slot=%s",
                 g_token[0] ? "SET" : "MISSING", st.label,
                 static_cast<unsigned long>(st.last_synced_trip_id), st.slot);
    }
}

void serial_cmd_task(void*) {
    char buf[128]{};
    std::size_t pos = 0;
    for (;;) {
        const int ch = std::fgetc(stdin);
        if (ch == EOF) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (pos > 0) {
                buf[pos] = '\0';
                handle_serial_command(buf);
                pos = 0;
            }
        } else if (pos + 1 < sizeof(buf) && ch >= 0x20 && ch <= 0x7e) {
            buf[pos++] = static_cast<char>(ch);
        }
    }
}

void sync_task(void*) {
    if (!g_token[0]) {
        set_label(State::NoToken, "No token");
        ESP_LOGI(kTag, "No X-BRVD-Token in NVS namespace '%s' key '%s'; sync in standby", kNvsNs, kKeyToken);
    }

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!g_token[0]) continue;

        bool wifi_ok = false, parked = false, usb_busy = false, req_sync = false, req_ota = false;
        portENTER_CRITICAL(&g_lock);
        wifi_ok = g_wifi_connected;
        parked = g_parked;
        usb_busy = g_usb_busy;
        req_sync = g_req_sync;
        req_ota = g_req_ota;
        g_req_sync = false;
        g_req_ota = false;
        portEXIT_CRITICAL(&g_lock);

        if (!wifi_ok || usb_busy) continue;

        const std::uint32_t now = static_cast<std::uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
        const bool due = req_sync || (now - g_last_sync_attempt >= (g_status.state == State::Error ? kRetryIntervalMs : kSyncIntervalMs));
        if (due) {
            g_last_sync_attempt = now;
            set_label(State::Syncing, "Syncing...");
            if (do_ingest_once()) {
                if (g_boot_report_needed) {
                    g_boot_report_needed = false;
                    save_pending_ota(0);
                    report_ota_status(esp_app_get_description()->version, "healthy", "Boot confirmed");
                }
                const Status st = status();
                if (st.ota_available && st.ota_auto_push && parked) {
                    (void)perform_ota();
                }
            }
        } else if (req_ota && parked) {
            (void)perform_ota();
        }
    }
}

} // namespace

void confirm_boot_valid() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;
    if (running && esp_ota_get_state_partition(running, &ota_state) == ESP_OK) {
        if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
            esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(kTag, "OTA boot confirmed valid slot=%s err=%s", running->label, esp_err_to_name(err));
        }
    }
}

bool start() {
    if (g_task) return true;
    load_config();
    // Internal RAM stack required because esp_ota_write / NVS disable flash cache.
    const BaseType_t ok = xTaskCreate(sync_task, "brvd_sync", 8192, nullptr, 3, &g_task);
    (void)xTaskCreate(serial_cmd_task, "brvd_sync_cmd", 4096, nullptr, 2, nullptr);
    return ok == pdPASS;
}

void tick(std::uint32_t, bool wifi_connected, bool parked, bool usb_busy) {
    portENTER_CRITICAL(&g_lock);
    const bool became_connected = wifi_connected && !g_wifi_connected;
    g_wifi_connected = wifi_connected;
    g_parked = parked;
    g_usb_busy = usb_busy;
    if (became_connected) g_req_sync = true;
    portEXIT_CRITICAL(&g_lock);
}

void notify_data_ready() {
    portENTER_CRITICAL(&g_lock);
    g_req_sync = true;
    portEXIT_CRITICAL(&g_lock);
}

void trigger_ota() {
    portENTER_CRITICAL(&g_lock);
    g_req_ota = true;
    portEXIT_CRITICAL(&g_lock);
}

void set_vehicle_snapshot(const VehicleSnapshot& snapshot) {
    portENTER_CRITICAL(&g_lock);
    g_vehicle = snapshot;
    portEXIT_CRITICAL(&g_lock);
}

Status status() {
    Status copy;
    portENTER_CRITICAL(&g_lock);
    copy = g_status;
    portEXIT_CRITICAL(&g_lock);
    return copy;
}

WebConfig web_config() {
    WebConfig copy;
    portENTER_CRITICAL(&g_lock);
    copy = g_web_cfg;
    portEXIT_CRITICAL(&g_lock);
    return copy;
}

} // namespace brvd::sync
