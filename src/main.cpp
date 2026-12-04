#include "app.hpp"
#include "macro.hpp"

#if RMRENDERER_ENABLE_RDC_DEBUG
#include <charconv>
#include <iostream>
#include <string_view>
#endif

int main(int argc, char **argv)
{
    using namespace rmRenderer;
    App app;

    App::AppInitInfo initInfo{
        .width = 1920,
        .height = 1080,
        .title = "rmRenderer Vulkan Demo",
    };

#if RMRENDERER_ENABLE_RDC_DEBUG
    auto parseUnsigned = [](const char *value, uint32_t &result)
    {
        const std::string_view text(value);
        const auto [end, error] = std::from_chars(
            text.data(),
            text.data() + text.size(),
            result);
        return error == std::errc{} && end == text.data() + text.size();
    };

    for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex)
    {
        const std::string_view argument(argv[argumentIndex]);
        if (argument == "--rdc-debug-session" ||
            argument == "--rdc-debug-case" ||
            argument == "--rdc-debug-max-captures" ||
            argument == "--rdc-debug-captures-on-start")
        {
            if (argumentIndex + 1 >= argc)
            {
                std::cerr << argument << " requires a value\n";
                return 2;
            }
            const char *value = argv[++argumentIndex];
            if (argument == "--rdc-debug-session")
            {
                initInfo.rdcDebugSessionDirectory = value;
            }
            else if (argument == "--rdc-debug-case")
            {
                initInfo.rdcDebugCaseId = value;
            }
            else if (argument == "--rdc-debug-max-captures")
            {
                if (!parseUnsigned(value, initInfo.rdcDebugMaxCaptures) ||
                    initInfo.rdcDebugMaxCaptures == 0)
                {
                    std::cerr << argument << " must be a positive integer\n";
                    return 2;
                }
            }
            else if (!parseUnsigned(value, initInfo.rdcDebugCapturesOnStart))
            {
                std::cerr << argument << " must be a non-negative integer\n";
                return 2;
            }
        }
    }

    if (!initInfo.rdcDebugSessionDirectory.empty() &&
        initInfo.rdcDebugCaseId.empty())
    {
        initInfo.rdcDebugCaseId =
            initInfo.rdcDebugSessionDirectory.filename().string();
    }
#else
    // avoid unused parameter warnings
    (void)argc;
    (void)argv;
#endif

    app.init(initInfo);
    app.run();
    app.cleanup();

    return 0;
}
