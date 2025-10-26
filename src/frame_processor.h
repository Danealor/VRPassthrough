#pragma once

#include "camera_manager.h"

// Stub frame processor
class FrameProcessor : public ICameraFrameCallback {
public:
    FrameProcessor() {}
    ~FrameProcessor() {}

    // ICameraFrameCallback implementation (stub)
    void OnFrameReceived(int cameraIndex, uint8_t* frameData,
                         int width, int height, int stride,
                         const std::string& format) override;

    void OnCameraDisconnected(int cameraIndex) override;
};
