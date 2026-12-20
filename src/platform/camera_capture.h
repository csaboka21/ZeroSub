/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace platform {

class CameraBackend;

struct CameraConfig {
    /* False keeps the QR Scanner away from the camera. */
    bool enabled{true};
    /* Size asked for; the camera may pick the nearest it can do. */
    /* 1280x960: a QR code at reading distance needs a few pixels per module. */
    unsigned int width{1280};
    unsigned int height{960};
    /* 0 or 180: turns the picture for a camera mounted upside down. */
    unsigned int rotation{180};
};

/*
 * One picture: the luma (Y) plane of a YUV frame, which the decoder reads,
 * and its chroma planes at half size, which only the colour preview uses.
 */
struct LumaFrame {
    unsigned int width{0};
    unsigned int height{0};
    /* Bytes per row of `pixels`; at least `width`. */
    unsigned int stride{0};
    std::vector<uint8_t> pixels;
    /* U (Cb) and V (Cr), chroma_width x chroma_height each, rows packed. Empty for a grey-only camera. */
    unsigned int chroma_width{0};
    unsigned int chroma_height{0};
    std::vector<uint8_t> chroma_u;
    std::vector<uint8_t> chroma_v;
    /* Counts up with every frame the camera delivered. */
    uint64_t sequence{0};
};

/*
 * The first camera libcamera finds (the CSI camera on the CardputerZero),
 * streaming YUV420 frames from the moment it is opened. libcamera's own thread
 * keeps the newest frame's luma plane; next_frame() hands it over. Closing is
 * the destructor.
 *
 * libcamera lives in a plug-in (libzerosub-camera-<libcamera version>.so) loaded on the first
 * open, so the app starts even where libcamera or its dependencies are
 * missing; open() then says what failed. Builds without camera support only
 * ever fail to open.
 */
class CameraCapture {
public:
    static std::unique_ptr<CameraCapture> open(const CameraConfig& config, std::string& error);

    ~CameraCapture();
    CameraCapture(const CameraCapture&) = delete;
    CameraCapture& operator=(const CameraCapture&) = delete;

    /* The camera's model and the size it streams, e.g. "imx219 1280x960". */
    std::string description() const;

    /*
     * Waits up to `timeout_ms` for a frame newer than the one `frame` holds and
     * swaps it into `frame`. False on a timeout.
     */
    bool next_frame(LumaFrame& frame, unsigned int timeout_ms);

    /* Frames that failed or were cancelled since opening; a rising count means trouble. */
    uint64_t failed_frames() const;

private:
    explicit CameraCapture(std::unique_ptr<CameraBackend> backend);

    std::unique_ptr<CameraBackend> backend_;
};

} // namespace platform
