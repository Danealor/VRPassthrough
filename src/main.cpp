#include "config.h"
#include "logger.h"
#include "camera_manager.h"
#include "openvr_session.h"
#include "frame_processor.h"
#include "debug_ui.h"

#include <iostream>
#include <thread>
#include <chrono>
#include <d3d11.h>
#include <d3dcompiler.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "d3dcompiler.lib")

// Windows CRT Memory Leak Detection
#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC
#include <stdlib.h>
#include <crtdbg.h>
#endif

// Simple shaders for full-screen camera texture rendering
const char* g_vertexShaderCode = R"(
struct VSOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOutput main(uint vertexID : SV_VertexID) {
    VSOutput output;
    // Generate fullscreen triangle from vertex ID
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    output.uv = uv;
    return output;
}
)";

const char* g_pixelShaderCode = R"(
cbuffer RotationConstants : register(b0) {
    int rotationDegrees;  // 0, 90, 180, or 270
    int3 padding;
};

Texture2D<float4> CameraTexture : register(t0);
SamplerState Sampler : register(s0);

struct PSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PSInput input) : SV_TARGET {
    float2 uv = input.uv;

    // Apply rotation by transforming UV coordinates
    if (rotationDegrees == 90) {
        // 90° clockwise: rotate coordinates
        uv = float2(1.0 - input.uv.y, input.uv.x);
    } else if (rotationDegrees == 180) {
        // 180°: flip both axes
        uv = float2(1.0 - input.uv.x, 1.0 - input.uv.y);
    } else if (rotationDegrees == 270) {
        // 270° clockwise (90° counter-clockwise)
        uv = float2(input.uv.y, 1.0 - input.uv.x);
    }
    // else 0° or invalid: use original uv

    // Sample camera texture with rotated UVs
    return CameraTexture.Sample(Sampler, uv);
}
)";

int main(int argc, char* argv[]) {
    // Enable Windows CRT memory leak detection
#ifdef _DEBUG
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG | _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDOUT);
    std::cout << "[DEBUG] CRT Memory Leak Detection ENABLED" << std::endl;
#else
    std::cout << "[RELEASE] Building Debug configuration for memory leak detection..." << std::endl;
#endif

    try {
        std::cout << "VR Passthrough Standalone v1.0.0" << std::endl;
        std::cout << "=================================" << std::endl;
        std::cout << std::endl;

        // Load configuration
        AppConfig config;
        if (!config.LoadFromFile("config.ini")) {
            std::cerr << "WARNING: Failed to load config.ini, using defaults" << std::endl;
        }

        // Validate configuration
        if (!config.Validate()) {
            std::cerr << "ERROR: Invalid configuration" << std::endl;
            return -1;
        }

        // Print configuration
        config.Print();

        std::cout << "DEBUG: About to get Logger instance..." << std::endl;
        std::cout.flush();

        Logger& logger = Logger::Instance();

        std::cout << "DEBUG: Got Logger instance, about to initialize..." << std::endl;
        std::cout.flush();

        // Initialize logger
        logger.Initialize(config.consoleOutput, config.fileOutput,
                          config.logPath, config.debugLogging);

        std::cout << "DEBUG: Logger initialized successfully" << std::endl;
        std::cout.flush();

        LogInfo("VR Passthrough Standalone starting...");

        // Initialize COM for WIC (Windows Imaging Component) MJPEG decoding
        HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(comHr)) {
            LogError("Failed to initialize COM: 0x%08X", comHr);
            return -1;
        }
        LogInfo("COM initialized for MJPEG decoding");

        // Initialize OpenVR session
        OpenVRSession vrSession;
        LogInfo("Initializing OpenVR session...");
        if (!vrSession.Initialize()) {
            LogError("Failed to initialize OpenVR session");
            CoUninitialize();
            return -1;
        }

        // Get D3D11 device from VR session
        ID3D11Device* device = vrSession.GetDevice();
        ID3D11DeviceContext* context = vrSession.GetContext();
        if (!device || !context) {
            LogError("Failed to get D3D11 device/context from VR session");
            return -1;
        }

        // Compile simple rendering shaders
        LogInfo("Compiling test shaders...");
        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errorBlob = nullptr;

        HRESULT hr = D3DCompile(g_vertexShaderCode, strlen(g_vertexShaderCode),
                                nullptr, nullptr, nullptr, "main", "vs_5_0",
                                0, 0, &vsBlob, &errorBlob);
        if (FAILED(hr)) {
            if (errorBlob) {
                LogError("VS compile error: %s", (char*)errorBlob->GetBufferPointer());
                errorBlob->Release();
            }
            return -1;
        }

        hr = D3DCompile(g_pixelShaderCode, strlen(g_pixelShaderCode),
                       nullptr, nullptr, nullptr, "main", "ps_5_0",
                       0, 0, &psBlob, &errorBlob);
        if (FAILED(hr)) {
            if (errorBlob) {
                LogError("PS compile error: %s", (char*)errorBlob->GetBufferPointer());
                errorBlob->Release();
            }
            return -1;
        }

        ID3D11VertexShader* vertexShader = nullptr;
        ID3D11PixelShader* pixelShader = nullptr;

        device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                                  nullptr, &vertexShader);
        device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                 nullptr, &pixelShader);

        vsBlob->Release();
        psBlob->Release();

        // Create sampler state for texture sampling
        ID3D11SamplerState* samplerState = nullptr;
        D3D11_SAMPLER_DESC samplerDesc = {};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.MaxAnisotropy = 1;
        samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        samplerDesc.MinLOD = 0;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;

        device->CreateSamplerState(&samplerDesc, &samplerState);

        // Create constant buffer for rotation
        ID3D11Buffer* rotationConstantBuffer = nullptr;
        D3D11_BUFFER_DESC cbDesc = {};
        cbDesc.ByteWidth = 16;  // int4 (int + padding)
        cbDesc.Usage = D3D11_USAGE_IMMUTABLE;
        cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

        struct RotationConstants {
            int rotationDegrees;
            int padding[3];
        } rotationData;
        rotationData.rotationDegrees = config.rotation;
        rotationData.padding[0] = rotationData.padding[1] = rotationData.padding[2] = 0;

        D3D11_SUBRESOURCE_DATA cbData = {};
        cbData.pSysMem = &rotationData;

        device->CreateBuffer(&cbDesc, &cbData, &rotationConstantBuffer);

        LogInfo("Test shaders and sampler compiled successfully (rotation=%d°)", config.rotation);

        // Initialize frame processor
        FrameProcessor processor;
        LogInfo("Initializing frame processor...");
        DXGI_FORMAT swapchainFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // Match OpenVR eye texture format
        if (!processor.Initialize(device, context,
                                 config.cameraWidth, config.cameraHeight,
                                 config.rotation, swapchainFormat)) {
            LogError("Failed to initialize frame processor");
            return -1;
        }

        // Initialize camera manager
        CameraManager cameraManager(&processor);

        LogInfo("Enumerating cameras...");
        if (!cameraManager.EnumerateCameras(config.cameraNameFilter)) {
            LogError("Failed to enumerate cameras matching '%s'",
                     config.cameraNameFilter.c_str());
            return -1;
        }

        LogInfo("Left camera: %s", cameraManager.GetCameraName(0).c_str());
        LogInfo("Right camera: %s", cameraManager.GetCameraName(1).c_str());

        LogInfo("Starting camera capture...");
        if (!cameraManager.StartCapture(config.cameraWidth, config.cameraHeight,
                                         config.cameraFPS, config.cameraFormat)) {
            LogError("Failed to start camera capture");
            return -1;
        }

        // Initialize debug UI
        DebugUI debugUI;
        if (config.debugOverlay) {
            if (!debugUI.Initialize(device, context)) {
                LogWarning("Failed to initialize debug UI overlay");
            }
        }

        LogInfo("All systems initialized successfully!");
        LogInfo("Starting VR render loop...");

        // Get eye render target size
        uint32_t eyeWidth, eyeHeight;
        vrSession.GetRecommendedRenderTargetSize(eyeWidth, eyeHeight);
        LogInfo("Eye render target size: %dx%d", eyeWidth, eyeHeight);

        // FPS tracking
        auto lastFPSTime = std::chrono::high_resolution_clock::now();
        int frameCounter = 0;
        float currentFPS = 0.0f;

        // Main render loop
        bool exitRequested = false;

        while (!exitRequested) {
            // Calculate FPS
            frameCounter++;
            auto now = std::chrono::high_resolution_clock::now();
            auto elapsed = std::chrono::duration<float>(now - lastFPSTime).count();
            if (elapsed >= 1.0f) {  // Update FPS every second
                currentFPS = frameCounter / elapsed;
                frameCounter = 0;
                lastFPSTime = now;
            }

            // Poll VR events
            if (!vrSession.PollEvents(exitRequested)) {
                LogWarning("PollEvents failed");
                break;
            }

            // Wait for compositor to be ready for next frame
            vrSession.WaitGetPoses();

            // Get eye textures directly (no GetResource/Release needed - more efficient!)
            ID3D11Texture2D* leftEyeTexture = vrSession.GetEyeTexture(0);
            ID3D11Texture2D* rightEyeTexture = vrSession.GetEyeTexture(1);

            if (leftEyeTexture && rightEyeTexture) {
                // Process camera frames (upload and convert to RGBA if needed)
                // For MJPEG: UploadFrameData decodes directly to RGBA (no conversion needed)
                // For YUY2: UploadFrameData stages data, then ConvertYUY2ToRGBA converts it
                bool isYUY2 = (config.cameraFormat == "YUY2");

                if (processor.UploadFrameData(0)) {
                    if (isYUY2) {
                        processor.ConvertYUY2ToRGBA(0);
                    }
                }
                if (processor.UploadFrameData(1)) {
                    if (isYUY2) {
                        processor.ConvertYUY2ToRGBA(1);
                    }
                }

                // Get camera texture SRVs (swap if configured)
                int leftCameraIndex = config.swapEyes ? 1 : 0;
                int rightCameraIndex = config.swapEyes ? 0 : 1;
                ID3D11ShaderResourceView* leftCameraSRV = processor.GetCameraTextureSRV(leftCameraIndex);
                ID3D11ShaderResourceView* rightCameraSRV = processor.GetCameraTextureSRV(rightCameraIndex);

                // Get eye render target views
                ID3D11RenderTargetView* leftRTV = vrSession.GetEyeRenderTarget(0);
                ID3D11RenderTargetView* rightRTV = vrSession.GetEyeRenderTarget(1);

                // Get camera stats for overlay
                int camera0Frames, camera1Frames;
                double camera0Latency, camera1Latency;
                processor.GetStats(camera0Frames, camera1Frames, camera0Latency, camera1Latency);

                // Begin ImGui frame (once per frame, renders to both eyes)
                if (config.debugOverlay) {
                    debugUI.BeginFrame((float)eyeWidth, (float)eyeHeight);
                    debugUI.RenderOverlay(currentFPS, camera0Latency, camera1Latency,
                                         camera0Frames, camera1Frames);
                }

                // Render left eye with full-screen scaling
                if (leftCameraSRV && leftRTV) {
                    context->OMSetRenderTargets(1, &leftRTV, nullptr);
                    context->PSSetShaderResources(0, 1, &leftCameraSRV);
                    context->PSSetSamplers(0, 1, &samplerState);
                    context->PSSetConstantBuffers(0, 1, &rotationConstantBuffer);
                    context->VSSetShader(vertexShader, nullptr, 0);
                    context->PSSetShader(pixelShader, nullptr, 0);
                    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

                    // Set viewport
                    D3D11_VIEWPORT viewport = {};
                    viewport.Width = (float)eyeWidth;
                    viewport.Height = (float)eyeHeight;
                    viewport.MinDepth = 0.0f;
                    viewport.MaxDepth = 1.0f;
                    context->RSSetViewports(1, &viewport);

                    context->Draw(3, 0);  // Full-screen triangle

                    // Render debug overlay on left eye
                    if (config.debugOverlay) {
                        debugUI.EndFrame();
                    }
                }

                // Render right eye with full-screen scaling
                if (rightCameraSRV && rightRTV) {
                    context->OMSetRenderTargets(1, &rightRTV, nullptr);
                    context->PSSetShaderResources(0, 1, &rightCameraSRV);
                    context->PSSetSamplers(0, 1, &samplerState);
                    context->PSSetConstantBuffers(0, 1, &rotationConstantBuffer);
                    context->VSSetShader(vertexShader, nullptr, 0);
                    context->PSSetShader(pixelShader, nullptr, 0);
                    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

                    // Set viewport
                    D3D11_VIEWPORT viewport = {};
                    viewport.Width = (float)eyeWidth;
                    viewport.Height = (float)eyeHeight;
                    viewport.MinDepth = 0.0f;
                    viewport.MaxDepth = 1.0f;
                    context->RSSetViewports(1, &viewport);

                    context->Draw(3, 0);  // Full-screen triangle

                    // Render debug overlay on right eye (reuse same draw data)
                    if (config.debugOverlay) {
                        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                    }
                }

                // Unbind resources
                ID3D11ShaderResourceView* nullSRV = nullptr;
                context->PSSetShaderResources(0, 1, &nullSRV);

                // Submit frames to compositor
                vrSession.SubmitFrames(leftEyeTexture, rightEyeTexture);
            }

            // Check if cameras are still running
            if (!cameraManager.IsCapturing()) {
                LogWarning("Cameras stopped capturing");

                if (config.autoReconnect) {
                    LogInfo("Attempting to reconnect cameras in %.1f seconds...",
                            config.reconnectDelay);
                    std::this_thread::sleep_for(
                        std::chrono::milliseconds(static_cast<int>(config.reconnectDelay * 1000)));

                    if (cameraManager.AttemptReconnect()) {
                        LogInfo("Camera reconnection successful");
                    } else {
                        LogError("Camera reconnection failed");
                        break;
                    }
                } else {
                    break;
                }
            }
        }

        LogInfo("Shutting down...");
        cameraManager.StopCapture();

        // Cleanup debug UI
        debugUI.Shutdown();

        // Cleanup resources
        if (rotationConstantBuffer) rotationConstantBuffer->Release();
        if (samplerState) samplerState->Release();
        if (pixelShader) pixelShader->Release();
        if (vertexShader) vertexShader->Release();

        processor.Shutdown();
        vrSession.Shutdown();
        CoUninitialize();  // Cleanup COM
        Logger::Instance().Shutdown();

        return 0;

    } catch (const std::exception& e) {
        std::cerr << "\n========================================" << std::endl;
        std::cerr << "EXCEPTION CAUGHT: " << e.what() << std::endl;
        std::cerr << "========================================\n" << std::endl;
        return -1;
    } catch (...) {
        std::cerr << "\n========================================" << std::endl;
        std::cerr << "UNKNOWN EXCEPTION CAUGHT" << std::endl;
        std::cerr << "========================================\n" << std::endl;
        return -1;
    }
}
