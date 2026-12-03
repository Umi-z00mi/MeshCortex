#pragma once

#include <iostream>
#include <mutex>
#include <string>

namespace meshcortex
{

inline void log(const char *level, const std::string &message)
{
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    std::clog << "[" << level << "] " << message << '\n';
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
