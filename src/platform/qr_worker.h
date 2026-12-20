/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "camera_capture.h"
#include "qr_decoder.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace platform {

/*
 * Runs the camera and the decoder on a thread of its own for the QR Scanner
 * page: every frame is searched for a code and shrunk into a small colour
 * preview. Stopping is the destructor, which closes the camera.
 */
class QrWorker {
public:
    /* The preview's size: a 4:3 picture shrunk to fit beside the text. */
    static constexpr unsigned int kPreviewWidth = 128;
    static constexpr unsigned int kPreviewHeight = 96;

    enum class Phase {
        /* Opening the camera. */
        Starting,
        Running,
        /* No camera, or it failed; `text` says why. The thread has ended. */
        Failed,
    };

    struct Status {
        Phase phase{Phase::Starting};
        /* One line for the page while starting, after a failure, or when frames stop. */
        std::string text;
        /* The camera's model and stream size. */
        std::string camera;

        /* kPreviewWidth x kPreviewHeight XRGB8888, row by row (grey without chroma); empty until the first frame. */
        std::vector<uint32_t> preview;
        uint64_t frames{0};
        /* Frames searched per second, over the last second. */
        float fps{0.0F};

        /* The last frame held a code: `code` is it, `preview_corners` where it is in the preview. */
        bool code_in_view{false};
        /* Counts up with every frame a code was read from. */
        uint32_t reads{0};
        DecodedCode code;
        std::array<std::array<int, 2>, 4> preview_corners{};
    };

    static std::unique_ptr<QrWorker> start(const CameraConfig& config);

    ~QrWorker();
    QrWorker(const QrWorker&) = delete;
    QrWorker& operator=(const QrWorker&) = delete;

    /* Changes whenever the status does. */
    uint32_t revision() const;
    Status status() const;

    /* While paused the preview and the last code stay as they are. */
    void set_paused(bool paused);

private:
    explicit QrWorker(const CameraConfig& config);

    void run();
    void publish(const Status& status);
    bool cancelled() const;

    const CameraConfig config_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> paused_{false};
    std::atomic<uint32_t> revision_{0};
    mutable std::mutex mutex_;
    Status status_;
    std::thread thread_;
};

} // namespace platform
