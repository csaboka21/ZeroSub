/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

namespace model::qr {

/* What a scanned code holds, judged from its text. */
enum class Kind {
    Text,
    Url,
    Wifi,
    Email,
    Phone,
    Sms,
    Geo,
    Contact,
    Event,
    Otp,
};

struct Content {
    Kind kind{Kind::Text};
    /* Labelled parts worth showing on their own, e.g. {"SSID", "home"}. May be empty. */
    std::vector<std::pair<std::string, std::string>> fields;
};

/* "URL", "Wi-Fi", "Contact" ... */
const char* kind_name(Kind kind);

/* Sorts the decoded text of a code and pulls out its fields. */
Content classify(const std::string& text);

/*
 * The text made fit for one label: control characters other than line breaks
 * become spaces, CR LF becomes LF, and anything past `max_bytes` is cut at a
 * UTF-8 character boundary with "..." added.
 */
std::string printable(const std::string& text, std::size_t max_bytes);

} // namespace model::qr
