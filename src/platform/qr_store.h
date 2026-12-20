/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace platform {

/* "zerosub/QR" on the SD card if one is mounted, otherwise in the home directory. */
std::string default_qr_directory();

/*
 * Writes the decoded text of a code, exactly as read, to a timestamped .txt
 * file (qr_YYYYMMDD_HHMMSS.txt), creating the folder if needed. Under sudo
 * the file goes to the invoking user. Returns the full path in `path`.
 */
bool save_qr_text(const std::string& directory, const std::string& text, std::string& path, std::string& error);

} // namespace platform
