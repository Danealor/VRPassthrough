#pragma once

#include <string>

/**
 * Application configuration structure
 * Loaded from config.ini at startup
 */
struct AppConfig {
    // Camera settings
    std::string cameraNameFilter = "3.0 USB Camera";
    int cameraWidth = 1920;
    int cameraHeight = 1080;
    int cameraFPS = 50;
    std::string cameraFormat = "YUY2";  // "YUY2" or "MJPEG"
    int rotation = 180;                  // 0, 90, 180, or 270
    bool swapEyes = false;               // Swap left/right cameras

    // Display settings
    int eyeWidth = 0;   // 0 = auto-detect from headset
    int eyeHeight = 0;  // 0 = auto-detect from headset

    // Advanced settings
    bool autoReconnect = true;
    int maxReconnectAttempts = 0;  // 0 = infinite
    float reconnectDelay = 2.0f;
    bool debugLogging = false;
    bool debugOverlay = true;

    // Logging settings
    bool consoleOutput = true;
    bool fileOutput = true;
    std::string logPath = "vr_passthrough.log";

    /**
     * Load configuration from INI file
     * @param path Path to config.ini file
     * @return true if successful, false on error
     */
    bool LoadFromFile(const std::string& path);

    /**
     * Validate configuration values
     * @return true if all values are valid, false otherwise
     */
    bool Validate() const;

    /**
     * Print configuration to console
     */
    void Print() const;
};
