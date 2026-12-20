/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "protocols/decoded_key.h"
#include "protocols/stream_decoders.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace model {

/*
 * Wireless weather sensors: outdoor thermometers and hygrometers of home weather
 * stations (Nexus, Acurite, Oregon Scientific, LaCrosse, inFactory, Bresser ...).
 *
 * Most send an OOK burst on 433.92 MHz every 30 to 60 seconds, the same frame
 * several times over. Listen with an AM preset. Frame layouts, timings and checks
 * follow the Flipper Zero weather station decoders (as in the Momentum firmware),
 * which describe the protocols documented by the rtl_433 project; a few layouts
 * and tolerances are corrected or widened.
 *
 * A decoded frame is reported as a DecodedKey under the Flipper Zero protocol
 * name. weather_reading() turns it back into values. Frames longer than 64 bits
 * keep their remaining bits in `extra`.
 */

/* True for the protocol names WeatherDecoder reports. */
bool is_weather_protocol(const std::string& protocol);

struct WeatherReading {
    uint32_t id{0};
    /* Hex digits the ID is shown with. */
    uint32_t id_digits{2};
    /* Oregon Scientific sensor model code; -1 when the protocol has none. */
    int32_t model{-1};
    /* -1 when the sensor does not say. */
    int channel{-1};
    int battery_low{-1};
    /* The sensor's "send now" button was pressed; -1 when not sent. */
    int button{-1};
    bool has_temperature{false};
    double temperature_c{0};
    bool has_humidity{false};
    int humidity{0};
    bool has_wind{false};
    double wind_kmh{0};
};

/* Reads the values from a frame of a weather protocol. False when it is not one or does not check out. */
bool weather_reading(const std::string& protocol,
                     uint32_t bits,
                     uint64_t key,
                     uint64_t extra,
                     uint32_t extra_bits,
                     WeatherReading& reading);
bool weather_reading(const DecodedKey& key, WeatherReading& reading);

class WeatherDecoder {
public:
    static constexpr std::size_t kMaxKeysPerPulse = 4;

    WeatherDecoder();
    void reset();
    /*
     * Feeds one pulse. Returns the number of frames written to `keys`; each has
     * passed its protocol's check. A frame is reported each time it is received.
     */
    std::size_t feed(bool high, uint32_t length_us, std::array<DecodedKey, kMaxKeysPerPulse>& keys);

    /* State of one decoder; the fields each one uses are its own business. */
    struct Machine {
        uint8_t step{0};
        uint32_t te_last{0};
        uint64_t data{0};
        uint64_t upper{0};
        uint32_t count{0};
        uint32_t header{0};
        uint32_t package_1{0};
        uint32_t package_2{0};
        uint32_t var_bits{0};
        uint64_t fixed{0};
        bool flag{false};
        bool have_bit{false};
        bool prev_bit{false};
        ManchesterState manchester;
    };

private:
    static constexpr std::size_t kMachines = 32;
    std::array<Machine, kMachines> machines_{};
};

} // namespace model
