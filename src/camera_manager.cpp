#include "camera_manager.h"
#include "logger.h"

#ifdef _WIN32

#include <atlbase.h>
#include <thread>
#include <chrono>

// Link required libraries
#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

// DirectShow Sample Grabber callback implementation
class SampleGrabberCallback : public ISampleGrabberCB {
public:
    SampleGrabberCallback(ICameraFrameCallback* callback, int cameraIndex, const std::string& format)
        : m_refCount(1), m_callback(callback), m_cameraIndex(cameraIndex), m_format(format) {}

    // IUnknown methods
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (riid == IID_IUnknown || riid == IID_ISampleGrabberCB) {
            *ppv = static_cast<ISampleGrabberCB*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() {
        return InterlockedIncrement(&m_refCount);
    }

    STDMETHODIMP_(ULONG) Release() {
        ULONG count = InterlockedDecrement(&m_refCount);
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // ISampleGrabberCB methods
    STDMETHODIMP SampleCB(double sampleTime, IMediaSample* sample) {
        return S_OK;  // Not used
    }

    STDMETHODIMP BufferCB(double sampleTime, BYTE* buffer, long bufferSize) {
        if (!buffer || bufferSize <= 0 || !m_callback) {
            return S_OK;
        }

        // Pass the ACTUAL buffer size from DirectShow - critical for MJPEG compressed data!
        m_callback->OnFrameReceived(m_cameraIndex, buffer,
                                     m_width, m_height, m_stride, (size_t)bufferSize, m_format);
        return S_OK;
    }

    void SetFormat(int width, int height, int stride) {
        m_width = width;
        m_height = height;
        m_stride = stride;
    }

private:
    LONG m_refCount;
    ICameraFrameCallback* m_callback;
    int m_cameraIndex;
    std::string m_format;
    int m_width = 0;
    int m_height = 0;
    int m_stride = 0;
};

CameraManager::CameraManager(ICameraFrameCallback* callback)
    : m_callback(callback) {
    // Initialize COM
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
}

CameraManager::~CameraManager() {
    StopCapture();
    CoUninitialize();
}

bool CameraManager::EnumerateCameras(const std::string& nameFilter) {
    LogInfo("Enumerating cameras with filter: '%s'", nameFilter.c_str());

    m_cameraNames.clear();
    m_cameraPaths.clear();

    // Create system device enumerator
    CComPtr<ICreateDevEnum> devEnum;
    HRESULT hr = devEnum.CoCreateInstance(CLSID_SystemDeviceEnum);
    if (FAILED(hr)) {
        LogError("Failed to create device enumerator: 0x%08X", hr);
        return false;
    }

    // Enumerate video input devices
    CComPtr<IEnumMoniker> enumMoniker;
    hr = devEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enumMoniker, 0);
    if (hr != S_OK) {
        LogError("No video capture devices found");
        return false;
    }

    // Iterate through devices
    IMoniker* moniker = nullptr;
    while (enumMoniker->Next(1, &moniker, nullptr) == S_OK) {
        CComPtr<IPropertyBag> propBag;
        hr = moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void**)&propBag);

        if (SUCCEEDED(hr)) {
            VARIANT varName;
            VariantInit(&varName);
            hr = propBag->Read(L"FriendlyName", &varName, nullptr);

            if (SUCCEEDED(hr)) {
                // Convert wide string to regular string
                char deviceName[256];
                WideCharToMultiByte(CP_UTF8, 0, varName.bstrVal, -1,
                                   deviceName, sizeof(deviceName), nullptr, nullptr);

                // Get device path for reconnection
                VARIANT varPath;
                VariantInit(&varPath);
                hr = propBag->Read(L"DevicePath", &varPath, nullptr);

                std::string devicePath;
                if (SUCCEEDED(hr)) {
                    char pathBuf[512];
                    WideCharToMultiByte(CP_UTF8, 0, varPath.bstrVal, -1,
                                       pathBuf, sizeof(pathBuf), nullptr, nullptr);
                    devicePath = pathBuf;
                    VariantClear(&varPath);
                }

                // Check if device matches filter
                std::string devName(deviceName);
                if (devName.find(nameFilter) != std::string::npos) {
                    LogInfo("  Found: %s (Path: %s)", deviceName, devicePath.c_str());
                    m_cameraNames.push_back(devName);
                    m_cameraPaths.push_back(devicePath);
                }

                VariantClear(&varName);
            }
        }

        moniker->Release();
    }

    if (m_cameraNames.size() < 2) {
        LogError("Only found %zu cameras matching '%s', need at least 2",
                 m_cameraNames.size(), nameFilter.c_str());
        return false;
    }

    LogInfo("Found %zu cameras matching filter", m_cameraNames.size());
    return true;
}

bool CameraManager::StartCapture(int width, int height, int fps,
                                   const std::string& format) {
    LogInfo("Starting camera capture: %dx%d@%dfps (%s)",
            width, height, fps, format.c_str());

    // Save configuration for reconnection
    m_width = width;
    m_height = height;
    m_fps = fps;
    m_format = format;

    if (m_cameraPaths.size() < 2) {
        LogError("Not enough cameras enumerated");
        return false;
    }

    // Initialize LEFT camera
    LogInfo("Initializing left camera: %s", m_cameraNames[0].c_str());
    if (!InitializeCamera(0, m_cameraPaths[0])) {
        LogError("Failed to initialize left camera");
        return false;
    }

    if (!m_cameras[0].isRunning) {
        LogError("Left camera failed to start");
        ReleaseCamera(0);
        return false;
    }

    // Initialize RIGHT camera (no delay needed)
    LogInfo("Initializing right camera: %s", m_cameraNames[1].c_str());
    if (!InitializeCamera(1, m_cameraPaths[1])) {
        LogError("Failed to initialize right camera");
        ReleaseCamera(0);  // Stop left camera
        return false;
    }

    if (!m_cameras[1].isRunning) {
        LogError("Right camera failed to start");
        ReleaseCamera(0);
        ReleaseCamera(1);
        return false;
    }

    LogInfo("Both cameras started successfully!");
    return true;
}

bool CameraManager::InitializeCamera(int index, const std::string& devicePath) {
    CameraGraph& cam = m_cameras[index];

    // Create filter graph
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IGraphBuilder, (void**)&cam.graphBuilder);
    if (FAILED(hr)) {
        LogError("Failed to create filter graph: 0x%08X", hr);
        return false;
    }

    // Create capture graph builder
    hr = CoCreateInstance(CLSID_CaptureGraphBuilder2, nullptr, CLSCTX_INPROC_SERVER,
                         IID_ICaptureGraphBuilder2, (void**)&cam.captureGraphBuilder);
    if (FAILED(hr)) {
        LogError("Failed to create capture graph builder: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    hr = cam.captureGraphBuilder->SetFiltergraph(cam.graphBuilder);
    if (FAILED(hr)) {
        LogError("Failed to set filter graph: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Find and add capture filter
    CComPtr<ICreateDevEnum> devEnum;
    hr = devEnum.CoCreateInstance(CLSID_SystemDeviceEnum);
    if (FAILED(hr)) {
        LogError("Failed to create device enumerator: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    CComPtr<IEnumMoniker> enumMoniker;
    hr = devEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enumMoniker, 0);
    if (hr != S_OK) {
        LogError("No video capture devices found");
        ReleaseCamera(index);
        return false;
    }

    // Find our specific device by device path (not name, since names may be identical)
    IMoniker* moniker = nullptr;
    bool foundDevice = false;
    while (enumMoniker->Next(1, &moniker, nullptr) == S_OK) {
        CComPtr<IPropertyBag> propBag;
        hr = moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void**)&propBag);

        if (SUCCEEDED(hr)) {
            // Get device path
            VARIANT varPath;
            VariantInit(&varPath);
            hr = propBag->Read(L"DevicePath", &varPath, nullptr);

            if (SUCCEEDED(hr)) {
                char currentPath[512];
                WideCharToMultiByte(CP_UTF8, 0, varPath.bstrVal, -1,
                                   currentPath, sizeof(currentPath), nullptr, nullptr);

                // Compare by device path, not name
                if (std::string(currentPath) == devicePath) {
                    // Bind to filter
                    hr = moniker->BindToObject(nullptr, nullptr, IID_IBaseFilter,
                                              (void**)&cam.captureFilter);
                    foundDevice = true;
                    VariantClear(&varPath);
                    moniker->Release();
                    break;
                }

                VariantClear(&varPath);
            }
        }

        moniker->Release();
    }

    if (!foundDevice || !cam.captureFilter) {
        LogError("Could not find capture filter for camera %d", index);
        ReleaseCamera(index);
        return false;
    }

    // Add capture filter to graph
    hr = cam.graphBuilder->AddFilter(cam.captureFilter, L"Capture Filter");
    if (FAILED(hr)) {
        LogError("Failed to add capture filter: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Set camera format
    if (!SetCameraFormat(cam.captureFilter, m_width, m_height, m_fps, m_format)) {
        LogWarning("Failed to set exact format, camera will use default");
    }

    // Query and log the actual format the camera is using
    CComPtr<IAMStreamConfig> streamConfig;
    hr = cam.captureFilter->QueryInterface(IID_IAMStreamConfig, (void**)&streamConfig);
    if (SUCCEEDED(hr)) {
        AM_MEDIA_TYPE* pmtActual = nullptr;
        hr = streamConfig->GetFormat(&pmtActual);
        if (SUCCEEDED(hr) && pmtActual && pmtActual->formattype == FORMAT_VideoInfo) {
            VIDEOINFOHEADER* vih = (VIDEOINFOHEADER*)pmtActual->pbFormat;
            int actualWidth = vih->bmiHeader.biWidth;
            int actualHeight = abs(vih->bmiHeader.biHeight);  // Height can be negative
            LogInfo("Camera %d actual format: %dx%d (requested %dx%d)",
                   index, actualWidth, actualHeight, m_width, m_height);
            DeleteMediaType(pmtActual);
        }
    }

    // Create sample grabber
    hr = CoCreateInstance(CLSID_SampleGrabber, nullptr, CLSCTX_INPROC_SERVER,
                         IID_IBaseFilter, (void**)&cam.sampleGrabberFilter);
    if (FAILED(hr)) {
        LogError("Failed to create sample grabber filter: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    hr = cam.sampleGrabberFilter->QueryInterface(IID_ISampleGrabber,
                                                  (void**)&cam.sampleGrabber);
    if (FAILED(hr)) {
        LogError("Failed to get sample grabber interface: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Configure sample grabber
    AM_MEDIA_TYPE mt;
    ZeroMemory(&mt, sizeof(AM_MEDIA_TYPE));
    mt.majortype = MEDIATYPE_Video;

    if (m_format == "YUY2") {
        mt.subtype = MEDIASUBTYPE_YUY2;
    } else if (m_format == "MJPEG") {
        mt.subtype = MEDIASUBTYPE_MJPG;
    }

    mt.formattype = FORMAT_VideoInfo;

    hr = cam.sampleGrabber->SetMediaType(&mt);
    if (FAILED(hr)) {
        LogError("Failed to set sample grabber media type: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Don't buffer samples (we want lowest latency)
    cam.sampleGrabber->SetBufferSamples(FALSE);
    cam.sampleGrabber->SetOneShot(FALSE);

    // Add sample grabber to graph (must do this before connecting)
    hr = cam.graphBuilder->AddFilter(cam.sampleGrabberFilter, L"Sample Grabber");
    if (FAILED(hr)) {
        LogError("Failed to add sample grabber to graph: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Create null renderer
    hr = CoCreateInstance(CLSID_NullRenderer, nullptr, CLSCTX_INPROC_SERVER,
                         IID_IBaseFilter, (void**)&cam.nullRenderer);
    if (FAILED(hr)) {
        LogError("Failed to create null renderer: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    hr = cam.graphBuilder->AddFilter(cam.nullRenderer, L"Null Renderer");
    if (FAILED(hr)) {
        LogError("Failed to add null renderer: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Connect: Capture Filter -> Sample Grabber -> Null Renderer
    hr = cam.captureGraphBuilder->RenderStream(&PIN_CATEGORY_CAPTURE, &MEDIATYPE_Video,
                                               cam.captureFilter, cam.sampleGrabberFilter,
                                               cam.nullRenderer);
    if (FAILED(hr)) {
        LogError("Failed to render stream: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Now that stream is connected, get format and set up callback
    AM_MEDIA_TYPE mtConnected;
    hr = cam.sampleGrabber->GetConnectedMediaType(&mtConnected);
    if (SUCCEEDED(hr) && mtConnected.formattype == FORMAT_VideoInfo) {
        VIDEOINFOHEADER* vih = (VIDEOINFOHEADER*)mtConnected.pbFormat;
        int width = vih->bmiHeader.biWidth;
        int height = abs(vih->bmiHeader.biHeight);
        int stride = ((width * vih->bmiHeader.biBitCount + 31) / 32) * 4;

        // Create callback and set format info
        SampleGrabberCallback* sgCallback = new SampleGrabberCallback(m_callback, index, m_format);
        sgCallback->SetFormat(width, height, stride);

        // Store as ISampleGrabberCB interface pointer
        cam.callback = sgCallback;

        hr = cam.sampleGrabber->SetCallback(cam.callback, 1);  // 1 = BufferCB mode
        FreeMediaType(mtConnected);

        if (FAILED(hr)) {
            LogError("Failed to set sample grabber callback: 0x%08X", hr);
            ReleaseCamera(index);
            return false;
        }
    } else {
        LogError("Failed to get connected media type");
        FreeMediaType(mtConnected);
        ReleaseCamera(index);
        return false;
    }

    // Get media control for starting/stopping
    hr = cam.graphBuilder->QueryInterface(IID_IMediaControl, (void**)&cam.mediaControl);
    if (FAILED(hr)) {
        LogError("Failed to get media control: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Start the graph
    hr = cam.mediaControl->Run();
    if (FAILED(hr)) {
        LogError("Failed to start media control: 0x%08X", hr);
        ReleaseCamera(index);
        return false;
    }

    // Query the ACTUAL media type that was negotiated
    AM_MEDIA_TYPE connectedMt;
    hr = cam.sampleGrabber->GetConnectedMediaType(&connectedMt);
    if (SUCCEEDED(hr)) {
        if (connectedMt.formattype == FORMAT_VideoInfo && connectedMt.pbFormat) {
            VIDEOINFOHEADER* vih = (VIDEOINFOHEADER*)connectedMt.pbFormat;

            // Determine format from subtype
            std::string actualFormat = "UNKNOWN";
            if (connectedMt.subtype == MEDIASUBTYPE_YUY2) {
                actualFormat = "YUY2";
            } else if (connectedMt.subtype == MEDIASUBTYPE_MJPG) {
                actualFormat = "MJPEG";
            } else if (connectedMt.subtype == MEDIASUBTYPE_RGB24) {
                actualFormat = "RGB24";
            } else if (connectedMt.subtype == MEDIASUBTYPE_RGB32) {
                actualFormat = "RGB32";
            }

            LogInfo("Camera %d ACTUAL negotiated format: %s, %dx%d (stride=%ld)",
                   index, actualFormat.c_str(),
                   vih->bmiHeader.biWidth, abs(vih->bmiHeader.biHeight),
                   vih->bmiHeader.biWidth * abs(vih->bmiHeader.biBitCount) / 8);
        }
        FreeMediaType(connectedMt);
    }

    cam.isRunning = true;
    cam.devicePath = devicePath;

    LogInfo("Camera %d initialized successfully", index);
    return true;
}

bool CameraManager::SetCameraFormat(IBaseFilter* captureFilter, int width, int height,
                                     int fps, const std::string& format) {
    // Get stream config interface
    CComPtr<IAMStreamConfig> streamConfig;
    HRESULT hr = captureFilter->QueryInterface(IID_IAMStreamConfig, (void**)&streamConfig);
    if (FAILED(hr)) {
        return false;
    }

    AM_MEDIA_TYPE* pmtConfig = nullptr;
    hr = streamConfig->GetFormat(&pmtConfig);
    if (FAILED(hr)) {
        return false;
    }

    if (pmtConfig->formattype == FORMAT_VideoInfo) {
        VIDEOINFOHEADER* vih = (VIDEOINFOHEADER*)pmtConfig->pbFormat;
        vih->bmiHeader.biWidth = width;
        vih->bmiHeader.biHeight = height;
        vih->AvgTimePerFrame = 10000000LL / fps;  // 100ns units

        if (format == "YUY2") {
            pmtConfig->subtype = MEDIASUBTYPE_YUY2;
        } else if (format == "MJPEG") {
            pmtConfig->subtype = MEDIASUBTYPE_MJPG;
        }

        hr = streamConfig->SetFormat(pmtConfig);
        DeleteMediaType(pmtConfig);

        return SUCCEEDED(hr);
    }

    DeleteMediaType(pmtConfig);
    return false;
}

void CameraManager::ReleaseCamera(int index) {
    CameraGraph& cam = m_cameras[index];

    if (cam.mediaControl) {
        cam.mediaControl->Stop();
        cam.mediaControl->Release();
        cam.mediaControl = nullptr;
    }

    if (cam.sampleGrabber) {
        cam.sampleGrabber->SetCallback(nullptr, 0);  // Clear callback
        cam.sampleGrabber->Release();
        cam.sampleGrabber = nullptr;
    }

    if (cam.callback) {
        cam.callback->Release();  // COM Release
        cam.callback = nullptr;
    }

    if (cam.nullRenderer) {
        cam.nullRenderer->Release();
        cam.nullRenderer = nullptr;
    }

    if (cam.sampleGrabberFilter) {
        cam.sampleGrabberFilter->Release();
        cam.sampleGrabberFilter = nullptr;
    }

    if (cam.captureFilter) {
        cam.captureFilter->Release();
        cam.captureFilter = nullptr;
    }

    if (cam.captureGraphBuilder) {
        cam.captureGraphBuilder->Release();
        cam.captureGraphBuilder = nullptr;
    }

    if (cam.graphBuilder) {
        cam.graphBuilder->Release();
        cam.graphBuilder = nullptr;
    }

    cam.isRunning = false;
}

void CameraManager::StopCapture() {
    LogInfo("Stopping camera capture...");
    ReleaseCamera(0);
    ReleaseCamera(1);
}

bool CameraManager::IsCapturing() const {
    return m_cameras[0].isRunning && m_cameras[1].isRunning;
}

bool CameraManager::AttemptReconnect() {
    LogInfo("Attempting camera reconnection...");

    // Stop existing cameras
    StopCapture();

    // Re-enumerate
    if (!EnumerateCameras(m_nameFilter)) {
        LogError("Failed to enumerate cameras during reconnect");
        return false;
    }

    // Restart capture with same settings
    if (!StartCapture(m_width, m_height, m_fps, m_format)) {
        LogError("Failed to restart capture during reconnect");
        return false;
    }

    LogInfo("Camera reconnection successful!");
    return true;
}

std::string CameraManager::GetCameraName(int index) const {
    if (index >= 0 && index < (int)m_cameraNames.size()) {
        return m_cameraNames[index];
    }
    return "";
}

#endif // _WIN32
