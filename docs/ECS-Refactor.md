# ECS 重构：从「Actor 拥有组件」到 filament 形状

> **历史文档（2026-12-08 注）**：这里记录的是"数据层搬迁"那一阶段（`Actor` 还在、组件还在）的过程与实测数据。
> 终点比本文写的更远：`Actor` 与组件层已经**删除**，编辑器只剩 entity + manager 行。
> 当前状态见 `docs/FeatureRebuild.md` §4d.15 和 `docs/ECS-C阶段交接.md` §7；本文里"`Actor` 保留为句柄"
> 之类的结论已不再成立。

目标：`Actor` 退化为 entity id 句柄，组件数据由各类型 manager 以 SoA 拥有，
调用链变成 `Entity → Instance → SoA 列`。参考 filament 的 `SingleInstanceComponentManager`
与 `FTransformManager`。

> 维护提示：这份文档只能用编辑器的 write/edit 写，**不要用 PowerShell 的 Set-Content**
> （会按本地代码页写出，中文变乱码）。

## 目标结构

```
utils::EntityManager (Extern/filament-utils)   —— 全局实体 id 分配器（32 位，带 generation）
Scene
 ├── std::vector<Entity> m_entities           —— 场景成员列表（等价 FScene::mEntities）
 ├── TransformManager                         —— SICM<local TRS, local/world matrix, parent/firstChild/next/prev>
 ├── RenderableManager / CameraManager / LightManager / MaterialRendererManager / ...
 └── （编辑器侧的 Actor 只是句柄，不持有数据）

调用：
   Entity e = scene.CreateActor(...);
   Instance i = scene.GetTransformManager().GetInstance(e);   // 一次哈希
   transformManager.GetWorldMatrix(i);                        // 列内连续访存
```

## Actor 变成句柄（最终形态）

`Core::ECS::Actor` 从「对象」变成「句柄」（只有 Entity + Scene* + 名字/tag/层级），
组件数据全部在 manager 里。`Actor::transform` 最终会变成转发到 `TransformManager` 的代理。

## 完成度对照

| 目标里的要求 | 状态 | 证据 |
| --- | --- | --- |
| Actor 不再是数据所有者 | ✅ | `Actor::m_components` 已删；组件由 `Scene` 的 `ComponentStore<T>` 持有；transform 是 `(TransformManager*, Instance)` 句柄 |
| 组件数据由 manager 以 SoA 拥有（Entity → Instance → SoA） | ✅ | `TransformManager`/`RenderableManager`/`CameraManager`/`LightManager`/`MaterialRendererManager` + `ComponentStore<T>`（`SICM<T*>`） |
| Scene 持有 manager 与 entity 列表 | ✅ | `Scene` 继承 `ComponentRegistry`，含 5 个 manager + `std::vector<Entity> m_entities` + `m_actorByEntity` |
| 序列化迁移 | ✅ | `Actor::OnSerialize` 遍历 store，格式不变；无头测试有往返覆盖 |
| 拾取/渲染迁移 | ✅ | `BuildSceneBvh`、可绘制物收集、灯光、后期栈、反射探针、`SceneView` 三处循环全部 entity-first；`FastAccessComponents` 已删除 |
| 编辑器迁移 | 部分 | 编辑器取组件已经走 `GetComponent/GetComponents`（新存储）；树行仍以 `Actor*` 为键，见「范围外/有意保留」 |
| 每步真实编译验证 | ✅ | 每一轮 `cmake --build ... --target Moon`，另有 `Tools/SceneEcsTest` 的无头测试与 benchmark |

### 关键数字（20000 个 actor，Release）

| 阶段 | 每 actor | 说明 |
| --- | --- | --- |
| create | 2.53 µs | 修复 O(N²) 后（原来 475 µs） |
| transform 读 / 写 | 0.01 / 0.10 µs | 列内连续访存 |
| `GetComponent<T>` | 0.04 µs | 一次类型哈希 + 一次实体下标 |
| `Scene::Update` 一帧 | 0.32 ms 总计 | 60fps 预算的 2% |

## 组件 → manager 映射

按「每帧是否按类型遍历全体」决定存储形态。**全部由 manager 拥有**，但 manager 内部
可以用 SoA 列，也可以退化成 slot 数组（重对象）。

| 现组件 | 新 manager | 存储 | 状态 |
| --- | --- | --- | --- |
| CTransform | `TransformManager` | SoA 12 列 | ✅ |
| CModelRenderer | `RenderableManager` | SoA 3 列 | ✅ |
| CCamera | `CameraManager` | 指针列（manager 拥有 Camera） | ✅ |
| CLight + 5 个子类 | `LightManager` | 单列（Light payload） | ✅ |
| CMaterialRenderer | `MaterialRendererManager` | 指针列（manager 拥有 MaterialRendererData） | ✅ |
| CPostProcessStack | `PostProcessManager` | 指针列 | ✅ |
| CReflectionProbe | `ReflectionProbeManager` | 指针列 | ✅ |
| ~~CBatchMesh{Line,Point,Triangle}~~ | ~~`BatchMeshManager`~~ | — | ❌ 已删除（2026-12-04）：唯一还活着的行为"给子 domain 上色"搬进 `CTopoShape`，拾取用的层标记换成 `CTopoRenderAnchor` |
| CTopoShape (Moon) | `TopoShapeManager` | 指针列 | ✅ 2026-12-04：挂在 Moon 侧 `MOON::EcsContext`（payload = `Part::TopoShapeData`） |

## 迁移阶段

1. **地基（已完成）**：`Entity` 别名 + `TransformManager`（FTransformManager 的移植）。
2. **身份打通（已完成）**：`Actor` 持有 `ECS::Entity`（构造时 create、析构时 destroy），
   `Scene` 维护 `std::vector<Entity> m_entities`（Create/Add/Remove/Destroy/CollectGarbages
   五处同步），新增 `Scene::GetEntities()`。
3. **渲染层解耦（已完成）**：`Rendering::Entities::Camera/Light` 只依赖 `ITransform`，
   不再持有 `Maths::FTransform&`。
4. **transform 数据搬进 manager（已完成）**：`CTransform` 变成
   `(TransformManager*, Instance)` + detached 暂存；`Scene` 拥有 `TransformManager`；
   `Actor::SetScene` / `DetachFromScene` 负责 attach/detach。
5. **逐个组件迁移（进行中）**：Transform / Renderable / Camera / Light / MaterialRenderer ✅；
   剩下 PostProcess、TopoShape、BatchMesh*、ReflectionProbe。
6. **Actor 不再拥有组件（已完成）**：`Actor::m_components` 已删除，组件对象由 `Scene` 的
   `ComponentStore<T>` 持有（`Scene` 继承 `ECS::ComponentRegistry`），`GetComponent<T>` 变成
   一次哈希 + 一次数组下标（不再有 `dynamic_pointer_cast` 线性扫描）。
7. **调用方迁移（基本完成）**：
   - 渲染侧的可绘制物收集已改成"遍历 `Scene::GetEntities()` + `RenderableManager` 列"；
   - 灯光收集（`FindActiveLights`）、后期处理栈查找（`FindPostProcessStack`）、
     反射探针收集（`FindActiveReflectionProbes`）同样改成 entity-first；
   - `Scene::FindMainCamera`、`BuildSceneBvh`、`computeBoundingBox` 和 `SceneView` 的三个
     循环（取景球、是否有可框选内容、是否有三角面可查）都改成 entity-first；
   - **`FastAccessComponents` 已整体删除**（`modelRenderers` / `cameras` / `lights` /
     `postProcessStacks` / `reflectionProbes` 五个人工维护的组件指针数组都没有了），
     渲染/拾取/取景全都走"实体列表 + manager 列"；
   - `Scene::GetActor(Entity)`（entity → actor 的哈希表）是把编辑器/渲染侧现有
     `Actor*` 代码接到新形状上的桥；
   - `Update/FixedUpdate/LateUpdate` 的 per-frame 快照改成复用一个成员 vector
     （原来每帧 `auto actors = m_actors;` 分配 + 拷贝三次）。
   还剩：编辑器侧 `Actor*` → `Entity`（树面板/选择集）、`TopoActor` 子类改为组件、
   `Actor::transform` 是否变成 `TransformProxy`。

## 范围外 / 有意保留的部分

这几处**不是存储问题**，属于对象模型或编辑器 UI，改它们的收益和风险都不在这个重构里：

- **`TopoActor` / `Feature` / `Feature3D` 继承链**（`Moon/core/component/TopoShapeActor.h`）。
  `TopoActor` 只多存一个 `Part::TopoShape*` 和三个渲染子 actor 的建法，但它是 CAD 特征
  体系的基类（`Feature : TopoActor`，`Feature3D : Feature`，还有撤销/重做、参数化重建的
  虚函数）。把它拆成"普通 Actor + 组件"等于重做特征系统，和 ECS 存储无关；真正属于 ECS
  的部分（`CTopoShape` 组件、`CModelRenderer`/`CMaterialRenderer` 数据）已经在 manager/
  store 里了。
- **`EntityTreeModel`（编辑器树）** 仍然以 `Actor*` 为键：树行需要名字、父子关系、图标、
  重命名状态，这些都是"编辑器对象"的属性，不是组件数据。`Scene::GetActor(Entity)` 已经
  就位，等树本身要大改（比如行改为懒解析）时再迁移。
- **`Actor::transform` 仍是 Actor 的成员**：它现在是一个纯句柄（`TransformManager*` +
  `Instance`，detached 时才暂存一份 `Maths::FTransform`），构造早于场景、且 `actor.transform`
  是公开 API。改成 `TransformProxy` 只能省下 detached 状态的那份暂存，收益不足以动它。

## 验证

编译之外，`Tools/SceneEcsTest` 是一个**真正跑起来**的无头集成测试：它链接主构建产出的
`MoonRender.lib`，在没有 OpenGL 上下文的进程里驱动一个 `Scene`（`Scene` 的构造函数只
`new BvhService`，而它的构造函数是空的），覆盖：

- 创建 actor → 分配 Entity、在 `TransformManager` 建行；
- transform 读写走 manager，父子世界变换传播；
- 组件落在 `Scene` 的 `ComponentStore<T>` 里，`AddComponent` 幂等、
  `HasComponent`/`GetComponents` 能看到 store 内容；
- `RemoveComponent<T>()` 清掉 store 项并释放 manager 行（第二次调用返回 false）；
- actor 离开场景（`RemoveActor`）后：transform 回到暂存数据、`GetActor` 查不到、
  组件仍归它所有；`AddActor` 回来后又回到 manager 的行上；
- `MarkAsDestroy` + `CollectGarbages` 真正删除 actor 并清掉 entity 映射；
- 层级（parent/children）簿记；
- 场景序列化往返（名字、transform 值、组件都还原）；
- 销毁 actor 释放 manager 行、entity → actor 表项、entity 列表清空。

```powershell
cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
cmake --build Build/SceneEcsTest --config Release
Build/SceneEcsTest/Release/scene_test.exe    # 打印 OK
Build/SceneEcsTest/Release/scene_bench.exe 20000 detail
```

它不在主构建里（`Tools/CMakeLists.txt` 没有引用它）：它消费已构建的库，是开发工具。

### benchmark 抓到的 O(N²)

`scene_bench` 第一次跑就抓到一个真问题：**创建 actor 是 O(N²)**。

- 20000 个 actor：create 9515 ms（475 µs/个），随 N 线性增长（1k: 27 µs，5k: 123 µs）；
- 二分结果：`new Actor` 只要 0.86 µs，`AddComponent` 0.59 µs，O(N) 全在
  `TransformManager` 的 attach 上；
- 根因：`CTransform::Attach` 用 `Open/CommitLocalTransformTransaction` 包住三个
  `SetLocal*`，而 commit 会调用 `ComputeAllWorldTransforms()`——每加一个 actor 就把
  全场景的世界矩阵重算一遍。明明刚建的行没有子节点，逐个 set 只会重算它自己。
- 修复：去掉那个事务（见 `CTransform.cpp` 的注释）。

修复后（同一台机器，Release）：

| 阶段 | 20000 个 actor |
|---|---|
| create | 50.55 ms（2.53 µs/个，原来 9515 ms） |
| read（world position） | 0.20 ms（0.01 µs/个） |
| write（local position） | 1.93 ms（0.10 µs/个） |
| 类型查找（`GetComponent<T>`） | 0.84 ms（0.04 µs/个） |
| `Scene::Update` 一帧 | **0.321 ms/帧**（0.016 µs/个） |
| destroy | 75.6 ms（3.78 µs/个，见下） |

`Scene::Update` 那一行是整个重构最关心的数字：20000 个 actor 走一遍
actor → 组件 → 回调只要 0.32 ms，60fps 预算（16.6 ms）里占 2%。

destroy 还带一点超线性（5k: 1.48 µs/个，20k: 3.78 µs/个），来自
`Scene::DestroyActor → ForgetEntity` 里对 `m_entities` 的 `std::remove`。它是"一次性场景
拆除"路径，不在每帧预算里，所以先留着；如果要批量删实体，改成 swap-remove + 把顺序语义
说清楚即可。

## 第 6 步：组件搬出 Actor

旧的 `Actor` 有两个数据源：`Scene` 里的 manager（数据）和 `Actor::m_components`
（`vector<shared_ptr<AComponent>>`，对象 + 线性查找）。第 6 步把后者删掉：

- `Core/ECS/ComponentStore.h`：`IComponentStore` + `ComponentStore<T>`。
  一个类型一个 store，`SICM<T*>` 存指针、store 拥有对象；提供
  `Has/Get/Destroy/DestroyAll/Attach/Detach/Serialize/CreateDefault/Visit`。
- `Core/ECS/ComponentRegistry.h`：store 注册表（`type_index → store` + 稳定顺序的 list），
  以及按实体批量 attach/detach/destroy。**独立于 Actor/Scene**，因为
  `Actor.inl` 要用它而不能 include `Scene.h`（Scene 又 include Actor，循环包含会让
  MSVC 前端直接 ICE，见 Actor.inl 的注释）。
- `Scene : public API::ISerializable, public ECS::ComponentRegistry`，四个 manager 仍然是成员。
- `Actor`：`m_components` 删除，新增 `m_componentRegistry`（`SetScene` 时指向 Scene）。
  `AddComponent/GetComponent/RemoveComponent/HasComponent/GetComponents/ForEachComponent/
  OnSerialize/OnDeserialize` 全部走 store。`CTransform` 仍是 Actor 的成员
  （构造早于场景，且 `actor.transform` 是公共 API），`GetComponent<CTransform>` 返回它。

序列化格式不变：组件类型仍是 `typeid(T).name()`，transform 仍排在最前；反序列化沿用原来的
typeid 分支（每个分支调用 `AddComponent<T>()`，现在落到 store 上）。

配套修的两个坑：

- `ComponentStore<T>::CreateDefault` 对抽象类型（`CLight`）要 `if constexpr` 跳过，
  否则 `new T(owner)` 会为了一个"只用来查基类"的实例化而编译失败。
- `Scene.h` 缺 `Intersection.h`（`HitRes`/`PointPickRes`），以前靠包含顺序碰巧成立，
  现在补上了。

## 第 3 步：渲染层解耦

新增两个文件：

- `Rendering/Entities/ITransform.h`：不持有内存的变换句柄接口（读 world position/rotation、
  forward/up/right，写 world position/rotation，以及给调试灯光用的 local setter）。
- `Rendering/Entities/TransformHandle.h`：`Entity::transform` 的新类型 = `ITransform*` +
  一个 owned（身份变换）兜底。`ReferenceOrValue` 是 `std::variant<T, T*>`，装不了抽象类型。

`CTransform` 直接 `public ::Rendering::Entities::ITransform`；`CCamera`/`CLight` 把
`p_owner.transform`（`CTransform&`）交给渲染实体。改到的调用点只有 3 处。

## 第 4 步：transform 进 manager

**归属**：`TransformManager` 是 `Scene` 的成员。行不是随实体创建，而是随"进入场景"创建：

- `Actor::SetScene(Scene&)` → 遍历组件 `OnAttachToScene` → `CTransform::Attach`：建行，
  把暂存 local TRS 灌进去（`OpenLocalTransformTransaction/Commit` 批量）；
- `Actor::DetachFromScene()` / `~CTransform` → 把 local TRS 拷回暂存，销毁行；
- `Actor::~Actor` 在销毁实体 id **之前** detach（组件析构在 dtor body 之后）。

`GetFTransform()` 已删除，4 处调用改为：`TransformManager::SetParent`、
`owner.transform.GetWorldMatrix()`（绘制）、
`Frustum::BoundingSphereInFrustum(sphere, const FMatrix4&)`（内部用新加的
`Maths::FTransform::DecomposeWorldMatrix()` 拆 TRS）、`GizmoBehaviour` 的 `TransformPose`。

**50k 实测**：

```
50000 transforms
  create               12.61 ms
  per-object edits      3.87 ms   （含每次 GetInstance 的哈希查找）
  batched edits         4.04 ms   （Open/Commit transaction）
  world column scan     0.06 ms   （遍历 GetWorldMatrices()：50k × 64B ≈ 53 GB/s）
  bytes/transform        240
```

## 第 5 步：通用 attach 钩子 + 组件陆续迁移

组件的生命周期钩子是 `AComponent::OnAttachToScene(Scene&)` / `OnDetachFromScene()`
（默认空实现）。`Actor::SetScene` 遍历 `m_components` 调 attach，`DetachFromScene()`
调 detach，`AddComponent` 在 actor 已在场景里时给新组件补一次 attach，
`RemoveComponent` 先 detach 再 erase。迁移一个组件的模板固定成：

1. 写一个 `XxxManager`（SICM 列 + `At<E>()` 访问器，和 `TransformManager` 同形）；
2. 组件对象变成 `(manager*, instance)` 句柄 + detached 时的暂存成员；
3. 实现两个钩子：attach 建行并灌入暂存值，detach 拷回并删行；
4. 调用方一行不改（`GetComponent<Xxx>()` 仍然返回那个句柄）。

### RenderableManager（CModelRenderer）

数据（`Model*` / `BoundingSphere` / `EFrustumBehaviour`）进三列；
`CModelRenderer::EFrustumBehaviour` 变成 `RenderableManager::EFrustumBehaviour` 的别名
（枚举值不变，场景文件兼容）。**50k 行实测**：`create 3.20 ms, column scan 0.000 ms`。

### CameraManager（CCamera）：重对象形态

相机是重对象（矩阵、视锥、缓存），拆列没有意义。`CameraManager` 的行里只有一个 `Camera*`，
对象由 manager `new/delete`：

```cpp
using Base = utils::SingleInstanceComponentManager<::Rendering::Entities::Camera*>;
// Create: 行里放 new Camera(transform)
// Destroy: delete 行里的指针，再让 SICM 做 swap-with-last
```

好处是 **Camera 对象的地址稳定**（SoA 扩容只搬指针），`CCamera::GetCamera()` 仍可返回
`Camera&`，编辑器/渲染侧一行没改。

### LightManager（CLight + 5 个子类）

5 个灯类保留为句柄（场景文件的组件名、Add Component 菜单都不动），负载
`Rendering::Entities::Light` 进 `LightManager` 的单列。子类里的 `m_data.xxx` 全部改成
`Data().xxx`。

渲染侧的 `LightSet` 从 `vector<reference_wrapper<Light>>` 改成 `vector<Light>`（**拷贝**）：
引用会指向 manager 的列，而列在新增 actor 时会搬家；灯只有几十个，每帧拷一份可以忽略，
而且渲染循环因此变成连续遍历。

### MaterialRendererManager（CMaterialRenderer）

负载 `MaterialRendererData`（材质实例数组 + 拥有的实例 + user matrix + visibility flags）
由 manager 拥有（指针列）；组件方法通过 `D()` 访问。attach/detach 时 `materials` 数组按值
拷贝、`ownedInstances`（`vector<unique_ptr>`）move（被指对象地址不变，所以数组里的指针仍有效）。

**顺手删掉了 10KB/actor 的死数据**：`m_materialNames`（`std::array<std::string, 255>`）
只被 `UpdateMaterialList()` 写入、全项目从未读取。该函数现在是空实现（保留签名）。

## 背景：为什么 transform 不能先搬

`Rendering::Entities::Entity` 原本是 `ReferenceOrValue<Maths::FTransform>`，即渲染层持有
ECS 组件的 `FTransform&`，而且 `Camera` 还会**写**它（视角导航）。SoA 的列会搬家，
不能持有指向列内的引用，所以先做了第 3 步的 `ITransform`。

## 与旧实现的行为一致性

- 世界矩阵 = `parentWorld * local`；world TRS 由矩阵分解（与 `Maths::FTransform` 同一套公式）。
- 父子关系用四列侵入式链表；删除时先把结点从链表摘出、子节点变孤儿并保持世界变换。
- `SetWorldPosition/Rotation/Scale` 会反解 local。
- 批量修改走 `OpenLocalTransformTransaction()/CommitLocalTransformTransaction()`。
- 一处刻意的修正：`SetLocalTransform(matrix)` 会把矩阵分解回 local TRS。

## 写下一个 manager 时会踩到的坑（已验证）

1. **不要用 `SICM::elementAt()` 访问第 0 行。** 它有 `assert(index)`，而第 0 行是保留的
   哨兵行（根节点的恒等父节点）。manager 内部要走 SoA 的 `elementAt`
   （`StructureOfArraysBase::elementAt`，没有断言）。各 manager 因此都有私有 `At<E>(i)`。
2. **哨兵行必须显式初始化成恒等。** `Structure{}` 会把标量列零初始化，于是 scale 是
   `(0,0,0)` 而不是 `(1,1,1)`。
3. **`SwapNode()` 需要一个临时行**（`end()`）：调用前必须 `soa.ensureCapacity(size + 1)`。
4. **`Maths::FTransform` 的析构不会从父节点注销自己**：子节点先死会留下悬空的
   `std::function`。新 manager 没有 notifier，`Destroy()` 显式处理。
5. **在 `Core::...` 命名空间里不要写 `Rendering::...` 限定名**，会解析到 `Core::Rendering`；
   用 `::Rendering::...`。
6. **用 PowerShell 改文件会把中文写成 GBK**（`Set-Content`），代码文件保持纯 ASCII，
   文档只用编辑器的 write/edit。
