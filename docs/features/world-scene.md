# EnTT Game World 与 Scene 设计

## 状态

- 当前状态：Proposed
- 关联里程碑：近期目标 10
- 当前代码事实：`App` 直接构造测试场景；`RenderScene` 同时保存导入后的 CPU 数据和 GPU render data；目前只有 glTF loader 进入运行时，xmake 已声明 `tinyobjloader`，尚未接入 EnTT、JSON 或 FBX importer。

## 目标与非目标

### 目标

- 用 EnTT 表达可编辑、可序列化的 entity/component 世界。
- JSON 场景能够初始化模型实例、灯光和 active camera。
- 资产导入格式统一转换为 renderer-neutral CPU 数据，再进入 `RenderScene`。
- World 修改通过明确 dirty sync 更新 GPU-facing 场景。

### 非目标

- 首版不实现 prefab、脚本、动画、物理、层级 transform、网络同步或多人编辑。
- JSON 不保存 vertex/index/texture 二进制数据和 Vulkan handle。
- 不让 Renderer 直接访问 `entt::registry` 或解析文件格式。

## 责任与数据流

```text
scene.json
    -> SceneSerializer
    -> World (EnTT registry + stable UUID)
    -> AssetManager / SceneImporter
        -> ImportedSceneData
        -> RenderScene CPU/GPU resources
    -> RenderWorldSync
        -> renderable transform/material mapping
        -> LightingResources
        -> active Camera
    -> ForwardRenderer
```

| 模块 | 职责 | 明确不负责 |
|---|---|---|
| `World` | entity 生命周期、component 存储、active camera、dirty 状态 | Vulkan 资源和格式导入 |
| `SceneSerializer` | schema version、JSON 读写、默认值、错误定位 | GPU 上传 |
| `AssetManager` | asset URI、缓存、导入状态与失败信息 | entity/component 所有权 |
| `SceneImporter` | glTF/OBJ/FBX 到 `ImportedSceneData` | 创建 ECS entity 或 Vulkan command |
| `RenderWorldSync` | World 到 `RenderScene`/lights/camera 的增量映射 | 文件解析和 UI |
| `RenderScene` | render asset 的 CPU/GPU 表示与 draw input | 作为游戏世界真相源 |

## 最小组件

| Component | 最小字段 | 序列化 |
|---|---|---|
| `IDComponent` | stable UUID | 必须 |
| `NameComponent` | UTF-8 name | 必须 |
| `TransformComponent` | position、quaternion rotation | 必须 |
| `MeshRendererComponent` | asset URI、scene/node selection、可见性 | 必须 |
| `DirectionalLightComponent` | color、intensity、shadow flag | 必须 |
| `PointLightComponent` | color、intensity、range、shadow flag | 必须 |
| `SpotLightComponent` | color、intensity、range、inner/outer cone、shadow flag | 必须 |
| `CameraComponent` | projection、FOV、near/far、active flag | 必须 |

首版 rotation 在 JSON 中保存 normalized quaternion，Inspector 可以显示和编辑 Euler angle，但不把 Euler angle 作为运行时真相源。没有 `Scale` 字段是编辑器第一阶段的明确限制；导入模型的原始 node transform 在 importer 内先合成到实例数据。

## JSON 契约

```json
{
  "schemaVersion": 1,
  "name": "SponzaValidation",
  "entities": [
    {
      "id": "stable-uuid",
      "name": "MainCamera",
      "transform": {
        "position": [0.0, 2.0, 5.0],
        "rotation": [0.0, 0.0, 0.0, 1.0]
      },
      "camera": {
        "projection": "perspective",
        "verticalFovDegrees": 60.0,
        "near": 0.1,
        "far": 100.0,
        "active": true
      }
    }
  ]
}
```

- component key 缺失表示 entity 不含该 component；字段缺失使用 schema 定义的默认值。
- 不序列化原始 `entt::entity` 数值；跨存档引用使用 stable UUID，加载后再建立 UUID 到本地 entity 的映射。
- 未知 component/字段首版记录 warning 并跳过，以便向前兼容；未知 `schemaVersion` 拒绝加载。
- 资产路径以 scene 文件目录为基准解析，保存时优先写相对 URI。
- 先解析和验证到临时 World；全部成功后再替换当前 World，避免失败读档破坏运行状态。
- 存档写入临时文件并原子替换目标，失败时保留原文件。

EnTT 的 `snapshot`/`snapshot_loader` 适合完整 registry 快照，archive 格式由项目自行定义；本项目首版优先显式逐组件 JSON schema，以获得可读文件、清晰版本迁移和更好的错误信息。可在组件稳定后复用 snapshot 遍历机制。

## 资产导入策略

- glTF：保留 `tinygltf` 路径，并扩展 camera/light/node transform 导入。
- OBJ：用已声明的 `tinyobjloader` 实现 geometry/material baseline；OBJ 本身不承担 camera/light 场景配置。
- FBX：需要新增 importer；候选为 Assimp，或推荐将 FBX 离线转换为 glTF。无论选择哪条路径，都必须输出同一 `ImportedSceneData`。
- World 只保存 asset URI 与实例组件；共享 mesh/material/image 由 `AssetManager`/`RenderScene` 缓存。

JSON World 是 camera/light 的最终真相源。glTF/FBX importer 可以在首次导入时把格式中确实存在的 camera/light 转成 ECS component；存档后这些数据以显式 component 保存，避免运行时行为依赖各格式能力差异。

[Assimp](https://assimp.org/)（访问于 2026-07-26）的价值在于把多种 3D 格式转换为统一的内存中间表示；rmRenderer 只借鉴这一导入边界，不把 `aiScene` 暴露给 Renderer。

## 生命周期与同步

- `App` 拥有 `World`、`AssetManager`、`RenderScene` 和 `RenderWorldSync`，Renderer 仍消费非拥有的 `RenderSceneInput`。
- 创建或删除可渲染 entity 可能导致 shared buffer rebuild；必须在相关 frame fence 安全后替换资源，并刷新非拥有 handle/descriptor。
- transform 修改只更新对应 renderable 的 world transform/bounds；灯光与 camera 修改分别进入现有资源更新路径。
- 读档、场景切换和 asset reload 必须使 TAA history 与 render-validation capture 状态失效。

## 分阶段实现与验证

1. `World` + transform/camera/light component，不接 GPU。
2. JSON round-trip：load -> save -> load 后语义等价，并覆盖未知字段、缺失资产和错误 schema。
3. glTF/OBJ `ImportedSceneData` 与 `RenderWorldSync`，固定场景画面保持等价。
4. FBX importer 选型与最小模型验证。
5. 增量 transform/light/camera 更新，检查实体删除、读档和资源失效。

外部依据：[EnTT ECS snapshot、loader 与 archive 文档](https://github.com/skypjack/entt/wiki/Entity-Component-System)，访问于 2026-07-26。
