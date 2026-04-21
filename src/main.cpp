#include "app.hpp"

int main()
{
    using namespace rmRenderer;
    App app;

    App::AppInitInfo initInfo{
        .width = 800,
        .height = 600,
        .title = "rmRenderer Vulkan Demo",
    };

    app.init(initInfo);
    app.run();
    app.cleanup();

    return 0;
}