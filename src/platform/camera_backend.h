/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "camera_capture.h"

#include <cstdint>
#include <string>

namespace platform {

/*
 * What the camera plug-in (src/camera_module) implements. The app and the
 * plug-in are built together by the same compiler, so C++ types may cross;
 * the ABI number guards against a stale plug-in left from another version.
 */
class CameraBackend {
public:
    virtual ~CameraBackend() = default;
    virtual std::string description() const = 0;
    virtual bool next_frame(LumaFrame& frame, unsigned int timeout_ms) = 0;
    virtual uint64_t failed_frames() const = 0;
};

constexpr int kCameraModuleAbi = 2;

/* extern "C" int zerosub_camera_abi(); */
using CameraAbiFunction = int (*)();
/* extern "C" CameraBackend* zerosub_camera_create(const CameraConfig*, std::string* error); nullptr on failure. */
using CameraCreateFunction = CameraBackend* (*)(const CameraConfig*, std::string*);

} // namespace platform
