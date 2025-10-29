#include "config.h"
#include "ini.h"
#include <iostream>
#include <cstring>

// Callback for INI parser
static int IniHandler(void* user, const char* section, const char* name, const char* value) {
    AppConfig* config = static_cast<AppConfig*>(user);

    #define MATCH(s, n) (strcmp(section, s) == 0 && strcmp(name, n) == 0)

    // [Camera] section
    if (MATCH("Camera", "NameFilter")) {
        config->cameraNameFilter = value;
    } else if (MATCH("Camera", "Width")) {
        config->cameraWidth = atoi(value);
    } else if (MATCH("Camera", "Height")) {
        config->cameraHeight = atoi(value);
    } else if (MATCH("Camera", "FPS")) {
        config->cameraFPS = atoi(value);
    } else if (MATCH("Camera", "Format")) {
        config->cameraFormat = value;
    } else if (MATCH("Camera", "Rotation")) {
        config->rotation = atoi(value);
    } else if (MATCH("Camera", "SwapEyes")) {
        config->swapEyes = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    }
    // [Display] section
    else if (MATCH("Display", "EyeWidth")) {
        config->eyeWidth = atoi(value);
    } else if (MATCH("Display", "EyeHeight")) {
        config->eyeHeight = atoi(value);
    }
    // [Advanced] section
    else if (MATCH("Advanced", "AutoReconnect")) {
        config->autoReconnect = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    } else if (MATCH("Advanced", "MaxReconnectAttempts")) {
        config->maxReconnectAttempts = atoi(value);
    } else if (MATCH("Advanced", "ReconnectDelay")) {
        config->reconnectDelay = static_cast<float>(atof(value));
    } else if (MATCH("Advanced", "DebugLogging")) {
        config->debugLogging = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    } else if (MATCH("Advanced", "DebugOverlay")) {
        config->debugOverlay = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    }
    // [Logging] section
    else if (MATCH("Logging", "ConsoleOutput")) {
        config->consoleOutput = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    } else if (MATCH("Logging", "FileOutput")) {
        config->fileOutput = (strcmp(value, "true") == 0 || strcmp(value, "1") == 0);
    } else if (MATCH("Logging", "LogPath")) {
        config->logPath = value;
    }

    #undef MATCH
    return 1;  // Success
}

bool AppConfig::LoadFromFile(const std::string& path) {
    if (ini_parse(path.c_str(), IniHandler, this) < 0) {
        std::cerr << "ERROR: Failed to load config file: " << path << std::endl;
        return false;
    }
    return true;
}

bool AppConfig::Validate() const {
    // Validate camera resolution
    if (cameraWidth <= 0 || cameraWidth > 7680) {
        std::cerr << "ERROR: Invalid camera width: " << cameraWidth << std::endl;
        return false;
    }
    if (cameraHeight <= 0 || cameraHeight > 4320) {
        std::cerr << "ERROR: Invalid camera height: " << cameraHeight << std::endl;
        return false;
    }

    // Validate FPS
    if (cameraFPS <= 0 || cameraFPS > 240) {
        std::cerr << "ERROR: Invalid camera FPS: " << cameraFPS << std::endl;
        return false;
    }

    // Validate format
    if (cameraFormat != "YUY2" && cameraFormat != "MJPEG") {
        std::cerr << "ERROR: Invalid camera format: " << cameraFormat
                  << " (must be YUY2 or MJPEG)" << std::endl;
        return false;
    }

    // Validate rotation
    if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) {
        std::cerr << "ERROR: Invalid rotation: " << rotation
                  << " (must be 0, 90, 180, or 270)" << std::endl;
        return false;
    }

    // Validate reconnect delay
    if (reconnectDelay < 0.1f || reconnectDelay > 60.0f) {
        std::cerr << "ERROR: Invalid reconnect delay: " << reconnectDelay
                  << " (must be between 0.1 and 60.0 seconds)" << std::endl;
        return false;
    }

    return true;
}

void AppConfig::Print() const {
    std::cout << "\n========== Configuration ==========" << std::endl;
    std::cout << "[Camera]" << std::endl;
    std::cout << "  NameFilter: " << cameraNameFilter << std::endl;
    std::cout << "  Resolution: " << cameraWidth << "x" << cameraHeight << "@" << cameraFPS << "fps" << std::endl;
    std::cout << "  Format: " << cameraFormat << std::endl;
    std::cout << "  Rotation: " << rotation << "°" << std::endl;
    std::cout << "  SwapEyes: " << (swapEyes ? "true" : "false") << std::endl;

    std::cout << "[Display]" << std::endl;
    if (eyeWidth > 0 && eyeHeight > 0) {
        std::cout << "  Eye Resolution: " << eyeWidth << "x" << eyeHeight << std::endl;
    } else {
        std::cout << "  Eye Resolution: Auto-detect" << std::endl;
    }

    std::cout << "[Advanced]" << std::endl;
    std::cout << "  AutoReconnect: " << (autoReconnect ? "true" : "false") << std::endl;
    std::cout << "  MaxReconnectAttempts: " << (maxReconnectAttempts == 0 ? "infinite" : std::to_string(maxReconnectAttempts)) << std::endl;
    std::cout << "  ReconnectDelay: " << reconnectDelay << "s" << std::endl;
    std::cout << "  DebugLogging: " << (debugLogging ? "true" : "false") << std::endl;
    std::cout << "  DebugOverlay: " << (debugOverlay ? "true" : "false") << std::endl;

    std::cout << "[Logging]" << std::endl;
    std::cout << "  ConsoleOutput: " << (consoleOutput ? "true" : "false") << std::endl;
    std::cout << "  FileOutput: " << (fileOutput ? "true" : "false") << std::endl;
    std::cout << "  LogPath: " << logPath << std::endl;
    std::cout << "===================================\n" << std::endl;
}
