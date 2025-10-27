#include "xr_session.h"
#include "logger.h"

#include <dxgi.h>
#include <d3d11_1.h>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

#define XR_CHECK(call, msg) \
    { \
        XrResult result = call; \
        if (XR_FAILED(result)) { \
            LogError("%s failed: %d", msg, result); \
            return false; \
        } \
    }

XRSession::XRSession() {
}

XRSession::~XRSession() {
    Shutdown();
}

bool XRSession::Initialize() {
    LogInfo("Initializing OpenXR session...");

    if (!CreateInstance()) return false;
    if (!CreateSystem()) return false;
    if (!CreateD3D11Device()) return false;
    if (!CreateSession()) return false;
    if (!CreateReferenceSpace()) return false;
    if (!CreateSwapchains()) return false;

    m_initialized = true;
    LogInfo("OpenXR session initialized successfully");
    return true;
}

void XRSession::Shutdown() {
    if (!m_initialized) return;

    LogInfo("Shutting down OpenXR session...");

    DestroySwapchains();

    if (m_appSpace != XR_NULL_HANDLE) {
        xrDestroySpace(m_appSpace);
        m_appSpace = XR_NULL_HANDLE;
    }

    if (m_session != XR_NULL_HANDLE) {
        xrDestroySession(m_session);
        m_session = XR_NULL_HANDLE;
    }

    if (m_d3dContext) {
        m_d3dContext->Release();
        m_d3dContext = nullptr;
    }

    if (m_d3dDevice) {
        m_d3dDevice->Release();
        m_d3dDevice = nullptr;
    }

    if (m_instance != XR_NULL_HANDLE) {
        xrDestroyInstance(m_instance);
        m_instance = XR_NULL_HANDLE;
    }

    m_initialized = false;
}

bool XRSession::CreateInstance() {
    // First, enumerate available extensions to check if D3D11 is supported
    uint32_t extensionCount = 0;
    xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr);

    std::vector<XrExtensionProperties> extensions(extensionCount, {XR_TYPE_EXTENSION_PROPERTIES});
    xrEnumerateInstanceExtensionProperties(nullptr, extensionCount, &extensionCount, extensions.data());

    LogDebug("Available OpenXR extensions:");
    bool d3d11Supported = false;
    bool debugUtilsSupported = false;
    for (const auto& ext : extensions) {
        LogDebug("  - %s", ext.extensionName);
        if (strcmp(ext.extensionName, XR_KHR_D3D11_ENABLE_EXTENSION_NAME) == 0) {
            d3d11Supported = true;
        }
        if (strcmp(ext.extensionName, XR_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0) {
            debugUtilsSupported = true;
        }
    }

    if (!d3d11Supported) {
        LogError("Required extension %s is not supported", XR_KHR_D3D11_ENABLE_EXTENSION_NAME);
        return false;
    }

    XrInstanceCreateInfo createInfo{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(createInfo.applicationInfo.applicationName, "VR Passthrough");
    createInfo.applicationInfo.applicationVersion = 1;
    strcpy_s(createInfo.applicationInfo.engineName, "Custom");
    createInfo.applicationInfo.engineVersion = 1;
    // Request OpenXR 1.0 for maximum compatibility with all runtimes
    createInfo.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);

    // Enable required extensions
    std::vector<const char*> enabledExtensions;
    enabledExtensions.push_back(XR_KHR_D3D11_ENABLE_EXTENSION_NAME);
    if (debugUtilsSupported) {
        enabledExtensions.push_back(XR_EXT_DEBUG_UTILS_EXTENSION_NAME);
        LogInfo("Enabling debug utils for detailed error reporting");
    }

    createInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExtensions.size());
    createInfo.enabledExtensionNames = enabledExtensions.data();

    LogInfo("Creating OpenXR instance with API version: 1.0.0 (for compatibility)");
    LogInfo("Requesting extension: %s", XR_KHR_D3D11_ENABLE_EXTENSION_NAME);

    XrResult result = xrCreateInstance(&createInfo, &m_instance);
    if (XR_FAILED(result)) {
        LogError("xrCreateInstance failed with error code: %d", result);

        // Try to get more info about available API layers
        uint32_t layerCount = 0;
        xrEnumerateApiLayerProperties(0, &layerCount, nullptr);
        if (layerCount > 0) {
            std::vector<XrApiLayerProperties> layers(layerCount, {XR_TYPE_API_LAYER_PROPERTIES});
            xrEnumerateApiLayerProperties(layerCount, &layerCount, layers.data());
            LogInfo("Available API layers:");
            for (const auto& layer : layers) {
                LogInfo("  - %s: %s", layer.layerName, layer.description);
            }
        }

        return false;
    }

    LogInfo("OpenXR instance created successfully");
    return true;
}

bool XRSession::CreateSystem() {
    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;

    XR_CHECK(xrGetSystem(m_instance, &systemInfo, &m_systemId), "xrGetSystem");

    // Get view configuration
    uint32_t viewCount;
    XR_CHECK(xrEnumerateViewConfigurationViews(m_instance, m_systemId, m_viewConfigType,
                                                0, &viewCount, nullptr),
             "xrEnumerateViewConfigurationViews (count)");

    m_viewConfigs.resize(viewCount, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    XR_CHECK(xrEnumerateViewConfigurationViews(m_instance, m_systemId, m_viewConfigType,
                                                viewCount, &viewCount, m_viewConfigs.data()),
             "xrEnumerateViewConfigurationViews");

    LogInfo("OpenXR system found: %d views", viewCount);
    return true;
}

bool XRSession::CreateD3D11Device() {
    // Get D3D11 adapter for the XR system
    XrGraphicsRequirementsD3D11KHR graphicsReq{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};

    PFN_xrGetD3D11GraphicsRequirementsKHR pfnGetD3D11GraphicsRequirementsKHR = nullptr;
    xrGetInstanceProcAddr(m_instance, "xrGetD3D11GraphicsRequirementsKHR",
                          (PFN_xrVoidFunction*)&pfnGetD3D11GraphicsRequirementsKHR);

    if (pfnGetD3D11GraphicsRequirementsKHR) {
        XR_CHECK(pfnGetD3D11GraphicsRequirementsKHR(m_instance, m_systemId, &graphicsReq),
                 "xrGetD3D11GraphicsRequirementsKHR");
    }

    // Create D3D11 device
    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0
    };

    UINT createDeviceFlags = 0;
#ifdef _DEBUG
    createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    HRESULT hr = D3D11CreateDevice(
        nullptr,  // Use default adapter
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createDeviceFlags,
        featureLevels,
        _countof(featureLevels),
        D3D11_SDK_VERSION,
        &m_d3dDevice,
        nullptr,
        &m_d3dContext
    );

    if (FAILED(hr)) {
        LogError("Failed to create D3D11 device: 0x%08X", hr);
        return false;
    }

    LogInfo("D3D11 device created");
    return true;
}

bool XRSession::CreateSession() {
    XrGraphicsBindingD3D11KHR graphicsBinding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    graphicsBinding.device = m_d3dDevice;

    XrSessionCreateInfo createInfo{XR_TYPE_SESSION_CREATE_INFO};
    createInfo.next = &graphicsBinding;
    createInfo.systemId = m_systemId;

    XR_CHECK(xrCreateSession(m_instance, &createInfo, &m_session), "xrCreateSession");

    LogInfo("OpenXR session created");
    return true;
}

bool XRSession::CreateReferenceSpace() {
    XrReferenceSpaceCreateInfo createInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    // Use VIEW space instead of LOCAL - VIEW doesn't require positional tracking
    // This is needed for costume/passthrough use without base stations
    createInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    createInfo.poseInReferenceSpace = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};

    XR_CHECK(xrCreateReferenceSpace(m_session, &createInfo, &m_appSpace),
             "xrCreateReferenceSpace");

    LogInfo("Reference space created (VIEW - no tracking required)");
    return true;
}

bool XRSession::CreateSwapchains() {
    // Query supported swapchain formats
    uint32_t formatCount;
    XR_CHECK(xrEnumerateSwapchainFormats(m_session, 0, &formatCount, nullptr),
             "xrEnumerateSwapchainFormats (count)");

    std::vector<int64_t> formats(formatCount);
    XR_CHECK(xrEnumerateSwapchainFormats(m_session, formatCount, &formatCount, formats.data()),
             "xrEnumerateSwapchainFormats");

    // Find a suitable format (prefer R8G8B8A8_UNORM or B8G8R8A8_UNORM)
    int64_t selectedFormat = 0;
    for (int64_t format : formats) {
        if (format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM) {
            selectedFormat = format;
            break;
        }
    }

    if (selectedFormat == 0) {
        // Just use the first available format
        selectedFormat = formats[0];
        LogWarning("Preferred format not available, using format: %lld", selectedFormat);
    } else {
        LogInfo("Using swapchain format: %lld", selectedFormat);
    }

    // Store the selected format
    m_swapchainFormat = selectedFormat;

    // Create swapchains for each eye
    for (int eye = 0; eye < 2; eye++) {
        SwapchainInfo& swapchain = m_swapchains[eye];
        const XrViewConfigurationView& viewConfig = m_viewConfigs[eye];

        swapchain.width = viewConfig.recommendedImageRectWidth;
        swapchain.height = viewConfig.recommendedImageRectHeight;

        XrSwapchainCreateInfo createInfo{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        createInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        createInfo.format = selectedFormat;
        createInfo.sampleCount = 1;
        createInfo.width = swapchain.width;
        createInfo.height = swapchain.height;
        createInfo.faceCount = 1;
        createInfo.arraySize = 1;
        createInfo.mipCount = 1;

        XR_CHECK(xrCreateSwapchain(m_session, &createInfo, &swapchain.handle),
                 "xrCreateSwapchain");

        // Enumerate swapchain images
        uint32_t imageCount;
        XR_CHECK(xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr),
                 "xrEnumerateSwapchainImages (count)");

        swapchain.images.resize(imageCount, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        XR_CHECK(xrEnumerateSwapchainImages(swapchain.handle, imageCount, &imageCount,
                                            reinterpret_cast<XrSwapchainImageBaseHeader*>(swapchain.images.data())),
                 "xrEnumerateSwapchainImages");

        // Create RTVs for each swapchain image (reuse pattern from OpenXR example)
        // RTVs are created ONCE and reused for the entire application lifetime
        swapchain.rtvs.resize(imageCount);
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc = {};
        rtvDesc.Format = (DXGI_FORMAT)m_swapchainFormat;
        rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;

        for (uint32_t i = 0; i < imageCount; i++) {
            HRESULT hr = m_d3dDevice->CreateRenderTargetView(
                swapchain.images[i].texture,
                &rtvDesc,
                &swapchain.rtvs[i]
            );
            if (FAILED(hr)) {
                LogError("Failed to create RTV for swapchain %d image %d: 0x%08X", eye, i, hr);
                return false;
            }
        }

        LogInfo("Swapchain %d created: %dx%d, %d images (with %d pre-created RTVs)",
                eye, swapchain.width, swapchain.height, imageCount, imageCount);
    }

    // Initialize views
    m_views.resize(2, {XR_TYPE_VIEW});

    return true;
}

void XRSession::DestroySwapchains() {
    for (int eye = 0; eye < 2; eye++) {
        // Release all RTVs first
        for (auto rtv : m_swapchains[eye].rtvs) {
            if (rtv) {
                rtv->Release();
            }
        }
        m_swapchains[eye].rtvs.clear();

        // Then destroy the swapchain
        if (m_swapchains[eye].handle != XR_NULL_HANDLE) {
            xrDestroySwapchain(m_swapchains[eye].handle);
            m_swapchains[eye].handle = XR_NULL_HANDLE;
        }
        m_swapchains[eye].images.clear();
    }
}

bool XRSession::PollEvents(bool& exitRequested, bool& sessionRunning) {
    exitRequested = false;
    sessionRunning = (m_sessionState == XR_SESSION_STATE_SYNCHRONIZED ||
                      m_sessionState == XR_SESSION_STATE_VISIBLE ||
                      m_sessionState == XR_SESSION_STATE_FOCUSED);

    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(m_instance, &event) == XR_SUCCESS) {
        switch (event.type) {
            case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: {
                XrEventDataSessionStateChanged* stateEvent =
                    reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
                m_sessionState = stateEvent->state;

                LogInfo("Session state changed: %d", m_sessionState);

                switch (m_sessionState) {
                    case XR_SESSION_STATE_READY: {
                        XrSessionBeginInfo beginInfo{XR_TYPE_SESSION_BEGIN_INFO};
                        beginInfo.primaryViewConfigurationType = m_viewConfigType;
                        XR_CHECK(xrBeginSession(m_session, &beginInfo), "xrBeginSession");
                        m_sessionBegun = true;
                        LogInfo("Session begun - frame loop must now run continuously");
                        break;
                    }
                    case XR_SESSION_STATE_STOPPING:
                        XR_CHECK(xrEndSession(m_session), "xrEndSession");
                        m_sessionBegun = false;
                        break;
                    case XR_SESSION_STATE_EXITING:
                    case XR_SESSION_STATE_LOSS_PENDING:
                        exitRequested = true;
                        break;
                }
                break;
            }
            case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
                exitRequested = true;
                break;
        }

        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }

    sessionRunning = (m_sessionState == XR_SESSION_STATE_SYNCHRONIZED ||
                      m_sessionState == XR_SESSION_STATE_VISIBLE ||
                      m_sessionState == XR_SESSION_STATE_FOCUSED);

    return true;
}

XrTime XRSession::WaitFrame() {
    XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
    XrResult result = xrWaitFrame(m_session, &waitInfo, &m_frameState);

    static int waitCount = 0;
    waitCount++;
    if (waitCount <= 5) {
        LogInfo("WaitFrame %d: result=%d, shouldRender=%s, predictedDisplayTime=%lld",
                waitCount, result, m_frameState.shouldRender ? "TRUE" : "FALSE",
                m_frameState.predictedDisplayTime);
    }

    return m_frameState.predictedDisplayTime;
}

bool XRSession::BeginFrame() {
    XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO};
    XrResult result = xrBeginFrame(m_session, &beginInfo);

    if (XR_FAILED(result)) {
        LogError("xrBeginFrame failed: %d", result);
        return false;
    }

    m_frameStarted = true;

    static int frameCount = 0;
    frameCount++;
    if (frameCount <= 5) {
        LogInfo("BeginFrame %d: shouldRender = %s", frameCount, m_frameState.shouldRender ? "TRUE" : "FALSE");
    }

    return m_frameState.shouldRender;
}

void XRSession::EndFrame(XrTime displayTime) {
    if (!m_frameStarted) return;

    // Locate views
    XrViewLocateInfo locateInfo{XR_TYPE_VIEW_LOCATE_INFO};
    locateInfo.viewConfigurationType = m_viewConfigType;
    locateInfo.displayTime = displayTime;
    locateInfo.space = m_appSpace;

    XrViewState viewState{XR_TYPE_VIEW_STATE};
    uint32_t viewCount = static_cast<uint32_t>(m_views.size());
    XrResult viewResult = xrLocateViews(m_session, &locateInfo, &viewState, viewCount, &viewCount, m_views.data());

    static int viewLogCount = 0;
    viewLogCount++;
    if (viewLogCount <= 5) {
        LogInfo("xrLocateViews: result=%d, viewStateFlags=0x%08X",
                viewResult, viewState.viewStateFlags);
    }

    // Prepare projection layers
    std::vector<XrCompositionLayerProjectionView> projectionViews(2);
    for (int eye = 0; eye < 2; eye++) {
        projectionViews[eye] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        projectionViews[eye].pose = m_views[eye].pose;
        projectionViews[eye].fov = m_views[eye].fov;
        projectionViews[eye].subImage.swapchain = m_swapchains[eye].handle;
        projectionViews[eye].subImage.imageRect.offset = {0, 0};
        projectionViews[eye].subImage.imageRect.extent = {m_swapchains[eye].width, m_swapchains[eye].height};
    }

    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = m_appSpace;
    layer.viewCount = 2;
    layer.views = projectionViews.data();

    const XrCompositionLayerBaseHeader* layers[] = {
        reinterpret_cast<XrCompositionLayerBaseHeader*>(&layer)
    };

    XrFrameEndInfo endInfo{XR_TYPE_FRAME_END_INFO};
    endInfo.displayTime = displayTime;
    endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    // FORCE: Always submit layers, ignore shouldRender (for no-tracking costume mode)
    endInfo.layerCount = 1;  // Was: m_frameState.shouldRender ? 1 : 0
    endInfo.layers = layers; // Was: m_frameState.shouldRender ? layers : nullptr

    static int endFrameCount = 0;
    endFrameCount++;
    if (endFrameCount <= 5) {
        LogInfo("EndFrame %d: submitting %d layers (shouldRender=%s)",
                endFrameCount, endInfo.layerCount, m_frameState.shouldRender ? "TRUE" : "FALSE");
    }

    XrResult result = xrEndFrame(m_session, &endInfo);

    if (XR_FAILED(result)) {
        LogError("xrEndFrame FAILED: result=%d", result);
    } else if (endFrameCount <= 5) {
        LogInfo("xrEndFrame succeeded: result=%d", result);
    }

    m_frameStarted = false;
}

int XRSession::AcquireSwapchainImage(int eyeIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return -1;

    XrSwapchainImageAcquireInfo acquireInfo{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    uint32_t imageIndex;
    XrResult result = xrAcquireSwapchainImage(m_swapchains[eyeIndex].handle, &acquireInfo, &imageIndex);

    if (XR_FAILED(result)) {
        LogError("xrAcquireSwapchainImage failed for eye %d: %d", eyeIndex, result);
        return -1;
    }

    XrSwapchainImageWaitInfo waitInfo{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    waitInfo.timeout = XR_INFINITE_DURATION;
    xrWaitSwapchainImage(m_swapchains[eyeIndex].handle, &waitInfo);

    m_swapchains[eyeIndex].acquiredIndex = imageIndex;
    return imageIndex;
}

void XRSession::ReleaseSwapchainImage(int eyeIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return;

    XrSwapchainImageReleaseInfo releaseInfo{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(m_swapchains[eyeIndex].handle, &releaseInfo);
}

ID3D11Texture2D* XRSession::GetSwapchainTexture(int eyeIndex, int imageIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return nullptr;
    if (imageIndex < 0 || imageIndex >= (int)m_swapchains[eyeIndex].images.size()) return nullptr;

    return m_swapchains[eyeIndex].images[imageIndex].texture;
}

ID3D11RenderTargetView* XRSession::GetSwapchainRTV(int eyeIndex, int imageIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return nullptr;
    if (imageIndex < 0 || imageIndex >= (int)m_swapchains[eyeIndex].rtvs.size()) return nullptr;

    return m_swapchains[eyeIndex].rtvs[imageIndex];
}

void XRSession::GetSwapchainDimensions(int& width, int& height) const {
    width = m_swapchains[0].width;
    height = m_swapchains[0].height;
}
