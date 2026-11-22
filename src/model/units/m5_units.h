/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace model::units {

/*
 * What usually answers at an I2C address: an M5Stack unit (and its chip), or
 * one of the CardputerZero's own chips on I2C1. Several units share some
 * addresses, so the text can name more than one. nullptr when nothing is known.
 */
const char* i2c_unit_name(uint8_t address);

/* True for the CardputerZero's own chips on I2C1 (codec, RTC, keyboard, IO expander, IMU). */
bool i2c_onboard(uint8_t address);

/* Sensirion CRC-8 (polynomial 0x31, initial value 0xFF) of a 2-byte word. */
uint8_t sensirion_crc(const uint8_t* data, std::size_t length);

/* SHT3x (ENV II / III) and SHT4x (ENV IV) raw words to degrees C and %RH. */
float sht_temperature_c(uint16_t raw);
float sht3x_humidity(uint16_t raw);
float sht4x_humidity(uint16_t raw);

/* BMP280 (ENV II / IV) trimming parameters, as read from registers 0x88..0x9F. */
struct Bmp280Calibration {
    uint16_t t1{0};
    int16_t t2{0};
    int16_t t3{0};
    uint16_t p1{0};
    std::array<int16_t, 8> p{}; /* P2..P9 */

    /* `raw` is the 24 bytes from 0x88, little endian. */
    static Bmp280Calibration from_registers(const uint8_t* raw);
};

/*
 * The BMP280 datasheet's floating-point compensation. adc values are the
 * 20-bit readings. False when the calibration cannot give a pressure.
 */
bool bmp280_compensate(const Bmp280Calibration& calibration,
                       int32_t adc_temperature,
                       int32_t adc_pressure,
                       float& temperature_c,
                       float& pressure_pa);

/* QMP6988 (ENV III) OTP coefficients, already scaled as QST's driver does. */
struct Qmp6988Calibration {
    int32_t a0{0};
    int32_t b00{0};
    int64_t a1{0};
    int64_t a2{0};
    int64_t bt1{0};
    int64_t bt2{0};
    int64_t bp1{0};
    int64_t b11{0};
    int64_t bp2{0};
    int64_t b12{0};
    int64_t b21{0};
    int64_t bp3{0};

    /* `raw` is the 25 bytes from 0xA0. */
    static Qmp6988Calibration from_registers(const uint8_t* raw);
};

/* `raw_*` are the 24-bit readings from 0xF7 (pressure) and 0xFA (temperature). */
void qmp6988_compensate(const Qmp6988Calibration& calibration,
                        uint32_t raw_temperature,
                        uint32_t raw_pressure,
                        float& temperature_c,
                        float& pressure_pa);

/* What the GPS unit's NMEA sentences said last. */
struct GpsFix {
    /* True once any $..GGA or $..RMC sentence with a valid checksum was seen. */
    bool seen{false};
    /* GGA fix quality: 0 none, 1 GPS, 2 DGPS, ... */
    int quality{0};
    int satellites{0};
    bool position_valid{false};
    double latitude{0.0};
    double longitude{0.0};
    float altitude_m{0.0F};
    /* hhmmss from the last sentence, UTC; empty if none. */
    std::string utc;
};

/*
 * Feeds one NMEA sentence (with or without the trailing CR/LF). Returns true
 * when it was a GGA or RMC sentence with a valid checksum and `fix` changed.
 */
bool nmea_parse(const std::string& sentence, GpsFix& fix);

} // namespace model::units
