#include "config.h"
#include "logger.h"
#include "camera_manager.h"
#include "xr_session.h"
#include "frame_processor.h"
#include "debug_ui.h"

#include <iostream>
#include <thread>
#include <chrono>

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

        // Initialize frame processor
        FrameProcessor processor;
        LogInfo("Initializing frame processor...");
        DXGI_FORMAT swapchainFormat = static_cast<DXGI_FORMAT>(xrSession.GetSwapchainFormat());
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

            // Begin frame
            if (!xrSession.BeginFrame()) {
                // BeginFrame can fail if session not started yet, just end frame and continue
                xrSession.EndFrame(displayTime);
                continue;
            }

            // Only render if session is actually running
            if (sessionRunning) {
                // Acquire swapchain images
                ID3D11Texture2D* leftEyeTexture = nullptr;
                ID3D11Texture2D* rightEyeTexture = nullptr;

                int leftIndex = xrSession.AcquireSwapchainImage(0);
                int rightIndex = xrSession.AcquireSwapchainImage(1);

                if (leftIndex >= 0) {
                    leftEyeTexture = xrSession.GetSwapchainTexture(0, leftIndex);
                }
                if (rightIndex >= 0) {
                    rightEyeTexture = xrSession.GetSwapchainTexture(1, rightIndex);
                }

                // Render camera frames to swapchain
                if (leftEyeTexture && rightEyeTexture) {
                    processor.RenderToSwapchain(leftEyeTexture, rightEyeTexture);
                }

                // Release swapchain images
                if (leftIndex >= 0) xrSession.ReleaseSwapchainImage(0);
                if (rightIndex >= 0) xrSession.ReleaseSwapchainImage(1);
            }

            // Always end frame (even if not rendering)
            xrSession.EndFrame(displayTime);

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
        processor.Shutdown();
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
