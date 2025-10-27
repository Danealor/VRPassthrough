#include "config.h"
#include "logger.h"
#include "camera_manager.h"
#include "xr_session.h"
#include "frame_processor.h"
#include "debug_ui.h"

#include <iostream>
#include <thread>
#include <chrono>
#include <d3d11.h>
#include <d3dcompiler.h>

#pragma comment(lib, "d3dcompiler.lib")

// Simple shaders for full-screen red quad
const char* g_vertexShaderCode = R"(
struct VSOutput {
    float4 position : SV_POSITION;
};

VSOutput main(uint vertexID : SV_VertexID) {
    VSOutput output;
    // Generate fullscreen triangle from vertex ID
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
)";

const char* g_pixelShaderCode = R"(
float4 main() : SV_TARGET {
    return float4(1, 0, 0, 1); // Solid red
}
)";

int main(int argc, char* argv[]) {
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

        // Initialize XR session
        XRSession xrSession;
        LogInfo("Initializing OpenXR session...");
        if (!xrSession.Initialize()) {
            LogError("Failed to initialize OpenXR session");
            return -1;
        }

        // Get D3D11 device from XR session
        ID3D11Device* device = xrSession.GetDevice();
        ID3D11DeviceContext* context = xrSession.GetContext();
        if (!device || !context) {
            LogError("Failed to get D3D11 device/context from XR session");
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

        LogInfo("Test shaders compiled successfully");

        LogInfo("TEST MODE: Skipping frame processor and camera initialization");

        // Initialize frame processor
        // FrameProcessor processor;
        // LogInfo("Initializing frame processor...");
        // DXGI_FORMAT swapchainFormat = static_cast<DXGI_FORMAT>(xrSession.GetSwapchainFormat());
        // if (!processor.Initialize(device, context,
        //                          config.cameraWidth, config.cameraHeight,
        //                          config.rotation, swapchainFormat)) {
        //     LogError("Failed to initialize frame processor");
        //     return -1;
        // }

        // Initialize camera manager
        // CameraManager cameraManager(&processor);

        // LogInfo("Enumerating cameras...");
        // if (!cameraManager.EnumerateCameras(config.cameraNameFilter)) {
        //     LogError("Failed to enumerate cameras matching '%s'",
        //              config.cameraNameFilter.c_str());
        //     return -1;
        // }

        // LogInfo("Left camera: %s", cameraManager.GetCameraName(0).c_str());
        // LogInfo("Right camera: %s", cameraManager.GetCameraName(1).c_str());

        // LogInfo("Starting camera capture...");
        // if (!cameraManager.StartCapture(config.cameraWidth, config.cameraHeight,
        //                                  config.cameraFPS, config.cameraFormat)) {
        //     LogError("Failed to start camera capture");
        //     return -1;
        // }

        LogInfo("All systems initialized successfully!");
        LogInfo("Starting VR render loop...");

        // Main render loop
        bool exitRequested = false;
        bool sessionRunning = false;

        while (!exitRequested) {
            // Poll XR events
            if (!xrSession.PollEvents(exitRequested, sessionRunning)) {
                LogWarning("PollEvents failed");
                break;
            }

            // Track session state transitions
            static bool wasRunning = false;
            if (sessionRunning && !wasRunning) {
                LogInfo("Session is now running (SYNCHRONIZED/VISIBLE/FOCUSED)");
                wasRunning = true;
            } else if (!sessionRunning && wasRunning) {
                LogInfo("Session is no longer running");
                wasRunning = false;
            }

            // CRITICAL: Only call frame loop after xrBeginSession is called!
            // OpenXR requires continuous WaitFrame/BeginFrame/EndFrame calls
            // even when not rendering, to maintain frame pacing contract
            if (!xrSession.IsSessionBegun()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }

            // Wait for next frame
            XrTime displayTime = xrSession.WaitFrame();
            if (displayTime == 0) {
                LogWarning("WaitFrame failed");
                break;
            }

            // Begin frame - this returns shouldRender flag
            bool shouldRender = xrSession.BeginFrame();

            // ALWAYS acquire swapchains, even if not rendering
            // (OpenXR requires this to maintain proper frame pacing)
            int leftIndex = xrSession.AcquireSwapchainImage(0);
            int rightIndex = xrSession.AcquireSwapchainImage(1);

            // FORCE RENDERING: Ignore shouldRender for no-tracking costume mode
            // (Unity worked with forceFadeOnBadTracking=false, we do the same)
            if (true) {  // Always render, ignore shouldRender
                ID3D11Texture2D* leftEyeTexture = nullptr;
                ID3D11Texture2D* rightEyeTexture = nullptr;

                if (leftIndex >= 0) {
                    leftEyeTexture = xrSession.GetSwapchainTexture(0, leftIndex);
                }
                if (rightIndex >= 0) {
                    rightEyeTexture = xrSession.GetSwapchainTexture(1, rightIndex);
                }

                // TEST: Clear to solid red instead of rendering camera
                if (leftEyeTexture && rightEyeTexture) {
                    ID3D11DeviceContext* ctx = xrSession.GetContext();

                    // Get pre-created RTVs (no longer creating/destroying per frame)
                    ID3D11RenderTargetView* leftRTV = xrSession.GetSwapchainRTV(0, leftIndex);
                    ID3D11RenderTargetView* rightRTV = xrSession.GetSwapchainRTV(1, rightIndex);

                    static int logCount = 0;
                    logCount++;
                    if (logCount <= 3) {
                        LogInfo("Using pre-created RTVs: leftRTV=%p, rightRTV=%p", leftRTV, rightRTV);
                    }

                    if (leftRTV && rightRTV) {
                        // Clear first (required by D3D11 best practices)
                        float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                        ctx->ClearRenderTargetView(leftRTV, black);
                        ctx->ClearRenderTargetView(rightRTV, black);

                        // Render full-screen red quad to both eyes
                        D3D11_VIEWPORT viewport = {0.0f, 0.0f, 4028.0f, 4028.0f, 0.0f, 1.0f};

                        // Render left eye
                        ctx->OMSetRenderTargets(1, &leftRTV, nullptr);
                        ctx->RSSetViewports(1, &viewport);
                        ctx->VSSetShader(vertexShader, nullptr, 0);
                        ctx->PSSetShader(pixelShader, nullptr, 0);
                        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                        ctx->Draw(3, 0);  // Draw fullscreen triangle

                        // Render right eye
                        ctx->OMSetRenderTargets(1, &rightRTV, nullptr);
                        ctx->Draw(3, 0);

                        // Unbind render targets before release
                        ID3D11RenderTargetView* nullRTV = nullptr;
                        ctx->OMSetRenderTargets(1, &nullRTV, nullptr);

                        // Flush GPU commands
                        ctx->Flush();

                        static bool logged = false;
                        if (!logged) {
                            LogInfo("TEST: Rendering full-screen red quad with pre-created RTVs");
                            logged = true;
                        }
                    }

                    LogDebug("F");

                    // processor.RenderToSwapchain(leftEyeTexture, rightEyeTexture);
                }
            }

            // ALWAYS release swapchain images (even if we didn't render)
            if (leftIndex >= 0) xrSession.ReleaseSwapchainImage(0);
            if (rightIndex >= 0) xrSession.ReleaseSwapchainImage(1);

            // Always end frame (even if not rendering)
            xrSession.EndFrame(displayTime);

            // Check if cameras are still running
            // if (!cameraManager.IsCapturing()) {
            //     LogWarning("Cameras stopped capturing");

            //     if (config.autoReconnect) {
            //         LogInfo("Attempting to reconnect cameras in %.1f seconds...",
            //                 config.reconnectDelay);
            //         std::this_thread::sleep_for(
            //             std::chrono::milliseconds(static_cast<int>(config.reconnectDelay * 1000)));

            //         if (cameraManager.AttemptReconnect()) {
            //             LogInfo("Camera reconnection successful");
            //         } else {
            //             LogError("Camera reconnection failed");
            //             break;
            //         }
            //     } else {
            //         break;
            //     }
            // }
        }

        LogInfo("Shutting down...");
        // cameraManager.StopCapture();
        // processor.Shutdown();
        xrSession.Shutdown();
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
