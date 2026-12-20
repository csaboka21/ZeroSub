/*
 * SPDX-License-Identifier: MIT
 */

#include "qr_store.h"

#include "capture_store.h"

#include <ctime>
#include <filesystem>
#include <fstream>

namespace platform {
namespace {

constexpr const char* kQrFolder = "QR";

} // namespace

std::string default_qr_directory() {
    return default_module_directory(kQrFolder);
}

bool save_qr_text(const std::string& directory, const std::string& text, std::string& path, std::string& error) {
    if (!ensure_capture_directory(directory, error)) {
        return false;
    }
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "qr_%Y%m%d_%H%M%S", &local);

    std::filesystem::path candidate = std::filesystem::path(directory) / (std::string(stamp) + ".txt");
    for (int suffix = 2; std::filesystem::exists(candidate) && suffix < 100; ++suffix) {
        candidate = std::filesystem::path(directory) / (std::string(stamp) + "_" + std::to_string(suffix) + ".txt");
    }

    std::ofstream output(candidate, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Could not create " + candidate.filename().string();
        return false;
    }
    output << text;
    if (!text.empty() && text.back() != '\n') {
        output << '\n';
    }
    output.close();
    if (!output) {
        error = "Could not write " + candidate.filename().string();
        return false;
    }
    path = candidate.string();
    hand_to_invoking_user(path);
    return true;
}

} // namespace platform
