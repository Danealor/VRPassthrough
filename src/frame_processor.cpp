#include "frame_processor.h"
#include "logger.h"

void FrameProcessor::OnFrameReceived(int cameraIndex, uint8_t* frameData,
                                      int width, int height, int stride,
                                      const std::string& format) {
    // Stub - just log first few frames
    static int frameCount[2] = {0, 0};
    if (frameCount[cameraIndex] < 5) {
        LogDebug("Camera %d frame: %dx%d, stride=%d, format=%s",
                 cameraIndex, width, height, stride, format.c_str());
        frameCount[cameraIndex]++;
    }
}

void FrameProcessor::OnCameraDisconnected(int cameraIndex) {
    LogWarning("Camera %d disconnected", cameraIndex);
}
