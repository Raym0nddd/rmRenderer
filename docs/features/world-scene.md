# 资源管线与 EnTT GameWorld 场景图设计

## 状态

- 实现状态：Proposed
- 关联里程碑：近期目标 10
- 当前代码事实：`App` 直接构造测试场景；`RenderScene` 同时保存导入后的 CPU 数据和 GPU render data；目前只有 glTF loader 进入运行时，xmake 已声明 `tinyobjloader`，尚未接入 EnTT、JSON 或 FBX importer。
- 必须参考：[Khronos Vulkan Tutorial 总参考](../references/khronos-vulkan-tutorial.md) 的 “Advanced glTF: High-Performance Character Pipelines”，实现层级时必须阅读其 `Scene_Graph_Hierarchy` 文档与固定版本的 [node.h](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/advanced_gltf/node.h)。

## 目标与非目标

### 目标

- 用 EnTT 表达可编辑、可序列化的 entity/component 世界。
- 建立 stable parent/child 关系、dirty propagation 和 renderer-facing 拓扑有序 transform cache。
- JSON 场景能够初始化模型实例、灯光和 active camera。
- 将 source asset、导入结果、缓存/版本、World instance 和 GPU render resource 分层。
- 资产导入格式统一转换为经过验证的 renderer-neutral CPU 数据，再进入 `RenderScene`。
- World 修改通过明确 dirty sync 更新 GPU-facing 场景。

### 非目标

- 首版不实现 prefab、脚本、动画、物理、IK、morph target、网络同步或多人编辑。
- Advanced glTF 的 compute skinning、ragdoll/physics、IK 和 facial animation 是后续阶段，不和场景图首版同时落地。
- JSON 不保存 vertex/index/texture 二进制数据和 Vulkan handle。
- 不让 Renderer 直接访问 `entt::registry` 或解析文件格式。
- 不把教程 sample 的全局 `SceneGraph` 容器直接作为 World、asset hierarchy 和 renderer hierarchy 三者共同真相源。

## 责任与数据流

```text
source glTF / OBJ / FBX / KTX2
    -> SceneImporter
    -> validated ImportedSceneData
    -> AssetManager (stable handle + version + state)

scene.json -> SceneSerializer
    -> World (EnTT registry + stable UUID + hierarchy)
    -> asset instances
    -> RenderWorldSync
        -> flat topological transform table
        -> renderable transform/material mapping
        -> LightingResources
        -> active Camera
    -> RenderScene CPU/GPU resources
    -> ForwardRenderer
```

| 模块 | 职责 | 明确不负责 |
|---|---|---|
| `World` | entity 生命周期、component 存储、active camera、dirty 状态 | Vulkan 资源和格式导入 |
| `SceneSerializer` | schema version、JSON 读写、默认值、错误定位 | GPU 上传 |
| `AssetManager` | stable asset handle、URI、版本、缓存、加载状态、依赖与失败信息 | entity/component 所有权 |
| `SceneImporter` | glTF/OBJ/FBX 到经过验证的 `ImportedSceneData` | 创建 ECS entity 或 Vulkan command |
| `RenderWorldSync` | 层级 transform、World 到 `RenderScene`/lights/camera 的增量映射 | 文件解析和 UI |
| `RenderScene` | render asset 的 CPU/GPU 表示与 draw input | 作为游戏世界真相源 |

## 最小组件

| Component | 最小字段 | 序列化 |
|---|---|---|
| `IDComponent` | stable UUID | 必须 |
| `NameComponent` | UTF-8 name | 必须 |
| `TransformComponent` | local position、normalized quaternion、scale | 必须 |
| `HierarchyComponent` | optional parent UUID；children/order 为运行时派生索引 | 必须 |
| `MeshRendererComponent` | asset URI、scene/node selection、可见性 | 必须 |
| `DirectionalLightComponent` | color、intensity、shadow flag | 必须 |
| `PointLightComponent` | color、intensity、range、shadow flag | 必须 |
| `SpotLightComponent` | color、intensity、range、inner/outer cone、shadow flag | 必须 |
| `CameraComponent` | projection、FOV、near/far、active flag | 必须 |

rotation 在 JSON 中保存 normalized quaternion，Inspector 可以显示和编辑 Euler angle，但不把 Euler angle 作为运行时真相源。scale 是层级 TRS 的一部分；首版拒绝 zero scale，并明确 non-uniform/negative scale 对 normal matrix、winding、physics 和 skinning 的限制。

parent 使用 stable UUID 序列化，不能使用 `entt::entity` 或 vector index。加载时先建立 UUID 映射，再验证 missing parent、self-parent 和 cycle；只有通过验证的层级才进入 World。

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
        "rotation": [0.0, 0.0, 0.0, 1.0],
        "scale": [1.0, 1.0, 1.0]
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
- `parent` 缺失表示 root；保存前验证整个 hierarchy 无环，加载后生成拓扑顺序。
- 先解析和验证到临时 World；全部成功后再替换当前 World，避免失败读档破坏运行状态。
- 存档写入临时文件并原子替换目标，失败时保留原文件。

EnTT 的 `snapshot`/`snapshot_loader` 适合完整 registry 快照，archive 格式由项目自行定义；本项目首版优先显式逐组件 JSON schema，以获得可读文件、清晰版本迁移和更好的错误信息。可在组件稳定后复用 snapshot 遍历机制。

## 资产导入策略

- glTF：保留 `tinygltf` 路径，并扩展 camera/light/node transform 导入。
- KTX2：作为 glTF 纹理资源管线的后续输入；解码/transcode 结果必须进入同一 image asset 状态机。
- OBJ：用已声明的 `tinyobjloader` 实现 geometry/material baseline；OBJ 本身不承担 camera/light 场景配置。
- FBX：需要新增 importer；候选为 Assimp，或推荐将 FBX 离线转换为 glTF。无论选择哪条路径，都必须输出同一 `ImportedSceneData`。
- World 只保存 asset URI 与实例组件；共享 mesh/material/image 由 `AssetManager`/`RenderScene` 缓存。

JSON World 是 camera/light 的最终真相源。glTF/FBX importer 可以在首次导入时把格式中确实存在的 camera/light 转成 ECS component；存档后这些数据以显式 component 保存，避免运行时行为依赖各格式能力差异。

资源状态至少区分 `Unloaded -> Importing -> CPUReady -> Uploading -> GPUReady`，并保留 `Failed`。每个 stable asset handle 指向一个显式 version；hot reload 先生成新版本，只有 CPU 验证和 GPU upload 都成功后才在安全帧边界替换，失败时继续使用旧版本。

[Assimp](https://assimp.org/)（访问于 2026-07-26）的价值在于把多种 3D 格式转换为统一的内存中间表示；rmRenderer 只借鉴这一导入边界，不把 `aiScene` 暴露给 Renderer。

## Advanced glTF 的本地适配

教程 sample 使用 flat node array、stable index、parent/children index、cached world matrix、dirty flag 和拓扑顺序更新。rmRenderer 借鉴其数据导向的 transform 更新，但保留三个边界：

1. `ImportedSceneData` 保存资产内部的 glTF node/skin/animation hierarchy，不拥有游戏 entity。
2. `World` 以 EnTT entity + stable UUID 表达 gameplay/editor hierarchy，是场景状态真相源。
3. `RenderWorldSync` 将可见 entity 和 asset node instance 展开为 renderer-facing flat/topological table；Renderer 不遍历 EnTT，也不反向修改 World。

修改 local transform 时标记该 entity 及其 descendants 的 world transform dirty；拓扑有序 cache 在一次线性 pass 中计算 parent-before-child world matrix，并只把变化范围同步到 GPU-facing buffer。reparent 必须先检查 cycle，再更新拓扑顺序、dirty subtree 和 bounds。

教程后续章节的 compute skinning 采用“skin once, use everywhere”的共享输出 buffer，适合作为 raster、ray tracing 和 physics 共同消费的后续方向；开始实现时还要单独设计 vertex layout、storage/vertex/AS usage、compute-to-consumer barrier、每帧/每角色 buffer 生命周期与 fallback。

## 生命周期与同步

- `App` 拥有 `World`、`AssetManager`、`RenderScene` 和 `RenderWorldSync`，Renderer 仍消费非拥有的 `RenderSceneInput`。
- source/imported CPU 数据由 `AssetManager` 拥有；GPU buffer/image 由 `RenderScene` 或后续专用 render-resource owner 拥有，World 只保存 stable asset handle。
- 创建或删除可渲染 entity 可能导致 shared buffer rebuild；必须在相关 frame fence 安全后替换资源，并刷新非拥有 handle/descriptor。
- transform/reparent 修改更新 dirty subtree 的 world transform/bounds；灯光与 camera 修改分别进入现有资源更新路径。
- 读档、场景切换和 asset reload 必须使 TAA history 与 render-validation capture 状态失效。

## 分阶段实现与验证

1. 定义 stable asset handle、`ImportedSceneData`、资源状态/version 和导入验证，不接 ECS/GPU。
2. `World` + TRS/hierarchy/camera/light component；验证 cycle、reparent、dirty propagation 和拓扑线性更新。
3. JSON round-trip：load -> save -> load 后语义等价，并覆盖 unknown field、missing parent/asset、cycle 和错误 schema。
4. glTF/OBJ `ImportedSceneData` 与 `RenderWorldSync`，固定场景画面保持等价。
5. GPU upload/version replacement 与增量 transform/light/camera 更新，检查实体删除、读档、hot reload 和资源失效。
6. FBX/KTX2 选型；之后分别为 animation/compute skinning、physics/IK、morph 和 production tooling 建立设计。

外部依据：

- [Advanced glTF: High-Performance Character Pipelines](https://docs.vulkan.org/tutorial/latest/Advanced_glTF/introduction.html)，访问于 2026-08-10。
- [Advanced glTF 附件源码](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/advanced_gltf)：scene graph、animation、compute skinning、morph、renderer 与 Jolt integration，固定于 `e8c3ba2`。
- [EnTT ECS snapshot、loader 与 archive 文档](https://github.com/skypjack/entt/wiki/Entity-Component-System)，访问于 2026-07-26。
