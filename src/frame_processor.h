#pragma once

#include "camera_manager.h"
#include <d3d11.h>
#include <mutex>

/**
 * Frame processor that converts camera frames to RGBA textures
 * and renders them to VR swapchain images
 */
class FrameProcessor : public ICameraFrameCallback {
public:
    FrameProcessor();
    ~FrameProcessor();

    /**
     * Initialize with D3D11 device and expected frame dimensions
     * @param device D3D11 device from XR session
     * @param context D3D11 device context
     * @param frameWidth Expected camera frame width
     * @param frameHeight Expected camera frame height
     * @param rotationDegrees Rotation to apply (0, 90, 180, 270)
     * @param swapchainFormat DXGI format of the VR swapchain
     * @return true if successful
     */
    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                   int frameWidth, int frameHeight, int rotationDegrees,
                   DXGI_FORMAT swapchainFormat);

    /**
     * Shutdown and cleanup resources
     */
    void Shutdown();

    /**
     * Render camera frames to VR swapchain textures
     * @param leftEyeTexture Left eye swapchain texture
     * @param rightEyeTexture Right eye swapchain texture
     */
    void RenderToSwapchain(ID3D11Texture2D* leftEyeTexture,
                          ID3D11Texture2D* rightEyeTexture);

    /**
     * Get frame statistics
     */
    void GetStats(int& camera0Frames, int& camera1Frames,
                 double& camera0Latency, double& camera1Latency);

    // ICameraFrameCallback implementation
    void OnFrameReceived(int cameraIndex, uint8_t* frameData,
                         int width, int height, int stride,
                         const std::string& format) override;

    void OnCameraDisconnected(int cameraIndex) override;

private:
    struct CameraFrame {
        std::vector<uint8_t> data;
        int width = 0;
        int height = 0;
        int stride = 0;
        std::string format;
        double timestamp = 0.0;
        bool ready = false;
    };

    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;

    // Staging textures for camera frames
    ID3D11Texture2D* m_stagingTextures[2] = {nullptr, nullptr};
    ID3D11ShaderResourceView* m_stagingSRVs[2] = {nullptr, nullptr};

    // YUY2 conversion shader resources
    ID3D11ComputeShader* m_yuy2Shader = nullptr;
    ID3D11Texture2D* m_rgbaTextures[2] = {nullptr, nullptr};
    ID3D11UnorderedAccessView* m_rgbaUAVs[2] = {nullptr, nullptr};
    ID3D11ShaderResourceView* m_rgbaSRVs[2] = {nullptr, nullptr};

    // Rotation shader resources
    ID3D11ComputeShader* m_rotationShader = nullptr;
    ID3D11Buffer* m_rotationConstants = nullptr;

    // Frame buffering
    CameraFrame m_frames[2];
    std::mutex m_frameMutex[2];

    // Statistics
    int m_frameCount[2] = {0, 0};
    double m_lastFrameTime[2] = {0.0, 0.0};

    int m_frameWidth = 0;
    int m_frameHeight = 0;
    int m_rotationDegrees = 0;
    DXGI_FORMAT m_swapchainFormat = DXGI_FORMAT_UNKNOWN;

    bool m_initialized = false;

    // Helper methods
    bool CreateShaders();
    bool CreateTextures();
    bool UploadFrameData(int cameraIndex);
    void ConvertYUY2ToRGBA(int cameraIndex);
    void ApplyRotation(int cameraIndex);
    void CopyToSwapchain(int cameraIndex, ID3D11Texture2D* swapchainTexture);
};
