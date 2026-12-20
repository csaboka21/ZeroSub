/*
 * SPDX-License-Identifier: MIT
 */

#include "protocols/key_factory.h"

#include <cstring>
#include <random>

namespace model {
namespace {

constexpr KeyTemplate kTemplates[] = {
    {"Princeton", 24, 390},
    {"CAME", 12, 0},
    {"CAME", 24, 0},
    {"Nice FLO", 12, 0},
    {"Nice FLO", 24, 0},
    {"Linear", 10, 0},
    {"LinearDelta3", 8, 0},
    {"GateTX", 24, 0},
    {"Holtek", 40, 0},
    {"Ansonic", 12, 0},
    {"SMC5326", 25, 300},
    {"Clemsa", 18, 0},
    {"BETT", 18, 0},
    {"Doitrand", 37, 0},
    {"Dooya", 40, 0},
    {"Phoenix_V2", 52, 0},
    {"Hormann HSM", 44, 0},
    {"Intertechno_V3", 32, 0},
    {"Marantec", 49, 0},
    {"MegaCode", 24, 0},
    {"Cham_Code", 9, 0},
    {"Holtek_HT12X", 12, 320},
    {"Legrand", 18, 375},
    {"Elplast", 18, 0},
    {"Allstar Firefly", 18, 0},
    {"KeyFinder", 24, 0},
    {"Marantec24", 24, 0},
    {"Feron", 32, 0},
    {"X10", 32, 0},
    {"Nord ICE", 33, 0},
    {"Mastercode", 36, 0},
    {"Dickert_MAHS", 36, 0},
    {"Treadmill37", 37, 0},
    {"Hollarm", 42, 0},
};

constexpr std::size_t kTemplateCount = sizeof(kTemplates) / sizeof(kTemplates[0]);

bool is_protocol(const KeyTemplate& key_template, const char* name) {
    return std::strcmp(key_template.protocol, name) == 0;
}

} // namespace

std::size_t key_template_count() {
    return kTemplateCount;
}

const KeyTemplate& key_template(std::size_t index) {
    return kTemplates[index % kTemplateCount];
}

uint64_t normalize_key(const KeyTemplate& key_template, uint64_t key) {
    const uint64_t mask = key_template.bits >= 64 ? ~0ULL : ((1ULL << key_template.bits) - 1);
    key &= mask;

    if (is_protocol(key_template, "Holtek")) {
        /* The top four bits are a fixed header. */
        key = (key & 0x0FFFFFFFFFULL) | 0x5000000000ULL;
    }
    else if (is_protocol(key_template, "Hormann HSM")) {
        /* The top byte and the lowest two bits are always set. */
        key |= 0xFF000000003ULL;
    }
    else if (is_protocol(key_template, "Marantec") || is_protocol(key_template, "MegaCode")) {
        /* The frame always starts with a 1. */
        key |= 1ULL << (key_template.bits - 1);
    }
    else if (is_protocol(key_template, "X10")) {
        /* The second and fourth bytes are the first and third inverted. */
        const uint64_t first = (key >> 24) & 0xFF;
        const uint64_t third = (key >> 8) & 0xFF;
        key = (first << 24) | ((~first & 0xFF) << 16) | (third << 8) | (~third & 0xFF);
    }
    else if (is_protocol(key_template, "Hollarm")) {
        /* The stored key is 40 bits; its low byte is the sum of the four bytes above it. */
        key &= 0xFFFFFFFF00ULL;
        uint8_t sum = 0;
        for (int shift = 8; shift <= 32; shift += 8) {
            sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(key >> shift));
        }
        key |= sum;
    }
    else if (is_protocol(key_template, "Dickert_MAHS")) {
        /* Eighteen DIP switches of two bits each: 00, 01 or 11, never 10. */
        for (uint32_t pair = 0; pair < 18; ++pair) {
            if (((key >> (pair * 2)) & 0x3) == 0x2) {
                key |= 1ULL << (pair * 2);
            }
        }
    }
    return key;
}

uint64_t random_key(const KeyTemplate& key_template) {
    std::random_device device;
    const uint64_t value = (static_cast<uint64_t>(device()) << 32) ^ device();
    return normalize_key(key_template, value);
}

} // namespace model
