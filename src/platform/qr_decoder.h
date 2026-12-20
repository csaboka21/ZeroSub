/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace platform {

/* One code found in a picture. */
struct DecodedCode {
    /* "QRCode", "DataMatrix", "EAN-13" ... */
    std::string format;
    std::string text;
    /* Corners in picture pixels: top left, top right, bottom right, bottom left. */
    std::array<std::array<int, 2>, 4> corners{};
};

/*
 * Looks for a QR code, Data Matrix, Aztec, PDF417 or 1D barcode in a greyscale
 * picture (zxing-cpp). Builds without the decoder never find anything.
 */
bool decode_code(const uint8_t* pixels,
                 unsigned int width,
                 unsigned int height,
                 unsigned int stride,
                 DecodedCode& code);

/* False in builds without the decoder. */
bool decoder_available();

} // namespace platform
