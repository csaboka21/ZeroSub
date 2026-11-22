/*
 * SPDX-License-Identifier: MIT
 */

#include "units/m5_units.h"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace model::units {
namespace {

struct KnownAddress {
    uint8_t address;
    const char* name;
};

/*
 * Common M5Stack units by default address, plus the CardputerZero's own I2C1
 * chips. Where units share an address, all of them are named.
 */
constexpr KnownAddress kKnownAddresses[] = {
    {0x10, "Audio codec ES8389 (on-board)"},
    {0x23, "DLight BH1750"},
    {0x25, "8Servos"},
    {0x26, "Weight I2C / Mini Scales"},
    {0x27, "EXT.IO PCA9554"},
    {0x28, "RFID / RFID2 (MFRC522, WS1850S)"},
    {0x29, "ToF VL53L0X / Color TCS3472"},
    {0x32, "RTC RX8130CE (on-board)"},
    {0x33, "Thermal MLX90640"},
    {0x34, "Keyboard TCA8418 (on-board)"},
    {0x38, "AHT20 temp / humidity"},
    {0x3C, "OLED SSD1306 / SH1107"},
    {0x40, "Encoder / INA226 / PCA9685"},
    {0x41, "8Encoder"},
    {0x43, "8Angle"},
    {0x44, "ENV III / IV (SHT30 / SHT40)"},
    {0x45, "SHT3x (alt address)"},
    {0x48, "ADC / Ameter (ADS1115)"},
    {0x49, "Vmeter (ADS1115)"},
    {0x4F, "IO expander M5IOE1 (on-board)"},
    {0x51, "RTC BM8563"},
    {0x52, "Joystick"},
    {0x57, "Heart MAX30100"},
    {0x58, "TVOC/eCO2 SGP30"},
    {0x5A, "NCIR MLX90614"},
    {0x5C, "ENV I (DHT12)"},
    {0x5F, "CardKB"},
    {0x60, "DAC MCP4725"},
    {0x61, "CO2 SCD30"},
    {0x62, "CO2 SCD40 / SCD41"},
    {0x63, "Joystick2"},
    {0x68, "IMU BMI270 (on-board) / MPU6886"},
    {0x70, "ENV III QMP6988 / PaHub TCA9548A"},
    {0x73, "Gesture PAJ7620U2"},
    {0x76, "ENV II / IV (BMP280)"},
    {0x77, "BMP280 (alt) / ENV Pro BME688"},
};

constexpr uint8_t kOnboardAddresses[] = {0x10, 0x32, 0x34, 0x4F, 0x68};

/* The comma-separated fields of an NMEA body (between '$' and '*'). */
std::vector<std::string> split_fields(const std::string& body) {
    std::vector<std::string> fields;
    std::string current;
    for (const char character : body) {
        if (character == ',') {
            fields.push_back(current);
            current.clear();
        }
        else {
            current.push_back(character);
        }
    }
    fields.push_back(current);
    return fields;
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    return -1;
}

/* ddmm.mmmm + N/S/E/W to signed degrees. */
bool nmea_coordinate(const std::string& value, const std::string& hemisphere, double& degrees) {
    if (value.empty() || hemisphere.empty()) {
        return false;
    }
    const double raw = std::atof(value.c_str());
    const double whole = std::floor(raw / 100.0);
    degrees = whole + (raw - whole * 100.0) / 60.0;
    if (hemisphere == "S" || hemisphere == "W") {
        degrees = -degrees;
    }
    return true;
}

} // namespace

const char* i2c_unit_name(uint8_t address) {
    for (const auto& known : kKnownAddresses) {
        if (known.address == address) {
            return known.name;
        }
    }
    return nullptr;
}

bool i2c_onboard(uint8_t address) {
    for (const auto onboard : kOnboardAddresses) {
        if (onboard == address) {
            return true;
        }
    }
    return false;
}

uint8_t sensirion_crc(const uint8_t* data, std::size_t length) {
    uint8_t crc = 0xFF;
    for (std::size_t index = 0; index < length; ++index) {
        crc ^= data[index];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80) != 0 ? static_cast<uint8_t>((crc << 1) ^ 0x31) : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

float sht_temperature_c(uint16_t raw) {
    return -45.0F + 175.0F * static_cast<float>(raw) / 65535.0F;
}

float sht3x_humidity(uint16_t raw) {
    return 100.0F * static_cast<float>(raw) / 65535.0F;
}

float sht4x_humidity(uint16_t raw) {
    const float humidity = -6.0F + 125.0F * static_cast<float>(raw) / 65535.0F;
    return humidity < 0.0F ? 0.0F : (humidity > 100.0F ? 100.0F : humidity);
}

Bmp280Calibration Bmp280Calibration::from_registers(const uint8_t* raw) {
    const auto u16 = [raw](std::size_t offset) {
        return static_cast<uint16_t>(raw[offset] | (raw[offset + 1] << 8));
    };
    Bmp280Calibration calibration;
    calibration.t1 = u16(0);
    calibration.t2 = static_cast<int16_t>(u16(2));
    calibration.t3 = static_cast<int16_t>(u16(4));
    calibration.p1 = u16(6);
    for (std::size_t index = 0; index < calibration.p.size(); ++index) {
        calibration.p[index] = static_cast<int16_t>(u16(8 + 2 * index));
    }
    return calibration;
}

bool bmp280_compensate(const Bmp280Calibration& c,
                       int32_t adc_temperature,
                       int32_t adc_pressure,
                       float& temperature_c,
                       float& pressure_pa) {
    const double adc_t = adc_temperature;
    double var1 = (adc_t / 16384.0 - c.t1 / 1024.0) * c.t2;
    double var2 = (adc_t / 131072.0 - c.t1 / 8192.0) * (adc_t / 131072.0 - c.t1 / 8192.0) * c.t3;
    const double t_fine = var1 + var2;
    temperature_c = static_cast<float>(t_fine / 5120.0);

    const double p2 = c.p[0], p3 = c.p[1], p4 = c.p[2], p5 = c.p[3];
    const double p6 = c.p[4], p7 = c.p[5], p8 = c.p[6], p9 = c.p[7];
    var1 = t_fine / 2.0 - 64000.0;
    var2 = var1 * var1 * p6 / 32768.0;
    var2 = var2 + var1 * p5 * 2.0;
    var2 = var2 / 4.0 + p4 * 65536.0;
    var1 = (p3 * var1 * var1 / 524288.0 + p2 * var1) / 524288.0;
    var1 = (1.0 + var1 / 32768.0) * c.p1;
    if (var1 == 0.0) {
        return false;
    }
    double pressure = 1048576.0 - adc_pressure;
    pressure = (pressure - var2 / 4096.0) * 6250.0 / var1;
    var1 = p9 * pressure * pressure / 2147483648.0;
    var2 = pressure * p8 / 32768.0;
    pressure = pressure + (var1 + var2 + p7) / 16.0;
    pressure_pa = static_cast<float>(pressure);
    return true;
}

Qmp6988Calibration Qmp6988Calibration::from_registers(const uint8_t* a) {
    /* 20-bit two's complement values, sign-extended through a shift up and back. */
    const auto s20 = [](uint32_t value) {
        return static_cast<int32_t>(value << 12) >> 12;
    };
    const auto s16 = [a](std::size_t offset) {
        return static_cast<int16_t>((a[offset] << 8) | a[offset + 1]);
    };
    const int32_t coe_a0 = s20((static_cast<uint32_t>(a[18]) << 12) | (a[19] << 4) | (a[24] & 0x0F));
    const int32_t coe_b00 = s20((static_cast<uint32_t>(a[0]) << 12) | (a[1] << 4) | ((a[24] & 0xF0) >> 4));

    Qmp6988Calibration c;
    c.a0 = coe_a0;
    c.b00 = coe_b00;
    c.a1 = 3608LL * s16(20) - 1731677965LL;
    c.a2 = 16889LL * s16(22) - 87619360LL;
    c.bt1 = 2982LL * s16(2) + 107370906LL;
    c.bt2 = 329854LL * s16(4) + 108083093LL;
    c.bp1 = 19923LL * s16(6) + 1133836764LL;
    c.b11 = 2406LL * s16(8) + 118215883LL;
    c.bp2 = 3079LL * s16(10) - 181579595LL;
    c.b12 = 6846LL * s16(12) + 85590281LL;
    c.b21 = 13836LL * s16(14) + 79333336LL;
    c.bp3 = 2915LL * s16(16) + 157155561LL;
    return c;
}

void qmp6988_compensate(const Qmp6988Calibration& ik,
                        uint32_t raw_temperature,
                        uint32_t raw_pressure,
                        float& temperature_c,
                        float& pressure_pa) {
    /* Fixed-point arithmetic from QST's reference driver; comments give the Q formats. */
    constexpr int32_t kSubtractor = 8388608;
    const int64_t dt = static_cast<int32_t>(raw_temperature) - kSubtractor;
    const int64_t dp = static_cast<int32_t>(raw_pressure) - kSubtractor;

    int64_t wk1 = ik.a1 * dt;                 /* 54Q23 */
    int64_t wk2 = (ik.a2 * dt) >> 14;         /* 39Q33 */
    wk2 = (wk2 * dt) >> 10;                   /* 52Q23 */
    wk2 = ((wk1 + wk2) / 32767) >> 19;        /* 20Q4 */
    const int64_t tx = static_cast<int16_t>((ik.a0 + wk2) >> 4); /* degrees C x 256 */

    wk1 = ik.bt1 * tx;                        /* 43Q15 */
    wk2 = (ik.bp1 * dp) >> 5;                 /* 49Q15 */
    wk1 += wk2;
    wk2 = (ik.bt2 * tx) >> 1;                 /* 48Q37 */
    wk2 = (wk2 * tx) >> 8;                    /* 55Q29 */
    int64_t wk3 = wk2;
    wk2 = (ik.b11 * tx) >> 4;                 /* 39Q30 */
    wk2 = (wk2 * dp) >> 1;                    /* 61Q29 */
    wk3 += wk2;
    wk2 = (ik.bp2 * dp) >> 13;                /* 39Q30 */
    wk2 = (wk2 * dp) >> 1;                    /* 61Q29 */
    wk3 += wk2;
    wk1 += wk3 >> 14;                         /* Q15 */
    wk2 = ik.b12 * tx;                        /* 45Q53 */
    wk2 = (wk2 * tx) >> 22;                   /* 39Q31 */
    wk2 = (wk2 * dp) >> 1;                    /* 61Q30 */
    wk3 = wk2;
    wk2 = (ik.b21 * tx) >> 6;                 /* 39Q54 */
    wk2 = (wk2 * dp) >> 23;                   /* 39Q31 */
    wk2 = (wk2 * dp) >> 1;                    /* 61Q30 */
    wk3 += wk2;
    wk2 = (ik.bp3 * dp) >> 12;                /* 39Q53 */
    wk2 = (wk2 * dp) >> 23;                   /* 39Q30 */
    wk2 = wk2 * dp;                           /* 62Q30 */
    wk3 += wk2;
    wk1 += wk3 >> 15;                         /* Q15 */
    wk1 /= 32767;
    wk1 >>= 11;                               /* Q4 */
    wk1 += ik.b00;                            /* Pa x 16 */

    temperature_c = static_cast<float>(tx) / 256.0F;
    pressure_pa = static_cast<float>(wk1) / 16.0F;
}

bool nmea_parse(const std::string& sentence, GpsFix& fix) {
    std::string line = sentence;
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
        line.pop_back();
    }
    if (line.size() < 10 || line[0] != '$') {
        return false;
    }
    const auto star = line.rfind('*');
    if (star == std::string::npos || star + 3 != line.size()) {
        return false;
    }
    uint8_t checksum = 0;
    for (std::size_t index = 1; index < star; ++index) {
        checksum ^= static_cast<uint8_t>(line[index]);
    }
    const int high = hex_value(line[star + 1]);
    const int low = hex_value(line[star + 2]);
    if (high < 0 || low < 0 || checksum != static_cast<uint8_t>(high * 16 + low)) {
        return false;
    }

    const auto fields = split_fields(line.substr(1, star - 1));
    if (fields.empty() || fields[0].size() != 5) {
        return false;
    }
    const std::string type = fields[0].substr(2);
    const auto field = [&fields](std::size_t index) {
        return index < fields.size() ? fields[index] : std::string();
    };

    if (type == "GGA") {
        /* $GPGGA,time,lat,N,lon,E,quality,satellites,hdop,altitude,M,... */
        fix.seen = true;
        fix.utc = field(1).substr(0, 6);
        fix.quality = std::atoi(field(6).c_str());
        fix.satellites = std::atoi(field(7).c_str());
        double latitude = 0.0;
        double longitude = 0.0;
        fix.position_valid = fix.quality > 0 && nmea_coordinate(field(2), field(3), latitude) &&
                             nmea_coordinate(field(4), field(5), longitude);
        if (fix.position_valid) {
            fix.latitude = latitude;
            fix.longitude = longitude;
            fix.altitude_m = static_cast<float>(std::atof(field(9).c_str()));
        }
        return true;
    }
    if (type == "RMC") {
        /* $GPRMC,time,status A/V,lat,N,lon,E,... */
        fix.seen = true;
        fix.utc = field(1).substr(0, 6);
        double latitude = 0.0;
        double longitude = 0.0;
        if (field(2) == "A" && nmea_coordinate(field(3), field(4), latitude) &&
            nmea_coordinate(field(5), field(6), longitude)) {
            fix.position_valid = true;
            fix.latitude = latitude;
            fix.longitude = longitude;
        }
        else if (field(2) == "V") {
            fix.position_valid = false;
        }
        return true;
    }
    return false;
}

} // namespace model::units
