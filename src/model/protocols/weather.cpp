/*
 * SPDX-License-Identifier: MIT
 */

#include "protocols/weather.h"

#include <cstring>

namespace model {
namespace {

using Machine = WeatherDecoder::Machine;
using Position = ManchesterState::Position;

/* ---- Helpers ------------------------------------------------------------ */

bool near(uint32_t value, uint32_t target, uint32_t tolerance) {
    return (value > target ? value - target : target - value) < tolerance;
}

int sext12(uint64_t value) {
    const int raw = static_cast<int>(value & 0xFFF);
    return (raw & 0x800) ? raw - 0x1000 : raw;
}

double f_to_c(double fahrenheit) {
    return (fahrenheit - 32.0) * 5.0 / 9.0;
}

uint64_t low_bits(uint32_t count) {
    return count >= 64 ? ~0ULL : (1ULL << count) - 1;
}

uint32_t nibble(uint64_t value, uint32_t shift) {
    return static_cast<uint32_t>((value >> shift) & 0xF);
}

uint8_t crc8(const uint8_t* data, std::size_t count, uint8_t polynomial, uint8_t init) {
    uint8_t crc = init;
    for (std::size_t index = 0; index < count; ++index) {
        crc ^= data[index];
        for (int bit = 0; bit < 8; ++bit) {
            crc = static_cast<uint8_t>((crc & 0x80) ? (crc << 1) ^ polynomial : crc << 1);
        }
    }
    return crc;
}

uint8_t crc4(const uint8_t* data, std::size_t count, uint8_t polynomial, uint8_t init) {
    uint8_t remainder = static_cast<uint8_t>(init << 4);
    const uint8_t poly = static_cast<uint8_t>(polynomial << 4);
    for (std::size_t index = 0; index < count; ++index) {
        remainder ^= data[index];
        for (int bit = 0; bit < 8; ++bit) {
            remainder = static_cast<uint8_t>((remainder & 0x80) ? (remainder << 1) ^ poly : remainder << 1);
        }
    }
    return static_cast<uint8_t>((remainder >> 4) & 0x0F);
}

/* LFSR digest, as rtl_433 calls it: the key rolls right once per message bit. */
uint8_t lfsr_digest8(const uint8_t* data, std::size_t count, uint8_t generator, uint8_t key) {
    uint8_t sum = 0;
    for (std::size_t index = 0; index < count; ++index) {
        for (int bit = 7; bit >= 0; --bit) {
            if ((data[index] >> bit) & 1) {
                sum ^= key;
            }
            key = static_cast<uint8_t>((key & 1) ? (key >> 1) ^ generator : key >> 1);
        }
    }
    return sum;
}

/* The same, over the message bits in reverse order, with the key rolling left. */
uint8_t lfsr_digest8_reflect(const uint8_t* data, std::size_t count, uint8_t generator, uint8_t key) {
    uint8_t sum = 0;
    for (std::size_t index = count; index-- > 0;) {
        for (int bit = 0; bit < 8; ++bit) {
            if ((data[index] >> bit) & 1) {
                sum ^= key;
            }
            key = static_cast<uint8_t>((key & 0x80) ? (key << 1) ^ generator : key << 1);
        }
    }
    return sum;
}

uint8_t sum_bytes(const uint8_t* data, std::size_t count) {
    uint32_t sum = 0;
    for (std::size_t index = 0; index < count; ++index) {
        sum += data[index];
    }
    return static_cast<uint8_t>(sum);
}

/* 1 when the byte has an odd number of set bits. */
uint8_t parity8(uint8_t value) {
    value ^= value >> 4;
    value &= 0xF;
    return static_cast<uint8_t>((0x6996 >> value) & 1);
}

uint8_t parity_bytes(const uint8_t* data, std::size_t count) {
    uint8_t parity = 0;
    for (std::size_t index = 0; index < count; ++index) {
        parity ^= parity8(data[index]);
    }
    return parity;
}

uint64_t reverse_bits(uint64_t value, uint32_t count) {
    uint64_t reversed = 0;
    for (uint32_t index = 0; index < count; ++index) {
        reversed = (reversed << 1) | ((value >> index) & 1);
    }
    return reversed;
}

/* Bytes of the frame `value`, most significant first: byte 0 is bits (8 * count - 1) .. (8 * count - 8). */
template <std::size_t N>
void bytes_of(uint64_t value, uint8_t (&out)[N], uint32_t first_shift) {
    for (std::size_t index = 0; index < N; ++index) {
        out[index] = static_cast<uint8_t>(value >> (first_shift - 8 * index));
    }
}

/* Swaps the bit order inside each nibble: Oregon Scientific sends nibbles LSB first. */
uint64_t reverse_nibbles(uint64_t value) {
    value = ((value & 0x5555555555555555ULL) << 1) | ((value & 0xAAAAAAAAAAAAAAAAULL) >> 1);
    value = ((value & 0x3333333333333333ULL) << 2) | ((value & 0xCCCCCCCCCCCCCCCCULL) >> 2);
    return value;
}

/* The CRC of a Rubicson sensor, whose frames look like Nexus and Solight ones. */
uint8_t rubicson_crc(uint64_t data) {
    const uint8_t message[] = {static_cast<uint8_t>(data >> 28),
                               static_cast<uint8_t>(data >> 20),
                               static_cast<uint8_t>(data >> 12),
                               0xF0,
                               static_cast<uint8_t>(data & 0xFF)};
    return crc8(message, 5, 0x31, 0x6C);
}

void set_temperature(WeatherReading& reading, double celsius) {
    reading.has_temperature = true;
    reading.temperature_c = celsius;
}

void set_humidity(WeatherReading& reading, int humidity) {
    reading.has_humidity = true;
    reading.humidity = humidity;
}

/* ---- Frame layouts ------------------------------------------------------ */

struct Frame {
    uint32_t bits;
    uint64_t key;
    uint64_t extra;
    uint32_t extra_bits;
};

bool plain(const Frame& frame, uint32_t bits) {
    return frame.bits == bits && frame.extra_bits == 0 && (frame.key & ~low_bits(bits)) == 0;
}

bool read_nexus(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 36) || nibble(d, 8) != 0xF || (d >> 4) == 0xFFFFFFFF) {
        return false;
    }
    const int temperature = sext12(d >> 12);
    if (temperature > 1000 || temperature < -500 || (d & 0xFF) > 100) {
        return false;
    }
    /* A Rubicson frame decodes as Nexus too: its CRC tells it apart. */
    if (rubicson_crc(d) == 0) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 28) & 0xFF);
    reading.battery_low = ((d >> 27) & 1) ? 0 : 1;
    reading.channel = static_cast<int>((d >> 24) & 0x03) + 1;
    set_temperature(reading, temperature / 10.0);
    if ((d & 0xFF) != 0) {
        set_humidity(reading, static_cast<int>(d & 0xFF));
    }
    return true;
}

bool read_solight_te44(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 36) || d == 0 || nibble(d, 8) != 0xF || rubicson_crc(d) != 0) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 28) & 0xFF);
    reading.battery_low = ((d >> 27) & 1) ? 0 : 1;
    reading.channel = static_cast<int>((d >> 24) & 0x03) + 1;
    set_temperature(reading, sext12(d >> 12) / 10.0);
    return true;
}

/*
 * IIIIIIII B0CC TTTTTTTTTTTT 1111 HHHHHHHH x: the Solight layout plus a trailing
 * bit, with the humidity where Solight has its CRC.
 */
bool read_auriol_hg06061(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 37) || nibble(d, 8) != 0xE || (d >> 4) == 0xFFFFFFFF) {
        return false;
    }
    const int temperature = sext12(d >> 13);
    const int humidity = static_cast<int>((d >> 1) & 0xFF);
    if (temperature > 700 || temperature < -500 || humidity > 100) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 29) & 0xFF);
    reading.battery_low = ((d >> 28) & 1) ? 0 : 1;
    reading.channel = static_cast<int>((d >> 25) & 0x03) + 1;
    set_temperature(reading, temperature / 10.0);
    set_humidity(reading, humidity);
    return true;
}

bool read_thermopro_tx4(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    const uint32_t type = static_cast<uint32_t>(d >> 33);
    if (!plain(frame, 37) || (type != 0x9 && type != 0x6)) {
        return false;
    }
    const int temperature = sext12(d >> 9);
    if (temperature > 800 || temperature < -500) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 25) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 24) & 1);
    reading.button = static_cast<int>((d >> 23) & 1);
    reading.channel = static_cast<int>((d >> 21) & 0x03) + 1;
    set_temperature(reading, temperature / 10.0);
    const int humidity = static_cast<int>((d >> 1) & 0xFF);
    /* 0xCC: the sensor has no hygrometer. */
    if (humidity != 0xCC && humidity <= 100) {
        set_humidity(reading, humidity);
    }
    return true;
}

bool read_gt_wt_02(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 37) || d == 0) {
        return false;
    }
    uint32_t sum = static_cast<uint32_t>((d >> 5) & 0xE);
    for (uint32_t index = 0; index < 7; ++index) {
        sum += nibble(d >> 9, index * 4);
    }
    if ((d & 0x3F) != (sum & 0x3F)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 29) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 28) & 1);
    reading.button = static_cast<int>((d >> 27) & 1);
    reading.channel = static_cast<int>((d >> 25) & 0x03) + 1;
    set_temperature(reading, sext12(d >> 13) / 10.0);
    /* 10 and 110 stand for the display's "LL" and "HH". */
    set_humidity(reading, static_cast<int>((d >> 6) & 0x7F));
    return true;
}

bool read_auriol_ahfl(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 42) || nibble(d, 6) != 0x4) {
        return false;
    }
    uint32_t sum = 0;
    for (uint32_t index = 0; index < 9; ++index) {
        sum += nibble(d >> 6, index * 4);
    }
    if ((sum & 0x3F) != (d & 0x3F)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 34) & 0xFF);
    reading.battery_low = ((d >> 33) & 1) ? 0 : 1;
    reading.button = static_cast<int>((d >> 32) & 1);
    reading.channel = static_cast<int>((d >> 30) & 0x03) + 1;
    set_temperature(reading, sext12(d >> 18) / 10.0);
    set_humidity(reading, static_cast<int>((d >> 11) & 0x7F));
    return true;
}

bool read_acurite_606tx(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 32) || d == 0) {
        return false;
    }
    uint8_t message[3];
    bytes_of(d, message, 24);
    if (lfsr_digest8(message, 3, 0x98, 0xF1) != (d & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 24) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 23) & 1);
    set_temperature(reading, sext12(d >> 8) / 10.0);
    return true;
}

bool read_acurite_609txc(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 40) || d == 0) {
        return false;
    }
    uint8_t message[4];
    bytes_of(d, message, 32);
    if (sum_bytes(message, 4) != (d & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 31) & 1);
    set_temperature(reading, sext12(d >> 16) / 10.0);
    set_humidity(reading, static_cast<int>((d >> 8) & 0xFF));
    return true;
}

bool read_vauno_en8822c(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 42) || d == 0) {
        return false;
    }
    uint32_t sum = 0;
    for (uint32_t shift = 6; shift <= 38; shift += 4) {
        sum += nibble(d, shift);
    }
    if (sum == 0 || (sum & 0x3F) != (d & 0x3F)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 34) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 33) & 1);
    reading.channel = static_cast<int>((d >> 30) & 0x03);
    set_temperature(reading, sext12(d >> 18) / 10.0);
    set_humidity(reading, static_cast<int>((d >> 11) & 0x7F));
    return true;
}

bool read_kedsum_th(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 42)) {
        return false;
    }
    uint8_t message[5];
    bytes_of(d, message, 32);
    const uint8_t crc = static_cast<uint8_t>(crc4(message, 4, 0x03, 0) ^ (message[4] >> 4));
    if (crc != (message[4] & 0x0F)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
    reading.battery_low = ((d >> 30) & 0x03) ? 0 : 1;
    reading.channel = static_cast<int>((d >> 28) & 0x03) + 1;
    const uint32_t raw = (nibble(d, 16) << 8) | (nibble(d, 20) << 4) | nibble(d, 24);
    set_temperature(reading, f_to_c((static_cast<double>(raw) - 900.0) / 10.0));
    set_humidity(reading, static_cast<int>((nibble(d, 8) << 4) | nibble(d, 12)));
    return true;
}

bool read_infactory(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 40)) {
        return false;
    }
    const uint8_t message[] = {static_cast<uint8_t>(d >> 32),
                               static_cast<uint8_t>(((d >> 24) & 0x0F) | ((d & 0x0F) << 4)),
                               static_cast<uint8_t>(d >> 16),
                               static_cast<uint8_t>(d >> 8),
                               static_cast<uint8_t>(d)};
    const uint8_t crc = static_cast<uint8_t>(crc4(message, 4, 0x13, 0) ^ (message[4] >> 4));
    if (crc != nibble(d, 28)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 26) & 1);
    set_temperature(reading, f_to_c((static_cast<double>((d >> 12) & 0xFFF) - 900.0) / 10.0));
    /* BCD; "A0" is 100 %. */
    set_humidity(reading, static_cast<int>(nibble(d, 8) * 10 + nibble(d, 4)));
    reading.channel = static_cast<int>(d & 0x03);
    return true;
}

bool read_bresser_3ch(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (plain(frame, 36)) {
        /* The older layout, sent before the newer one. It has no check, so it is sanity-checked. */
        const uint32_t id = static_cast<uint32_t>((d >> 28) & 0xFF);
        const uint32_t flags = static_cast<uint32_t>((d >> 25) & 0x0F);
        const uint32_t humidity = static_cast<uint32_t>(d & 0xFF);
        if (nibble(d, 8) != 0xF || id == 0xFF || id == 0 || flags == 0xF || flags == 0 ||
            ((d >> 12) & 0xFFF) == 0xFFF || humidity < 20 || humidity > 95) {
            return false;
        }
        reading.id = id;
        reading.channel = static_cast<int>(((d >> 27) & 1) | (((d >> 26) & 1) << 1));
        reading.button = static_cast<int>((d >> 25) & 1);
        reading.battery_low = static_cast<int>((d >> 24) & 1);
        set_temperature(reading, sext12(d >> 12) / 10.0);
        set_humidity(reading, static_cast<int>(humidity));
        return true;
    }
    if (plain(frame, 40)) {
        uint8_t message[4];
        bytes_of(d, message, 32);
        if (d == 0 || sum_bytes(message, 4) != (d & 0xFF)) {
            return false;
        }
        reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
        reading.battery_low = static_cast<int>((d >> 31) & 1);
        reading.button = static_cast<int>((d >> 30) & 1);
        reading.channel = static_cast<int>((d >> 28) & 0x03);
        set_temperature(reading, f_to_c((static_cast<double>((d >> 16) & 0xFFF) - 900.0) / 10.0));
        set_humidity(reading, static_cast<int>((d >> 8) & 0xFF));
        return true;
    }
    return false;
}

constexpr int kAcuriteChannels[] = {3, 0, 2, 1};

bool read_acurite_592txr(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 56)) {
        return false;
    }
    uint8_t message[6];
    bytes_of(d, message, 48);
    if (sum_bytes(message, 6) != (d & 0xFF) || parity_bytes(&message[2], 4) != 0) {
        return false;
    }
    reading.channel = kAcuriteChannels[(d >> 54) & 0x03];
    reading.id = static_cast<uint32_t>((d >> 40) & 0x3FFF);
    reading.id_digits = 4;
    reading.battery_low = ((d >> 38) & 1) ? 0 : 1;
    set_humidity(reading, static_cast<int>((d >> 24) & 0x7F));
    const uint32_t raw = static_cast<uint32_t>(((d >> 9) & 0xF80) | ((d >> 8) & 0x7F));
    set_temperature(reading, (static_cast<double>(raw) - 1000.0) / 10.0);
    return true;
}

bool read_acurite_5n1(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (frame.bits != 64 || frame.extra_bits != 0 || ((d >> 40) & 0x3F) != 0x38) {
        return false;
    }
    uint8_t message[7];
    bytes_of(d, message, 56);
    if (sum_bytes(message, 7) != (d & 0xFF) || parity_bytes(&message[2], 5) != 0) {
        return false;
    }
    reading.channel = kAcuriteChannels[(d >> 62) & 0x03];
    reading.id = static_cast<uint32_t>((d >> 48) & 0x3FFF);
    reading.id_digits = 4;
    reading.battery_low = ((d >> 46) & 1) ? 0 : 1;
    set_humidity(reading, static_cast<int>((d >> 8) & 0x7F));
    const uint32_t raw = static_cast<uint32_t>(((d >> 17) & 0x780) | ((d >> 16) & 0x7F));
    set_temperature(reading, f_to_c((static_cast<double>(raw) - 400.0) / 10.0));
    const uint32_t wind = (static_cast<uint32_t>((d >> 32) & 0x1F) << 3) | static_cast<uint32_t>((d >> 28) & 0x07);
    reading.has_wind = true;
    reading.wind_kmh = wind > 0 ? wind * 0.8278 + 1.0 : 0.0;
    return true;
}

bool read_gt_wt_03(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 41)) {
        return false;
    }
    const uint8_t message[] = {static_cast<uint8_t>(d >> 33),
                               static_cast<uint8_t>(d >> 25),
                               static_cast<uint8_t>(d >> 17),
                               static_cast<uint8_t>(d >> 9)};
    uint8_t sum = 0;
    for (uint8_t byte : message) {
        uint16_t key = 0x3100;
        for (int bit = 7; bit >= 0; --bit) {
            if ((byte >> bit) & 1) {
                sum ^= static_cast<uint8_t>(key & 0xFF);
            }
            key = static_cast<uint16_t>(key >> 1);
        }
    }
    if ((sum ^ static_cast<uint8_t>((d >> 1) & 0xFF)) != 0x2D) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 33) & 0xFF);
    set_humidity(reading, static_cast<int>((d >> 25) & 0xFF));
    reading.battery_low = static_cast<int>((d >> 24) & 1);
    reading.button = static_cast<int>((d >> 23) & 1);
    reading.channel = static_cast<int>((d >> 21) & 0x03) + 1;
    set_temperature(reading, sext12(d >> 9) / 10.0);
    return true;
}

bool read_tx141thbv2(const Frame& frame, WeatherReading& reading) {
    if ((frame.bits != 40 && frame.bits != 41) || !plain(frame, frame.bits)) {
        return false;
    }
    const uint64_t d = frame.bits == 41 ? frame.key >> 1 : frame.key;
    if (d == 0) {
        return false;
    }
    uint8_t message[4];
    bytes_of(d, message, 32);
    if (lfsr_digest8_reflect(message, 4, 0x31, 0xF4) != (d & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 31) & 1);
    reading.button = static_cast<int>((d >> 30) & 1);
    reading.channel = static_cast<int>((d >> 28) & 0x03) + 1;
    set_temperature(reading, (static_cast<double>((d >> 16) & 0xFFF) - 500.0) / 10.0);
    set_humidity(reading, static_cast<int>((d >> 8) & 0xFF));
    return true;
}

bool read_acurite_986(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 40) || d == 0) {
        return false;
    }
    uint8_t message[4];
    bytes_of(d, message, 32);
    if (crc8(message, 4, 0x07, 0x00) != (d & 0xFF)) {
        return false;
    }
    /* Bytes are sent LSB first. */
    reading.id = static_cast<uint32_t>((reverse_bits(d >> 24, 8) << 8) | reverse_bits(d >> 16, 8));
    reading.id_digits = 4;
    reading.battery_low = static_cast<int>((d >> 14) & 1);
    reading.channel = static_cast<int>((d >> 15) & 1) + 1;
    int temperature = static_cast<int>(reverse_bits(d >> 32, 8));
    if (temperature & 0x80) {
        temperature = -(temperature & 0x7F);
    }
    set_temperature(reading, f_to_c(temperature));
    return true;
}

bool read_ambient_weather(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 48)) {
        return false;
    }
    uint8_t message[5];
    bytes_of(d, message, 40);
    if (static_cast<uint8_t>(lfsr_digest8(message, 5, 0x98, 0x3E) ^ 0x64) != (d & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 32) & 0xFF);
    reading.battery_low = static_cast<int>((d >> 31) & 1);
    reading.channel = static_cast<int>((d >> 28) & 0x07) + 1;
    set_temperature(reading, f_to_c((static_cast<double>((d >> 16) & 0xFFF) - 400.0) / 10.0));
    set_humidity(reading, static_cast<int>((d >> 8) & 0xFF));
    return true;
}

/*
 * PP PP PP II ?K KK KK | KK CT TT HH SS DF XX RR: 120 bits. `key` holds the
 * first 64, `extra` the last 56.
 */
bool read_emos_e601x(const Frame& frame, WeatherReading& reading) {
    if (frame.bits != 120 || frame.extra_bits != 56) {
        return false;
    }
    const uint64_t upper = frame.key >> 8;
    const uint64_t lower = ((frame.key & 0xFF) << 56) | (frame.extra & low_bits(56));
    if ((upper >> 32) != 0xAAA583) {
        return false;
    }
    uint8_t message[13];
    for (int index = 0; index < 7; ++index) {
        message[index] = static_cast<uint8_t>(upper >> (48 - 8 * index));
    }
    for (int index = 0; index < 6; ++index) {
        message[7 + index] = static_cast<uint8_t>(lower >> (56 - 8 * index));
    }
    if (sum_bytes(message, 13) != ((lower >> 8) & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((upper >> 24) & 0xFF);
    reading.channel = static_cast<int>((lower >> 52) & 0x03);
    set_temperature(reading, sext12(lower >> 40) / 10.0);
    set_humidity(reading, static_cast<int>((lower >> 32) & 0xFF));
    /* Flags ?B??: B is set while the battery is good. */
    reading.battery_low = ((lower >> 18) & 1) ? 0 : 1;
    return true;
}

bool read_lacrosse_tx(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (frame.bits != 44 || frame.extra_bits != 0 || (d >> 40) != 0 || nibble(d, 36) != 0xA) {
        return false;
    }
    uint32_t sum = 0;
    for (uint32_t shift = 4; shift <= 36; shift += 4) {
        sum += nibble(d, shift);
    }
    if ((sum & 0x0F) != nibble(d, 0)) {
        return false;
    }
    const uint32_t type = nibble(d, 32);
    const uint32_t tens = nibble(d, 20);
    const uint32_t units = nibble(d, 16);
    const uint32_t tenths = nibble(d, 12);
    /* The integer part is sent twice. */
    if (tens > 9 || units > 9 || tenths > 9 || nibble(d, 8) != tens || nibble(d, 4) != units) {
        return false;
    }
    const double value = tens * 10.0 + units + tenths * 0.1;
    if (type == 0x0) {
        set_temperature(reading, value - 50.0);
    }
    else if (type == 0xE) {
        set_humidity(reading, static_cast<int>(value));
    }
    else {
        return false;
    }
    reading.id = (nibble(d, 28) << 3) | (nibble(d, 24) >> 1);
    return true;
}

/* Two 32-bit copies of the data, the second inverted, then an 8-bit check. */
bool read_tx_8300(const Frame& frame, WeatherReading& reading) {
    if (frame.bits != 72 || frame.extra_bits != 8) {
        return false;
    }
    const uint32_t first = static_cast<uint32_t>(frame.key >> 32);
    const uint32_t second = static_cast<uint32_t>(frame.key);
    if (second == 0 || first != static_cast<uint32_t>(~second)) {
        return false;
    }
    uint32_t x = 0;
    uint32_t y = 0;
    for (uint32_t shift = 0; shift < 32; shift += 4) {
        x += (first >> shift) & 0x0F;
        y += (first >> shift) & 0x05;
    }
    const uint8_t check = static_cast<uint8_t>(((~x & 0xF) << 4) | (~y & 0xF));
    if (check != (frame.extra & 0xFF)) {
        return false;
    }
    set_humidity(reading, static_cast<int>(nibble(first, 28) * 10 + nibble(first, 24)));
    reading.battery_low = ((first >> 22) & 0x03) ? 1 : 0;
    reading.channel = static_cast<int>((first >> 20) & 0x03);
    reading.id = (first >> 12) & 0x7F;
    const double value = nibble(first, 8) * 10.0 + nibble(first, 4) + nibble(first, 0) * 0.1;
    set_temperature(reading, ((first >> 19) & 1) ? -value : value);
    return true;
}

bool read_wendox_w6726(const Frame& frame, WeatherReading& reading) {
    const uint64_t d = frame.key;
    if (!plain(frame, 29) || d == 0) {
        return false;
    }
    const uint8_t message[] = {static_cast<uint8_t>(d >> 28),
                               static_cast<uint8_t>(d >> 20),
                               static_cast<uint8_t>(d >> 12),
                               static_cast<uint8_t>(d >> 4)};
    if (crc4(message, 4, 0x9, 0xD) != (d & 0x0F)) {
        return false;
    }
    reading.id = static_cast<uint32_t>((d >> 24) & 0x1F);
    reading.battery_low = static_cast<int>((d >> 6) & 1);
    double temperature;
    if ((d >> 23) & 1) {
        temperature = static_cast<double>(((d >> 14) & 0x1FF) + 12) / 10.0;
    }
    else {
        temperature = static_cast<double>((~(d >> 14) & 0x1FF) + 1 - 12) / -10.0;
    }
    set_temperature(reading, temperature < -50.0 ? -50.0 : (temperature > 70.0 ? 70.0 : temperature));
    return true;
}

/* BCD digits as Oregon Scientific sends them: low nibble first. */
uint32_t oregon_bcd(uint64_t data) {
    return nibble(data, 0) * 10 + nibble(data, 4);
}

double oregon_temperature(uint64_t data) {
    const int value = static_cast<int>(oregon_bcd(data >> 4) * 10 + nibble(data, 12));
    return ((data & 0xF) ? -value : value) / 10.0;
}

/* Bits of an Oregon v2.1 sensor's variable part, without the checksum; 0 when unknown. */
uint32_t oregon2_var_bits(uint32_t model) {
    switch (model) {
        case 0xEC40: /* THR228N, THN132N */
        case 0x9CD3:
        case 0xACD3:
        case 0xBCD3:
        case 0xCCD3:
        case 0xDCD3: /* RTHN129 */
            return 16;
        case 0x1D20: /* THGR122N */
            return 24;
        default:
            return 0;
    }
}

void oregon_fixed(uint64_t fixed, WeatherReading& reading) {
    reading.model = static_cast<int32_t>((fixed >> 16) & 0xFFFF);
    reading.id = static_cast<uint32_t>((fixed >> 4) & 0xFF);
    reading.battery_low = (fixed & 0x4) ? 1 : 0;
}

/*
 * 32 bits of fixed data (model, channel, rolling ID, flags), then for known
 * models their values and an 8-bit checksum.
 */
bool read_oregon2(const Frame& frame, WeatherReading& reading) {
    if (frame.extra_bits != 0 || frame.bits < 32 || frame.bits > 64) {
        return false;
    }
    const uint32_t var_total = frame.bits - 32;
    const uint64_t fixed = frame.key >> var_total;
    const uint32_t model = static_cast<uint32_t>((fixed >> 16) & 0xFFFF);
    const uint32_t var_bits = oregon2_var_bits(model);
    if ((var_bits == 0 && var_total != 0) || (var_bits != 0 && var_total != var_bits + 8)) {
        return false;
    }
    oregon_fixed(fixed, reading);
    uint32_t channel_bits = static_cast<uint32_t>((fixed >> 12) & 0xF);
    reading.channel = 1;
    while (channel_bits > 1) {
        ++reading.channel;
        channel_bits >>= 1;
    }
    if (var_bits == 0) {
        return true;
    }
    const uint64_t data = (frame.key & low_bits(var_total)) >> 8;
    if (model == 0x1D20) {
        set_humidity(reading, static_cast<int>(oregon_bcd(data)));
        set_temperature(reading, oregon_temperature(data >> 8));
    }
    else {
        set_temperature(reading, oregon_temperature(data));
    }
    return true;
}

/* 32 bits of fixed data, then (THGR221 only) 28 bits of values and an 8-bit checksum: `extra` holds the last 4. */
bool read_oregon3(const Frame& frame, WeatherReading& reading) {
    if (frame.bits != 68 || frame.extra_bits != 4) {
        return false;
    }
    const uint64_t fixed = frame.key >> 32;
    if (((fixed >> 16) & 0xFFFF) != 0xF824) {
        return false;
    }
    oregon_fixed(fixed, reading);
    reading.channel = static_cast<int>((fixed >> 12) & 0xF);
    const uint64_t var = ((frame.key & 0xFFFFFFFF) << 4) | (frame.extra & 0xF);
    const uint64_t data = var >> 8;
    set_humidity(reading, static_cast<int>(oregon_bcd(data >> 4)));
    set_temperature(reading, oregon_temperature(data >> 12));
    return true;
}

bool read_oregon_v1(const Frame& frame, WeatherReading& reading) {
    if (!plain(frame, 32) || frame.key == 0) {
        return false;
    }
    const uint64_t data = reverse_bits(frame.key, 32);
    uint32_t sum = static_cast<uint32_t>((data & 0xFF) + ((data >> 8) & 0xFF) + ((data >> 16) & 0xFF));
    sum = (sum & 0xFF) + ((sum >> 8) & 0xFF);
    if (sum != ((data >> 24) & 0xFF)) {
        return false;
    }
    reading.id = static_cast<uint32_t>(data & 0x3F);
    reading.channel = static_cast<int>((data >> 6) & 0x03) + 1;
    const double value = nibble(data, 8) * 0.1 + nibble(data, 12) + nibble(data, 16) * 10.0;
    set_temperature(reading, ((data >> 21) & 1) ? -value : value);
    reading.battery_low = static_cast<int>((data >> 23) & 1);
    return true;
}

using ReadFunction = bool (*)(const Frame&, WeatherReading&);

struct WeatherProtocol {
    const char* name;
    ReadFunction read;
};

/* Names as the Flipper Zero weather station app uses them. */
constexpr WeatherProtocol kProtocols[] = {
    {"Nexus-TH", read_nexus},
    {"Solight TE44", read_solight_te44},
    {"Auriol HG06061", read_auriol_hg06061},
    {"ThermoPRO-TX4", read_thermopro_tx4},
    {"GT-WT02", read_gt_wt_02},
    {"GT-WT03", read_gt_wt_03},
    {"Auriol AHFL", read_auriol_ahfl},
    {"Acurite-606TX", read_acurite_606tx},
    {"Acurite-609TXC", read_acurite_609txc},
    {"Acurite-986", read_acurite_986},
    {"Acurite 592TXR", read_acurite_592txr},
    {"Acurite 5n1", read_acurite_5n1},
    {"Vauno-EN8822C", read_vauno_en8822c},
    {"Kedsum-TH", read_kedsum_th},
    {"inFactory-TH", read_infactory},
    {"Bresser-3CH", read_bresser_3ch},
    {"TX141THBv2", read_tx141thbv2},
    {"LaCrosse_TX", read_lacrosse_tx},
    {"Ambient_Weather", read_ambient_weather},
    {"EMOS E601x", read_emos_e601x},
    {"TX8300", read_tx_8300},
    {"Wendox W6726", read_wendox_w6726},
    {"Oregon2", read_oregon2},
    {"Oregon3", read_oregon3},
    {"Oregon-v1", read_oregon_v1},
};

const WeatherProtocol* find_protocol(const char* name) {
    for (const auto& protocol : kProtocols) {
        if (std::strcmp(name, protocol.name) == 0) {
            return &protocol;
        }
    }
    return nullptr;
}

/* Fills `key` with a frame, but only if it checks out. */
bool emit(const char* name,
          uint32_t bits,
          uint64_t data,
          uint32_t te_us,
          DecodedKey& key,
          uint64_t extra = 0,
          uint32_t extra_bits = 0) {
    WeatherReading reading;
    const WeatherProtocol* protocol = find_protocol(name);
    if (protocol == nullptr || !protocol->read(Frame{bits, data, extra, extra_bits}, reading)) {
        return false;
    }
    key = DecodedKey{};
    key.protocol = protocol->name;
    key.bits = bits;
    key.key = data;
    key.extra = extra;
    key.extra_bits = extra_bits;
    key.te_us = te_us;
    return true;
}

void push_bit(Machine& machine, bool bit) {
    machine.data = (machine.data << 1) | (bit ? 1 : 0);
    ++machine.count;
}

/* ---- Pulse-distance sensors --------------------------------------------- */

/*
 * A fixed pulse, then a gap whose length is the bit: the longer gap is a 1.
 * Frames are separated by a sync gap, which also opens the next one.
 */
struct PpmSpec {
    const char* name;
    /* Bits received, and how many of the last ones are a zero tail left out of the frame. */
    uint32_t bits;
    uint32_t tail_bits;
    uint32_t pulse;
    uint32_t pulse_tolerance;
    uint32_t zero;
    uint32_t zero_tolerance;
    uint32_t one;
    uint32_t one_tolerance;
    uint32_t sync_min;
    uint32_t sync_max;
    /* A short gap (pulse long) also ends a frame. */
    bool short_end;
};

constexpr PpmSpec kPpmSpecs[] = {
    {"Nexus-TH", 36, 0, 490, 150, 980, 300, 1960, 600, 3320, 4520, false},
    {"Auriol HG06061", 37, 0, 500, 150, 1000, 300, 2000, 450, 3400, 4600, false},
    {"ThermoPRO-TX4", 37, 0, 500, 150, 2000, 300, 4000, 600, 7500, 10500, false},
    {"GT-WT02", 37, 0, 500, 150, 2000, 300, 4000, 600, 7800, 10200, false},
    {"Auriol AHFL", 42, 0, 500, 150, 2000, 300, 4000, 600, 7800, 10200, false},
    {"Acurite-606TX", 32, 0, 500, 150, 2000, 300, 4000, 600, 7300, 9700, true},
    {"Acurite-609TXC", 40, 0, 500, 150, 1000, 300, 2000, 600, 7300, 9700, true},
    {"Vauno-EN8822C", 42, 0, 500, 150, 1940, 300, 3880, 450, 6900, 8600, false},
    {"Solight TE44", 36, 0, 490, 150, 980, 250, 1960, 300, 3000, 5000, true},
    {"Kedsum-TH", 42, 0, 500, 150, 2000, 300, 4000, 600, 7400, 8600, false},
    {"inFactory-TH", 40, 0, 500, 150, 2000, 300, 4000, 600, 6800, 9200, false},
    /* The older Bresser layout: 36 bits and a 16-bit zero tail. */
    {"Bresser-3CH", 52, 16, 475, 150, 950, 250, 1900, 300, 3500, 6000, false},
};
constexpr std::size_t kPpmCount = sizeof(kPpmSpecs) / sizeof(kPpmSpecs[0]);

bool ppm_finish(const PpmSpec& spec, const Machine& machine, DecodedKey& key) {
    if (machine.count != spec.bits || (machine.data & low_bits(spec.tail_bits)) != 0) {
        return false;
    }
    return emit(spec.name, spec.bits - spec.tail_bits, machine.data >> spec.tail_bits, spec.pulse, key);
}

/* step: 0 idle, 1 collecting. flag: a valid pulse came before this gap. */
bool feed_ppm(const PpmSpec& spec, Machine& machine, bool high, uint32_t length, DecodedKey& key) {
    if (high) {
        machine.flag = machine.step == 1 && near(length, spec.pulse, spec.pulse_tolerance);
        if (machine.step == 1 && !machine.flag) {
            machine.step = 0;
        }
        return false;
    }

    bool found = false;
    if (machine.step == 1 && machine.flag) {
        machine.flag = false;
        const bool sync = length >= spec.sync_min;
        if (sync || (spec.short_end && near(length, spec.pulse, spec.pulse_tolerance))) {
            found = ppm_finish(spec, machine, key);
            machine.step = sync && length <= spec.sync_max ? 1 : 0;
            machine.data = 0;
            machine.count = 0;
            return found;
        }
        if (near(length, spec.zero, spec.zero_tolerance)) {
            push_bit(machine, false);
        }
        else if (near(length, spec.one, spec.one_tolerance)) {
            push_bit(machine, true);
        }
        else {
            machine.step = 0;
        }
        if (machine.count > spec.bits) {
            machine.step = 0;
        }
        return false;
    }

    machine.flag = false;
    machine.step = length >= spec.sync_min && length <= spec.sync_max ? 1 : 0;
    machine.data = 0;
    machine.count = 0;
    return found;
}

/* ---- Pulse-width sensors with a preamble -------------------------------- */

/*
 * A run of equal pulse/gap pairs, then bits: short pulse and long gap is a 0,
 * long pulse and short gap a 1. A long gap or the next preamble ends the frame.
 */
struct PwmSpec {
    const char* name;
    uint32_t bits;
    uint32_t preamble;
    uint32_t preamble_tolerance;
    uint32_t min_preamble;
    uint32_t short_te;
    uint32_t long_te;
    uint32_t tolerance;
    uint32_t end_gap;
};

constexpr PwmSpec kPwmSpecs[] = {
    {"Acurite 592TXR", 56, 600, 180, 3, 200, 400, 90, 1000},
    {"Acurite 5n1", 64, 600, 180, 3, 200, 400, 90, 1000},
    {"GT-WT03", 41, 855, 240, 3, 285, 570, 120, 2000},
};
constexpr std::size_t kPwmCount = sizeof(kPwmSpecs) / sizeof(kPwmSpecs[0]);

/* 0 or 1 for a bit, -1 for neither. */
int pwm_bit(const PwmSpec& spec, uint32_t high, uint32_t low) {
    if (near(high, spec.short_te, spec.tolerance) && near(low, spec.long_te, spec.tolerance)) {
        return 0;
    }
    if (near(high, spec.long_te, spec.tolerance) && near(low, spec.short_te, spec.tolerance)) {
        return 1;
    }
    return -1;
}

/* step: 0 idle, 1 preamble, 2 data. */
bool feed_pwm(const PwmSpec& spec, Machine& machine, bool high, uint32_t length, DecodedKey& key) {
    if (high) {
        if (machine.step == 0 && near(length, spec.preamble, spec.preamble_tolerance)) {
            machine.step = 1;
            machine.header = 0;
        }
        machine.te_last = length;
        return false;
    }

    const bool preamble_pair = near(machine.te_last, spec.preamble, spec.preamble_tolerance) &&
                               near(length, spec.preamble, spec.preamble_tolerance);
    if (machine.step == 1) {
        if (preamble_pair) {
            ++machine.header;
            return false;
        }
        const int bit = pwm_bit(spec, machine.te_last, length);
        if (machine.header >= spec.min_preamble && bit >= 0) {
            machine.data = static_cast<uint64_t>(bit);
            machine.count = 1;
            machine.step = 2;
        }
        else {
            machine.step = 0;
        }
        return false;
    }
    if (machine.step == 2) {
        if (length >= spec.end_gap || preamble_pair) {
            if (!preamble_pair && machine.count + 1 == spec.bits) {
                /* The last bit's gap ran into the pause: its pulse alone tells it. */
                if (near(machine.te_last, spec.short_te, spec.tolerance)) {
                    push_bit(machine, false);
                }
                else if (near(machine.te_last, spec.long_te, spec.tolerance)) {
                    push_bit(machine, true);
                }
            }
            const bool found = machine.count == spec.bits && emit(spec.name, spec.bits, machine.data, spec.short_te, key);
            machine.data = 0;
            machine.count = 0;
            machine.step = preamble_pair ? 1 : 0;
            machine.header = 1;
            return found;
        }
        const int bit = pwm_bit(spec, machine.te_last, length);
        if (bit < 0 || machine.count >= 64) {
            machine.step = 0;
            return false;
        }
        push_bit(machine, bit == 1);
    }
    return false;
}

/* ---- LaCrosse TX141TH-Bv2 ----------------------------------------------- */

/* Four 832 us pulse/gap pairs, then bits of about 625 us: the longer half says which. */
bool feed_tx141(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kPreamble = 832;
    constexpr uint32_t kTolerance = 240;
    const auto bit_of = [&](uint32_t first, uint32_t second, bool& bit) {
        if (!near(first + second, 208 + 417, kTolerance)) {
            return false;
        }
        bit = first > second;
        return true;
    };

    if (high) {
        if (m.step == 0 && near(length, kPreamble, kTolerance)) {
            m.step = 1;
            m.header = 0;
        }
        m.te_last = length;
        return false;
    }

    bool bit = false;
    if (m.step == 1) {
        if (near(m.te_last, kPreamble, kTolerance) && near(length, kPreamble, kTolerance)) {
            ++m.header;
        }
        else if (m.header >= 3 && bit_of(m.te_last, length, bit)) {
            m.data = bit ? 1 : 0;
            m.count = 1;
            m.step = 2;
        }
        else {
            m.step = 0;
        }
        return false;
    }
    if (m.step == 2) {
        /* A 624 us pulse and an 832 us gap close the frame and start the next preamble. */
        if (near(m.te_last, 624, kTolerance) && near(length, kPreamble, kTolerance)) {
            const bool found = (m.count == 40 || m.count == 41) && emit("TX141THBv2", m.count, m.data, 208, key);
            m.data = 0;
            m.count = 0;
            m.header = 1;
            m.step = 1;
            return found;
        }
        if (bit_of(m.te_last, length, bit) && m.count < 41) {
            push_bit(m, bit);
        }
        else {
            /* The last frame of a burst ends in silence instead. */
            const bool found = (m.count == 40 || m.count == 41) && emit("TX141THBv2", m.count, m.data, 208, key);
            m.step = 0;
            return found;
        }
    }
    return false;
}

/* ---- Acurite 986 -------------------------------------------------------- */

bool feed_acurite_986(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kSync = 1750;
    constexpr uint32_t kSyncTolerance = 750;
    switch (m.step) {
        case 0:
            if (!high && near(length, kSync, kSyncTolerance)) {
                m.step = 1;
                m.data = 0;
                m.count = 0;
            }
            return false;
        case 1:
        case 2:
        case 3:
            /* Three sync pulse/gap pairs. */
            if (near(length, kSync, kSyncTolerance)) {
                if (!high) {
                    ++m.step;
                }
            }
            else {
                m.step = 0;
            }
            return false;
        case 4:
            if (high) {
                m.te_last = length;
                m.step = 5;
            }
            else {
                m.step = 0;
            }
            return false;
        default:
            if (high) {
                m.step = 0;
                return false;
            }
            if (near(length, 800, 500)) {
                push_bit(m, length >= 800);
                m.step = 4;
                return false;
            }
            {
                const bool found = m.count == 40 && emit("Acurite-986", 40, m.data, 800, key);
                m.step = 0;
                m.data = 0;
                m.count = 0;
                return found;
            }
    }
}

/* ---- Ambient Weather F007TH --------------------------------------------- */

bool feed_ambient_weather(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint64_t kHeaderMask = 0xFFFFC0000000000ULL;
    constexpr uint64_t kHeader1 = 0xFFD440000000000ULL;
    constexpr uint64_t kHeader2 = 0x001440000000000ULL;
    const bool is_short = near(length, 500, 120);
    const bool is_long = !is_short && near(length, 1000, 240);
    if (!is_short && !is_long) {
        m.data = 0;
        m.manchester.set(Position::MiddleOfOne);
        return false;
    }
    bool emitted = false;
    bool bit = false;
    m.manchester.advance(high, is_long, emitted, bit);
    if (!emitted) {
        return false;
    }
    m.data = (m.data << 1) | (bit ? 0 : 1);
    const uint64_t header = m.data & kHeaderMask;
    if ((header == kHeader1 || header == kHeader2) && emit("Ambient_Weather", 48, m.data & low_bits(48), 500, key)) {
        m.data = 0;
        return true;
    }
    return false;
}

/* ---- EMOS E601x ---------------------------------------------------------- */

bool feed_emos(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kShort = 260;
    constexpr uint32_t kLong = 800;
    constexpr uint32_t kTolerance = 100;
    switch (m.step) {
        case 0:
            if (high && near(length, kShort * 7, 200)) {
                m.step = 1;
                m.te_last = length;
            }
            return false;
        case 1:
            if (high) {
                m.te_last = length;
            }
            else if (near(m.te_last, kShort * 7, 200) && near(length, kShort, kTolerance)) {
                m.step = 2;
                m.data = 0;
                m.upper = 0;
                m.count = 0;
            }
            else {
                m.step = 0;
            }
            return false;
        case 2:
            if (high) {
                m.te_last = length;
                m.step = 3;
            }
            else {
                m.step = 0;
            }
            return false;
        default: {
            if (high) {
                m.step = 0;
                return false;
            }
            int bit;
            if (near(m.te_last, kShort, kTolerance) && near(length, kLong, kTolerance)) {
                bit = 0;
            }
            else if (near(m.te_last, kLong, kTolerance) && near(length, kShort, kTolerance)) {
                bit = 1;
            }
            else {
                m.step = 0;
                return false;
            }
            m.upper = (m.upper << 1) | (m.data >> 63);
            push_bit(m, bit == 1);
            m.step = 2;
            if (m.count == 24 && m.data != 0xAAA583) {
                m.step = 0;
                return false;
            }
            if (m.count == 120) {
                m.step = 0;
                /* `upper` holds the first 56 bits and `data` the last 64. */
                const uint64_t first = (m.upper << 8) | (m.data >> 56);
                return emit("EMOS E601x", 120, first, kShort, key, m.data & low_bits(56), 56);
            }
            return false;
        }
    }
}

/* ---- LaCrosse TX-3/TX-4/TX-6U/TX-7U --------------------------------------- */

/* Pulse width bits (550 us is a 1, 1300 us a 0), each followed by a 1000 us gap. */
bool feed_lacrosse_tx(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kGap = 1000;
    constexpr uint32_t kGapTolerance = 240;
    constexpr uint32_t kShort = 550;
    constexpr uint32_t kLong = 1300;
    constexpr uint32_t kTolerance = 150;
    switch (m.step) {
        case 0:
            if (!high && near(length, kGap, kGapTolerance)) {
                m.step = 1;
                m.header = 0;
            }
            return false;
        case 1:
            if (high) {
                if (near(length, kShort, kTolerance) && m.header > 1) {
                    m.step = 3;
                    m.data = 0;
                    m.count = 0;
                    m.te_last = length;
                }
                else if (length > kLong * 2) {
                    m.step = 0;
                }
            }
            else if (near(length, kGap, kGapTolerance)) {
                ++m.header;
            }
            else {
                m.step = 0;
            }
            return false;
        case 2:
            if (high) {
                m.te_last = length;
                m.step = 3;
            }
            else {
                m.step = 0;
            }
            return false;
        default:
            if (high) {
                m.step = 0;
                return false;
            }
            if (length > kGap * 3) {
                if (near(m.te_last, kShort, kTolerance)) {
                    push_bit(m, true);
                }
                else if (near(m.te_last, kLong, kTolerance)) {
                    push_bit(m, false);
                }
                /* The leading 0000 is taken for preamble: 40 of the 44 bits are left. */
                const uint64_t frame = m.data & low_bits(40);
                const bool found = nibble(frame, 36) == 0xA && emit("LaCrosse_TX", 44, frame, kShort, key);
                m.data = 0;
                m.count = 0;
                m.step = 0;
                return found;
            }
            if (near(length, kGap, kGapTolerance) && near(m.te_last, kShort, kTolerance)) {
                push_bit(m, true);
                m.step = 2;
            }
            else if (near(length, kGap, kGapTolerance) && near(m.te_last, kLong, kTolerance)) {
                push_bit(m, false);
                m.step = 2;
            }
            else {
                m.step = 0;
            }
            return false;
    }
}

/* ---- Ambient Weather TX-8300 -------------------------------------------- */

bool feed_tx_8300(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kShort = 1940;
    constexpr uint32_t kLong = 3880;
    constexpr uint32_t kTolerance = 400;
    switch (m.step) {
        case 0:
            if (high && near(length, kShort * 2, kTolerance * 2)) {
                m.step = 1;
            }
            return false;
        case 1:
            if (!high && (near(length, kShort * 2, kTolerance * 2) || near(length, kShort * 3, kTolerance * 2))) {
                m.step = 2;
                m.data = 0;
                m.count = 1;
                m.package_1 = 0;
                m.package_2 = 0;
            }
            else {
                m.step = 0;
            }
            return false;
        case 2:
            if (high) {
                m.te_last = length;
                m.step = 3;
            }
            else {
                m.step = 0;
            }
            return false;
        default:
            if (high) {
                m.step = 0;
                return false;
            }
            if (length >= kShort * 5) {
                const bool found = m.count == 72 &&
                                   emit("TX8300",
                                        72,
                                        (static_cast<uint64_t>(m.package_1) << 32) | m.package_2,
                                        kShort,
                                        key,
                                        m.data & 0xFF,
                                        8);
                m.step = 0;
                return found;
            }
            if (near(m.te_last, kShort, kTolerance) && near(length, kLong, kTolerance * 2)) {
                push_bit(m, true);
                m.step = 2;
            }
            else if (near(m.te_last, kShort, kTolerance) && near(length, kShort, kTolerance)) {
                push_bit(m, false);
                m.step = 2;
            }
            else {
                m.step = 0;
                return false;
            }
            if (m.count == 32) {
                m.package_1 = static_cast<uint32_t>(m.data);
                m.data = 0;
            }
            else if (m.count == 64) {
                m.package_2 = static_cast<uint32_t>(m.data);
                m.data = 0;
            }
            return false;
    }
}

/* ---- Wendox W6726 -------------------------------------------------------- */

bool feed_wendox(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kShort = 1955;
    constexpr uint32_t kLong = 5865;
    constexpr uint32_t kTolerance = 300;
    switch (m.step) {
        case 0:
            if (high && near(length, kShort, kTolerance)) {
                m.step = 1;
                m.te_last = length;
                m.header = 0;
            }
            return false;
        case 1:
            if (high) {
                m.te_last = length;
            }
            else if (near(m.te_last, kShort, kTolerance) && near(length, kLong, kTolerance * 2)) {
                ++m.header;
            }
            else if (m.header > 4 && m.header < 12 && near(m.te_last, kLong, kTolerance * 2) &&
                     near(length, kShort, kTolerance)) {
                /* The first data bit is always a 1. */
                m.data = 1;
                m.count = 1;
                m.step = 2;
            }
            else {
                m.step = 0;
            }
            return false;
        case 2:
            if (high) {
                m.te_last = length;
                m.step = 3;
            }
            else {
                m.step = 0;
            }
            return false;
        default:
            if (high) {
                m.step = 0;
                return false;
            }
            if (length > kShort + kLong) {
                /* The guard time hides the last bit's gap. */
                bool found = false;
                if (near(m.te_last, kShort, kTolerance)) {
                    push_bit(m, false);
                }
                else if (near(m.te_last, kLong, kTolerance * 2)) {
                    push_bit(m, true);
                }
                if (m.count == 29) {
                    found = emit("Wendox W6726", 29, m.data, kShort, key);
                }
                m.step = 0;
                return found;
            }
            if (near(m.te_last, kShort, kTolerance) && near(length, kLong, kTolerance * 3)) {
                push_bit(m, false);
                m.step = 2;
            }
            else if (near(m.te_last, kLong, kTolerance * 2) && near(length, kShort, kTolerance)) {
                push_bit(m, true);
                m.step = 2;
            }
            else {
                m.step = 0;
            }
            return false;
    }
}

/* ---- Bresser 3CH, newer layout -------------------------------------------- */

/* Four 750 us pulse/gap pairs, then 40 bits: 250/500 us is a 0, 500/250 us a 1. */
bool feed_bresser_v1(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kShort = 250;
    constexpr uint32_t kLong = 500;
    constexpr uint32_t kTolerance = 150;
    switch (m.step) {
        case 0:
            if (high && near(length, kShort * 3, kTolerance)) {
                m.te_last = length;
                m.step = 1;
                m.data = 0;
                m.count = 0;
            }
            return false;
        case 1:
            /* Gap of a preamble pair; te_last adds up the pulses so far. */
            if (!high && near(length, kShort * 3, kTolerance)) {
                m.step = near(m.te_last, kShort * 12, kTolerance * 2) ? 3 : 2;
            }
            else {
                m.step = 0;
            }
            return false;
        case 2:
            if (high && near(length, kShort * 3, kTolerance)) {
                m.te_last += length;
                m.step = 1;
            }
            else {
                m.step = 0;
            }
            return false;
        case 3:
            if (high) {
                m.te_last = length;
                m.step = 4;
            }
            else {
                m.step = 0;
            }
            return false;
        default: {
            if (high) {
                m.step = 0;
                return false;
            }
            if (near(m.te_last, kShort, kTolerance) && near(length, kLong, kTolerance)) {
                push_bit(m, false);
            }
            else if (near(m.te_last, kLong, kTolerance) && near(length, kShort, kTolerance)) {
                push_bit(m, true);
            }
            else if (m.count == 39 && near(m.te_last, kShort, kTolerance) && length > kLong) {
                /* The last 0 bit's gap runs into the pause after the frame. */
                push_bit(m, false);
            }
            else if (m.count == 39 && near(m.te_last, kLong, kTolerance) && length > kLong) {
                push_bit(m, true);
            }
            else {
                m.step = 0;
                return false;
            }
            m.step = 3;
            if (m.count == 40) {
                m.step = 0;
                return emit("Bresser-3CH", 40, m.data, kShort, key);
            }
            return false;
        }
    }
}

/* ---- Oregon Scientific ----------------------------------------------------- */

/* Oregon v2.1: Manchester, inverted, each bit sent twice (as itself and inverted). */
bool feed_oregon2(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint64_t kPreamble = 0x7FFF5; /* 15 ones and 0101 */
    const auto restart = [&]() {
        m.step = 0;
        m.data = 0;
        m.count = 0;
        m.have_bit = false;
        m.manchester.set(Position::MiddleOfOne);
    };

    const bool is_long = near(length, 1000, 200);
    const bool is_short = !is_long && near(length, 500, 200);
    if (!is_long && !is_short) {
        restart();
        return false;
    }
    bool emitted = false;
    bool bit = false;
    m.manchester.advance(!high, is_long, emitted, bit);
    if (!emitted) {
        return false;
    }
    if (!m.have_bit) {
        m.prev_bit = bit;
        m.have_bit = true;
        return false;
    }
    m.have_bit = false;
    if (m.prev_bit == bit) {
        restart();
        return false;
    }
    push_bit(m, bit);

    switch (m.step) {
        case 0:
            if (m.count >= 19 && (m.data & 0x7FFFF) == kPreamble) {
                m.step = 1;
                m.data = 0;
                m.count = 0;
            }
            return false;
        case 1:
            if (m.count == 32) {
                m.fixed = reverse_nibbles(m.data) & 0xFFFFFFFF;
                m.data = 0;
                m.count = 0;
                m.var_bits = oregon2_var_bits(static_cast<uint32_t>((m.fixed >> 16) & 0xFFFF));
                if (m.var_bits == 0) {
                    /* An unknown model: only its fixed part can be shown. */
                    const bool found = emit("Oregon2", 32, m.fixed, 488, key);
                    restart();
                    return found;
                }
                m.step = 2;
            }
            return false;
        default:
            if (m.count == m.var_bits + 8) {
                const uint32_t var_total = m.var_bits + 8;
                const uint64_t var = reverse_nibbles(m.data) & low_bits(var_total);
                const bool found = emit("Oregon2", 32 + var_total, (m.fixed << var_total) | var, 488, key);
                restart();
                return found;
            }
            return false;
    }
}

/* Oregon v3: Manchester, inverted, at about twice the v2.1 bit rate. */
bool feed_oregon3(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    /*
     * The preamble is 24 ones and 0101. Manchester sync costs the first bit or
     * two, so only the last 20 ones are required.
     */
    constexpr uint64_t kPreamble = 0xFFFFF5;
    const auto restart = [&]() {
        m.step = 0;
        m.data = 0;
        m.count = 0;
        m.manchester.set(Position::MiddleOfOne);
    };

    const bool is_long = near(length, 1100, 300);
    const bool is_short = !is_long && near(length, 500, 300);
    if (!is_long && !is_short) {
        restart();
        return false;
    }
    bool emitted = false;
    bool bit = false;
    m.manchester.advance(!high, is_long, emitted, bit);
    if (!emitted) {
        return false;
    }
    push_bit(m, bit);

    switch (m.step) {
        case 0:
            if (m.count >= 24 && (m.data & 0xFFFFFF) == kPreamble) {
                m.step = 1;
                m.data = 0;
                m.count = 0;
            }
            return false;
        case 1:
            if (m.count == 32) {
                m.fixed = reverse_nibbles(m.data) & 0xFFFFFFFF;
                m.data = 0;
                m.count = 0;
                if (((m.fixed >> 16) & 0xFFFF) == 0xF824) {
                    m.var_bits = 28;
                    m.step = 2;
                }
                else {
                    restart();
                }
            }
            return false;
        default:
            if (m.count == m.var_bits + 8) {
                const uint64_t var = reverse_nibbles(m.data) & low_bits(36);
                const bool found =
                    emit("Oregon3", 68, (m.fixed << 32) | (var >> 4), 488, key, var & 0xF, 4);
                restart();
                return found;
            }
            return false;
    }
}

/* Oregon v1: Manchester at 342 bit/s after a preamble and a long sync pulse. */
bool feed_oregon_v1(Machine& m, bool high, uint32_t length, DecodedKey& key) {
    constexpr uint32_t kShort = 1465;
    constexpr uint32_t kLong = 2930;
    constexpr uint32_t kTolerance = 350;
    constexpr uint32_t kHeaderOk = 0xFF;
    switch (m.step) {
        case 0:
            if (high && near(length, kShort, kTolerance)) {
                m.step = 1;
                m.te_last = length;
                m.header = 0;
            }
            return false;
        case 1:
            if (high) {
                if (near(length, kShort, kTolerance) || near(length, kShort * 4, kTolerance * 2)) {
                    m.te_last = length;
                }
                else {
                    m.step = 0;
                }
            }
            else if (near(length, kShort, kTolerance) && near(m.te_last, kShort, kTolerance)) {
                ++m.header;
            }
            else if (near(length, kShort * 3, kTolerance * 2) && near(m.te_last, kShort, kTolerance)) {
                if (m.header > 7) {
                    m.header = kHeaderOk;
                }
            }
            else if (m.header == kHeaderOk && near(m.te_last, kShort * 4, kTolerance * 2)) {
                /* The sync pulse; a frame starting with a 1 shortens the gap after it. */
                m.data = 0;
                m.count = 1;
                m.manchester.set(Position::MiddleOfOne);
                m.flag = length < kShort * 4;
                m.step = 2;
            }
            else {
                m.step = 0;
            }
            return false;
        default: {
            bool is_long;
            if (near(length, kShort, kTolerance)) {
                is_long = false;
            }
            else if (near(length, kLong, kTolerance)) {
                is_long = true;
            }
            else if (!high && length >= kLong * 2) {
                bool found = false;
                if (m.count == 32) {
                    uint64_t data = m.data;
                    if (m.flag) {
                        data = ~data | (1ULL << 31);
                    }
                    found = emit("Oregon-v1", 32, data & 0xFFFFFFFF, kShort, key);
                }
                m.data = 0;
                m.count = 0;
                m.manchester.set(Position::MiddleOfOne);
                m.step = 0;
                return found;
            }
            else {
                m.step = 0;
                return false;
            }
            bool emitted = false;
            bool bit = false;
            m.manchester.advance(high, is_long, emitted, bit);
            if (emitted) {
                m.data = (m.data << 1) | (bit ? 0 : 1);
                ++m.count;
            }
            return false;
        }
    }
}

/* Indexes into WeatherDecoder's machines after the table-driven ones. */
enum CustomMachine : std::size_t {
    kTx141 = kPpmCount + kPwmCount,
    kAcurite986,
    kAmbient,
    kEmos,
    kLaCrosse,
    kTx8300,
    kWendox,
    kBresserV1,
    kOregon2,
    kOregon3,
    kOregonV1,
    kMachineCount,
};

} // namespace

bool is_weather_protocol(const std::string& protocol) {
    return find_protocol(protocol.c_str()) != nullptr;
}

bool weather_reading(const std::string& protocol,
                     uint32_t bits,
                     uint64_t key,
                     uint64_t extra,
                     uint32_t extra_bits,
                     WeatherReading& reading) {
    const WeatherProtocol* found = find_protocol(protocol.c_str());
    reading = WeatherReading{};
    return found != nullptr && found->read(Frame{bits, key, extra, extra_bits}, reading);
}

bool weather_reading(const DecodedKey& key, WeatherReading& reading) {
    return weather_reading(key.protocol, key.bits, key.key, key.extra, key.extra_bits, reading);
}

WeatherDecoder::WeatherDecoder() {
    static_assert(kMachineCount <= kMachines, "WeatherDecoder needs more machines");
}

void WeatherDecoder::reset() {
    machines_ = {};
}

std::size_t WeatherDecoder::feed(bool high, uint32_t length_us, std::array<DecodedKey, kMaxKeysPerPulse>& keys) {
    std::size_t found = 0;
    DecodedKey key;
    const auto take = [&](bool decoded) {
        if (decoded && found < keys.size()) {
            keys[found++] = key;
        }
    };

    for (std::size_t index = 0; index < kPpmCount; ++index) {
        take(feed_ppm(kPpmSpecs[index], machines_[index], high, length_us, key));
    }
    for (std::size_t index = 0; index < kPwmCount; ++index) {
        take(feed_pwm(kPwmSpecs[index], machines_[kPpmCount + index], high, length_us, key));
    }
    take(feed_tx141(machines_[kTx141], high, length_us, key));
    take(feed_acurite_986(machines_[kAcurite986], high, length_us, key));
    take(feed_ambient_weather(machines_[kAmbient], high, length_us, key));
    take(feed_emos(machines_[kEmos], high, length_us, key));
    take(feed_lacrosse_tx(machines_[kLaCrosse], high, length_us, key));
    take(feed_tx_8300(machines_[kTx8300], high, length_us, key));
    take(feed_wendox(machines_[kWendox], high, length_us, key));
    take(feed_bresser_v1(machines_[kBresserV1], high, length_us, key));
    take(feed_oregon2(machines_[kOregon2], high, length_us, key));
    take(feed_oregon3(machines_[kOregon3], high, length_us, key));
    take(feed_oregon_v1(machines_[kOregonV1], high, length_us, key));
    return found;
}

} // namespace model
