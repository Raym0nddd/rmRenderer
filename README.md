# rmRenderer

2024.8.27

## 项目简介
rmRenderer 是一个使用 C++ 编写的软渲染器学习项目，目标是在 CPU 上实现“模型加载 → 变换 → 光栅化 → 着色 → 输出到窗口”的完整流程。项目采用前向渲染思路，提供多个可切换的着色器实现，并实现了基于 Shadow Mapping 的阴影（含 PCF 软化），用于验证典型实时渲染管线中的关键步骤与数据流转。


## 项目文件架构
```
rmRenderer
├─ CMakeLists.txt                 # CMake 工程入口（目标/源文件/编译标准）
├─ CMakePresets.json              # Windows + Ninja + MSVC 预设（x64/x86, Debug/Release）
├─ README.md
├─ assets
│  └─ obj
│     ├─ african_head.obj         # 示例模型
│     ├─ african_head_diffuse.tga # 漫反射贴图
│     ├─ african_head_nm.tga      # 法线贴图
│     ├─ african_head_spec.tga    # 高光/高光指数贴图
│     └─ cube.obj                 # 备用测试模型
├─ renderer
│  ├─ main.cpp                    # 程序入口：创建窗口/绑定输入/选择 Shader/主循环渲染
│  ├─ test
│  │  └─ test.hpp                 # 渲染管线与功能的测试入口（含 test_myShadingPipeLine）
│  ├─ win32
│  │  ├─ win32.cpp                # Win32 窗口/输入/像素缓冲显示实现
│  │  └─ win32.hpp                # 平台层 API（window/input/time）声明
│  └─ core
│     ├─ api.hpp                   # core 模块聚合头（便于 include）
│     ├─ camera.cpp                # 轨道相机实现（Orbit/Pan/Dolly）与回调
│     ├─ camera.hpp                # 相机数据结构与输入更新接口
│     ├─ framebuffer.cpp           # 颜色/深度缓冲实现与清屏
│     ├─ framebuffer.hpp           # FrameBuffer 定义（color/depth buffers）
│     ├─ graphics.cpp              # 软光栅化核心：bbox 光栅化、插值、深度测试、绘制模型/阴影图
│     ├─ graphics.hpp              # 渲染相关函数声明（viewport/rasterize/draw_model 等）
│     ├─ IShader.cpp               # Shader 实现（Flat/Gouraud/Phong/Blinn-Phong/NormalMap/Shadow）
│     ├─ IShader.hpp               # Shader 接口 + ShaderData/Material + 阴影 PCF 采样
│     ├─ maths.cpp                 # 向量/矩阵等数学实现
│     ├─ maths.hpp                 # 数学类型与工具函数声明（vec/mat/clamp 等）
│     ├─ model.cpp                 # OBJ 模型加载 + 贴图采样接口
│     ├─ model.hpp                 # Model 数据结构（顶点/uv/法线/面索引）
│     ├─ tgaimage.cpp              # TGA 图片读写（贴图加载）
│     └─ tgaimage.hpp              # TGAImage/TGAColor 声明
└─ out (构建输出)
```

## 程序运行
程序启动后将创建一个渲染窗口，在主循环中不断更新相机与光源参数，并将 `FrameBuffer` 的颜色缓冲绘制到窗口。默认加载 `assets/obj/african_head.obj` 及其贴图资源，可通过切换 Shader 观察不同渲染效果。

### 运行与交互
鼠标与键盘交互如下：
- 鼠标左键拖动：绕目标点旋转相机（Orbit）
- 鼠标右键拖动：平移相机（Pan）
- 鼠标滚轮：缩放相机（Dolly）
- `Space`：相机复位
- `E`：切换当前 Shader（Flat/Gouraud/Phong/Blinn-Phong/NormalMap）
- `Q`：开关阴影贴图
- `A`：让光源在 XZ 平面绕转（测试用）

### 渲染方式与管线
整体采用 CPU 前向渲染管线，核心流程为：
- 顶点处理：`IShader::vertex_shader` 输出裁剪空间坐标与插值所需属性
- 图元组装：默认按三角形绘制（非三角面按顶点顺序拆分）
- 光栅化：bbox 遍历三角形，计算重心坐标并进行插值
- 透视校正：对深度、UV、法线等属性进行 `1/w` 修正插值
- 深度测试：每像素 z-buffer，通过深度比较写入更近的片元
- 片元着色：`IShader::fragment_shader` 计算最终颜色并写入颜色缓冲

资源与数据支持：
- 贴图：diffuse / normal / specular（TGA）
- 阴影：Shadow Mapping 两遍渲染（生成深度图 → 主渲染采样），并使用 3x3 PCF 进行软化

### 已实现的渲染效果
- Flat Shading（FlatShader）
- Gouraud Shading（GouraudShader）
- Phong/Blinn-Phong（PhoneShader/BlinnPhoneShader）
- 法线贴图（NormalMapShader）
- 阴影贴图 + 3x3 PCF（ShadowShader）

## 如何编译
> 目前 Win32 后端依赖 Windows + MSVC 环境，示例路径也写死在 `renderer/main.cpp`。请根据本机路径调整 `ASSETS_PATH`。

### 使用 CMake Preset（推荐）
```bash
cmake --preset x64-debug
cmake --build --preset x64-debug
```

### 使用通用 CMake 命令
```bash
cmake -S . -B out/build
cmake --build out/build
```

可执行文件生成后运行 `rmRenderer` 即可看到窗口输出。

## 参考

* [TinyRenderer](https://github.com/ssloy/tinyrenderer/wiki/Lesson-0:-getting-started)
* [别人的开源软渲项目](https://github.com/DrFlower/Hana-SoftwareRenderer)
* [还有这个项目](https://github.com/zauonlok/renderer)
* 以及一些网上的[资料](https://zhuanlan.zhihu.com/p/399056546)和其它代码