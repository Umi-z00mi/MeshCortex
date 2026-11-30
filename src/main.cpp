#include "meshcortex/app.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string>
#include <utility>

#include "meshcortex/config.hpp"
#include "meshcortex/log.hpp"

namespace
{

volatile std::sig_atomic_t stopRequested = 0;

void requestStop(int)
{
    stopRequested = 1;
}

void printUsage(const char *program)
{
    std::cout << "Usage: " << program
              << " [--config PATH] [--help] [--version]\n";
}

}

int main(int argc, char **argv)
{
    std::string configPath = "/etc/meshcortex.conf";
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--help")
        {
            printUsage(argv[0]);
            return 0;
        }
        if (argument == "--version")
        {
            std::cout << "MeshCortex " << MESH_CORTEX_VERSION << '\n';
            return 0;
        }
        if (argument == "--config" && index + 1 < argc)
        {
            configPath = argv[++index];
            continue;
        }
        printUsage(argv[0]);
        std::cerr << "Invalid command-line argument: " << argument << '\n';
        return 2;
    }

    struct sigaction action{};
    action.sa_handler = requestStop;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, nullptr) != 0 ||
        sigaction(SIGTERM, &action, nullptr) != 0)
    {
        std::cerr << "Failed to install shutdown signal handlers\n";
        return 1;
    }

    try
    {
        auto config = meshcortex::Config::load(configPath);
        meshcortex::App app(std::move(config));
        meshcortex::logInfo("MeshCortex starting");
        app.run(stopRequested);
    }
    catch (const std::exception &error)
    {
        meshcortex::logError(error.what());
        return 1;
    }
    return 0;
}
