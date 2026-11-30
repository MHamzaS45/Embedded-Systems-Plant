// Host-side unit test: g++ -std=c++17 -I. tests/test_control.cpp control.cpp -o /tmp/t && /tmp/t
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
    evaluate(st, s, 0);        assert(!(s.alert_mask & alert_soil_dry));
    s = make(29, 60, 200); evaluate(st, s, 1000); assert(s.alert_mask & alert_soil_dry);
    s = make(33, 60, 200); evaluate(st, s, 2000); assert(s.alert_mask & alert_soil_dry);   // still latched
    s = make(36, 60, 200); evaluate(st, s, 3000); assert(!(s.alert_mask & alert_soil_dry)); // cleared

    // grow light: on when dark, but only after min on/off time; off when bright
    State g; s = make(50, 60, 200); evaluate(g, s, 0); assert(s.grow_duty_percent == 0);
    s = make(50, 10, 200); evaluate(g, s, 10000); assert(s.grow_duty_percent == 0);        // too soon (<60 s)
    s = make(50, 10, 200); evaluate(g, s, 61000); assert(s.grow_duty_percent == grow_light_duty_percent);
    s = make(50, 30, 200); evaluate(g, s, 62000); assert(s.grow_duty_percent == grow_light_duty_percent); // hysteresis
    s = make(50, 40, 200); evaluate(g, s, 130000); assert(s.grow_duty_percent == 0);       // cleared >35 %
    // fail-safe: sensor fault turns grow light off immediately
    State f; s = make(50, 10, 200); evaluate(f, s, 0); s = make(50, 10, 200); evaluate(f, s, 61000);
    assert(s.grow_duty_percent > 0);
    s = make(50, 0, 200, false); evaluate(f, s, 62000);
    assert(s.grow_duty_percent == 0 && (s.alert_mask & alert_sensor_fault));

    if (!external_dht22_enabled) {
        State optional_sensor;
        Sample without_dht22 = make(50, 60, 200);
        without_dht22.dht_ok = false;
        evaluate(optional_sensor, without_dht22, 0);
        assert(!(without_dht22.alert_mask & alert_sensor_fault));
    }

    // temperature (negative values) and alert bits
    State t; s = make(50, 60, -50); evaluate(t, s, 0); assert(s.alert_mask & alert_temp_low);
    s = make(50, 60, 110); evaluate(t, s, 1000); assert(s.alert_mask & alert_temp_low);   // 11.0 C still latched
    s = make(50, 60, 130); evaluate(t, s, 2000); assert(!(s.alert_mask & alert_temp_low));
    std::puts("control tests passed");
}
