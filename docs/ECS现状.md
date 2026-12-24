# ECS 现状

> 快照日期：2026-12-16；基线提交 `0cced059`（工作区干净）。
> 本文只写**现在代码是什么样**。重构过程（每一刀怎么走、踩过什么坑）在
> `docs/FeatureRebuild.md` §4c/§4d 与 `docs/ECS-C阶段交接.md` §7；API 速查在
> `docs/API.md` §2.1/§2.2。

## 0. 一句话

场景里的东西只有一种：**entity**（32 位 id，本身没有数据）。一个 entity "有什么" = 各 manager
里按 entity 存的**行**。没有 `Actor`，没有组件对象。引擎侧 8 个 manager（`Ecs::ManagerSet`，
进程级），Moon 侧 11 个 manager（`MOON::EcsContext`，进程级单例）；`Scene` 只是成员表 + 生命周期
+ BVH + 序列化。

## 1. 对照当初的目标

| 检查点 | 状态 | 说明 |
|---|---|---|
| A 数据层 | ✅ | 行按 entity 存；`Entity -> Instance -> 列` |
| B 组件层 | ✅ | `AComponent` / `ComponentStore` / `ComponentRegistry` 已删（全仓 0 处） |
| C 对象层 | ✅ | `Actor` 类已删；全仓 24 处 `Actor` 都是注释/字符串；`Scene` 没有任何 actor API |
| D（可选）句柄 | 🟡 | `Feature3D`/`DatumFeature` 已删、`Feature` 是唯一特征类；call site 仍 `Feature*` 444 / `Feature&` 343 |

"ECS 重写"本身（A/B/C）已完成；D 是后续纯度优化，不阻塞结项。

## 2. 分层与文件地图

自上而下三层：

1. **引擎 ECS 层** — `MoonRender/include/Ecs/`（16 个头文件）、`MoonRender/src/Ecs/`（14 个 .cpp）：
   - `Ecs/Entity.h`：`Ecs::Entity = utils::Entity`，以及 `IsAlive` / `GetEntityIndex` / `kEntityIndexMask`
   - `Ecs/ManagerSet.h`：8 个 manager 的 owner，entity 的创建/销毁入口
   - `Ecs/Scene.h`：`Ecs::Scene`，**纯成员表**（`AddEntity` / `RemoveEntity` / `HasEntity` /
     `GetEntities` / `Gc` / `Clear`）
   - 8 个 manager：`TransformManager`、`RenderableManager`、`LightManager`、`CameraManager`、
     `MaterialManager`、`PostProcessManager`、`ReflectionProbeManager`、`EntityInfoManager`
   - 行上的自由函数：`EntityInfoOps`、`MaterialOps`、`RenderableOps`
   - `Ecs/TransformRef.h`：payload（灯/相机）借 transform 行的只读视图（存 entity，不存 instance）
2. **场景系统** — `MoonRender/include/Core/SceneSystem/Scene.h`、`src/Core/SceneSystem/Scene.cpp`：
   `Core::SceneSystem::Scene`（编辑器嘴里的"场景"）：成员集合、延迟删除、pick 索引、BVH、
   序列化 v2、移除 hook、默认相机/灯/环境。
3. **Moon 侧扩展** — `Moon/core/EcsContext.h`：`MOON::EcsContext` 单例，11 个 manager
   （形状 + 特征/身体 + 8 个能力行）与形状句柄表。

> 名字容易混：`Ecs::Scene` 是引擎的**成员集合**；`Core::SceneSystem::Scene` 是编辑器用的
> **场景对象**（持有 `Ecs::Scene` 和一个 `ManagerSet&`）。业务代码里的 `scene` 一般是后者。

## 3. Entity、Instance、行

### Entity

- `Ecs::Entity = utils::Entity`（`Ecs/Entity.h:18`），32 位值；`isNull()` 即"值 == 0"。
- 位布局（`Extern/filament-utils/include/utils/EntityManager.h:117`）：低 **17 位是索引**
  （索引 0 保留给"空"，最多 2^17−1 个同时存活），高位是 **generation**（`uint8_t mGens[]`
  记录，回收一次 +1）。`Ecs::IsAlive(e)` = 非空且 generation 与当前槽一致。
- id 由进程级的 `utils::EntityManager::get()` 分配（`ManagerSet` 引用它）。
- id 销毁后索引会被复用（generation 变），所以**过期 entity 可以检测**：
  `Ecs::IsAlive(e) == false`。

### Instance 与行

- 行 = `utils::SingleInstanceComponentManager<...>` 的 SoA（Filament 移植，在 `Extern/filament-utils`）。
- `Entity -> Instance` 是 manager 内的一张哈希；`Instance -> Entity` 是 SoA 自带的一列。
- **Instance 就是行下标**；下标 0 是保留的 dummy 行。
- 删除行 = `swap-with-last + pop_back`：被删行消失，**原来最后一行搬到被删位置**，其它行下标不变。
  所以 instance 不是永久稳定的身份标识，别把它写进持久化数据。

### 行怎么分配（内存）

- SoA 的分配器：`utils::StructureOfArraysBase<HeapArena<>, ...>`（`StructureOfArrays.h:710`）；
  `HeapArena = Arena<HeapAllocator, NoLock, Untracked>`（`Allocator.h:840`）——一个带名字/统计/
  锁策略的 allocator 门面，底层 `aligned_alloc`。这里的 `Arena` **不是** bump allocator；
  ECS 也没有用 `LinearAllocator`（那是给 `ArenaScope` 用的）。
- 一次容量增长 = **一次分配**（`StructureOfArrays.h:273` `setCapacity`）：
  - 按 `max(alignof(max_align_t), alignof(列...))` 对齐；
  - `getNeededSize(capacity)` 把**所有列**排进**同一个 buffer**；
  - 增长倍率 1.5×（`ensureCapacity`，`:298`）；
  - 扩容时 `move_each` 逐列搬到新 buffer，再释放旧 buffer。
- 结论：**不要缓存指向行/列的指针或引用**（扩容、swap-with-last 都会让它们失效）；缓存 `Entity`，
  需要时现取 `Instance`。`TransformRef` 就是这么写的（`Ecs/TransformRef.h:10-12`）。
- payload 是各自 `new` 的，行的 SoA 里放指针或数值列：
  - Moon 侧 `EcsManager<T*>`：`Create` 里 `new T(...)`、`Destroy` 里 `delete`
    （`Moon/core/EcsManager.h:47-72`）；
  - 引擎侧：`LightManager`/`CameraManager` 存 `Slot*`（payload + `TransformRef`），
    `MaterialManager` 存 `MaterialData*`，`PostProcessManager` 存 `PostProcessStack*`，
    `ReflectionProbeManager` 存 `ReflectionProbeData*`，`EntityInfoManager` 存 `EntityInfo*`；
  - `TransformManager`（12 个数值列）与 `RenderableManager`（MODEL /
    CUSTOM_BOUNDING_SPHERE / FRUSTUM_BEHAVIOUR 3 列）是纯值列，无堆 payload。
- Moon 侧 `EcsManager<T*>` 与引擎侧 manager 同构（同一个 SICM 基类），内存行为一致。

## 4. 生命周期

### ManagerSet（`Ecs/ManagerSet.h:40`）

- 进程级（`Core::Context` 持有）；`Scene` 持引用；同一 entity 可以进多个 scene，共享同一套行。
- `CreateEntity()`：只分配 id，不建行；`CreateEntityWithTransform()`：id + transform 行
  （`ManagerSet.h:50/54`）。
- `DestroyEntity(e)`（`ManagerSet.cpp`）：先销毁 Light/Camera（payload 里的 `TransformRef` 要读
  transform 行，必须在 transform 行之前走），再 Renderable → Material → PostProcess →
  ReflectionProbe，然后 `EntityInfo` 行、`Transform` 行，最后释放 id。
- `Gc()`：清掉"id 已死但行还在"的行（`gc(entityManager, destroy)`）。

### Core::SceneSystem::Scene（`Core/SceneSystem/Scene.h:150` 起的私有成员）

- `CreateEntity(name, tag)`（`Scene.cpp:173`）：`ManagerSet::CreateEntityWithTransform()` →
  `EntityInfoManager::Create(name, tag, active=true)` → 加入 `Ecs::Scene` 与 `m_entityByIndex`
  （pick 表）。名字为空时用自增编号。
- `RemoveEntity(e)`（`Scene.cpp:194`）：
  1. 不是成员 → false；
  2. 先读 `Ecs::ChildrenOf`（父行销毁后子节点会被摘成根，再也找不到）；
  3. 从成员表、pick 索引表移除；
  4. `DestroyEntityRows(e)`：`ManagerSet::DestroyEntity`（所有行 + id），**之后**调
     `m_entityRemovedHook(e)`（Moon 侧 `EcsContext` 在这里 `ReleaseTopoShape`）；
  5. 递归删除子实体。
- `HasEntity(e)` = `Ecs::Scene::HasEntity`（成员 **且** 存活）；`FindEntityByName/Tag` 查
  `EntityInfoManager`；`EntityOfEntityIndex` 查 `m_entityByIndex`。
- `DelayDestroyEntity(s)`：先入 `m_delayEntities`，`Update` 里统一 `RemoveEntity`。
- `CollectGarbages()`（`Scene.cpp:240`）= `Ecs::Scene::Gc()` + pick 索引按 `HasEntity` 修剪。
  **当前没有生产调用点**（只有测试调）；manager 的行也不会因 entity 死掉自动消失，得靠
  `ManagerSet::Gc()` 或逐个 `DestroyEntity`。现在正常删除都走 `RemoveEntity`，所以问题不大；
  若绕过 Scene 直接 `ManagerSet::DestroyEntity`，Scene 里会留下 stale 成员直到 GC。
- `~Scene`：对每个成员**先**调 removed hook（释放 Moon 侧形状），**再** `DestroyEntity`。
- 序列化（`Scene.cpp:332`）：`<scene version="2">` → `<actors>` → `<actor name tag active id parent>`
  （`id` 是文档内序号；**`parent` 是父的文档内序号 + 1，0 = 无父**），子节点
  `<components>`/`<behaviours>` 里是 `<component type="..."><data ...>`（Transform 的
  position/rotation/scale 等）。读到没有 version 2 的文件时不恢复父子（平铺）。
- 拾取：`PickToken = GetEntityIndex(e) + 1`（`PickingRenderPass.cpp:27`；id 像素 24 位，entity id
  32 位，所以传索引+1，0 保持"没东西"）；解码 `Scene::EntityOfEntityIndex`。

## 5. 引擎侧 8 个 manager 一览

| manager | 行内容 | 建行时机 |
|---|---|---|
| `TransformManager` | 12 个值列：local pos/rot/scale/matrix、world matrix/pos/rot/scale，父子链表 parent/firstChild/next/prev（`TransformManager.h:123`） | `CreateEntityWithTransform`、`Create` |
| `EntityInfoManager` | `name`、`tag`、`activeSelf` | `Scene::CreateEntity`（每个 entity 都有） |
| `RenderableManager` | model 指针、自定义包围球、frustum behaviour | 需要渲染时 `Create` / `Ecs::EnsureRenderable` |
| `LightManager` | `Slot*`：Light + `TransformRef` | 需要时 `Create(e, transforms)` |
| `CameraManager` | `Slot*`：Camera + `TransformRef` | 需要时 `Create(e, transforms)` |
| `MaterialManager` | `MaterialData*`：材质槽、owning 实例、user matrix、可见性 flags | `Ecs::EnsureMaterials` 或显式 `Create` |
| `PostProcessManager` | `PostProcessStack*` | 需要时 `Create` |
| `ReflectionProbeManager` | `ReflectionProbeData*` | 需要时 `Create` |

`TransformManager` 的父子关系是侵入式链表（4 列），reparent/断链 O(1) 且不分配
（`TransformManager.h:9-10`）；世界矩阵按 `world = parentWorld * local` 传播。
`active` 是 `activeSelf` 与所有祖先的与（`EntityInfoManager.h` 的注释；工具函数
`Ecs::SetActiveRecursive`）。

## 6. 行上的自由函数

- `Ecs/EntityInfoOps.h`（签名均为 `(Core::SceneSystem::Scene&, Entity, ...)`）：
  `NameOf` / `TagOf` / `ParentOf` / `ChildrenOf` / `SetParent` / `ChildEntityByName` /
  `SetActiveRecursive`。名字/标签/active 在 `EntityInfoManager`，父子在 `TransformManager`。
- `Ecs/MaterialOps.h`：`EnsureMaterials` / `MaterialsOf` / `MaterialAtIndex` /
  `SetMaterialAtIndex` / `SetMaterialInstanceAtIndex` / `FillWithMaterial` /
  `FillWithMaterialInstance` / `RemoveMaterialAtIndex` / `RemoveMaterialByInstance` /
  `RemoveAllMaterials` / `SetVisibilityFlags` / `VisibilityFlags` / `HasVisibilityFlags`。
- `Ecs/RenderableOps.h`：`EnsureRenderable` / `SetModel` / `ModelOf` / `SetFrustumBehaviour` /
  `ModelBoundingBox`。

示例：

```cpp
Ecs::TransformManager& tm = scene.GetTransformManager();
if (tm.HasComponent(e)) {
    Ecs::TransformManager::Instance i = tm.GetInstance(e);
    const Maths::FVector3 local = tm.GetLocalPosition(i);
}

for (Ecs::Entity child : Ecs::ChildrenOf(scene, e)) { /* ... */ }
```

## 7. 编辑器/渲染侧谁读哪行

- **渲染**：`SceneRenderer::ParseScene` 遍历 `scene.GetEntities()`，对每个 entity 读
  renderable / material / transform / info 行，直接读 manager，不经过 Actor。
- **拾取**：`PickingRenderPass` 写 `PickToken`；`Scene::EntityOfEntityIndex` 解码。
- **树**：`EntityTreeModel` 的每一项是 entity；名字/标签/可见性读 `EntityInfoManager`；
  拓扑锚点（`TopoRenderAnchor`：AllFaces / AllEdges / AllVertices）是子 entity，也在树里。
- **属性面板**：`EntityPropertyComponent`（原 `ActorPropertyComponent`）按 entity 读写行；
  Transform 直接写 `TransformManager` 的 world 列。
- **选择**：`SelectionManager` 存 entity；拓扑解析按 entity。
- **预览球**：`PreviewView` 有自己的 `Scene`（同一个 `ManagerSet`）；预览目标与灯是 entity。
- **文档**：`.moon` 由 `MoonDocument` 读写；特征仍由 `Feature` / `FeatureBody` 句柄操作（§8）。

## 8. Moon 侧：EcsContext 与特征

- `MOON::EcsContext`（`Moon/core/EcsContext.h:43`，单例）持 11 个 manager：
  - `Part::TopoShapeManager`（`Part::TopoShape`，形状/离散化）；
  - `EcsManager<FeatureData>`、`EcsManager<BodyData>`；
  - 8 个能力/几何行：`RepeatData`、`SectionsData`、`AxisLinkData`、`UpToFaceData`、
    `SketchData`、`DirectionData`、`AxisData`、`PlaneData`。
- 形状句柄：`CTopoShape`（命名空间仍是 `Core::ECS::Components`，历史遗留），按 entity 由
  `EcsContext::EnsureTopoShape` / `FindTopoShape` / `ReleaseTopoShape` 管理；释放时机就是
  `Scene` 的 removed hook。渲染锚点是它的子 entity。
- 特征系统（D 阶段现状）：
  - `Feature`（`Moon/feature/Feature.h:23`）是**唯一的特征类**（`Feature3D`/`DatumFeature` 已删）；
  - 数据在行里：`FeatureData`（type、参数、链接、subValues、referenceNames、sourcePath、
    previewShape）+ 能力行/几何行 + 形状行（`Part::TopoShape`）；
  - 类型语义在自由函数里：`FeatureOps::Create` / `Execute` / `IsToolSubtractive` 按 type 查表
    （`FeatureOps.cpp:68` 的 `kEntries` 15 项；`:201` 的 `kOperations` 14 项，外加 `Feature3D`
    形状行）；参数读写是 `FeatureOps*.h` 里的 `Xxx` / `SetXxx`；
  - `FeatureBody` 是编辑期句柄（`BodyData::chain` 是 entity 列表）；
  - 句柄保留的代价：call site 仍是 `Feature*`（444）/ `Feature&`（343）；迁到 entity +
    `FeatureOps` 是 D 的剩余工作。

## 9. 不变量与坑

1. 没有 `GetActor`；entity 上能挂的只有行，且行只能通过 manager 访问。
2. 不要跨 `Create` / `Destroy` 缓存 `Instance` 或指向行的指针/引用；传 `Entity`。
3. `EntityInfoManager` 的行不是"组件"——`Scene::CreateEntity` 一定建；其它行按需建。
4. active 的继承语义：有效状态 = `activeSelf` 与所有祖先的与；写用 `Ecs::SetActiveRecursive`。
5. `RemoveEntity` 会递归删子实体；先读 children 再销毁父行；Moon 形状释放在 removed hook。
6. `Ecs::Scene::GetEntities()` 的顺序不是契约（成员表删除是 swap-with-last）。
7. `ManagerSet` 是进程级的；`Scene` 析构会销毁本 Scene 成员的行 + id，但不会销毁 manager。
8. `CollectGarbages()` / `ManagerSet::Gc()` 目前没有生产调用点；正常删除走 `RemoveEntity`
   （`DelayDestroyEntity` → `Update`）。
9. 文档 v2 的 `<parent>` 是文档内序号 + 1，不是 entity id；旧文件父级不恢复。
10. 特征的 S5 迁移有 5 处回归已修（`docs/ECS-C阶段交接.md` §7.5–§7.9）；动 `FeatureOps` 的
    输入解析（`ProfileFace` / `BaseSolidShape`）与 `getToolShape` / `IsToolSubtractive` /
    `isRefineActive` 前先看那份清单。

## 10. 测试与验证

- 独立测试工程 `Tools/SceneEcsTest`（消费 `Build` 里编好的 `MoonRender.lib`，不参与主构建）：
  - `ecs2_test`：`Ecs::ManagerSet` / `Ecs::Scene` / 各 manager 行 / 多 scene 共享 / 销毁 / GC；
  - `scene_test`：`Core::SceneSystem::Scene`（CreateEntity、transform 父子传播、active 继承、
    序列化往返含父子恢复、RemoveEntity 释放行、CollectGarbages）；
  - `moon_ecs_test`：Moon 侧 `EcsManager<T*>`（FeatureData / BodyData / 能力行）的
    Create / Find / Destroy / gc；
  - `scene_bench` / `ecs2_bench`：基准。
- 运行（DLL 需要 `Build\bin\Release` 在 PATH 上）：

```powershell
cmake --build Build --target Moon --config Release -- /nologo /m:1
cmake --build Build\SceneEcsTest --config Release -- /nologo /m:1
$env:PATH = "D:\Project\UseQt\Build\bin\Release;D:\Project\UseQt\Build\Extern\Release;" + $env:PATH
Build\SceneEcsTest\Release\ecs2_test.exe
Build\SceneEcsTest\Release\scene_test.exe
Build\SceneEcsTest\Release\moon_ecs_test.exe
```

- Moon 侧没有无头测试（几何/UI 依赖 OCCT + GL）；建模行为靠真机回归。已确认：文档打开、
  STEP 面上草图 → pad/pocket、选择/拾取；待回归：属性面板、材质预览、pattern/mirror 的减法
  预览、场景切换、primitive。

## 11. 已知缺口 / 后续

- D 的 call-site 迁移：`Feature*` 444 / `Feature&` 343 → `Ecs::Entity` + `FeatureOps`；
  然后删 `Feature` / `FeatureBody` 句柄。
- primitive（Box/Sphere/Cone/Cylinder）不随 `.moon` 保存（类型是 `Feature3D`，无参数、无 source）。
- `CollectGarbages()` / `ManagerSet::Gc()` 无生产调用点（§9.8）。
- 命名遗留：`Core::ECS::Components`（`CTopoShape` 等，37 处）、`.moon` 的 `<Actor>` 元素名、
  注释里的 24 处 `Actor` 字样。
- `docs/FeatureModeling.md` 描述的仍是 `TopoActor` / `Feature : TopoActor` 的旧世界（历史文件）。

## 12. 相关文档

- `docs/API.md` §2.1/§2.2：当前 ECS / Scene 的 API 速查（已按 entity 重写）
- `docs/FeatureRebuild.md` §4c/§4d：C 阶段与 S5 迁移的过程记录（历史）
- `docs/ECS-C阶段交接.md` §7：本轮收尾的 5 个回归、修复、真机验证清单、落地建议
- `docs/ECS-Refactor.md` / `docs/ECS-Handoff.md` / `docs/ECS-NewLayer.md`：历史文档（旧世界）
- `docs/FeatureModeling.md`、`docs/SketcherObj.md`：特征/草图侧，部分内容可能仍按旧 Actor 写
