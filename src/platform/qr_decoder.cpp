/*
 * SPDX-License-Identifier: MIT
 */

#include "qr_decoder.h"

#ifndef APP_HAS_CAMERA
#define APP_HAS_CAMERA 0
#endif

#if APP_HAS_CAMERA

#include "ReadBarcode.h"

namespace platform {

bool decode_code(const uint8_t* pixels,
                 unsigned int width,
                 unsigned int height,
                 unsigned int stride,
                 DecodedCode& code) {
    const ZXing::ImageView image(pixels, static_cast<int>(width), static_cast<int>(height), ZXing::ImageFormat::Lum,
                                 static_cast<int>(stride));
    /*
     * A camera picture is soft, unevenly lit and skewed: tryHarder looks at
     * every row and keeps going where the quick pass gives up. One symbol, no
     * inverted search. Rotation stays on so 1D codes read either way, and
     * downscaling finds codes held close.
     */
    ZXing::ReaderOptions options;
    options.setFormats(ZXing::BarcodeFormat::Any);
    options.setTryHarder(true);
    options.setTryRotate(true);
    options.setTryInvert(false);
    options.setTryDownscale(true);
    options.setMaxNumberOfSymbols(1);

    const ZXing::Barcode barcode = ZXing::ReadBarcode(image, options);
    if (!barcode.isValid()) {
        return false;
    }
    code.format = ZXing::ToString(barcode.format());
    code.text = barcode.text();
    const auto& position = barcode.position();
    for (std::size_t corner = 0; corner < 4; ++corner) {
        code.corners[corner] = {position[corner].x, position[corner].y};
    }
    return true;
}

bool decoder_available() {
    return true;
}

} // namespace platform

#else

namespace platform {

bool decode_code(const uint8_t*, unsigned int, unsigned int, unsigned int, DecodedCode&) {
    return false;
}

bool decoder_available() {
    return false;
}

} // namespace platform

#endif
