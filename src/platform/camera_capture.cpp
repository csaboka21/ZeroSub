/*
 * SPDX-License-Identifier: MIT
 */

#include "camera_capture.h"

#include "camera_backend.h"

#ifndef APP_HAS_CAMERA
#define APP_HAS_CAMERA 0
#endif

#if APP_HAS_CAMERA

#include <cstdio>
#include <filesystem>
#include <mutex>
#include <vector>

#include <dlfcn.h>

#ifndef APP_CAMERA_MODULE_DIR
#define APP_CAMERA_MODULE_DIR "/usr/lib/zerosub"
#endif

namespace platform {
namespace {

/*
 * One plug-in per libcamera version, as libcamera has no stable ABI. Only
 * the one whose libcamera is installed loads: 0.7 on M5's stock OS, 0.8 on
 * Debian 13 based systems such as Gh0st OS.
 */
constexpr const char* kModuleNames[] = {
    "libzerosub-camera-0.7.so",
    "libzerosub-camera-0.8.so",
};

/* The library a "cannot open shared object file" error names, else "". */
std::string missing_library(const std::string& error) {
    const auto missing = error.find(": cannot open shared object file");
    if (missing == std::string::npos) {
        return {};
    }
    /* "<plug-in path>: libX.so.N: cannot open ..." -> "libX.so.N" */
    std::string library = error.substr(0, missing);
    const auto separator = library.rfind(": ");
    if (separator != std::string::npos) {
        library = library.substr(separator + 2);
    }
    return std::filesystem::path(library).filename().string();
}

/*
 * dlerror() made to fit the page's one status line, most useful part first:
 * "Missing libpisp.so.1" for a library that is not installed, "libcamera
 * version mismatch" for a missing symbol.
 */
std::string short_dl_error(std::string error) {
    const std::string library = missing_library(error);
    if (!library.empty()) {
        return "Missing " + library;
    }
    if (error.find("undefined symbol") != std::string::npos) {
        return "libcamera version mismatch (see terminal)";
    }
    const auto colon = error.find(": ");
    if (colon != std::string::npos && !error.empty() && error.front() == '/') {
        error = error.substr(colon + 2);
    }
    return error;
}

/*
 * Loads a camera plug-in once: next to the executable first (a build tree),
 * then where the package installs them. It stays loaded for the life of the
 * process, so libcamera is never torn down while its threads run.
 */
CameraCreateFunction load_module(std::string& error) {
    static std::mutex mutex;
    static CameraCreateFunction create = nullptr;
    static std::string load_error;
    std::lock_guard<std::mutex> lock(mutex);
    if (create || !load_error.empty()) {
        error = load_error;
        return create;
    }

    std::vector<std::filesystem::path> directories;
    std::error_code ignored;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", ignored);
    if (!executable.empty()) {
        directories.push_back(executable.parent_path());
    }
    directories.emplace_back(APP_CAMERA_MODULE_DIR);

    bool found = false;
    std::string problem; /* A failure other than "this libcamera is not here". */
    for (const char* name : kModuleNames) {
        std::string path;
        for (const auto& directory : directories) {
            const auto candidate = directory / name;
            if (std::filesystem::exists(candidate, ignored)) {
                path = candidate.string();
                break;
            }
        }
        if (path.empty()) {
            continue;
        }
        found = true;

        void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            const char* text = dlerror();
            const std::string message = text ? text : "unknown error";
            std::fprintf(stderr, "zerosub: camera plug-in %s: %s\n", name, message.c_str());
            /* Its libcamera is not installed: expected, try the next one. */
            if (missing_library(message).rfind("libcamera", 0) == 0) {
                continue;
            }
            if (problem.empty()) {
                problem = short_dl_error(message);
            }
            continue;
        }

        const auto abi = reinterpret_cast<CameraAbiFunction>(dlsym(handle, "zerosub_camera_abi"));
        const auto factory = reinterpret_cast<CameraCreateFunction>(dlsym(handle, "zerosub_camera_create"));
        if (!abi || !factory || abi() != kCameraModuleAbi) {
            if (problem.empty()) {
                problem = "Camera plug-in is from another ZeroSub version";
            }
            continue;
        }
        std::fprintf(stderr, "zerosub: camera plug-in %s loaded\n", name);
        create = factory;
        return create;
    }

    if (!found) {
        load_error = "Camera plug-in missing (libzerosub-camera-*.so)";
    } else if (!problem.empty()) {
        load_error = "No camera: " + problem;
    } else {
        load_error = "No camera: libcamera 0.7 or 0.8 not installed";
    }
    error = load_error;
    return nullptr;
}

} // namespace

std::unique_ptr<CameraCapture> CameraCapture::open(const CameraConfig& config, std::string& error) {
    const CameraCreateFunction create = load_module(error);
    if (!create) {
        return nullptr;
    }
    std::unique_ptr<CameraBackend> backend(create(&config, &error));
    if (!backend) {
        return nullptr;
    }
    return std::unique_ptr<CameraCapture>(new CameraCapture(std::move(backend)));
}

} // namespace platform

#else

namespace platform {

std::unique_ptr<CameraCapture> CameraCapture::open(const CameraConfig&, std::string& error) {
    error = "This build has no camera support";
    return nullptr;
}

} // namespace platform

#endif

namespace platform {

std::string CameraCapture::description() const {
    return backend_->description();
}

bool CameraCapture::next_frame(LumaFrame& frame, unsigned int timeout_ms) {
    return backend_->next_frame(frame, timeout_ms);
}

uint64_t CameraCapture::failed_frames() const {
    return backend_->failed_frames();
}

CameraCapture::CameraCapture(std::unique_ptr<CameraBackend> backend) : backend_(std::move(backend)) {}

CameraCapture::~CameraCapture() = default;

} // namespace platform
