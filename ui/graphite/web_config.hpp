#pragma once
// Pure C++ cached summary pulled from the BRVD Web Console inside POST /api/v1/ingest.
// Stored in NVS by firmware/brvd_wifi/sync_client and consumed offline by ui/graphite/View.
// Contains no secrets, no tokens, and no VIN.
#include <cstddef>
#include <cstdint>

namespace brvd::gfx {

struct WebTripName {
    std::uint32_t id{0};
    char name[49]{}; // NFC Vietnamese UTF-8 (rendered with Vietnamese brvd_bold_14/16/22)
};

struct WebConfig {
    bool valid{false};
    std::uint32_t base_odo_km{0};
    std::uint32_t total_odo_km{0};
    float fuel_factor_k{1.0f};
    std::uint32_t fuel_price_vnd{0};

    bool has_inspection_due{false};
    char inspection_due[12]{};      // "YYYY-MM-DD"
    std::int16_t inspection_days{0};

    bool has_insurance_due{false};
    char insurance_due[12]{};       // "YYYY-MM-DD"
    std::int16_t insurance_days{0};

    bool has_maint{false};
    std::int32_t oil_rem_km{0};
    std::uint8_t oil_pct{0};
    std::int32_t tire_rem_km{0};
    std::uint8_t tire_pct{0};

    std::uint8_t trip_name_count{0};
    WebTripName trip_names[8]{};

    const char* find_trip_name(std::uint32_t id) const noexcept {
        for (std::size_t i = 0; i < trip_name_count && i < 8; ++i) {
            if (trip_names[i].id == id && trip_names[i].name[0] != '\0') return trip_names[i].name;
        }
        return nullptr;
    }

    bool docs_overdue() const noexcept {
        return valid && ((has_inspection_due && inspection_days <= 0) ||
                         (has_insurance_due && insurance_days <= 0));
    }
    bool docs_soon() const noexcept {
        return valid && ((has_inspection_due && inspection_days > 0 && inspection_days <= 30) ||
                         (has_insurance_due && insurance_days > 0 && insurance_days <= 30));
    }
};

} // namespace brvd::gfx
