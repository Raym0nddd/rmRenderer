#include "app.hpp"

int main()
{
    using namespace rmRenderer;
    App app;

    App::AppInitInfo initInfo{
        .width = 1280,
        .height = 720,
        .title = "rmRenderer Vulkan Demo",
    };

    app.init(initInfo);
    app.run();
    app.cleanup();

    return 0;
}