/*
 * SPDX-License-Identifier: MIT
 */

#include "protocols/tpms.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace model {
namespace {

constexpr double kKpaPerPsi = 6.894757;
/* Longest frame, in bytes. */
constexpr std::size_t kMaxBytes = 12;
/* Longest run of equal bit periods a sync pattern holds, with some margin. */
constexpr uint32_t kMaxRun = 8;
/* A pulse may be off its nearest whole number of bit periods by this fraction of one. */
constexpr uint32_t kTolerancePercent = 40;
/* Segments shorter than this cannot hold a frame. */
constexpr std::size_t kMinBits = 100;
/* A segment this long is noise that happens to fit: keep only its recent half. */
constexpr std::size_t kMaxBits = 4096;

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

uint16_t crc16(const uint8_t* data, std::size_t count, uint16_t polynomial, uint16_t init) {
    uint16_t crc = init;
    for (std::size_t index = 0; index < count; ++index) {
        crc ^= static_cast<uint16_t>(data[index] << 8);
        for (int bit = 0; bit < 8; ++bit) {
            crc = static_cast<uint16_t>((crc & 0x8000) ? (crc << 1) ^ polynomial : crc << 1);
        }
    }
    return crc;
}

uint8_t xor_of(const uint8_t* data, std::size_t first, std::size_t last) {
    uint8_t value = 0;
    for (std::size_t index = first; index <= last; ++index) {
        value ^= data[index];
    }
    return value;
}

uint32_t be32(const uint8_t* data) {
    return (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8) | data[3];
}

/* ---- Frame layouts ------------------------------------------------------ */

bool toyota(const uint8_t* b, TpmsReading& reading) {
    if (crc8(b, 8, 0x07, 0x80) != b[8]) {
        return false;
    }
    const unsigned pressure = ((b[4] & 0x7FU) << 1) | (b[5] >> 7);
    const unsigned temperature = ((b[5] & 0x7FU) << 1) | (b[6] >> 7);
    /* The pressure is sent twice, the second time inverted. */
    if (pressure != (b[7] ^ 0xFFU)) {
        return false;
    }
    reading.id = be32(b);
    reading.id_digits = 8;
    reading.pressure_kpa = (pressure * 0.25 - 7.0) * kKpaPerPsi;
    reading.has_temperature = true;
    reading.temperature_c = static_cast<double>(temperature) - 40.0;
    return true;
}

bool pmv107j(const uint8_t* b, TpmsReading& reading) {
    /* b[0] holds the frame's first two bits; the CRC covers bits 0 to 57. */
    if (crc8(b, 8, 0x13, 0x00) != b[8]) {
        return false;
    }
    if (b[5] != (b[6] ^ 0xFFU)) {
        return false;
    }
    reading.id = (static_cast<uint32_t>(b[0]) << 26) | (static_cast<uint32_t>(b[1]) << 18) |
                 (static_cast<uint32_t>(b[2]) << 10) | (static_cast<uint32_t>(b[3]) << 2) | (b[4] >> 6);
    reading.id_digits = 7;
    reading.pressure_kpa = (static_cast<double>(b[5]) - 40.0) * 2.48;
    reading.has_temperature = true;
    reading.temperature_c = static_cast<double>(b[7]) - 40.0;
    reading.battery_ok = (b[4] & 0x20) ? 0 : 1;
    return true;
}

bool ford(const uint8_t* b, TpmsReading& reading) {
    unsigned sum = 0;
    for (int index = 0; index < 7; ++index) {
        sum += b[index];
    }
    if ((sum & 0xFFU) != b[7]) {
        return false;
    }
    /* Only three combinations of the state bits are known; anything else is not a Ford frame. */
    const unsigned state = b[6] & 0x4CU;
    if ((state != 0x08 && state != 0x04 && state != 0x44) || (b[6] & 0x90U) != 0) {
        return false;
    }
    reading.id = be32(b);
    reading.id_digits = 8;
    reading.pressure_kpa = static_cast<double>(((b[6] & 0x20U) << 3) | b[4]) * 0.25 * kKpaPerPsi;
    reading.has_temperature = (b[5] & 0x80) == 0;
    reading.temperature_c = static_cast<double>(b[5] & 0x7F) - 56.0;
    return true;
}

bool citroen(const uint8_t* b, TpmsReading& reading) {
    /* b[0] is a state byte outside the checksum. */
    if (b[6] == 0 || b[7] == 0 || xor_of(b, 1, 9) != 0) {
        return false;
    }
    reading.id = be32(b + 1);
    reading.id_digits = 8;
    reading.pressure_kpa = b[6] * 1.364;
    reading.has_temperature = true;
    reading.temperature_c = static_cast<double>(b[7]) - 50.0;
    return true;
}

bool renault(const uint8_t* b, TpmsReading& reading) {
    if (crc8(b, 8, 0x07, 0x00) != b[8]) {
        return false;
    }
    reading.id = (static_cast<uint32_t>(b[5]) << 16) | (static_cast<uint32_t>(b[4]) << 8) | b[3];
    reading.id_digits = 6;
    reading.pressure_kpa = static_cast<double>(((b[0] & 0x03U) << 8) | b[1]) * 0.75;
    reading.has_temperature = true;
    reading.temperature_c = static_cast<double>(b[2]) - 30.0;
    return true;
}

bool hyundai_vdo(const uint8_t* b, TpmsReading& reading) {
    if (crc8(b, 9, 0x07, 0xAA) != b[9]) {
        return false;
    }
    reading.id = be32(b + 1);
    reading.id_digits = 8;
    reading.pressure_kpa = b[6] * 1.375;
    reading.has_temperature = true;
    reading.temperature_c = static_cast<double>(b[7]) - 50.0;
    return true;
}

bool abarth_124(const uint8_t* b, TpmsReading& reading) {
    if (xor_of(b, 0, 8) != 0) {
        return false;
    }
    const double temperature = static_cast<double>(b[6]) - 50.0;
    if (temperature < -50.0 || temperature > 125.0) {
        return false;
    }
    reading.id = be32(b);
    reading.id_digits = 8;
    reading.pressure_kpa = b[5] * 1.38;
    reading.has_temperature = true;
    reading.temperature_c = temperature;
    return true;
}

bool egq_q85(const uint8_t* b, TpmsReading& reading) {
    const uint16_t sent = static_cast<uint16_t>((b[11] << 8) | b[10]);
    if (xor_of(b, 0, 8) != 0 || crc16(b, 10, 0x1021, 0xFFFF) != sent) {
        return false;
    }
    const double temperature = static_cast<double>(b[6]) - 55.0;
    if (temperature < -20.0 || temperature > 80.0) {
        return false;
    }
    reading.id = be32(b);
    reading.id_digits = 8;
    reading.pressure_kpa = b[5] * 3.0;
    reading.has_temperature = true;
    reading.temperature_c = temperature;
    return true;
}

/* ---- Protocol table ----------------------------------------------------- */

struct TpmsProtocol {
    const char* name;
    /* Length of one raw bit period: half a data bit. */
    uint32_t te_us;
    bool differential;
    /* Sync pattern in raw bit periods. */
    const char* sync;
    /* Data starts this many bit periods after the start of the sync pattern. */
    uint32_t data_offset;
    /* Data bits after the sync, and the bytes they are packed into (right-aligned). */
    uint32_t data_bits;
    uint32_t bytes;
    bool (*interpret)(const uint8_t* bytes, TpmsReading& reading);
};

/* Strongest checks first, so a frame is claimed by the protocol it most likely is. */
constexpr TpmsProtocol kProtocols[] = {
    {"TPMS EGQ Q85", 52, false, "101010101010101010101001", 24, 96, 12, egq_q85},
    {"TPMS Hyundai VDO", 52, false, "10101010101010101010101010101001", 32, 80, 10, hyundai_vdo},
    {"TPMS Toyota", 52, true, "101010011110", 11, 72, 9, toyota},
    {"TPMS PMV-107J", 100, true, "111110", 6, 66, 9, pmv107j},
    {"TPMS Renault", 52, false, "1010101010101001", 16, 72, 9, renault},
    {"TPMS Abarth 124", 52, false, "101010101010101010101001", 24, 72, 9, abarth_124},
    {"TPMS Citroen", 52, false, "1010101010101001", 16, 80, 10, citroen},
    {"TPMS Ford", 52, false, "1010101010101001", 16, 64, 8, ford},
};

const TpmsProtocol* find_protocol(const std::string& name) {
    for (const auto& protocol : kProtocols) {
        if (name == protocol.name) {
            return &protocol;
        }
    }
    return nullptr;
}

/* Raw bit periods, seen through an optional inversion. */
struct Bits {
    const std::vector<uint8_t>& raw;
    uint8_t invert;

    std::size_t size() const {
        return raw.size();
    }
    uint8_t operator[](std::size_t index) const {
        return raw[index] ^ invert;
    }
};

bool matches(const Bits& bits, std::size_t position, const char* pattern) {
    for (std::size_t index = 0; pattern[index] != '\0'; ++index) {
        if (position + index >= bits.size() || bits[position + index] != (pattern[index] == '1' ? 1 : 0)) {
            return false;
        }
    }
    return true;
}

/* Manchester: a low-to-high period pair is a 1, high-to-low a 0. */
bool manchester(const Bits& bits, std::size_t start, uint32_t count, std::array<uint8_t, kMaxBytes * 8>& out) {
    if (start + 2U * count > bits.size()) {
        return false;
    }
    for (uint32_t index = 0; index < count; ++index) {
        const uint8_t first = bits[start + 2U * index];
        const uint8_t second = bits[start + 2U * index + 1U];
        if (first == second) {
            return false;
        }
        out[index] = second;
    }
    return true;
}

/*
 * Differential Manchester: the level changes at every bit boundary, and a
 * change in the middle of a bit makes it a 0. `previous` is the period just
 * before the first bit.
 */
bool differential(const Bits& bits,
                  std::size_t previous,
                  uint32_t count,
                  std::array<uint8_t, kMaxBytes * 8>& out) {
    if (previous + 2U * count >= bits.size()) {
        return false;
    }
    uint8_t last = bits[previous];
    for (uint32_t index = 0; index < count; ++index) {
        const uint8_t first = bits[previous + 1U + 2U * index];
        const uint8_t second = bits[previous + 2U + 2U * index];
        if (first == last) {
            return false;
        }
        out[index] = first == second ? 1 : 0;
        last = second;
    }
    return true;
}

void pack(const std::array<uint8_t, kMaxBytes * 8>& data, const TpmsProtocol& protocol, uint8_t* bytes) {
    std::memset(bytes, 0, protocol.bytes);
    const uint32_t pad = protocol.bytes * 8 - protocol.data_bits;
    for (uint32_t index = 0; index < protocol.data_bits; ++index) {
        if (data[index]) {
            const uint32_t position = pad + index;
            bytes[position / 8] |= static_cast<uint8_t>(0x80U >> (position % 8));
        }
    }
}

void to_key(const TpmsProtocol& protocol, const uint8_t* bytes, uint32_t te_us, DecodedKey& key) {
    key = DecodedKey{};
    key.protocol = protocol.name;
    key.bits = protocol.bytes * 8;
    key.te_us = te_us;
    for (uint32_t index = 0; index < protocol.bytes; ++index) {
        if (index < 8) {
            key.key = (key.key << 8) | bytes[index];
        }
        else {
            key.extra = (key.extra << 8) | bytes[index];
            key.extra_bits += 8;
        }
    }
}

} // namespace

bool is_tpms_protocol(const std::string& protocol) {
    return find_protocol(protocol) != nullptr;
}

bool tpms_reading(const std::string& protocol_name,
                  uint32_t bits,
                  uint64_t key,
                  uint64_t extra,
                  uint32_t extra_bits,
                  TpmsReading& reading) {
    const TpmsProtocol* protocol = find_protocol(protocol_name);
    if (protocol == nullptr || bits != protocol->bytes * 8 || extra_bits + 64 < bits ||
        extra_bits != (bits > 64 ? bits - 64 : 0)) {
        return false;
    }
    std::array<uint8_t, kMaxBytes> bytes{};
    const uint32_t key_bytes = std::min<uint32_t>(protocol->bytes, 8);
    for (uint32_t index = 0; index < key_bytes; ++index) {
        bytes[index] = static_cast<uint8_t>(key >> (8 * (key_bytes - 1 - index)));
    }
    const uint32_t extra_bytes = extra_bits / 8;
    for (uint32_t index = 0; index < extra_bytes; ++index) {
        bytes[8 + index] = static_cast<uint8_t>(extra >> (8 * (extra_bytes - 1 - index)));
    }
    reading = TpmsReading{};
    return protocol->interpret(bytes.data(), reading);
}

bool tpms_reading(const DecodedKey& key, TpmsReading& reading) {
    return tpms_reading(key.protocol, key.bits, key.key, key.extra, key.extra_bits, reading);
}

TpmsDecoder::TpmsDecoder() {
    for (const auto& protocol : kProtocols) {
        const bool known = std::any_of(slicers_.begin(), slicers_.end(), [&](const Slicer& slicer) {
            return slicer.te_us == protocol.te_us;
        });
        if (!known) {
            Slicer slicer;
            slicer.te_us = protocol.te_us;
            slicer.bits.reserve(1024);
            slicers_.push_back(std::move(slicer));
        }
    }
}

void TpmsDecoder::reset() {
    for (auto& slicer : slicers_) {
        slicer.bits.clear();
    }
}

bool TpmsDecoder::feed(bool high, uint32_t length_us, DecodedKey& key) {
    bool found = false;
    for (auto& slicer : slicers_) {
        const uint32_t te = slicer.te_us;
        const uint32_t periods = (length_us + te / 2) / te;
        const uint32_t nearest = periods * te;
        const uint32_t distance = length_us > nearest ? length_us - nearest : nearest - length_us;
        const bool fits = periods >= 1 && periods <= kMaxRun && distance * 100 <= te * kTolerancePercent;

        if (fits) {
            slicer.bits.insert(slicer.bits.end(), periods, high ? 1 : 0);
            if (slicer.bits.size() > kMaxBits) {
                slicer.bits.erase(slicer.bits.begin(), slicer.bits.begin() + kMaxBits / 2);
            }
            continue;
        }
        /*
         * The run of pulses at this rate has ended: look for a frame in it. A
         * long pulse may have swallowed the frame's last period or two, so
         * those are kept.
         */
        if (periods > kMaxRun) {
            slicer.bits.insert(slicer.bits.end(), 2, high ? 1 : 0);
        }
        if (!found && slicer.bits.size() >= kMinBits && scan(slicer, key)) {
            found = true;
        }
        slicer.bits.clear();
    }
    return found;
}

bool TpmsDecoder::scan(const Slicer& slicer, DecodedKey& key) const {
    std::array<uint8_t, kMaxBytes * 8> data{};
    std::array<uint8_t, kMaxBytes> bytes{};
    for (const uint8_t invert : {uint8_t{0}, uint8_t{1}}) {
        const Bits bits{slicer.bits, invert};
        for (std::size_t position = 0; position < bits.size(); ++position) {
            for (const auto& protocol : kProtocols) {
                if (protocol.te_us != slicer.te_us || !matches(bits, position, protocol.sync)) {
                    continue;
                }
                const std::size_t start = position + protocol.data_offset;
                /* The differential start-up may sit one period either way of the sync's end. */
                const std::size_t tries = protocol.differential ? 2 : 1;
                for (std::size_t attempt = 0; attempt < tries; ++attempt) {
                    const bool decoded = protocol.differential
                                             ? differential(bits, start - 1 + attempt, protocol.data_bits, data)
                                             : manchester(bits, start, protocol.data_bits, data);
                    if (!decoded) {
                        continue;
                    }
                    pack(data, protocol, bytes.data());
                    TpmsReading reading;
                    if (protocol.interpret(bytes.data(), reading)) {
                        to_key(protocol, bytes.data(), slicer.te_us, key);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

} // namespace model
