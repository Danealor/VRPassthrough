#pragma once

#include <string>
#include <fstream>
#include <mutex>

enum LogLevel {
    LOG_DEBUG,
    LOG_INFO,
    LOG_WARNING,
    LOG_ERROR
};

/**
 * Thread-safe logger with console and file output
 * Singleton pattern for global access
 */
class Logger {
public:
    static Logger& Instance();

    /**
     * Initialize logger with configuration
     * @param consoleEnabled Enable console output
     * @param fileEnabled Enable file output
     * @param filePath Path to log file
     * @param debugEnabled Enable DEBUG level messages
     */
    void Initialize(bool consoleEnabled, bool fileEnabled,
                    const std::string& filePath, bool debugEnabled);

    /**
     * Shutdown logger and close file
     */
    void Shutdown();

    /**
     * Log a message with printf-style formatting
     * @param level Log level
     * @param format Printf-style format string
     * @param ... Variable arguments
     */
    void Log(LogLevel level, const char* format, ...);

    /**
     * Get string representation of log level
     */
    static const char* LevelToString(LogLevel level);

private:
    Logger();
    ~Logger();

    // Prevent copying
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void WriteToConsole(LogLevel level, const std::string& message);
    void WriteToFile(LogLevel level, const std::string& message);
    std::string GetTimestamp();

    std::unique_ptr<std::mutex> m_mutex;
    std::ofstream m_logFile;
    bool m_consoleEnabled = true;
    bool m_fileEnabled = false;
    bool m_debugEnabled = false;
    bool m_initialized = false;
};

// Convenience macros for logging
#define LogDebug(...) Logger::Instance().Log(LOG_DEBUG, __VA_ARGS__)
#define LogInfo(...) Logger::Instance().Log(LOG_INFO, __VA_ARGS__)
#define LogWarning(...) Logger::Instance().Log(LOG_WARNING, __VA_ARGS__)
#define LogError(...) Logger::Instance().Log(LOG_ERROR, __VA_ARGS__)
