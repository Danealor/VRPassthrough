#pragma once

#include <d3d11.h>
#include <vector>
#include <string>

#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

/**
 * OpenXR session manager with D3D11 integration
 * Handles VR headset lifecycle and swapchain management
 */
class XRSession {
public:
    XRSession();
    ~XRSession();

    /**
     * Initialize OpenXR instance, system, and session with D3D11
     * @return true if successful
     */
    bool Initialize();

    /**
     * Shutdown and cleanup OpenXR resources
     */
    void Shutdown();

    /**
     * Poll OpenXR events and update session state
     * @param exitRequested Set to true if application should exit
     * @param sessionRunning Set to true if session is in RUNNING state
     * @return true if successful
     */
    bool PollEvents(bool& exitRequested, bool& sessionRunning);

    /**
     * Wait for next frame and get predicted display time
     * Call this at the start of each frame
     * @return Predicted display time for this frame
     */
    XrTime WaitFrame();

    /**
     * Begin frame rendering
     * Call after WaitFrame and before rendering
     * @return true if should render this frame
     */
    bool BeginFrame();

    /**
     * End frame and submit to compositor
     * Call after rendering both eyes
     * @param displayTime The display time from WaitFrame
     */
    void EndFrame(XrTime displayTime);

    /**
     * Acquire next swapchain image for rendering
     * @param eyeIndex 0 = left eye, 1 = right eye
     * @return Image index, or -1 on error
     */
    int AcquireSwapchainImage(int eyeIndex);

    /**
     * Release swapchain image after rendering
     * @param eyeIndex 0 = left eye, 1 = right eye
     */
    void ReleaseSwapchainImage(int eyeIndex);

    /**
     * Get D3D11 texture for swapchain image
     * @param eyeIndex 0 = left eye, 1 = right eye
     * @param imageIndex Image index from AcquireSwapchainImage
     * @return D3D11 texture pointer
     */
    ID3D11Texture2D* GetSwapchainTexture(int eyeIndex, int imageIndex);

    /**
     * Get pre-created RenderTargetView for swapchain image
     * @param eyeIndex 0 = left eye, 1 = right eye
     * @param imageIndex Image index from AcquireSwapchainImage
     * @return RTV pointer (do NOT release this)
     */
    ID3D11RenderTargetView* GetSwapchainRTV(int eyeIndex, int imageIndex);

    /**
     * Get D3D11 device
     */
    ID3D11Device* GetDevice() { return m_d3dDevice; }

    /**
     * Get D3D11 device context
     */
    ID3D11DeviceContext* GetContext() { return m_d3dContext; }

    /**
     * Get swapchain dimensions
     */
    void GetSwapchainDimensions(int& width, int& height) const;

    /**
     * Get swapchain format
     */
    int64_t GetSwapchainFormat() const { return m_swapchainFormat; }

    /**
     * Check if session is initialized
     */
    bool IsInitialized() const { return m_initialized; }

    /**
     * Check if session has been begun (xrBeginSession called)
     * After this point, frame loop MUST be called continuously
     */
    bool IsSessionBegun() const { return m_sessionBegun; }

private:
    // OpenXR instance and system
    XrInstance m_instance = XR_NULL_HANDLE;
    XrSystemId m_systemId = XR_NULL_SYSTEM_ID;
    XrSession m_session = XR_NULL_HANDLE;
    XrSpace m_appSpace = XR_NULL_HANDLE;
    XrSessionState m_sessionState = XR_SESSION_STATE_UNKNOWN;

    // D3D11 graphics
    ID3D11Device* m_d3dDevice = nullptr;
    ID3D11DeviceContext* m_d3dContext = nullptr;

    // Swapchains (0 = left eye, 1 = right eye)
    struct SwapchainInfo {
        XrSwapchain handle = XR_NULL_HANDLE;
        std::vector<XrSwapchainImageD3D11KHR> images;
        std::vector<ID3D11RenderTargetView*> rtvs;  // Pre-created RTVs for each image
        int32_t width = 0;
        int32_t height = 0;
        uint32_t acquiredIndex = 0;
    };
    SwapchainInfo m_swapchains[2];
    int64_t m_swapchainFormat = 0;  // DXGI format of swapchains

    // View configuration
    XrViewConfigurationType m_viewConfigType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    std::vector<XrView> m_views;
    std::vector<XrViewConfigurationView> m_viewConfigs;

    // Frame state
    XrFrameState m_frameState = {XR_TYPE_FRAME_STATE};
    bool m_frameStarted = false;

    bool m_initialized = false;
    bool m_sessionBegun = false;  // True after xrBeginSession called

    // Helper methods
    bool CreateInstance();
    bool CreateSystem();
    bool CreateD3D11Device();
    bool CreateSession();
    bool CreateReferenceSpace();
    bool CreateSwapchains();
    void DestroySwapchains();
};
