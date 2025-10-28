#pragma once

#include <string>
#include <vector>
#include <mutex>

#ifdef _WIN32
#include <dshow.h>

// qedit.h is not in modern Windows SDK, so we define ISampleGrabber ourselves
interface ISampleGrabberCB : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SampleCB(double SampleTime, IMediaSample* pSample) = 0;
    virtual HRESULT STDMETHODCALLTYPE BufferCB(double SampleTime, BYTE* pBuffer, long BufferLen) = 0;
};

interface ISampleGrabber : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL OneShot) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE* pType) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE* pType) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL BufferThem) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long* pBufferSize, long* pBuffer) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample** ppSample) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCallback(ISampleGrabberCB* pCallback, long WhichMethodToCallback) = 0;
};

// GUIDs for Sample Grabber and Null Renderer
static const CLSID CLSID_SampleGrabber = {0xC1F400A0, 0x3F08, 0x11d3, {0x9F,0x0B,0x00,0x60,0x08,0x03,0x9E,0x37}};
static const IID IID_ISampleGrabber = {0x6B652FFF, 0x11FE, 0x4fce, {0x92,0xAD,0x02,0x66,0xB5,0xD7,0xC7,0x8F}};
static const IID IID_ISampleGrabberCB = {0x0579154A, 0x2B53, 0x4994, {0xB0,0xD0,0xE7,0x73,0x14,0x8E,0xFF,0x85}};
static const CLSID CLSID_NullRenderer = {0xC1F400A4, 0x3F08, 0x11d3, {0x9F,0x0B,0x00,0x60,0x08,0x03,0x9E,0x37}};

// Helper to free media type
inline void FreeMediaType(AM_MEDIA_TYPE& mt) {
    if (mt.cbFormat != 0) {
        CoTaskMemFree((PVOID)mt.pbFormat);
        mt.cbFormat = 0;
        mt.pbFormat = nullptr;
    }
    if (mt.pUnk != nullptr) {
        mt.pUnk->Release();
        mt.pUnk = nullptr;
    }
}

inline void DeleteMediaType(AM_MEDIA_TYPE* pmt) {
    if (pmt) {
        FreeMediaType(*pmt);
        CoTaskMemFree(pmt);
    }
}

#endif

/**
 * Callback interface for receiving camera frames
 */
class ICameraFrameCallback {
public:
    virtual ~ICameraFrameCallback() = default;

    /**
     * Called when a new frame is available from a camera
     * @param cameraIndex 0 = left camera, 1 = right camera
     * @param frameData Raw frame data (YUY2 or MJPEG)
     * @param width Frame width in pixels
     * @param height Frame height in pixels
     * @param stride Bytes per row (may include padding) - only meaningful for uncompressed formats
     * @param bufferSize Actual size of frameData buffer in bytes (CRITICAL for MJPEG!)
     * @param format "YUY2" or "MJPEG"
     */
    virtual void OnFrameReceived(int cameraIndex, uint8_t* frameData,
                                  int width, int height, int stride, size_t bufferSize,
                                  const std::string& format) = 0;

    /**
     * Called when a camera disconnects unexpectedly
     * @param cameraIndex 0 = left camera, 1 = right camera
     */
    virtual void OnCameraDisconnected(int cameraIndex) = 0;
};

#ifdef _WIN32

/**
 * DirectShow camera manager for Windows
 * Handles enumeration, capture, and auto-reconnection
 */
class CameraManager {
public:
    explicit CameraManager(ICameraFrameCallback* callback);
    ~CameraManager();

    /**
     * Enumerate cameras matching the name filter
     * @param nameFilter Substring to match in camera names
     * @return true if at least 2 cameras found
     */
    bool EnumerateCameras(const std::string& nameFilter);

    /**
     * Start capturing from both cameras with staggered initialization
     * @param width Desired frame width
     * @param height Desired frame height
     * @param fps Desired frame rate
     * @param format "YUY2" or "MJPEG"
     * @return true if both cameras started successfully
     */
    bool StartCapture(int width, int height, int fps, const std::string& format);

    /**
     * Stop capture and release DirectShow resources
     */
    void StopCapture();

    /**
     * Check if cameras are currently capturing
     * @return true if both cameras are running
     */
    bool IsCapturing() const;

    /**
     * Attempt to reconnect cameras after disconnection
     * @return true if reconnection successful
     */
    bool AttemptReconnect();

    /**
     * Get the name of a camera
     * @param index 0 = left, 1 = right
     * @return Camera device name
     */
    std::string GetCameraName(int index) const;

private:
    // Per-camera DirectShow graph
    struct CameraGraph {
        IGraphBuilder* graphBuilder = nullptr;
        ICaptureGraphBuilder2* captureGraphBuilder = nullptr;
        IMediaControl* mediaControl = nullptr;
        IBaseFilter* captureFilter = nullptr;
        ISampleGrabber* sampleGrabber = nullptr;
        IBaseFilter* sampleGrabberFilter = nullptr;
        IBaseFilter* nullRenderer = nullptr;
        ISampleGrabberCB* callback = nullptr;  // Owned pointer to callback
        bool isRunning = false;
        std::string devicePath;  // For reconnection
    };

    // Initialize a single camera
    bool InitializeCamera(int index, const std::string& devicePath);

    // Release DirectShow graph for a single camera
    void ReleaseCamera(int index);

    // Set format on capture filter
    bool SetCameraFormat(IBaseFilter* captureFilter, int width, int height,
                         int fps, const std::string& format);

    // Static callback for DirectShow sample grabber
    static HRESULT CALLBACK SampleCallback(IMediaSample* sample, void* userData);

    ICameraFrameCallback* m_callback;
    CameraGraph m_cameras[2];  // left, right
    std::vector<std::string> m_cameraNames;
    std::vector<std::string> m_cameraPaths;

    // Configuration for reconnection
    std::string m_nameFilter;
    int m_width = 0;
    int m_height = 0;
    int m_fps = 0;
    std::string m_format;
};

#else
// Stub for non-Windows platforms
class CameraManager {
public:
    explicit CameraManager(ICameraFrameCallback* callback) {}
    bool EnumerateCameras(const std::string& nameFilter) { return false; }
    bool StartCapture(int width, int height, int fps, const std::string& format) { return false; }
    void StopCapture() {}
    bool IsCapturing() const { return false; }
    bool AttemptReconnect() { return false; }
    std::string GetCameraName(int index) const { return ""; }
};
#endif
