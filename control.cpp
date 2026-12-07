#include "control.hpp"

#include <algorithm>

#include "plant_config.hpp"

namespace plant::control {
namespace {
// Schmitt trigger: set below `low`, clear above `clear`.
void update_low(bool &flag, int value, int low, int clear) {
    if (!flag && value < low) flag = true;
    else if (flag && value > clear) flag = false;
}
// Set above `high`, clear below `clear`.
void update_high(bool &flag, int value, int high, int clear) {
    if (!flag && value > high) flag = true;
    else if (flag && value < clear) flag = false;
}
}  // namespace

int raw_to_percent(std::uint16_t raw, std::uint16_t raw_at_zero,
                   std::uint16_t raw_at_hundred) {
    if (raw_at_zero == raw_at_hundred) return 0;
    const auto numerator = (static_cast<std::int32_t>(raw) - raw_at_zero) * 100;
    const auto denominator = static_cast<std::int32_t>(raw_at_hundred) - raw_at_zero;
    return std::clamp(static_cast<int>(numerator / denominator), 0, 100);
}

void evaluate(State &s, Sample &x, std::uint32_t now_ms) {
    const auto &t = thresholds;

    update_low(s.soil_dry, x.soil_percent, t.soil_dry_percent, t.soil_dry_clear_percent);
    update_high(s.soil_wet, x.soil_percent, t.soil_wet_percent, t.soil_wet_clear_percent);

    if (x.light_ok) {
        update_low(s.light_low, x.light_percent, t.light_low_percent,
                   t.light_low_clear_percent);
        update_high(s.light_bright, x.light_percent, t.light_bright_percent,
                    t.light_bright_clear_percent);
    }
    if (x.dht_ok) {
        update_low(s.temp_low, x.temperature_tenths_c, t.temp_low_tenths_c,
                   t.temp_low_clear_tenths_c);
    }

    // Grow light: wanted when light is low and not bright. Fail-safe OFF when
    // the light sensor is faulty. Changes respect the minimum on/off time.
    const bool wanted = x.light_ok && s.light_low && !s.light_bright;
    if (!s.grow_initialised) {
        s.grow_on = wanted;
        s.grow_changed_ms = now_ms;
        s.grow_initialised = true;
    } else if (wanted != s.grow_on &&
               (now_ms - s.grow_changed_ms >= grow_min_state_ms || !x.light_ok)) {
        s.grow_on = wanted;
        s.grow_changed_ms = now_ms;
    }
    x.grow_duty_percent = s.grow_on ? grow_light_duty_percent : 0;

    std::uint8_t mask = 0;
    if (s.soil_dry) mask |= alert_soil_dry;
    if (x.light_ok && s.light_low) mask |= alert_light_low;
    if (x.dht_ok && s.temp_low) mask |= alert_temp_low;
    if (s.soil_wet) mask |= alert_soil_wet;
    if ((external_dht22_enabled && !x.dht_ok) || !x.light_ok)
        mask |= alert_sensor_fault;
    x.alert_mask = mask;
}

const char *soil_status(int p) {
    if (p < thresholds.soil_dry_percent) return "DRY";
    if (p > thresholds.soil_wet_percent) return "WET";
    return "OK";
}

const char *light_status(int p) {
    if (p < thresholds.light_low_percent) return "LOW";
    if (p > thresholds.light_bright_percent) return "BRIGHT";
    return "OK";
}
}  // namespace plant::control

