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

        // Initialize frame processor
        FrameProcessor processor;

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

        LogInfo("Camera capture started successfully!");
        LogInfo("Press Ctrl+C to exit...");

        // Main loop (stub - just keep cameras running for now)
        bool exitRequested = false;
        while (!exitRequested) {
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

            // Sleep to avoid busy loop
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        LogInfo("Shutting down...");
        cameraManager.StopCapture();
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
