#include "network_manager.hpp"
#include <cstdio>
#include <cstring>

namespace brvd::wifi {
namespace {
constexpr std::uint32_t kConnectTimeoutMs = 25000u;
constexpr std::uint32_t kReconnectFirstDelayMs = 5000u;
constexpr std::uint32_t kReconnectSteadyDelayMs = 15000u;
constexpr std::size_t kSettingsSsidPreview = 14;

void copy_string(char* dst, std::size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::snprintf(dst, cap, "%s", src);
}
} // namespace

bool valid_password(Security security, const char* password) noexcept {
    if (security == Security::Open) return true;
    if (security == Security::Enterprise) return false;
    if (!password) return false;
    std::size_t len = 0;
    while (password[len] != '\0') {
        const unsigned char ch = static_cast<unsigned char>(password[len]);
        if (ch < 0x20u || ch > 0x7Eu) return false;
        ++len;
        if (len > kMaxPassLen) return false;
    }
    return len >= 8;
}

Manager::Manager(Discovery discovery, StationTransport& transport, CredentialStore* store)
    : discovery_(discovery), transport_(transport), store_(store) {
    load_store();
}

void Manager::load_store() {
    if (store_) {
        Credentials loaded{};
        bool saved_enabled = true;
        const bool has_creds = store_->load(loaded, saved_enabled);
        enabled_ = saved_enabled;
        if (has_creds && loaded.ssid[0] != '\0' && valid_password(loaded.security, loaded.password)) {
            saved_ = loaded;
            copy_string(selected_.ssid, sizeof(selected_.ssid), saved_.ssid);
            selected_.security = saved_.security;
            has_saved_ = true;
            auto_paused_ = false;
            retry_scheduled_ = false;
            reconnect_attempts_ = 0;
        }
    }
    if (discovery_.set_enabled) {
        discovery_.set_enabled(enabled_);
    }
}

Page Manager::page(unsigned first) const {
    if (!discovery_.read) return Page{};
    if (!enabled_) {
        Page disabled{};
        disabled.radio = Radio::Disabled;
        return disabled;
    }
    return discovery_.read(first);
}

void Manager::set_enabled(bool enable, std::uint32_t now) {
    if (enabled_ == enable) return;
    enabled_ = enable;
    if (store_) (void)store_->save_enabled(enabled_);
    retry_scheduled_ = false;
    reconnect_attempts_ = 0;
    if (!enabled_) {
        transport_.disconnect();
        link_ = Link::Disconnected;
    } else if (has_saved_) {
        auto_paused_ = false;
        next_auto_at_ = now;
    }
    if (discovery_.set_enabled) {
        discovery_.set_enabled(enabled_);
    }
}

void Manager::scan(std::uint32_t) {
    if (!enabled_ || busy()) return;
    const auto radio = page(0).radio;
    if (radio != Radio::Ready && radio != Radio::ScanFailed) return;
    auto_paused_ = true;
    retry_scheduled_ = false;
    transport_.disconnect();
    link_ = Link::Disconnected;
    if (discovery_.scan) discovery_.scan();
}

void Manager::select(const Network& network) {
    if (!enabled_ || busy() || !network.ssid[0]) return;
    auto_paused_ = true;
    retry_scheduled_ = false;
    selected_ = network;
    link_ = Link::Disconnected;
}

bool Manager::selected_is_saved() const noexcept {
    return has_saved_ && selected_.ssid[0] != '\0' &&
           std::strcmp(selected_.ssid, saved_.ssid) == 0 &&
           selected_.security != Security::Enterprise;
}

void Manager::start_attempt(const Credentials& credentials, std::uint32_t now) {
    active_creds_ = credentials;
    started_ = now;
    auto_paused_ = false;
    retry_scheduled_ = false;
    transport_.start(active_creds_, now);
    link_ = Link::Connecting;
}

bool Manager::connect_saved(std::uint32_t now) {
    if (!enabled_ || busy() || !selected_.ssid[0]) return false;
    if (page(0).radio != Radio::Ready) return false;
    if (selected_.security == Security::Open) {
        Credentials open_creds{};
        copy_string(open_creds.ssid, sizeof(open_creds.ssid), selected_.ssid);
        open_creds.security = Security::Open;
        reconnect_attempts_ = 0;
        start_attempt(open_creds, now);
        return true;
    }
    if (!selected_is_saved()) return false;
    Credentials creds = saved_;
    creds.security = selected_.security;
    reconnect_attempts_ = 0;
    start_attempt(creds, now);
    return true;
}

bool Manager::connect_with_password(const char* password, std::uint32_t now) {
    if (!enabled_ || busy() || !selected_.ssid[0]) return false;
    if (page(0).radio != Radio::Ready) return false;
    if (!valid_password(selected_.security, password)) return false;
    Credentials creds{};
    copy_string(creds.ssid, sizeof(creds.ssid), selected_.ssid);
    if (selected_.security == Security::Secured && password) {
        copy_string(creds.password, sizeof(creds.password), password);
    }
    creds.security = selected_.security;
    reconnect_attempts_ = 0;
    start_attempt(creds, now);
    return true;
}

void Manager::disconnect() {
    auto_paused_ = true;
    retry_scheduled_ = false;
    transport_.disconnect();
    link_ = Link::Disconnected;
}

void Manager::forget_saved() {
    if (busy()) {
        transport_.disconnect();
        link_ = Link::Disconnected;
    }
    if (store_) store_->clear();
    saved_ = Credentials{};
    active_creds_ = Credentials{};
    has_saved_ = false;
    auto_paused_ = true;
    retry_scheduled_ = false;
    reconnect_attempts_ = 0;
}

void Manager::schedule_reconnect(std::uint32_t now) {
    const std::uint32_t delay = reconnect_attempts_ == 0 ? kReconnectFirstDelayMs : kReconnectSteadyDelayMs;
    ++reconnect_attempts_;
    retry_scheduled_ = true;
    next_auto_at_ = now + delay;
}

void Manager::tick(std::uint32_t now) {
    status_ = transport_.poll(now);
    if (!enabled_) {
        link_ = Link::Disconnected;
        retry_scheduled_ = false;
        return;
    }

    const auto current_radio = page(0).radio;
    if (current_radio == Radio::Unavailable) {
        if (busy()) {
            transport_.disconnect();
            link_ = Link::Failed;
        }
        retry_scheduled_ = false;
        return;
    }

    if (link_ == Link::Connected) {
        if (status_.link != Link::Connected) {
            link_ = status_.link;
            if (has_saved_ && !auto_paused_) {
                reconnect_attempts_ = 0;
                schedule_reconnect(now);
            }
        }
        return;
    }

    if (link_ == Link::Connecting) {
        if (now - started_ >= kConnectTimeoutMs) {
            transport_.disconnect();
            link_ = Link::TimedOut;
            if (has_saved_ && !auto_paused_) {
                schedule_reconnect(now);
            }
            return;
        }
        link_ = status_.link;
        if (link_ == Link::Connected) {
            reconnect_attempts_ = 0;
            retry_scheduled_ = false;
            const bool changed = !has_saved_ ||
                std::strcmp(saved_.ssid, active_creds_.ssid) != 0 ||
                std::strcmp(saved_.password, active_creds_.password) != 0 ||
                saved_.security != active_creds_.security;
            if (changed) {
                if (!store_ || store_->save(active_creds_)) {
                    saved_ = active_creds_;
                    has_saved_ = true;
                }
            } else {
                has_saved_ = true;
            }
        } else if (link_ == Link::AuthFailed) {
            const bool using_saved = has_saved_ &&
                std::strcmp(active_creds_.ssid, saved_.ssid) == 0 &&
                std::strcmp(active_creds_.password, saved_.password) == 0;
            // Allow at most one calm retry for saved credentials in case of a transient 4-way timeout,
            // then pause so a changed hotspot password does not hammer the AP.
            if (using_saved && !auto_paused_ && reconnect_attempts_ == 0) {
                schedule_reconnect(now);
            } else {
                auto_paused_ = true;
                retry_scheduled_ = false;
            }
        } else if (link_ == Link::NotFound || link_ == Link::TimedOut || link_ == Link::Failed) {
            if (has_saved_ && !auto_paused_ && std::strcmp(active_creds_.ssid, saved_.ssid) == 0) {
                schedule_reconnect(now);
            }
        }
        return;
    }

    if (status_.link == Link::Connected) {
        link_ = Link::Connected;
        reconnect_attempts_ = 0;
        retry_scheduled_ = false;
        if (active_creds_.ssid[0] != '\0') {
            const bool changed = !has_saved_ ||
                std::strcmp(saved_.ssid, active_creds_.ssid) != 0 ||
                std::strcmp(saved_.password, active_creds_.password) != 0 ||
                saved_.security != active_creds_.security;
            if (changed && (!store_ || store_->save(active_creds_))) {
                saved_ = active_creds_;
                has_saved_ = true;
            }
        }
        return;
    }

    if (has_saved_ && !auto_paused_ && current_radio == Radio::Ready) {
        const bool due = !retry_scheduled_ || static_cast<std::int32_t>(now - next_auto_at_) >= 0;
        if (due) {
            copy_string(selected_.ssid, sizeof(selected_.ssid), saved_.ssid);
            selected_.security = saved_.security;
            retry_scheduled_ = false;
            active_creds_ = saved_;
            started_ = now;
            transport_.start(active_creds_, now);
            link_ = Link::Connecting;
        }
    }
}

void Manager::settings_wifi_label(char* out, std::size_t size) const {
    if (!out || size == 0) return;
    if (!enabled_) { copy_string(out, size, "OFF"); return; }
    const auto radio = page(0).radio;
    if (radio == Radio::Unavailable) { copy_string(out, size, "Unavailable"); return; }
    if (radio == Radio::Starting) { copy_string(out, size, "Starting..."); return; }
    if (link_ == Link::Connected) {
        const char* ssid = status_.ssid[0] ? status_.ssid : selected_.ssid;
        if (!ssid[0]) { copy_string(out, size, "Connected"); return; }
        const std::size_t len = std::strlen(ssid);
        if (len <= kSettingsSsidPreview || size <= kSettingsSsidPreview + 3) {
            copy_string(out, size, ssid);
        } else {
            std::snprintf(out, size, "%.*s..", static_cast<int>(kSettingsSsidPreview - 2), ssid);
        }
        return;
    }
    if (link_ == Link::Connecting) { copy_string(out, size, "Connecting..."); return; }
    if (radio == Radio::Scanning) { copy_string(out, size, "Scanning..."); return; }
    if (link_ == Link::AuthFailed) { copy_string(out, size, "Auth failed"); return; }
    if (link_ == Link::TimedOut || link_ == Link::Failed) { copy_string(out, size, "Failed"); return; }
    copy_string(out, size, "Disconnected");
}

void Manager::settings_time_label(char* out, std::size_t size) const {
    if (!out || size == 0) return;
    if (status_.time_synced && status_.time_text[0]) {
        copy_string(out, size, status_.time_text);
        return;
    }
    if (enabled_ && link_ == Link::Connected) {
        copy_string(out, size, "Syncing NTP...");
        return;
    }
    copy_string(out, size, "Unverified");
}

} // namespace brvd::wifi
