#include "app.hpp"

#include <iostream>
#include <stdexcept>

int main(int argc, char **argv)
{
    rmRenderer::App app;
    try
    {
        const auto info = rmRenderer::App::parseCommandLine(argc, argv);
        app.init(info);
        app.run();
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        app.cleanup();
        return 1;
    }

    app.cleanup();
    return 0;
}
