#pragma once

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>

namespace meshcortex
{

inline void log(const char *level, const std::string &message)
{
    static std::mutex mutex;
    const auto now = std::chrono::system_clock::to_time_t(
        std::chrono::system_clock::now());

    std::lock_guard<std::mutex> lock(mutex);
    std::clog << std::put_time(std::localtime(&now), "%Y-%m-%d %H:%M:%S")
              << " [" << level << "] " << message << '\n';
}

inline void logInfo(const std::string &message)
{
    log("INFO", message);
}

inline void logDebug(const std::string &message)
{
    log("DEBUG", message);
}

inline void logWarning(const std::string &message)
{
    log("WARN", message);
}

inline void logError(const std::string &message)
{
    log("ERROR", message);
}

}
