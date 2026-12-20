/*
 * SPDX-License-Identifier: MIT
 */

#include "qr_worker.h"

#include <algorithm>
#include <chrono>

namespace platform {
namespace {

constexpr unsigned int kFrameTimeoutMs = 500;
/* Timeouts in a row before the page says frames stopped coming. */
constexpr unsigned int kStalledTimeouts = 4;

uint32_t clamp_byte(int value) {
    return static_cast<uint32_t>(std::clamp(value, 0, 255));
}

/*
 * Nearest-neighbour shrink of the frame into the XRGB8888 preview. Colour
 * comes from the chroma planes (full-range BT.601, libcamera's sYCC); without
 * them the preview is grey.
 */
void shrink(const LumaFrame& frame, std::vector<uint32_t>& preview) {
    preview.resize(static_cast<std::size_t>(QrWorker::kPreviewWidth) * QrWorker::kPreviewHeight);
    const bool colour = frame.chroma_width != 0 && frame.chroma_height != 0 &&
                        frame.chroma_u.size() >= static_cast<std::size_t>(frame.chroma_width) * frame.chroma_height &&
                        frame.chroma_v.size() == frame.chroma_u.size();
    for (unsigned int y = 0; y < QrWorker::kPreviewHeight; ++y) {
        const unsigned int source_y = y * frame.height / QrWorker::kPreviewHeight;
        const uint8_t* line = frame.pixels.data() + static_cast<std::size_t>(source_y) * frame.stride;
        uint32_t* out = preview.data() + static_cast<std::size_t>(y) * QrWorker::kPreviewWidth;
        const std::size_t chroma_row =
            colour ? static_cast<std::size_t>(std::min(source_y / 2, frame.chroma_height - 1)) * frame.chroma_width : 0;
        for (unsigned int x = 0; x < QrWorker::kPreviewWidth; ++x) {
            const unsigned int source_x = x * frame.width / QrWorker::kPreviewWidth;
            const int luma = line[source_x];
            if (!colour) {
                const uint32_t grey = static_cast<uint32_t>(luma);
                out[x] = 0xFF000000U | (grey << 16) | (grey << 8) | grey;
                continue;
            }
            const std::size_t chroma_index = chroma_row + std::min(source_x / 2, frame.chroma_width - 1);
            const int u = static_cast<int>(frame.chroma_u[chroma_index]) - 128;
            const int v = static_cast<int>(frame.chroma_v[chroma_index]) - 128;
            /* Fixed point, 16 fractional bits. */
            const uint32_t red = clamp_byte(luma + ((91881 * v) >> 16));
            const uint32_t green = clamp_byte(luma - ((22554 * u + 46802 * v) >> 16));
            const uint32_t blue = clamp_byte(luma + ((116130 * u) >> 16));
            out[x] = 0xFF000000U | (red << 16) | (green << 8) | blue;
        }
    }
}

int scale(int value, unsigned int from, unsigned int to) {
    if (from == 0) {
        return 0;
    }
    const int scaled = static_cast<int>(static_cast<long>(value) * static_cast<long>(to) / static_cast<long>(from));
    return std::clamp(scaled, 0, static_cast<int>(to) - 1);
}

} // namespace

std::unique_ptr<QrWorker> QrWorker::start(const CameraConfig& config) {
    std::unique_ptr<QrWorker> worker(new QrWorker(config));
    worker->thread_ = std::thread(&QrWorker::run, worker.get());
    return worker;
}

QrWorker::QrWorker(const CameraConfig& config) : config_(config) {
    status_.text = "Starting the camera...";
}

QrWorker::~QrWorker() {
    cancel_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
}

uint32_t QrWorker::revision() const {
    return revision_.load();
}

QrWorker::Status QrWorker::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void QrWorker::set_paused(bool paused) {
    paused_ = paused;
}

void QrWorker::publish(const Status& status) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = status;
    }
    ++revision_;
}

bool QrWorker::cancelled() const {
    return cancel_.load();
}

void QrWorker::run() {
    Status status;
    status.text = "Starting the camera...";
    publish(status);

    if (!decoder_available()) {
        status.phase = Phase::Failed;
        status.text = "This build has no camera support";
        publish(status);
        return;
    }

    std::string error;
    auto camera = CameraCapture::open(config_, error);
    if (!camera) {
        status.phase = Phase::Failed;
        status.text = error;
        publish(status);
        return;
    }
    status.phase = Phase::Running;
    status.camera = camera->description();
    status.text.clear();
    publish(status);

    LumaFrame frame;
    unsigned int timeouts = 0;
    unsigned int frames_this_second = 0;
    auto second_start = std::chrono::steady_clock::now();

    while (!cancelled()) {
        if (!camera->next_frame(frame, kFrameTimeoutMs)) {
            if (++timeouts == kStalledTimeouts) {
                status.text = "No frames from the camera";
                status.fps = 0.0F;
                publish(status);
            }
            continue;
        }
        if (timeouts >= kStalledTimeouts) {
            status.text.clear();
        }
        timeouts = 0;
        if (paused_) {
            /* Frames keep being taken so the newest one is ready on resume. */
            continue;
        }

        DecodedCode code;
        status.code_in_view = decode_code(frame.pixels.data(), frame.width, frame.height, frame.stride, code);
        if (status.code_in_view) {
            ++status.reads;
            for (std::size_t corner = 0; corner < 4; ++corner) {
                status.preview_corners[corner] = {scale(code.corners[corner][0], frame.width, kPreviewWidth),
                                                  scale(code.corners[corner][1], frame.height, kPreviewHeight)};
            }
            status.code = std::move(code);
        }
        shrink(frame, status.preview);
        ++status.frames;

        ++frames_this_second;
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration<float>(now - second_start).count();
        if (elapsed >= 1.0F) {
            status.fps = static_cast<float>(frames_this_second) / elapsed;
            frames_this_second = 0;
            second_start = now;
        }
        if (!cancelled()) {
            publish(status);
        }
    }
}

} // namespace platform
