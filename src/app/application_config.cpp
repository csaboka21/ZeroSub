/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "application_config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace app {
namespace {

std::string trim(std::string value) {
    const auto is_not_space = [](unsigned char character) {
        return !std::isspace(character);
    };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), is_not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), is_not_space).base(), value.end());
    return value;
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parse_bool(const std::string& value, bool& result) {
    const auto normalized = lowercase(trim(value));
    if (normalized == "yes" || normalized == "true" || normalized == "1") {
        result = true;
        return true;
    }
    if (normalized == "no" || normalized == "false" || normalized == "0") {
        result = false;
        return true;
    }
    return false;
}

/* A decimal SPI clock within [minimum, maximum]; false for anything else. */
bool parse_speed(const std::string& text, unsigned long minimum, unsigned long maximum, std::uint32_t& speed) {
    const auto value = trim(text);
    const bool digits_only =
        !value.empty() && value.size() <= 8 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isdigit(character) != 0;
        });
    const unsigned long parsed = digits_only ? std::stoul(value) : 0;
    if (parsed < minimum || parsed > maximum) {
        return false;
    }
    speed = static_cast<std::uint32_t>(parsed);
    return true;
}

/* A GPIO number from 0 to 53; empty or "none" gives -1, which turns the line off. */
bool parse_gpio(const std::string& text, int& gpio) {
    const auto value = lowercase(trim(text));
    if (value.empty() || value == "none" || value == "-1") {
        gpio = -1;
        return true;
    }
    const bool digits_only = value.size() <= 2 && std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isdigit(character) != 0;
    });
    if (!digits_only || std::stoi(value) > 53) {
        return false;
    }
    gpio = std::stoi(value);
    return true;
}

bool is_section(const std::string& line, const std::string& expected) {
    const auto normalized = trim(line);
    return normalized.size() >= 2 && normalized.front() == '[' && normalized.back() == ']' &&
           lowercase(trim(normalized.substr(1, normalized.size() - 2))) == expected;
}

bool is_key(const std::string& line, const std::string& expected) {
    const auto separator = line.find('=');
    return separator != std::string::npos &&
           lowercase(trim(line.substr(0, separator))) == expected;
}

} // namespace

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error) {
    error.clear();
    std::ifstream input(path);
    if (!input) {
        error = "could not open file";
        return false;
    }

    std::string section;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            section = lowercase(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos) {
            continue;
        }

        const auto key = lowercase(trim(line.substr(0, separator)));
        if (section == "application" && key == "dark_mode") {
            if (!parse_bool(line.substr(separator + 1), config.dark_mode)) {
                error = "invalid dark_mode value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "cc1101" && key == "spi_device") {
            config.cc1101_spi_device = trim(line.substr(separator + 1));
        }
        else if (section == "storage" && key == "directory") {
            config.capture_directory = trim(line.substr(separator + 1));
        }
        else if (section == "infrared" && key == "receive_device") {
            config.infrared_receive_device = trim(line.substr(separator + 1));
        }
        else if (section == "infrared" && key == "send_device") {
            config.infrared_send_device = trim(line.substr(separator + 1));
        }
        else if (section == "infrared" && key == "directory") {
            config.infrared_directory = trim(line.substr(separator + 1));
        }
        else if (section == "nfc" && key == "spi_device") {
            config.nfc_spi_device = trim(line.substr(separator + 1));
        }
        else if (section == "nfc" && key == "directory") {
            config.nfc_directory = trim(line.substr(separator + 1));
        }
        else if (section == "nfc" && key == "spi_speed_hz") {
            /* The ST25R3916 allows up to 10 MHz. */
            if (!parse_speed(line.substr(separator + 1), 100000, 10000000, config.nfc_spi_speed_hz)) {
                error = "invalid spi_speed_hz value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "rfid" && key == "gpio_chip") {
            config.rfid_gpio_chip = trim(line.substr(separator + 1));
        }
        else if (section == "rfid" && key == "directory") {
            config.rfid_directory = trim(line.substr(separator + 1));
        }
        else if (section == "imu" && key == "enabled") {
            if (!parse_bool(line.substr(separator + 1), config.imu_enabled)) {
                error = "invalid enabled value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "web" && key == "port") {
            const auto value = trim(line.substr(separator + 1));
            const bool digits_only = !value.empty() && value.size() <= 5 &&
                                     std::all_of(value.begin(), value.end(), [](unsigned char character) {
                                         return std::isdigit(character) != 0;
                                     });
            if (!digits_only || std::stoi(value) < 1 || std::stoi(value) > 65535) {
                error = "invalid port value at line " + std::to_string(line_number);
                return false;
            }
            config.web_port = static_cast<std::uint16_t>(std::stoi(value));
        }
        else if (section == "camera" && key == "enabled") {
            if (!parse_bool(line.substr(separator + 1), config.camera_enabled)) {
                error = "invalid enabled value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "camera" && key == "rotation") {
            const auto value = trim(line.substr(separator + 1));
            if (value != "0" && value != "180") {
                error = "invalid rotation value at line " + std::to_string(line_number) + " (0 or 180)";
                return false;
            }
            config.camera_rotation = value == "180" ? 180U : 0U;
        }
        else if (section == "imu" && key == "i2c_device") {
            config.imu_i2c_device = trim(line.substr(separator + 1));
        }
        else if (section == "units" && key == "gpio_chip") {
            config.units_gpio_chip = trim(line.substr(separator + 1));
        }
        else if (section == "units" && key == "i2c_device") {
            config.units_i2c_device = trim(line.substr(separator + 1));
        }
        else if (section == "units" && key == "uart_device") {
            config.units_uart_device = trim(line.substr(separator + 1));
        }
        else if (section == "units" && key == "switch_gpio") {
            if (!parse_gpio(line.substr(separator + 1), config.units_switch_gpio)) {
                error = "invalid switch_gpio value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "rfid" && key == "carrier_uart") {
            config.rfid_carrier_uart = trim(line.substr(separator + 1));
        }
        else if (section == "rfid" && (key == "modulation_gpio" || key == "field_gpio" || key == "relay_gpio" ||
                                       key == "reader_gpio")) {
            int& gpio = key == "modulation_gpio" ? config.rfid_modulation_gpio
                        : key == "field_gpio"    ? config.rfid_field_gpio
                        : key == "relay_gpio"    ? config.rfid_relay_gpio
                                                 : config.rfid_reader_gpio;
            if (!parse_gpio(line.substr(separator + 1), gpio)) {
                error = "invalid " + key + " value at line " + std::to_string(line_number);
                return false;
            }
        }
        else if (section == "cc1101" && key == "spi_speed_hz") {
            /* The CC1101 allows up to 10 MHz; single-byte access is safe to 6.5 MHz. */
            if (!parse_speed(line.substr(separator + 1), 10000, 6500000, config.cc1101_spi_speed_hz)) {
                error = "invalid spi_speed_hz value at line " + std::to_string(line_number);
                return false;
            }
        }
    }

    return true;
}

bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error) {
    error.clear();

    const std::filesystem::path config_path(path);
    const auto parent = config_path.parent_path();
    if (!parent.empty()) {
        std::error_code filesystem_error;
        std::filesystem::create_directories(parent, filesystem_error);
        if (filesystem_error) {
            error = "could not create parent directory: " + filesystem_error.message();
            return false;
        }
    }

    std::vector<std::string> lines;
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        lines.push_back(line);
    }

    std::vector<std::string> updated;
    bool in_application_section = false;
    bool found_application_section = false;
    bool wrote_dark_mode = false;
    const std::string dark_mode_line = config.dark_mode ? "dark_mode=yes" : "dark_mode=no";

    for (const auto& current_line : lines) {
        const auto normalized = trim(current_line);
        const bool section_header = normalized.size() >= 2 && normalized.front() == '[' &&
                                    normalized.back() == ']';
        if (section_header) {
            if (in_application_section && !wrote_dark_mode) {
                updated.push_back(dark_mode_line);
                wrote_dark_mode = true;
            }
            in_application_section = is_section(current_line, "application");
            found_application_section = found_application_section || in_application_section;
        }

        if (in_application_section && is_key(current_line, "dark_mode")) {
            if (!wrote_dark_mode) {
                updated.push_back(dark_mode_line);
                wrote_dark_mode = true;
            }
            continue;
        }
        updated.push_back(current_line);
    }

    if (!wrote_dark_mode) {
        if (!updated.empty() && !updated.back().empty()) {
            updated.emplace_back();
        }
        if (!found_application_section) {
            updated.emplace_back("[application]");
        }
        updated.push_back(dark_mode_line);
    }

    std::ofstream output(path, std::ios::trunc);
    if (!output) {
        error = "could not open file for writing";
        return false;
    }
    for (const auto& updated_line : updated) {
        output << updated_line << '\n';
    }
    if (!output) {
        error = "failed while writing file";
        return false;
    }

    return true;
}

} // namespace app
