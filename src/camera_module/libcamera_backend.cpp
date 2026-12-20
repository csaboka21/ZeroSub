/*
 * SPDX-License-Identifier: MIT
 *
 * The camera plug-in (libzerosub-camera-<libcamera version>.so): the only
 * code that links libcamera. It is built once per libcamera version, since
 * libcamera has no stable ABI. The app loads it with dlopen when the QR Scanner opens, so a
 * missing libcamera (or one of its many dependencies) only disables that page
 * instead of stopping the whole app from starting.
 */

#include "camera_backend.h"

#include <libcamera/libcamera.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>

#include <sys/mman.h>

namespace platform {

using namespace libcamera;

class LibcameraBackend final : public CameraBackend {
public:
    struct Mapping {
        void* address{MAP_FAILED};
        std::size_t length{0};
    };

    std::unique_ptr<CameraManager> manager;
    std::shared_ptr<Camera> camera;
    std::unique_ptr<CameraConfiguration> configuration;
    std::unique_ptr<FrameBufferAllocator> allocator;
    std::vector<std::unique_ptr<Request>> requests;
    /* How the chroma follows the luma plane; None leaves the preview grey. */
    enum class Chroma { None, Planar, PlanarSwapped, Interleaved, InterleavedSwapped };
    struct Planes {
        const uint8_t* luma{nullptr};
        /* The first chroma plane (U, V or interleaved pairs), and the second for planar formats. */
        const uint8_t* chroma0{nullptr};
        const uint8_t* chroma1{nullptr};
    };

    std::vector<Mapping> mappings;
    /* Where each buffer's planes start in their mappings. */
    std::map<const FrameBuffer*, Planes> planes;
    Chroma chroma{Chroma::None};
    Stream* stream{nullptr};
    unsigned int width{0};
    unsigned int height{0};
    unsigned int stride{0};
    std::string model;
    /* The pipeline could not turn the picture, so the copy does. */
    bool rotate_in_software{false};
    bool acquired{false};
    bool started{false};
    bool connected{false};

    std::mutex mutex;
    std::condition_variable ready;
    LumaFrame latest;
    std::atomic<bool> stopping{false};
    std::atomic<uint64_t> failed{0};

    ~LibcameraBackend() override;
    std::string description() const override;
    bool next_frame(LumaFrame& frame, unsigned int timeout_ms) override;
    uint64_t failed_frames() const override;
    bool open(const CameraConfig& config, std::string& error);
    void on_request_completed(Request* request);
    void copy_chroma(const Planes& source);
};

namespace {

bool luma_first(const PixelFormat& format) {
    /* Formats whose first plane is a full-size 8-bit Y plane. */
    return format == formats::YUV420 || format == formats::YVU420 || format == formats::NV12 ||
           format == formats::NV21 || format == formats::YUV422 || format == formats::NV16;
}

} // namespace

bool LibcameraBackend::open(const CameraConfig& config, std::string& error) {
    /* libcamera is chatty on stderr; keep it to errors unless the user asked otherwise. */
    setenv("LIBCAMERA_LOG_LEVELS", "*:ERROR", 0);

    manager = std::make_unique<CameraManager>();
    if (manager->start() != 0) {
        error = "libcamera did not start";
        return false;
    }
    const auto cameras = manager->cameras();
    if (cameras.empty()) {
        error = "No camera found (check the camera overlay in config.txt)";
        return false;
    }
    camera = cameras.front();
    if (camera->acquire() != 0) {
        error = "The camera is in use by another program";
        return false;
    }
    acquired = true;

    const auto model_property = camera->properties().get(properties::Model);
    model = model_property ? *model_property : camera->id();

    configuration = camera->generateConfiguration({StreamRole::Viewfinder});
    if (!configuration || configuration->empty()) {
        error = "The camera offers no viewfinder stream";
        return false;
    }
    StreamConfiguration& stream_config = configuration->at(0);
    stream_config.pixelFormat = formats::YUV420;
    stream_config.size = Size(config.width, config.height);
    stream_config.bufferCount = 4;
    if (config.rotation == 180) {
        configuration->orientation = Orientation::Rotate180;
    }
    if (configuration->validate() == CameraConfiguration::Invalid) {
        error = "The camera rejected a " + std::to_string(config.width) + "x" + std::to_string(config.height) +
                " YUV stream";
        return false;
    }
    if (config.rotation == 180 && configuration->orientation != Orientation::Rotate180) {
        configuration->orientation = Orientation::Rotate0;
        rotate_in_software = true;
        if (configuration->validate() == CameraConfiguration::Invalid) {
            error = "The camera rejected its own stream settings";
            return false;
        }
    }
    if (!luma_first(stream_config.pixelFormat)) {
        error = "The camera cannot stream YUV (offers " + stream_config.pixelFormat.toString() + ")";
        return false;
    }
    /* Colour for the preview from the 4:2:0 formats; 4:2:2 stays grey. */
    const PixelFormat& format = stream_config.pixelFormat;
    chroma = format == formats::YUV420   ? Chroma::Planar
             : format == formats::YVU420 ? Chroma::PlanarSwapped
             : format == formats::NV12   ? Chroma::Interleaved
             : format == formats::NV21   ? Chroma::InterleavedSwapped
                                         : Chroma::None;
    if (camera->configure(configuration.get()) != 0) {
        error = "Could not configure the camera";
        return false;
    }
    stream = stream_config.stream();
    width = stream_config.size.width;
    height = stream_config.size.height;
    stride = stream_config.stride;

    allocator = std::make_unique<FrameBufferAllocator>(camera);
    if (allocator->allocate(stream) < 0) {
        error = "Could not allocate camera buffers";
        return false;
    }
    for (const auto& buffer : allocator->buffers(stream)) {
        /* Planes usually share one dmabuf at different offsets: map each fd once, all of it that is used. */
        std::map<int, std::size_t> lengths;
        for (const auto& plane : buffer->planes()) {
            std::size_t& length = lengths[plane.fd.get()];
            length = std::max<std::size_t>(length, plane.offset + plane.length);
        }
        std::map<int, const uint8_t*> bases;
        for (const auto& [fd, length] : lengths) {
            Mapping mapping;
            mapping.length = length;
            mapping.address = mmap(nullptr, mapping.length, PROT_READ, MAP_SHARED, fd, 0);
            if (mapping.address == MAP_FAILED) {
                error = std::string("Could not map a camera buffer: ") + std::strerror(errno);
                return false;
            }
            mappings.push_back(mapping);
            bases[fd] = static_cast<const uint8_t*>(mapping.address);
        }
        const auto& buffer_planes = buffer->planes();
        auto plane_start = [&](std::size_t index) -> const uint8_t* {
            const FrameBuffer::Plane& plane = buffer_planes[index];
            return bases[plane.fd.get()] + plane.offset;
        };
        Planes& mapped = planes[buffer.get()];
        mapped.luma = plane_start(0);
        const bool planar = chroma == Chroma::Planar || chroma == Chroma::PlanarSwapped;
        if (chroma != Chroma::None && buffer_planes.size() >= (planar ? 3U : 2U)) {
            mapped.chroma0 = plane_start(1);
            mapped.chroma1 = planar ? plane_start(2) : nullptr;
        }
        else if (chroma != Chroma::None && buffer_planes.size() == 1) {
            /* One plane holding all three, laid out as the format says. */
            const uint8_t* after_luma = mapped.luma + static_cast<std::size_t>(stride) * height;
            mapped.chroma0 = after_luma;
            mapped.chroma1 = planar ? after_luma + static_cast<std::size_t>(stride / 2) * (height / 2) : nullptr;
        }

        std::unique_ptr<Request> request = camera->createRequest();
        if (!request || request->addBuffer(stream, buffer.get()) != 0) {
            error = "Could not set up camera requests";
            return false;
        }
        requests.push_back(std::move(request));
    }

    camera->requestCompleted.connect(this, &LibcameraBackend::on_request_completed);
    connected = true;

    /* Continuous autofocus where the module has it (Camera Module 3); fixed-focus ones have no AfMode. */
    ControlList controls;
    if (camera->controls().count(&controls::AfMode) != 0) {
        controls.set(controls::AfMode, controls::AfModeContinuous);
    }
    if (camera->start(&controls) != 0) {
        error = "Could not start the camera";
        return false;
    }
    started = true;
    for (auto& request : requests) {
        if (camera->queueRequest(request.get()) != 0) {
            error = "Could not queue camera requests";
            return false;
        }
    }
    return true;
}

void LibcameraBackend::copy_chroma(const Planes& source) {
    if (!source.chroma0) {
        latest.chroma_width = latest.chroma_height = 0;
        latest.chroma_u.clear();
        latest.chroma_v.clear();
        return;
    }
    const unsigned int chroma_width = width / 2;
    const unsigned int chroma_height = height / 2;
    const std::size_t size = static_cast<std::size_t>(chroma_width) * chroma_height;
    latest.chroma_width = chroma_width;
    latest.chroma_height = chroma_height;
    latest.chroma_u.resize(size);
    latest.chroma_v.resize(size);
    const bool swapped = chroma == Chroma::PlanarSwapped || chroma == Chroma::InterleavedSwapped;
    uint8_t* first = swapped ? latest.chroma_v.data() : latest.chroma_u.data();
    uint8_t* second = swapped ? latest.chroma_u.data() : latest.chroma_v.data();
    const bool planar = chroma == Chroma::Planar || chroma == Chroma::PlanarSwapped;
    /* libcamera's 4:2:0 layouts: planar chroma rows are half the luma stride, interleaved ones the full stride. */
    const unsigned int chroma_stride = planar ? stride / 2 : stride;

    for (unsigned int row = 0; row < chroma_height; ++row) {
        const unsigned int out_row = rotate_in_software ? chroma_height - 1 - row : row;
        uint8_t* out0 = first + static_cast<std::size_t>(out_row) * chroma_width;
        uint8_t* out1 = second + static_cast<std::size_t>(out_row) * chroma_width;
        const uint8_t* line0 = source.chroma0 + static_cast<std::size_t>(row) * chroma_stride;
        const uint8_t* line1 = planar ? source.chroma1 + static_cast<std::size_t>(row) * chroma_stride : nullptr;
        for (unsigned int column = 0; column < chroma_width; ++column) {
            const unsigned int out_column = rotate_in_software ? chroma_width - 1 - column : column;
            if (planar) {
                out0[out_column] = line0[column];
                out1[out_column] = line1[column];
            }
            else {
                out0[out_column] = line0[2 * column];
                out1[out_column] = line0[2 * column + 1];
            }
        }
    }
}

void LibcameraBackend::on_request_completed(Request* request) {
    if (request->status() == Request::RequestCancelled || stopping) {
        return;
    }
    FrameBuffer* buffer = request->buffers().begin()->second;
    const auto found = planes.find(buffer);
    if (buffer->metadata().status != FrameMetadata::FrameSuccess || found == planes.end()) {
        ++failed;
    }
    else {
        std::lock_guard<std::mutex> lock(mutex);
        latest.width = width;
        latest.height = height;
        latest.stride = width;
        latest.pixels.resize(static_cast<std::size_t>(width) * height);
        const uint8_t* source = found->second.luma;
        uint8_t* target = latest.pixels.data();
        for (unsigned int row = 0; row < height; ++row) {
            const uint8_t* line = source + static_cast<std::size_t>(row) * stride;
            if (rotate_in_software) {
                uint8_t* out = target + static_cast<std::size_t>(height - 1 - row) * width + width;
                for (unsigned int column = 0; column < width; ++column) {
                    *--out = line[column];
                }
            }
            else {
                std::memcpy(target + static_cast<std::size_t>(row) * width, line, width);
            }
        }
        copy_chroma(found->second);
        ++latest.sequence;
    }
    ready.notify_all();

    if (!stopping) {
        request->reuse(Request::ReuseBuffers);
        camera->queueRequest(request);
    }
}

LibcameraBackend::~LibcameraBackend() {
    stopping = true;
    if (started) {
        camera->stop();
    }
    if (connected) {
        camera->requestCompleted.disconnect(this, &LibcameraBackend::on_request_completed);
    }
    requests.clear();
    for (const auto& mapping : mappings) {
        if (mapping.address != MAP_FAILED) {
            munmap(mapping.address, mapping.length);
        }
    }
    if (allocator && stream) {
        allocator->free(stream);
    }
    allocator.reset();
    configuration.reset();
    if (acquired) {
        camera->release();
    }
    camera.reset();
    if (manager) {
        manager->stop();
    }
}


std::string LibcameraBackend::description() const {
    return model + " " + std::to_string(width) + "x" + std::to_string(height);
}

bool LibcameraBackend::next_frame(LumaFrame& frame, unsigned int timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex);
    const uint64_t seen = frame.sequence;
    if (!ready.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                        [this, seen]() { return latest.sequence != seen; })) {
        return false;
    }
    /* Swap rather than copy: the camera thread refills the old buffer next time. */
    std::swap(frame.pixels, latest.pixels);
    std::swap(frame.chroma_u, latest.chroma_u);
    std::swap(frame.chroma_v, latest.chroma_v);
    frame.chroma_width = latest.chroma_width;
    frame.chroma_height = latest.chroma_height;
    frame.width = latest.width;
    frame.height = latest.height;
    frame.stride = latest.stride;
    frame.sequence = latest.sequence;
    return true;
}

uint64_t LibcameraBackend::failed_frames() const {
    return failed.load();
}

} // namespace platform

/* The plug-in's entry points, looked up by camera_capture.cpp. */
extern "C" __attribute__((visibility("default"))) int zerosub_camera_abi() {
    return platform::kCameraModuleAbi;
}

extern "C" __attribute__((visibility("default"))) platform::CameraBackend*
zerosub_camera_create(const platform::CameraConfig* config, std::string* error) {
    auto backend = std::make_unique<platform::LibcameraBackend>();
    if (!backend->open(*config, *error)) {
        return nullptr;
    }
    return backend.release();
}
