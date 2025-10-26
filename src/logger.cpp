#include "logger.h"
#include <iostream>
#include <cstdarg>
#include <ctime>
#include <chrono>

#ifdef _WIN32
#include <Windows.h>
#endif

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

Logger::Logger() : m_mutex(new std::mutex()) {
}

Logger::~Logger() {
    Shutdown();
}

void Logger::Initialize(bool consoleEnabled, bool fileEnabled,
                        const std::string& filePath, bool debugEnabled) {
    // TEMP: Skip mutex for Windows/Git Bash compatibility
    // std::lock_guard<std::mutex> lock(*m_mutex);

    m_consoleEnabled = consoleEnabled;
    m_fileEnabled = fileEnabled;
    m_debugEnabled = debugEnabled;

    if (m_fileEnabled && !m_logFile.is_open()) {
        m_logFile.open(filePath, std::ios::out | std::ios::app);
        if (!m_logFile.is_open()) {
            std::cerr << "ERROR: Failed to open log file: " << filePath << std::endl;
            m_fileEnabled = false;
        }
    }

    m_initialized = true;

    // Log initialization message
    Log(LOG_INFO, "Logger initialized (console=%d, file=%d, debug=%d)",
        consoleEnabled, fileEnabled, debugEnabled);
}

void Logger::Shutdown() {
    // TEMP: Skip mutex for Windows/Git Bash compatibility
    // if (m_mutex) {
    //     std::lock_guard<std::mutex> lock(*m_mutex);

        if (m_logFile.is_open()) {
            m_logFile.close();
        }

        m_initialized = false;
    // }
}

void Logger::Log(LogLevel level, const char* format, ...) {
    // Skip debug messages if debug logging is disabled
    if (level == LOG_DEBUG && !m_debugEnabled) {
        return;
    }

    // Format message
    char buffer[4096];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    std::string message(buffer);

    // TEMP: Skip mutex for Windows/Git Bash compatibility
    // Thread-safe output
    // if (m_mutex) {
    //     std::lock_guard<std::mutex> lock(*m_mutex);

        if (m_consoleEnabled) {
            WriteToConsole(level, message);
        }

        if (m_fileEnabled && m_logFile.is_open()) {
            WriteToFile(level, message);
        }
    // }
}

void Logger::WriteToConsole(LogLevel level, const std::string& message) {
#ifdef _WIN32
    // Use Windows console colors
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);

    // Check if we have a valid console handle
    if (hConsole == NULL || hConsole == INVALID_HANDLE_VALUE) {
        // No console, just use cout
        std::cout << "[" << LevelToString(level) << "] " << message << std::endl;
        return;
    }

    WORD originalAttributes = 0;

    // Save original attributes
    CONSOLE_SCREEN_BUFFER_INFO consoleInfo;
    if (GetConsoleScreenBufferInfo(hConsole, &consoleInfo)) {
        originalAttributes = consoleInfo.wAttributes;
    } else {
        // Failed to get console info, just use cout
        std::cout << "[" << LevelToString(level) << "] " << message << std::endl;
        return;
    }

    // Set color based on log level
    switch (level) {
        case LOG_DEBUG:
            SetConsoleTextAttribute(hConsole, FOREGROUND_INTENSITY);  // Gray
            break;
        case LOG_INFO:
            SetConsoleTextAttribute(hConsole, FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            break;
        case LOG_WARNING:
            SetConsoleTextAttribute(hConsole, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            break;
        case LOG_ERROR:
            SetConsoleTextAttribute(hConsole, FOREGROUND_RED | FOREGROUND_INTENSITY);
            break;
    }

    std::cout << "[" << LevelToString(level) << "] " << message << std::endl;

    // Restore original color
    SetConsoleTextAttribute(hConsole, originalAttributes);
#else
    // ANSI color codes for Unix-like systems
    const char* color = "";
    const char* reset = "\033[0m";

    switch (level) {
        case LOG_DEBUG:   color = "\033[90m"; break;  // Gray
        case LOG_INFO:    color = "\033[92m"; break;  // Green
        case LOG_WARNING: color = "\033[93m"; break;  // Yellow
        case LOG_ERROR:   color = "\033[91m"; break;  // Red
    }

    std::cout << color << "[" << LevelToString(level) << "] "
              << message << reset << std::endl;
#endif
}

void Logger::WriteToFile(LogLevel level, const std::string& message) {
    m_logFile << GetTimestamp() << " [" << LevelToString(level) << "] "
              << message << std::endl;
    m_logFile.flush();  // Ensure immediate write
}

std::string Logger::GetTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;

    char buffer[32];
    std::tm tm;

#ifdef _WIN32
    localtime_s(&tm, &timeT);
#else
    localtime_r(&timeT, &tm);
#endif

    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d.%03d",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec,
             static_cast<int>(ms.count()));

    return std::string(buffer);
}

const char* Logger::LevelToString(LogLevel level) {
    switch (level) {
        case LOG_DEBUG:   return "DEBUG";
        case LOG_INFO:    return "INFO ";
        case LOG_WARNING: return "WARN ";
        case LOG_ERROR:   return "ERROR";
        default:          return "UNKNOWN";
    }
}
