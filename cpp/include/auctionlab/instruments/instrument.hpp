#pragma once

#include <cmath>
#include <optional>
#include <string>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/core/types.hpp"

namespace auctionlab {

struct Instrument {
    InstrumentId id{0};
    std::string symbol;
    std::string exchange{"NSE"};
    MarketSegment segment{MarketSegment::EQUITY};
    InstrumentType instrument_type{InstrumentType::EQUITY};

    PriceTicks tick_size_ticks{1};     // e.g., 1 tick = 0.05 INR (if tick_value = 0.05)
    double tick_size_value{0.05};      // human-readable tick size in currency units
    Quantity lot_size{1};

    PriceTicks previous_close_ticks{0};
    PriceTicks adjusted_base_ticks{0};
    PriceTicks lower_price_band_ticks{0};
    PriceTicks upper_price_band_ticks{0};

    std::string expiry;                // YYYY-MM-DD for derivatives, empty for equity
    bool preopen_eligible{true};

    bool is_valid(std::string* reason = nullptr) const noexcept {
        if (id == 0) {
            if (reason) *reason = "Instrument id must be > 0";
            return false;
        }
        if (symbol.empty()) {
            if (reason) *reason = "Instrument symbol must not be empty";
            return false;
        }
        if (tick_size_ticks <= 0 || tick_size_value <= 0.0 || !std::isfinite(tick_size_value)) {
            if (reason) *reason = "Tick size must be positive and finite";
            return false;
        }
        if (lot_size <= 0) {
            if (reason) *reason = "Lot size must be positive";
            return false;
        }
        if (previous_close_ticks <= 0 || adjusted_base_ticks <= 0) {
            if (reason) *reason = "Reference prices must be positive";
            return false;
        }
        if (lower_price_band_ticks <= 0 || upper_price_band_ticks <= 0 ||
            lower_price_band_ticks > upper_price_band_ticks) {
            if (reason) *reason = "Invalid price bands";
            return false;
        }
        if (segment == MarketSegment::EQUITY && instrument_type != InstrumentType::EQUITY) {
            if (reason) *reason = "EQUITY segment requires EQUITY instrument_type";
            return false;
        }
        if (segment == MarketSegment::EQUITY_DERIVATIVES) {
            if (instrument_type == InstrumentType::EQUITY) {
                if (reason) *reason = "EQUITY_DERIVATIVES segment requires future instrument_type";
                return false;
            }
            if (expiry.empty()) {
                if (reason) *reason = "Derivatives instrument requires expiry";
                return false;
            }
        }
        return true;
    }

    bool is_within_price_band(PriceTicks price) const noexcept {
        return price >= lower_price_band_ticks && price <= upper_price_band_ticks;
    }

    bool is_tick_aligned(PriceTicks price) const noexcept {
        return price > 0 && (price % tick_size_ticks == 0);
    }

    bool is_lot_valid(Quantity qty) const noexcept {
        return qty > 0 && (qty % lot_size == 0);
    }

    static std::optional<PriceTicks> price_to_ticks(double price, double tick_size_val) noexcept {
        if (!std::isfinite(price) || !std::isfinite(tick_size_val) || price <= 0.0 || tick_size_val <= 0.0) {
            return std::nullopt;
        }
        double raw = price / tick_size_val;
        double rounded = std::round(raw);
        if (std::abs(raw - rounded) > 1e-6) {
            return std::nullopt;  // Not tick-aligned
        }
        return static_cast<PriceTicks>(rounded);
    }

    double ticks_to_price(PriceTicks ticks) const noexcept {
        return static_cast<double>(ticks) * tick_size_value;
    }
};

}  // namespace auctionlab
