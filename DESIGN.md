# VR Passthrough Standalone - Design Documentation

## Design Goals

1. **Minimal Latency**: Achieve 1-2 frame latency (13-26ms @ 75Hz) from camera to display
2. **High Efficiency**: Minimize CPU/GPU/battery usage for extended wear time
3. **Reliability**: Auto-reconnect cameras, graceful error handling
4. **Debuggability**: Real-time performance metrics and comprehensive logging
5. **Maintainability**: Clean architecture with clear separation of concerns

## Architecture Overview

### Component Diagram

```
┌─────────────────────────────────────────────────────────────────┐
│                         Main Loop (main.cpp)                     │
│  - Event polling                                                 │
│  - Frame timing synchronization                                  │
│  - Auto-reconnect logic                                          │
└───────┬────────────────────────────┬────────────────────────────┘
        │                            │
        ▼                            ▼
┌──────────────────┐        ┌──────────────────┐
│  Camera Manager  │◄───────┤   XR Session     │
│  (DirectShow)    │        │   (OpenXR+D3D11) │
└────────┬─────────┘        └────────┬─────────┘
         │                           │
         │ ICameraFrameCallback      │ Swapchain textures
         │                           │
         ▼                           ▼
┌──────────────────────────────────────────┐
│         Frame Processor                  │
│  - YUY2→RGBA conversion (GPU)           │
│  - Rotation (90° increments)            │
│  - Texture staging and synchronization   │
└──────────────────────────────────────────┘
         │
         ▼
┌──────────────────┐
│    Debug UI      │
│    (ImGui)       │
└──────────────────┘
```

## Detailed Component Design

### 1. Camera Manager (`camera_manager.h/cpp`)

**Responsibilities**:
- Enumerate cameras using DirectShow IMoniker
- Create capture graphs with ISampleGrabber
- Configure YUY2/MJPEG format at specified resolution/FPS
- Deliver frame data via callback interface
- Detect disconnections and support reconnection

**DirectShow Pipeline**:
```
[Video Capture Filter] → [Sample Grabber Filter] → [Null Renderer]
                              ↓
                        SampleCallback
                              ↓
                      ICameraFrameCallback::OnFrameReceived
```

**Key Classes**:

```cpp
class ICameraFrameCallback {
public:
    virtual void OnFrameReceived(
        int cameraIndex,           // 0 = left, 1 = right
        uint8_t* frameData,        // Raw YUY2/MJPEG data
        int width,                 // Frame width
        int height,                // Frame height
        int stride,                // Bytes per row
        const std::string& format  // "YUY2" or "MJPEG"
    ) = 0;

    virtual void OnCameraDisconnected(int cameraIndex) = 0;
};

class CameraManager {
public:
    // Initialize with callback handler
    CameraManager(ICameraFrameCallback* callback);

    // Find cameras matching name filter
    bool EnumerateCameras(const std::string& nameFilter);

    // Start both cameras with staggered initialization
    bool StartCapture(int width, int height, int fps,
                      const std::string& format);

    // Stop capture and release DirectShow resources
    void StopCapture();

    // Check if cameras are actively capturing
    bool IsCapturing() const;

    // Attempt reconnection after failure
    bool AttemptReconnect();

private:
    // Per-camera DirectShow objects
    struct CameraGraph {
        IGraphBuilder* graphBuilder;
        ICaptureGraphBuilder2* captureGraphBuilder;
        IMediaControl* mediaControl;
        IBaseFilter* captureFilter;
        ISampleGrabber* sampleGrabber;
        IBaseFilter* nullRenderer;
        bool isRunning;
    };

    CameraGraph m_cameras[2];  // left, right
    ICameraFrameCallback* m_callback;
    std::vector<std::string> m_cameraNames;

    // Staggered initialization (3s delay between cameras)
    bool InitializeCamera(int index, const std::string& deviceName);
};
```

**Auto-Reconnect Strategy**:
1. Monitor `IMediaControl->GetState()` for graph state changes
2. On `State_Stopped` (unexpected), call `OnCameraDisconnected`
3. Main loop detects disconnection and starts reconnect timer
4. After delay, call `StopCapture()` → `EnumerateCameras()` → `StartCapture()`

### 2. XR Session Manager (`xr_session.h/cpp`)

**Responsibilities**:
- Initialize OpenXR instance and system
- Create D3D11 device and bind to OpenXR session
- Manage stereo swapchains (left/right eye)
- Handle session lifecycle (idle → ready → running → stopping)
- Synchronize frame timing (xrWaitFrame/xrBeginFrame/xrEndFrame)

**OpenXR Session Lifecycle**:
```
Create Instance → Get System → Create D3D11 Device → Create Session
    ↓
Poll Events (wait for XR_SESSION_STATE_READY)
    ↓
Begin Session → XR_SESSION_STATE_RUNNING
    ↓
Frame Loop:
  - xrWaitFrame() → get predicted display time
  - xrBeginFrame() → signal start of frame
  - Render to swapchains
  - xrEndFrame() → submit to compositor
```

**Key Classes**:

```cpp
class XRSession {
public:
    XRSession();
    ~XRSession();

    // Initialize OpenXR with D3D11 graphics binding
    bool Initialize();

    // Poll events and update session state
    // Returns: exitRequested, sessionRunning via references
    bool PollEvents(bool& exitRequested, bool& sessionRunning);

    // Frame synchronization
    XrTime WaitFrame();              // Get predicted display time
    bool BeginFrame();               // Signal frame start
    void EndFrame(XrTime displayTime); // Submit frame to compositor

    // Swapchain management
    int GetSwapchainImageCount(int eyeIndex) const;
    int AcquireSwapchainImage(int eyeIndex);
    void ReleaseSwapchainImage(int eyeIndex);
    ID3D11Texture2D* GetSwapchainImage(int eyeIndex, int imageIndex);

    // View information
    XrView GetEyeView(int eyeIndex) const;
    XrRect2Di GetEyeViewport(int eyeIndex) const;

    // Graphics device access
    ID3D11Device* GetD3DDevice() { return m_d3dDevice; }
    ID3D11DeviceContext* GetD3DContext() { return m_d3dContext; }

private:
    // OpenXR objects
    XrInstance m_instance;
    XrSystemId m_systemId;
    XrSession m_session;
    XrSpace m_appSpace;
    XrSessionState m_sessionState;
    bool m_sessionRunning;

    // D3D11 graphics
    ID3D11Device* m_d3dDevice;
    ID3D11DeviceContext* m_d3dContext;

    // Swapchains (index 0 = left eye, 1 = right eye)
    struct SwapchainInfo {
        XrSwapchain handle;
        std::vector<XrSwapchainImageD3D11KHR> images;
        int32_t width;
        int32_t height;
    };
    SwapchainInfo m_swapchains[2];

    // Frame state
    XrFrameState m_frameState;
    std::vector<XrView> m_views;
    std::vector<XrViewConfigurationView> m_viewConfigs;
};
```

**Error Handling**:
- All OpenXR calls check return codes (XR_SUCCESS)
- Session state transitions handled gracefully
- Lost session (XR_SESSION_STATE_LOSS_PENDING) triggers cleanup and exit

### 3. Frame Processor (`frame_processor.h/cpp`)

**Responsibilities**:
- Receive camera frames via ICameraFrameCallback
- Convert YUY2 to RGBA using GPU compute shader
- Apply rotation (0°, 90°, 180°, 270°) via texture sampling
- Thread-safe frame buffering (camera thread → render thread)
- Render processed frames to OpenXR swapchain textures

**Pipeline**:
```
Camera Callback (DirectShow thread)
    ↓
Copy to staging texture (thread-safe)
    ↓
Render Thread:
    ↓
YUY2 → RGBA (Compute Shader)
    ↓
Rotation (Pixel Shader)
    ↓
Copy to Swapchain Texture
```

**Key Classes**:

```cpp
class FrameProcessor : public ICameraFrameCallback {
public:
    FrameProcessor(ID3D11Device* device, ID3D11DeviceContext* context);
    ~FrameProcessor();

    // Configuration
    void SetRotation(int degrees);  // 0, 90, 180, 270

    // Render camera frame to XR swapchain
    void RenderToSwapchain(int eyeIndex, ID3D11Texture2D* swapchainTexture);

    // ICameraFrameCallback implementation
    void OnFrameReceived(int cameraIndex, uint8_t* frameData,
                         int width, int height, int stride,
                         const std::string& format) override;
    void OnCameraDisconnected(int cameraIndex) override;

    // Performance metrics
    struct Stats {
        float avgProcessTimeMs;
        float avgRenderTimeMs;
        int droppedFrames;
    };
    Stats GetStats() const;

private:
    // Format conversion
    void ConvertYUY2ToRGBA(ID3D11Texture2D* yuy2Texture,
                           ID3D11Texture2D* rgbaTexture);
    void DecodeMJPEGToRGBA(uint8_t* mjpegData, int dataSize,
                           ID3D11Texture2D* rgbaTexture);

    // Rotation application
    void ApplyRotation(ID3D11Texture2D* sourceTexture,
                       ID3D11Texture2D* destTexture);

    // D3D11 resources
    ID3D11Device* m_device;
    ID3D11DeviceContext* m_context;

    // Shaders
    ID3D11ComputeShader* m_yuy2ToRgbaCS;
    ID3D11PixelShader* m_rotatePS;
    ID3D11VertexShader* m_fullscreenVS;
    ID3D11Buffer* m_constantBuffer;

    // Staging textures (double-buffered)
    struct CameraFrame {
        ID3D11Texture2D* stagingTexture;
        ID3D11Texture2D* rgbaTexture;
        std::mutex frameMutex;
        bool frameReady;
        uint64_t frameNumber;
    };
    CameraFrame m_frames[2];  // left, right

    int m_rotation;  // 0, 1, 2, 3
    Stats m_stats;
};
```

**Thread Safety**:
- `OnFrameReceived` called from DirectShow callback thread
- `RenderToSwapchain` called from main render thread
- Per-eye mutex protects staging texture access
- Double buffering prevents blocking camera callbacks

### 4. Shader Implementation

#### YUY2 to RGBA Conversion (`yuv_to_rgba.hlsl`)

**Format Details**:
- YUY2 = 4:2:2 chroma subsampling
- Layout: [Y0 U0 Y1 V0] [Y2 U1 Y3 V1] ...
- 2 pixels share same U/V values
- 4 bytes per 2 pixels (2 bytes per pixel average)

**Shader Strategy**:
```hlsl
// Input: StructuredBuffer<uint> (raw YUY2 bytes packed as uint32)
// Output: RWTexture2D<float4> (RGBA texture)

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID) {
    uint x = DTid.x;
    uint y = DTid.y;

    // Calculate byte offset in YUY2 buffer
    uint byteOffset = y * stride + (x * 2);
    uint pixelPair = YUY2Buffer[byteOffset / 4];

    // Extract Y, U, V based on even/odd pixel
    float Y, U, V;
    if (x % 2 == 0) {
        // Even pixel: Y0 U Y1 V
        Y = (pixelPair & 0xFF) / 255.0;
        U = ((pixelPair >> 8) & 0xFF) / 255.0;
        V = ((pixelPair >> 24) & 0xFF) / 255.0;
    } else {
        // Odd pixel: Y0 U Y1 V
        Y = ((pixelPair >> 16) & 0xFF) / 255.0;
        U = ((pixelPair >> 8) & 0xFF) / 255.0;
        V = ((pixelPair >> 24) & 0xFF) / 255.0;
    }

    // YUV to RGB (BT.601 standard)
    U -= 0.5;
    V -= 0.5;
    float R = Y + 1.402 * V;
    float G = Y - 0.344 * U - 0.714 * V;
    float B = Y + 1.772 * U;

    OutputRGBA[uint2(x, y)] = float4(saturate(R), saturate(G),
                                      saturate(B), 1.0);
}
```

#### Rotation Shader (`rotate_texture.hlsl`)

**Rotation via UV Remapping**:
```
Rotation    UV Transformation
--------    ------------------
0°          u' = u,     v' = v
90° CW      u' = 1-v,   v' = u
180°        u' = 1-u,   v' = 1-v
270° CW     u' = v,     v' = 1-u
```

**Shader Implementation**:
```hlsl
cbuffer RotationConstants : register(b0) {
    int Rotation;  // 0, 1, 2, 3
};

Texture2D<float4> InputTexture : register(t0);
SamplerState LinearSampler : register(s0);

// Vertex shader (fullscreen triangle)
struct VSOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint vertexID : SV_VertexID) {
    VSOutput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(output.uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// Pixel shader
float4 PSMain(VSOutput input) : SV_TARGET {
    float2 uv = input.uv;

    if (Rotation == 1) {        // 90° CW
        uv = float2(1.0 - input.uv.y, input.uv.x);
    } else if (Rotation == 2) { // 180°
        uv = float2(1.0 - input.uv.x, 1.0 - input.uv.y);
    } else if (Rotation == 3) { // 270° CW
        uv = float2(input.uv.y, 1.0 - input.uv.x);
    }

    return InputTexture.Sample(LinearSampler, uv);
}
```

### 5. Debug UI (`debug_ui.h/cpp`)

**Responsibilities**:
- Initialize ImGui with D3D11 backend
- Render overlay showing:
  - FPS (camera capture rate and render rate)
  - Frame latency (camera → display)
  - Camera status (connected, resolution, format)
  - CPU/GPU usage estimates
  - Frame drop count
- Toggle visibility with F1 key

**ImGui Integration**:
```cpp
class DebugUI {
public:
    DebugUI(ID3D11Device* device, ID3D11DeviceContext* context);
    ~DebugUI();

    // Initialize ImGui
    bool Initialize();

    // Call each frame
    void BeginFrame();
    void Render(const DebugStats& stats);
    void EndFrame();

    // Toggle visibility
    void SetVisible(bool visible);
    bool IsVisible() const;

private:
    ID3D11Device* m_device;
    ID3D11DeviceContext* m_context;
    bool m_visible;
};

struct DebugStats {
    // Camera stats
    bool cameraConnected[2];
    int cameraWidth, cameraHeight;
    float cameraFPS[2];
    std::string cameraFormat;

    // Render stats
    float renderFPS;
    float frameLatencyMs;
    int droppedFrames;

    // System stats
    float cpuUsagePercent;
    float gpuUsagePercent;
};
```

### 6. Configuration System (`config.h`, INI parser)

**INI Format**:
```ini
[Camera]
NameFilter=3.0 USB Camera
Width=1920
Height=1080
FPS=50
Format=YUY2
Rotation=180

[Display]
# Optional overrides (0 = auto-detect from headset)
EyeWidth=0
EyeHeight=0

[Advanced]
AutoReconnect=true
MaxReconnectAttempts=0
ReconnectDelay=2.0
DebugLogging=false
DebugOverlay=true

[Logging]
ConsoleOutput=true
FileOutput=true
LogPath=vr_passthrough.log
```

**Config Structure**:
```cpp
struct AppConfig {
    // Camera
    std::string cameraNameFilter;
    int cameraWidth;
    int cameraHeight;
    int cameraFPS;
    std::string cameraFormat;  // "YUY2" or "MJPEG"
    int rotation;              // 0, 90, 180, 270

    // Display
    int eyeWidth;   // 0 = auto
    int eyeHeight;  // 0 = auto

    // Advanced
    bool autoReconnect;
    int maxReconnectAttempts;
    float reconnectDelay;
    bool debugLogging;
    bool debugOverlay;

    // Logging
    bool consoleOutput;
    bool fileOutput;
    std::string logPath;

    // Load from file
    bool LoadFromFile(const std::string& path);

    // Validate settings
    bool Validate() const;
};
```

### 7. Logging System (`logger.h/cpp`)

**Requirements**:
- Thread-safe logging
- Multiple output targets (console + file)
- Log levels (DEBUG, INFO, WARNING, ERROR)
- Automatic timestamping
- Performance (minimal overhead)

**Implementation**:
```cpp
enum LogLevel {
    LOG_DEBUG,
    LOG_INFO,
    LOG_WARNING,
    LOG_ERROR
};

class Logger {
public:
    static Logger& Instance();

    void Initialize(const AppConfig& config);
    void Shutdown();

    void Log(LogLevel level, const char* format, ...);

    // Convenience macros
    #define LogDebug(...) Logger::Instance().Log(LOG_DEBUG, __VA_ARGS__)
    #define LogInfo(...) Logger::Instance().Log(LOG_INFO, __VA_ARGS__)
    #define LogWarning(...) Logger::Instance().Log(LOG_WARNING, __VA_ARGS__)
    #define LogError(...) Logger::Instance().Log(LOG_ERROR, __VA_ARGS__)

private:
    Logger();

    void WriteToConsole(const std::string& message);
    void WriteToFile(const std::string& message);

    std::mutex m_mutex;
    std::ofstream m_logFile;
    bool m_consoleEnabled;
    bool m_fileEnabled;
    LogLevel m_minLevel;
};
```

### 8. Main Loop (`main.cpp`)

**Pseudocode**:

```cpp
int main() {
    // 1. Load configuration
    AppConfig config;
    if (!config.LoadFromFile("config.ini")) {
        return -1;
    }

    // 2. Initialize logging
    Logger::Instance().Initialize(config);
    LogInfo("VR Passthrough Standalone starting...");

    // 3. Initialize XR session
    XRSession xrSession;
    if (!xrSession.Initialize()) {
        LogError("Failed to initialize OpenXR");
        return -1;
    }

    // 4. Initialize frame processor
    FrameProcessor processor(xrSession.GetD3DDevice(),
                             xrSession.GetD3DContext());
    processor.SetRotation(config.rotation);

    // 5. Initialize debug UI
    DebugUI debugUI(xrSession.GetD3DDevice(),
                    xrSession.GetD3DContext());
    debugUI.Initialize();
    debugUI.SetVisible(config.debugOverlay);

    // 6. Initialize camera manager
    CameraManager cameraManager(&processor);
    if (!cameraManager.EnumerateCameras(config.cameraNameFilter)) {
        LogError("Failed to find cameras matching filter: %s",
                 config.cameraNameFilter.c_str());
        return -1;
    }

    if (!cameraManager.StartCapture(config.cameraWidth,
                                     config.cameraHeight,
                                     config.cameraFPS,
                                     config.cameraFormat)) {
        LogError("Failed to start camera capture");
        return -1;
    }

    // 7. Main loop
    bool exitRequested = false;
    bool sessionRunning = false;
    float reconnectTimer = 0.0f;
    int reconnectAttempts = 0;

    auto lastFrameTime = std::chrono::high_resolution_clock::now();

    while (!exitRequested) {
        auto currentTime = std::chrono::high_resolution_clock::now();
        float deltaTime = std::chrono::duration<float>(
            currentTime - lastFrameTime).count();
        lastFrameTime = currentTime;

        // Poll XR events
        xrSession.PollEvents(exitRequested, sessionRunning);

        // Handle keyboard input (F1 = toggle debug UI)
        if (GetAsyncKeyState(VK_F1) & 0x8000) {
            debugUI.SetVisible(!debugUI.IsVisible());
        }

        if (!sessionRunning) {
            Sleep(100);
            continue;
        }

        // Check for camera disconnection
        if (!cameraManager.IsCapturing()) {
            if (config.autoReconnect) {
                reconnectTimer += deltaTime;
                if (reconnectTimer >= config.reconnectDelay) {
                    LogInfo("Attempting camera reconnection (attempt %d)...",
                            reconnectAttempts + 1);

                    if (cameraManager.AttemptReconnect()) {
                        LogInfo("Camera reconnection successful");
                        reconnectAttempts = 0;
                    } else {
                        reconnectAttempts++;
                        if (config.maxReconnectAttempts > 0 &&
                            reconnectAttempts >= config.maxReconnectAttempts) {
                            LogError("Max reconnect attempts reached, exiting");
                            break;
                        }
                    }
                    reconnectTimer = 0.0f;
                }
            }
            continue;
        }

        // XR frame timing
        XrTime displayTime = xrSession.WaitFrame();
        if (!xrSession.BeginFrame()) {
            continue;
        }

        // Render each eye
        for (int eye = 0; eye < 2; eye++) {
            int imageIndex = xrSession.AcquireSwapchainImage(eye);
            ID3D11Texture2D* swapchainTexture =
                xrSession.GetSwapchainImage(eye, imageIndex);

            // Render camera frame
            processor.RenderToSwapchain(eye, swapchainTexture);

            xrSession.ReleaseSwapchainImage(eye);
        }

        // Render debug UI (if enabled)
        if (debugUI.IsVisible()) {
            debugUI.BeginFrame();

            DebugStats stats;
            // ... populate stats from processor, cameraManager ...

            debugUI.Render(stats);
            debugUI.EndFrame();
        }

        // Submit frame to compositor
        xrSession.EndFrame(displayTime);
    }

    // 8. Cleanup
    LogInfo("Shutting down...");
    cameraManager.StopCapture();
    Logger::Instance().Shutdown();

    return 0;
}
```

## Performance Considerations

### Memory Layout

**Camera Frame Flow**:
```
DirectShow Buffer (system memory)
    ↓ memcpy
Staging Texture (D3D11_USAGE_STAGING, system memory)
    ↓ Map/Unmap
GPU Texture (D3D11_USAGE_DEFAULT, GPU memory)
    ↓ Compute Shader
RGBA Texture (GPU memory)
    ↓ Pixel Shader
Rotated Texture (GPU memory)
    ↓ Copy
Swapchain Texture (GPU memory)
    ↓
OpenXR Compositor
```

**Optimization**: Minimize CPU→GPU copies by using shared staging texture.

### Threading Model

**Threads**:
1. **Main Thread**: OpenXR frame loop, rendering
2. **DirectShow Thread 1**: Left camera callback
3. **DirectShow Thread 2**: Right camera callback
4. **ImGui Thread**: Same as main (D3D11 not multi-threaded)

**Synchronization**:
- Per-eye mutex protects staging texture access
- No blocking in camera callbacks (just memcpy + signal)
- Render thread checks `frameReady` flag before processing

### Latency Budget

```
Camera Capture:        16.7ms (1 frame @ 60fps)
YUY2 Decode:            0.5ms (GPU compute)
Rotation:               0.3ms (GPU pixel shader)
OpenXR Wait:            0-16ms (variable)
Compositor:             1-2 frames (13-26ms)
--------------------------------------------
Total:                  ~33-50ms (2-3 frames)
```

Target: <2 frames (~26ms @ 75Hz)

## Dependencies

### External Libraries

1. **OpenXR SDK** (v1.0+)
   - Headers: `openxr.h`, `openxr_platform.h`
   - Library: `openxr_loader.lib`
   - Source: https://github.com/KhronosGroup/OpenXR-SDK

2. **Dear ImGui** (v1.89+)
   - Headers: `imgui.h`, `imgui_impl_dx11.h`, `imgui_impl_win32.h`
   - Source: https://github.com/ocornut/imgui

3. **DirectX 11** (Windows SDK)
   - Headers: `d3d11.h`, `dxgi.h`
   - Libraries: `d3d11.lib`, `dxgi.lib`

4. **DirectShow** (Windows SDK)
   - Headers: `dshow.h`, `qedit.h`
   - Libraries: `strmiids.lib`

### Optional Libraries

- **stb_image** (for MJPEG decoding): Single-header library
- **ini.h** (for config parsing): Single-header INI parser

## Build System (CMake)

See `CMakeLists.txt` for full configuration.

**Key Features**:
- Automatic shader compilation (fxc.exe)
- Dependency management via submodules
- Debug/Release configurations
- Copy config.ini to build directory

## Testing Strategy

### Unit Tests
- Camera enumeration logic
- YUY2 decoding correctness
- Rotation matrix calculations
- Config file parsing

### Integration Tests
- Camera capture → frame callback
- Frame processor → swapchain rendering
- Auto-reconnect behavior

### Manual Testing
1. **Basic passthrough**: Both cameras showing in headset
2. **Rotation**: Test all 4 rotation angles
3. **Disconnect/reconnect**: Unplug camera, verify auto-reconnect
4. **Performance**: Check FPS, latency, dropped frames
5. **Battery life**: Run for 30+ minutes on battery

## Future Enhancements

1. **Eye Tracking Integration**: Use Beyond 2e eye tracking for gaze-based UI
2. **Foveated Rendering**: Reduce resolution outside gaze area
3. **IR Passthrough**: Support IR cameras for night vision
4. **Multiple Formats**: Support more camera formats (NV12, RGB24)
5. **Cross-Platform**: Port to Linux/Mac (requires OpenXR + AVFoundation work)
6. **Recording**: Save passthrough video to disk
7. **Network Streaming**: Stream passthrough to remote viewer

## References

- OpenXR Specification: https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html
- DirectShow Programming Guide: https://docs.microsoft.com/en-us/windows/win32/directshow
- YUV to RGB Conversion: https://docs.microsoft.com/en-us/windows/win32/medfound/about-yuv-video
- Dear ImGui Documentation: https://github.com/ocornut/imgui/wiki
