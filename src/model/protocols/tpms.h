/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "protocols/decoded_key.h"

#include <cstdint>
#include <string>
#include <vector>

namespace model {

/*
 * Tyre pressure sensors (TPMS).
 *
 * The sensors send a short FSK burst, Manchester or differential-Manchester
 * coded at roughly 10 kbit/s (5 kbit/s for PMV-107J), protected by a CRC or a
 * checksum. Listen with an FM preset on 433.92 MHz (Europe) or 315 MHz (North
 * America).
 *
 * The decoder slices the pulse train into raw bits at each known bit rate,
 * looks for each protocol's sync pattern, decodes the frame after it and keeps
 * it only when its check passes. As the demodulator's polarity depends on the
 * radio, both polarities are tried.
 *
 * Frame layouts follow the descriptions in the rtl_433 project. A decoded
 * frame is reported as a DecodedKey: its bytes, most significant first, fill
 * `key` and then `extra`. tpms_reading() turns it back into values.
 */

/* True for the protocol names TpmsDecoder reports. */
bool is_tpms_protocol(const std::string& protocol);

struct TpmsReading {
    uint32_t id{0};
    /* Hex digits the ID is shown with. */
    uint32_t id_digits{8};
    double pressure_kpa{0};
    bool has_temperature{false};
    double temperature_c{0};
    /* -1 when the sensor does not say. */
    int battery_ok{-1};
};

/* Reads the values from a frame of a TPMS protocol. False when it is not one or does not check out. */
bool tpms_reading(const std::string& protocol,
                  uint32_t bits,
                  uint64_t key,
                  uint64_t extra,
                  uint32_t extra_bits,
                  TpmsReading& reading);
bool tpms_reading(const DecodedKey& key, TpmsReading& reading);

class TpmsDecoder {
public:
    TpmsDecoder();
    void reset();
    /*
     * Feeds one pulse. Returns true when `key` holds a frame whose check
     * passed. A frame is reported each time it is received.
     */
    bool feed(bool high, uint32_t length_us, DecodedKey& key);

private:
    struct Slicer {
        uint32_t te_us{0};
        /* One entry per bit period: 1 while high, 0 while low. */
        std::vector<uint8_t> bits;
    };

    bool scan(const Slicer& slicer, DecodedKey& key) const;

    std::vector<Slicer> slicers_;
};

} // namespace model
