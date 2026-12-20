/*
 * SPDX-License-Identifier: MIT
 */

#include "qr_content.h"

#include <cctype>
#include <cstdlib>

namespace model::qr {
namespace {

using Fields = std::vector<std::pair<std::string, std::string>>;

char lower(char character) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
}

bool starts_with_ci(const std::string& text, const char* prefix) {
    std::size_t index = 0;
    for (; prefix[index] != '\0'; ++index) {
        if (index >= text.size() || lower(text[index]) != lower(prefix[index])) {
            return false;
        }
    }
    return true;
}

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    character = lower(character);
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    return -1;
}

/* %XX escapes; '+' stays as it is. */
std::string percent_decode(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == '%' && index + 2 < text.size()) {
            const int high = hex_value(text[index + 1]);
            const int low = hex_value(text[index + 2]);
            if (high >= 0 && low >= 0) {
                out.push_back(static_cast<char>(high * 16 + low));
                index += 2;
                continue;
            }
        }
        out.push_back(text[index]);
    }
    return out;
}

/* "key=value&key=value" after a '?'. Keys are lowercased. */
Fields query_parameters(const std::string& query) {
    Fields out;
    std::size_t start = 0;
    while (start <= query.size()) {
        auto end = query.find('&', start);
        if (end == std::string::npos) {
            end = query.size();
        }
        const auto pair = query.substr(start, end - start);
        const auto equals = pair.find('=');
        if (!pair.empty()) {
            std::string key = pair.substr(0, equals);
            for (auto& character : key) {
                character = lower(character);
            }
            const std::string value = equals == std::string::npos ? std::string() : pair.substr(equals + 1);
            out.emplace_back(key, percent_decode(value));
        }
        start = end + 1;
    }
    return out;
}

std::string find_value(const Fields& fields, const char* key) {
    for (const auto& field : fields) {
        if (field.first == key) {
            return field.second;
        }
    }
    return {};
}

void add_field(Fields& fields, const char* label, const std::string& value) {
    const auto trimmed = trim(value);
    if (!trimmed.empty()) {
        fields.emplace_back(label, trimmed);
    }
}

/*
 * The "KEY:value;KEY:value;;" body of WIFI:, MECARD: and MATMSG: codes, with
 * backslash escapes. Keys are uppercased; a repeated key keeps its first value.
 */
Fields semicolon_fields(const std::string& body) {
    Fields out;
    std::string part;
    auto flush = [&out, &part]() {
        const auto colon = part.find(':');
        if (colon != std::string::npos && colon > 0) {
            std::string key = part.substr(0, colon);
            for (auto& character : key) {
                character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
            }
            out.emplace_back(key, part.substr(colon + 1));
        }
        part.clear();
    };
    for (std::size_t index = 0; index < body.size(); ++index) {
        const char character = body[index];
        if (character == '\\' && index + 1 < body.size()) {
            part.push_back(body[++index]);
        }
        else if (character == ';') {
            flush();
        }
        else {
            part.push_back(character);
        }
    }
    flush();
    return out;
}

/*
 * Lines of a vCard or iCalendar text: "NAME;PARAM=x:value" becomes
 * {"NAME", "value"}. Folded lines (starting with a space) are joined.
 */
Fields property_lines(const std::string& text) {
    Fields out;
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty() && (line.front() == ' ' || line.front() == '\t') && !out.empty()) {
            out.back().second += line.substr(1);
        }
        else {
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
                std::string name = line.substr(0, colon);
                name = name.substr(0, name.find(';'));
                for (auto& character : name) {
                    character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
                }
                out.emplace_back(name, line.substr(colon + 1));
            }
        }
        start = end + 1;
    }
    return out;
}

/* vCard "N:Family;Given;Middle;Prefix;Suffix" as "Given Family". */
std::string vcard_name(const std::string& value) {
    const auto first = value.find(';');
    if (first == std::string::npos) {
        return value;
    }
    const std::string family = value.substr(0, first);
    const auto second = value.find(';', first + 1);
    const std::string given = value.substr(first + 1, second == std::string::npos ? std::string::npos : second - first - 1);
    return trim(given + " " + family);
}

/* iCalendar "20261218T153000Z" as "2026-12-18 15:30 UTC"; anything else unchanged. */
std::string ical_time(const std::string& value) {
    if (value.size() < 8) {
        return value;
    }
    std::string out = value.substr(0, 4) + "-" + value.substr(4, 2) + "-" + value.substr(6, 2);
    if (value.size() >= 13 && value[8] == 'T') {
        out += " " + value.substr(9, 2) + ":" + value.substr(11, 2);
        if (value.back() == 'Z') {
            out += " UTC";
        }
    }
    return out;
}

Content classify_wifi(const std::string& text) {
    Content content;
    content.kind = Kind::Wifi;
    const auto fields = semicolon_fields(text.substr(5));
    add_field(content.fields, "SSID", find_value(fields, "S"));
    std::string security = find_value(fields, "T");
    if (security.empty() || starts_with_ci(security, "nopass")) {
        security = "Open";
    }
    add_field(content.fields, "Security", security);
    add_field(content.fields, "Password", find_value(fields, "P"));
    if (starts_with_ci(find_value(fields, "H"), "true")) {
        content.fields.emplace_back("Hidden", "yes");
    }
    return content;
}

Content classify_mailto(const std::string& text) {
    Content content;
    content.kind = Kind::Email;
    const std::string rest = text.substr(7);
    const auto question = rest.find('?');
    add_field(content.fields, "To", percent_decode(rest.substr(0, question)));
    if (question != std::string::npos) {
        const auto query = query_parameters(rest.substr(question + 1));
        add_field(content.fields, "Subject", find_value(query, "subject"));
        add_field(content.fields, "Body", find_value(query, "body"));
    }
    return content;
}

Content classify_matmsg(const std::string& text) {
    Content content;
    content.kind = Kind::Email;
    const auto fields = semicolon_fields(text.substr(7));
    add_field(content.fields, "To", find_value(fields, "TO"));
    add_field(content.fields, "Subject", find_value(fields, "SUB"));
    add_field(content.fields, "Body", find_value(fields, "BODY"));
    return content;
}

Content classify_sms(const std::string& text) {
    Content content;
    content.kind = Kind::Sms;
    /* "SMSTO:number:message" or "sms:number?body=message". */
    const std::string rest = text.substr(text.find(':') + 1);
    const auto split = rest.find_first_of(":?");
    add_field(content.fields, "To", rest.substr(0, split));
    if (split != std::string::npos) {
        if (rest[split] == ':') {
            add_field(content.fields, "Message", rest.substr(split + 1));
        }
        else {
            add_field(content.fields, "Message", find_value(query_parameters(rest.substr(split + 1)), "body"));
        }
    }
    return content;
}

Content classify_geo(const std::string& text) {
    Content content;
    const std::string rest = text.substr(4);
    const auto question = rest.find('?');
    const std::string position = rest.substr(0, question);
    const auto comma = position.find(',');
    if (comma == std::string::npos) {
        return content;
    }
    char* end = nullptr;
    const std::string latitude = position.substr(0, comma);
    std::strtod(latitude.c_str(), &end);
    if (end == latitude.c_str()) {
        return content;
    }
    content.kind = Kind::Geo;
    const auto second = position.find(',', comma + 1);
    add_field(content.fields, "Latitude", latitude);
    add_field(content.fields, "Longitude", position.substr(comma + 1, second == std::string::npos ? std::string::npos : second - comma - 1));
    if (question != std::string::npos) {
        add_field(content.fields, "Place", find_value(query_parameters(rest.substr(question + 1)), "q"));
    }
    return content;
}

Content classify_mecard(const std::string& text) {
    Content content;
    content.kind = Kind::Contact;
    const auto fields = semicolon_fields(text.substr(7));
    std::string name = find_value(fields, "N");
    const auto comma = name.find(',');
    if (comma != std::string::npos) {
        /* "Family,Given". */
        name = trim(name.substr(comma + 1) + " " + name.substr(0, comma));
    }
    add_field(content.fields, "Name", name);
    add_field(content.fields, "Phone", find_value(fields, "TEL"));
    add_field(content.fields, "Email", find_value(fields, "EMAIL"));
    add_field(content.fields, "Company", find_value(fields, "ORG"));
    add_field(content.fields, "Web", find_value(fields, "URL"));
    return content;
}

Content classify_vcard(const std::string& text) {
    Content content;
    content.kind = Kind::Contact;
    const auto fields = property_lines(text);
    std::string name = find_value(fields, "FN");
    if (name.empty()) {
        name = vcard_name(find_value(fields, "N"));
    }
    add_field(content.fields, "Name", name);
    add_field(content.fields, "Phone", find_value(fields, "TEL"));
    add_field(content.fields, "Email", find_value(fields, "EMAIL"));
    add_field(content.fields, "Company", find_value(fields, "ORG"));
    add_field(content.fields, "Web", find_value(fields, "URL"));
    return content;
}

Content classify_event(const std::string& text) {
    Content content;
    content.kind = Kind::Event;
    const auto fields = property_lines(text);
    add_field(content.fields, "Title", find_value(fields, "SUMMARY"));
    add_field(content.fields, "Start", ical_time(find_value(fields, "DTSTART")));
    add_field(content.fields, "End", ical_time(find_value(fields, "DTEND")));
    add_field(content.fields, "Place", find_value(fields, "LOCATION"));
    return content;
}

Content classify_otp(const std::string& text) {
    Content content;
    content.kind = Kind::Otp;
    /* otpauth://TYPE/LABEL?secret=...&issuer=... The secret is not shown. */
    const std::string rest = text.substr(10);
    const auto slash = rest.find('/');
    std::string type = rest.substr(0, slash);
    for (auto& character : type) {
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    add_field(content.fields, "Type", type);
    if (slash != std::string::npos) {
        const std::string tail = rest.substr(slash + 1);
        const auto question = tail.find('?');
        add_field(content.fields, "Account", percent_decode(tail.substr(0, question)));
        if (question != std::string::npos) {
            add_field(content.fields, "Issuer", find_value(query_parameters(tail.substr(question + 1)), "issuer"));
        }
    }
    return content;
}

Content classify_url(const std::string& text) {
    Content content;
    content.kind = Kind::Url;
    std::string host = text;
    const auto scheme = host.find("://");
    if (scheme != std::string::npos) {
        host = host.substr(scheme + 3);
    }
    host = host.substr(0, host.find_first_of("/?#"));
    const auto at = host.rfind('@');
    if (at != std::string::npos) {
        host = host.substr(at + 1);
    }
    add_field(content.fields, "Host", host);
    return content;
}

} // namespace

const char* kind_name(Kind kind) {
    switch (kind) {
        case Kind::Url:
            return "URL";
        case Kind::Wifi:
            return "Wi-Fi";
        case Kind::Email:
            return "Email";
        case Kind::Phone:
            return "Phone";
        case Kind::Sms:
            return "SMS";
        case Kind::Geo:
            return "Location";
        case Kind::Contact:
            return "Contact";
        case Kind::Event:
            return "Event";
        case Kind::Otp:
            return "2FA key";
        case Kind::Text:
            break;
    }
    return "Text";
}

Content classify(const std::string& raw) {
    const std::string text = trim(raw);
    if (starts_with_ci(text, "WIFI:")) {
        return classify_wifi(text);
    }
    if (starts_with_ci(text, "mailto:")) {
        return classify_mailto(text);
    }
    if (starts_with_ci(text, "MATMSG:")) {
        return classify_matmsg(text);
    }
    if (starts_with_ci(text, "tel:")) {
        Content content;
        content.kind = Kind::Phone;
        add_field(content.fields, "Number", text.substr(4));
        return content;
    }
    if (starts_with_ci(text, "smsto:") || starts_with_ci(text, "sms:") || starts_with_ci(text, "mmsto:")) {
        return classify_sms(text);
    }
    if (starts_with_ci(text, "geo:")) {
        Content content = classify_geo(text);
        if (content.kind == Kind::Geo) {
            return content;
        }
    }
    if (starts_with_ci(text, "MECARD:")) {
        return classify_mecard(text);
    }
    if (starts_with_ci(text, "BEGIN:VCARD")) {
        return classify_vcard(text);
    }
    if (starts_with_ci(text, "BEGIN:VEVENT") || starts_with_ci(text, "BEGIN:VCALENDAR")) {
        return classify_event(text);
    }
    if (starts_with_ci(text, "otpauth://")) {
        return classify_otp(text);
    }
    if (starts_with_ci(text, "http://") || starts_with_ci(text, "https://") || starts_with_ci(text, "www.")) {
        if (text.find_first_of(" \t\r\n") == std::string::npos) {
            return classify_url(text);
        }
    }
    return {};
}

std::string printable(const std::string& text, std::size_t max_bytes) {
    std::string out;
    out.reserve(text.size() < max_bytes ? text.size() : max_bytes + 3);
    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto character = static_cast<unsigned char>(text[index]);
        if (out.size() >= max_bytes) {
            /* Back off to the start of a UTF-8 character. */
            while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
                out.pop_back();
            }
            if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) {
                out.pop_back();
            }
            out += "...";
            return out;
        }
        if (character == '\r') {
            if (index + 1 < text.size() && text[index + 1] == '\n') {
                continue;
            }
            out.push_back('\n');
        }
        else if (character == '\n') {
            out.push_back('\n');
        }
        else if (character < 0x20 || character == 0x7F) {
            out.push_back(' ');
        }
        else {
            out.push_back(static_cast<char>(character));
        }
    }
    return out;
}

} // namespace model::qr
