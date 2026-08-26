# RenderDoc 工作区

该目录是完整的 rmRenderer AI RDC debugging 子系统。它不参与 renderer 的正常构建或运行；`renderdoc/tools/` 是项目稳定工具入口，`renderdoc/rdc-cli/` 是独立维护的 Replay backend 子仓库。

```text
renderdoc/
├── README.md                         # 目录契约，提交
├── SETUP.md                          # 构建、验证和子仓库维护，提交
├── tools/                            # rdc_tool wrapper、schema 和测试，提交
├── rdc-cli/                          # 独立 Git submodule，提交 gitlink
├── captures/                         # 手工或程序生成的 .rdc，不提交
├── config/                           # RenderDoc UI 本机配置，不提交
├── debug/<case-id>/                  # 单次调查材料与导出，不提交
├── .venv/                            # rdc-cli 隔离 Python 环境，不提交
├── runtime-v1.45-cp<ABI>-x<bits>/    # 匹配的 pyd/dll/manifest，不提交
├── build-v1.45-cp<ABI>-x<bits>/      # RenderDoc native build tree，不提交
└── rdc-data/                         # local daemon session 数据，不提交
```

根目录名 `renderdoc` 会被 Python 识别为 namespace package。项目 backend 因此不会用裸 `import renderdoc` 判断安装状态，而是优先加载 runtime manifest 指定目录，并验证真实 Replay API surface。AI-facing `rdc_tool.py` 只接受解析后仍位于本目录内的 capture、summary 和输出路径。

新机器先更新 submodule，再运行 `powershell -NoProfile -ExecutionPolicy Bypass -File renderdoc/tools/setup.ps1`。完整初始化、native build、故障定位和子仓库维护见 [`SETUP.md`](SETUP.md)，日常命令见 [`tools/README.md`](tools/README.md)。
