#pragma once

#include <d3d11.h>

/**
 * Debug UI overlay using ImGui
 * Displays performance metrics in VR headset
 */
class DebugUI {
public:
    DebugUI();
    ~DebugUI();

    /**
     * Initialize ImGui with D3D11 device
     */
    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);

    /**
     * Shutdown and cleanup ImGui
     */
    void Shutdown();

    /**
     * Begin new ImGui frame
     * @param displayWidth Display width in pixels
     * @param displayHeight Display height in pixels
     */
    void BeginFrame(float displayWidth, float displayHeight);

    /**
     * Render debug overlay to current render target
     * @param fps Current framerate
     * @param camera0Latency Left camera latency in seconds
     * @param camera1Latency Right camera latency in seconds
     * @param camera0Frames Left camera frame count
     * @param camera1Frames Right camera frame count
     */
    void RenderOverlay(float fps, double camera0Latency, double camera1Latency,
                       int camera0Frames, int camera1Frames);

    /**
     * End ImGui frame and render
     */
    void EndFrame();

    /**
     * Toggle overlay visibility
     */
    void ToggleVisibility();

    /**
     * Check if overlay is visible
     */
    bool IsVisible() const { return m_visible; }

private:
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    bool m_initialized = false;
    bool m_visible = true;

    // Latency smoothing (1 second window)
    static constexpr int LATENCY_WINDOW_SIZE = 60;  // ~1 second at 60fps
    double m_camera0LatencySum = 0.0;
    double m_camera1LatencySum = 0.0;
    int m_latencySampleCount = 0;
    double m_displayedCamera0Latency = 0.0;
    double m_displayedCamera1Latency = 0.0;
};
