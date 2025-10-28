#pragma once

#include <openvr.h>
#include <d3d11.h>
#include <vector>

/**
 * OpenVR Session Manager
 *
 * Wrapper around OpenVR (SteamVR native API) for direct VR integration.
 * This replaces XRSession to work around OpenXR runtime issues with
 * no-tracking mode (forceFadeOnBadTracking setting).
 *
 * Key differences from OpenXR:
 * - Direct SteamVR integration (no abstraction layer)
 * - Better support for no-tracking scenarios (costume use case)
 * - Simpler API for SteamVR-specific applications
 */
class OpenVRSession {
public:
    OpenVRSession();
    ~OpenVRSession();

    /**
     * Initialize OpenVR session and create D3D11 resources
     * @return true if successful
     */
    bool Initialize();

    /**
     * Shutdown OpenVR session and cleanup resources
     */
    void Shutdown();

    /**
     * Poll VR events (button presses, system events, etc.)
     * @param exitRequested Set to true if application should exit
     * @return true if successful
     */
    bool PollEvents(bool& exitRequested);

    /**
     * Wait for next frame timing
     * This synchronizes with the compositor's frame pacing
     */
    void WaitGetPoses();

    /**
     * Acquire swapchain texture for rendering
     * @param eyeIndex 0 = left eye, 1 = right eye
     * @return Render target view for the eye texture
     */
    ID3D11RenderTargetView* GetEyeRenderTarget(int eyeIndex);

    /**
     * Get eye texture directly (for rendering camera frames)
     * @param eyeIndex 0 = left eye, 1 = right eye
     * @return Eye texture pointer (do NOT release)
     */
    ID3D11Texture2D* GetEyeTexture(int eyeIndex);

    /**
     * Submit rendered frames to compositor
     * @param leftEyeTexture Left eye texture (can be nullptr)
     * @param rightEyeTexture Right eye texture (can be nullptr)
     */
    void SubmitFrames(ID3D11Texture2D* leftEyeTexture, ID3D11Texture2D* rightEyeTexture);

    /**
     * Get D3D11 device
     */
    ID3D11Device* GetDevice() const { return m_d3dDevice; }

    /**
     * Get D3D11 device context
     */
    ID3D11DeviceContext* GetContext() const { return m_d3dContext; }

    /**
     * Get recommended render target size for one eye
     */
    void GetRecommendedRenderTargetSize(uint32_t& width, uint32_t& height) const;

    /**
     * Create a debug preview window showing left eye
     * @return true if successful
     */
    bool CreatePreviewWindow();

    /**
     * Update the preview window with current frame
     */
    void UpdatePreview();

    /**
     * Check if session is initialized
     */
    bool IsInitialized() const { return m_initialized; }

private:
    // OpenVR system interfaces
    vr::IVRSystem* m_vrSystem = nullptr;
    vr::IVRCompositor* m_vrCompositor = nullptr;

    // D3D11 resources
    ID3D11Device* m_d3dDevice = nullptr;
    ID3D11DeviceContext* m_d3dContext = nullptr;

    // Eye textures and render targets
    struct EyeTarget {
        ID3D11Texture2D* texture = nullptr;
        ID3D11RenderTargetView* rtv = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    EyeTarget m_eyeTargets[2];  // Left and right eye

    // Tracking poses (not used for rendering, but required by API)
    vr::TrackedDevicePose_t m_trackedPoses[vr::k_unMaxTrackedDeviceCount];

    bool m_initialized = false;

    // Helper methods
    bool CreateD3D11Device();
    bool CreateEyeTextures();
    void DestroyEyeTextures();
};
