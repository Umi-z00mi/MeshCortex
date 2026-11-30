#include "meshcortex/text_utils.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

void require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

}

int main()
{
    try
    {
        const std::string text = "АБВ";
        require(meshcortex::truncateUtf8(text, 3) == "А",
                "truncation should not split a multibyte character");

        const auto chunks = meshcortex::splitUtf8(text, 2);
        require(chunks == std::vector<std::string>{"А", "Б", "В"},
                "splitting should preserve UTF-8 character boundaries");
        require(meshcortex::splitUtf8(text, 1).empty(),
                "an undersized chunk should not produce invalid UTF-8");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
