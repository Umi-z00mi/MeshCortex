#include "meshcortex/meshcore_protocol.hpp"

#include <iostream>
#include <string>

int main()
{
    using namespace meshcortex::meshcore;

    std::string direct{0x10, 0, 0, 0};
    appendLittleEndian(direct, 0x060504030201ULL, 6);
    direct += std::string{1, 0};
    appendLittleEndian(direct, 42, 4);
    direct += "hello";

    const auto message = parseTextMessage(direct);
    if (!message || message->isChannel ||
        message->senderPrefix != 0x060504030201ULL ||
        message->timestamp != 42 || message->text != "hello")
    {
        std::cerr << "direct message was not parsed\n";
        return 1;
    }
    if (parseTextMessage(direct.substr(0, 8)))
    {
        std::cerr << "truncated frame should be rejected\n";
        return 1;
    }
    return 0;
}
