#include "openvr_session.h"
#include "logger.h"

#include <d3d11_1.h>
#include <dxgi.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

OpenVRSession::OpenVRSession() {
}

OpenVRSession::~OpenVRSession() {
    Shutdown();
}

bool OpenVRSession::Initialize() {
    LogInfo("Initializing OpenVR session...");

    // Initialize OpenVR
    vr::EVRInitError error = vr::VRInitError_None;
    m_vrSystem = vr::VR_Init(&error, vr::VRApplication_Scene);

    if (error != vr::VRInitError_None) {
        LogError("Failed to initialize OpenVR: %s", vr::VR_GetVRInitErrorAsEnglishDescription(error));
        return false;
    }

    if (!m_vrSystem) {
        LogError("VR_Init returned null system pointer");
        return false;
    }

    LogInfo("OpenVR initialized successfully");

    // Get compositor interface
    m_vrCompositor = vr::VRCompositor();
    if (!m_vrCompositor) {
        LogError("Failed to get VR Compositor interface");
        return false;
    }

    LogInfo("VR Compositor interface acquired");

    // Get recommended render target size
    uint32_t width, height;
    m_vrSystem->GetRecommendedRenderTargetSize(&width, &height);
    LogInfo("Recommended render target size: %dx%d", width, height);

    // Create D3D11 device
    if (!CreateD3D11Device()) {
        return false;
    }

    // Create eye render targets
    if (!CreateEyeTextures()) {
        return false;
    }

    // Set explicit timing mode for better control over frame pacing
    m_vrCompositor->SetExplicitTimingMode(vr::VRCompositorTimingMode_Explicit_ApplicationPerformsPostPresentHandoff);

    m_initialized = true;
    LogInfo("OpenVR session initialized successfully");
    return true;
}

void OpenVRSession::Shutdown() {
    if (!m_initialized) return;

    LogInfo("Shutting down OpenVR session...");

    DestroyEyeTextures();

    if (m_d3dContext) {
        m_d3dContext->Release();
        m_d3dContext = nullptr;
    }

    if (m_d3dDevice) {
        m_d3dDevice->Release();
        m_d3dDevice = nullptr;
    }

    if (m_vrSystem) {
        vr::VR_Shutdown();
        m_vrSystem = nullptr;
        m_vrCompositor = nullptr;
    }

    m_initialized = false;
    LogInfo("OpenVR session shut down");
}

bool OpenVRSession::CreateD3D11Device() {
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

bool OpenVRSession::CreateEyeTextures() {
    uint32_t width, height;
    GetRecommendedRenderTargetSize(width, height);

    // Create texture for each eye
    for (int eye = 0; eye < 2; eye++) {
        m_eyeTargets[eye].width = width;
        m_eyeTargets[eye].height = height;

        D3D11_TEXTURE2D_DESC texDesc = {};
        texDesc.Width = width;
        texDesc.Height = height;
        texDesc.MipLevels = 1;
        texDesc.ArraySize = 1;
        texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        texDesc.SampleDesc.Count = 1;
        texDesc.Usage = D3D11_USAGE_DEFAULT;
        texDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        texDesc.CPUAccessFlags = 0;
        texDesc.MiscFlags = 0;

        HRESULT hr = m_d3dDevice->CreateTexture2D(&texDesc, nullptr, &m_eyeTargets[eye].texture);
        if (FAILED(hr)) {
            LogError("Failed to create eye texture %d: 0x%08X", eye, hr);
            return false;
        }

        // Create render target view
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc = {};
        rtvDesc.Format = texDesc.Format;
        rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;

        hr = m_d3dDevice->CreateRenderTargetView(m_eyeTargets[eye].texture, &rtvDesc, &m_eyeTargets[eye].rtv);
        if (FAILED(hr)) {
            LogError("Failed to create RTV for eye %d: 0x%08X", eye, hr);
            return false;
        }
    }

    LogInfo("Eye render targets created: %dx%d per eye", width, height);
    return true;
}

void OpenVRSession::DestroyEyeTextures() {
    for (int eye = 0; eye < 2; eye++) {
        if (m_eyeTargets[eye].rtv) {
            m_eyeTargets[eye].rtv->Release();
            m_eyeTargets[eye].rtv = nullptr;
        }
        if (m_eyeTargets[eye].texture) {
            m_eyeTargets[eye].texture->Release();
            m_eyeTargets[eye].texture = nullptr;
        }
    }
}

bool OpenVRSession::PollEvents(bool& exitRequested) {
    exitRequested = false;

    if (!m_vrSystem) return false;

    vr::VREvent_t event;
    while (m_vrSystem->PollNextEvent(&event, sizeof(event))) {
        switch (event.eventType) {
            case vr::VREvent_Quit:
                LogInfo("VR system requested quit");
                exitRequested = true;
                m_vrSystem->AcknowledgeQuit_Exiting();
                break;

            case vr::VREvent_ProcessQuit:
                LogInfo("VR process quit requested");
                exitRequested = true;
                break;

            case vr::VREvent_TrackedDeviceActivated:
                LogInfo("Device %d activated", event.trackedDeviceIndex);
                break;

            case vr::VREvent_TrackedDeviceDeactivated:
                LogInfo("Device %d deactivated", event.trackedDeviceIndex);
                break;
        }
    }

    return true;
}

void OpenVRSession::WaitGetPoses() {
    if (!m_vrCompositor) return;

    // Wait for compositor to be ready for next frame
    m_vrCompositor->WaitGetPoses(m_trackedPoses, vr::k_unMaxTrackedDeviceCount, nullptr, 0);
}

ID3D11RenderTargetView* OpenVRSession::GetEyeRenderTarget(int eyeIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return nullptr;
    return m_eyeTargets[eyeIndex].rtv;
}

ID3D11Texture2D* OpenVRSession::GetEyeTexture(int eyeIndex) {
    if (eyeIndex < 0 || eyeIndex >= 2) return nullptr;
    return m_eyeTargets[eyeIndex].texture;
}

void OpenVRSession::SubmitFrames(ID3D11Texture2D* leftEyeTexture, ID3D11Texture2D* rightEyeTexture) {
    if (!m_vrCompositor) return;

    // Submit left eye
    if (leftEyeTexture) {
        vr::Texture_t texture = { leftEyeTexture, vr::TextureType_DirectX, vr::ColorSpace_Auto };
        vr::EVRCompositorError error = m_vrCompositor->Submit(vr::Eye_Left, &texture);

        static int leftLogCount = 0;
        leftLogCount++;
        if (leftLogCount <= 3) {
            if (error != vr::VRCompositorError_None) {
                LogError("Left eye submit failed: %d", error);
            } else {
                LogInfo("Left eye submitted successfully (frame %d)", leftLogCount);
            }
        }
    }

    // Submit right eye
    if (rightEyeTexture) {
        vr::Texture_t texture = { rightEyeTexture, vr::TextureType_DirectX, vr::ColorSpace_Auto };
        vr::EVRCompositorError error = m_vrCompositor->Submit(vr::Eye_Right, &texture);

        static int rightLogCount = 0;
        rightLogCount++;
        if (rightLogCount <= 3) {
            if (error != vr::VRCompositorError_None) {
                LogError("Right eye submit failed: %d", error);
            } else {
                LogInfo("Right eye submitted successfully (frame %d)", rightLogCount);
            }
        }
    }

    // Post-present handoff (required for explicit timing mode)
    m_vrCompositor->PostPresentHandoff();
}

void OpenVRSession::GetRecommendedRenderTargetSize(uint32_t& width, uint32_t& height) const {
    if (m_vrSystem) {
        m_vrSystem->GetRecommendedRenderTargetSize(&width, &height);
    } else {
        width = 1512;  // Fallback for Bigscreen Beyond
        height = 1512;
    }
}
