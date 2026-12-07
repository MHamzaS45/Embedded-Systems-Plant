// Host-side unit test: g++ -std=c++17 -Isrc tests/test_control.cpp src/control.cpp -o build/test_control.exe
#include <cassert>
#include <cstdio>

#include "control.hpp"
#include "plant_config.hpp"

using namespace plant;
using namespace plant::control;

static Sample make(int soil, int light, int temp_tenths, bool light_ok = true) {
    Sample s;
    s.dht_ok = true; s.temperature_tenths_c = temp_tenths;
    s.soil_percent = soil; s.light_ok = light_ok; s.light_percent = light;
    return s;
}

int main() {
    // calibration maths
    assert(raw_to_percent(0, 0, 3000) == 0);
    assert(raw_to_percent(1500, 0, 3000) == 50);
    assert(raw_to_percent(5000, 0, 3000) == 100);          // clamp high
    assert(raw_to_percent(900, 1000, 920) == 100);         // inverted range, clamp
    assert(raw_to_percent(960, 1000, 920) == 50);          // inverted range
    assert(raw_to_percent(10, 5, 5) == 0);                 // degenerate calibration

    // soil hysteresis
    State st; Sample s = make(50, 60, 200);
    evaluate(st, s);        assert(!(s.alert_mask & alert_soil_dry));
    s = make(29, 60, 200); evaluate(st, s); assert(s.alert_mask & alert_soil_dry);
    s = make(33, 60, 200); evaluate(st, s); assert(s.alert_mask & alert_soil_dry);   // still latched
    s = make(36, 60, 200); evaluate(st, s); assert(!(s.alert_mask & alert_soil_dry)); // cleared

    // Grow strip switches on below 5%, stays on through the clear band, then turns off.
    State g; s = make(50, 5, 200); evaluate(g, s); assert(s.grow_duty_percent == 0);
    s = make(50, 4, 200); evaluate(g, s);
    assert(s.grow_duty_percent == grow_light_brightness_percent);
    s = make(50, 8, 200); evaluate(g, s);
    assert(s.grow_duty_percent == grow_light_brightness_percent);
    s = make(50, 9, 200); evaluate(g, s); assert(s.grow_duty_percent == 0);

    // Fail-safe: an invalid light reading turns the grow strip off.
    State f; s = make(50, 4, 200); evaluate(f, s);
    assert(s.grow_duty_percent > 0);
    s = make(50, 0, 200, false); evaluate(f, s);
    assert(s.grow_duty_percent == 0 && (s.alert_mask & alert_sensor_fault));

    if (!external_dht22_enabled) {
        State optional_sensor;
        Sample without_dht22 = make(50, 60, 200);
        without_dht22.dht_ok = false;
        evaluate(optional_sensor, without_dht22);
        assert(!(without_dht22.alert_mask & alert_sensor_fault));
    }

    // temperature (negative values) and alert bits
    State t; s = make(50, 60, -50); evaluate(t, s); assert(s.alert_mask & alert_temp_low);
    s = make(50, 60, 110); evaluate(t, s); assert(s.alert_mask & alert_temp_low);   // 11.0 C still latched
    s = make(50, 60, 130); evaluate(t, s); assert(!(s.alert_mask & alert_temp_low));
    std::puts("control tests passed");
}
