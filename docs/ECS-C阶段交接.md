# ECS 重构 C 阶段交接文档

> 交接时间：2026-12-08（收尾完成）
> 分支：`feature-ecs`，最新提交 `bbc6a513`（本轮改动**全部未提交**，等 review）
> 状态：**`Actor` 已删除** —— `MoonRender/include/Core/ECS/Actor.h` 与 `src/Core/ECS/Actor.cpp` 已删；
> Moon 构建 exit 0，三个无头测试全 OK；**渲染/拾取/树的真机回归还没做**
> 目标：**删除 `Actor`**（用户明确要求：本来的目标是重写 ECS，`Actor` 要被删掉）—— 已达成

**接手先读 §7（收尾记录），§2 是原来的计划、已全部执行。**

---

## 1. 现在是什么样

### 1.1 已经成立的形态（Filament 式）

| 概念 | 这里的实现 | Filament 对应 |
|---|---|---|
| 实体 | `::Ecs::Entity` = `utils::Entity`（32 位：17 位索引 + 15 位 generation，`Ecs::kEntityIndexMask`） | `utils::Entity`（`EntityManager::GENERATION_SHIFT = 17`，完全一致） |
| 实体表 | `Ecs::Scene`（`m_ecsScene`，`Scene::GetEntities()`） | `utils::EntityManager` |
| 组件存储 | 引擎侧 `Ecs::ManagerSet`：`TransformManager` / `RenderableManager` / `MaterialManager` / `CameraManager` / `LightManager` / `PostProcessManager` / `ReflectionProbeManager` / `EntityInfoManager`；Moon 侧 `MOON::EcsContext`：`TopoShapeManager` / `FeatureManager` / `BodyManager` / 各能力行 | `utils::SingleInstanceComponentManager<T>` |
| 行为 | 在 manager 行上，按 entity 遍历；没有"每对象一个类" | 渲染器直接遍历行 |

**拾取**（和 Filament 完全同构，源码依据见 §5）：

- 拾取像素里放的就是**实体索引 + 1**（0 表示空）：`Moon/renderer/PickingRenderPass.cpp` 的 `PickToken`。
- 解码：`Scene::EntityOfEntityIndex(index)` → **直接得到 `Entity`**，不再经过 `Actor`。
- 顶点属性 `domainId`（面/边/点的子形状 id）也用**叶子实体的索引 + 1**，和拾取像素同一编号。
- Filament 的做法（`D:\Project\C++\Qt-Filament`）：`View::pick()` → `PickingQueryResult{ utils::Entity renderable; ... }`，实现里 `identity = a<<16|b<<8|g; result.renderable = Entity::import(identity)` —— **拾取结果就是实体**。

### 1.2 这一阶段删掉/改掉的东西

- `TopoActor`（`core/component/TopoShapeActor.h/.cpp`）**已删除**。
- `CTopoShape` 不再持有 `Actor&`：构造是 `(::Ecs::Entity, Core::SceneSystem::Scene*)`，名称/标签/子节点/世界矩阵都走行。
- 形状句柄的所有权：`EcsContext` 按 entity 持有（`EnsureTopoShape` / `ReleaseTopoShape` / `FindTopoShape`），`TopoShapeHandleOf(Scene&, Entity)` 是唯一形式（actor 版重载已删）。
- 每帧驱动：`EcsContext::UpdateTopoShapes(dt)`，由 `SceneView::Update` 调用。
- `Scene::Update/FixedUpdate/LateUpdate` **不再遍历 actor**（`Actor` 的更新回调全是空实现、全仓无子类）；延迟销毁按 entity（`m_delayEntities` / `DelayDestroyEntity(s)`）。
- `Scene::SetEntityRemovedHook`：实体离开场景时通知 Moon 侧释放形状（引擎不可能知道 Moon 侧状态）。
- `ViewTool` / `SelectionManager` / `EntityTreeModel` / `PropertyWidget` / `PickingRenderPass` 的拾取与选择路径都已经是 entity。

### 1.3 验证方式（每次改动都要跑）

```powershell
# 1) 构建（注意必须是 /m:1，/m 会因沙箱禁止命名管道而静默 exit 1）
cmake --build Build --target Moon --config Release -- /nologo /m:1

# 2) 三个无头测试
cmake --build Build\SceneEcsTest --config Release -- /nologo /m:1
$env:PATH = "D:\Project\UseQt\Build\bin\Release;D:\Project\UseQt\Build\Extern\Release;" + $env:PATH
Build\SceneEcsTest\Release\ecs2_test.exe
Build\SceneEcsTest\Release\scene_test.exe
Build\SceneEcsTest\Release\moon_ecs_test.exe      # 全部应输出 OK

# 3) BOM 审计（edit/脚本写入会掉 UTF-8 BOM，MSVC 报 C2001/C2017）
#    对每个改动文件与 `git show HEAD:<path>` 对比首三字节，缺了就补
```

没有 Moon 侧的无头测试（需要 GL/OCC），所以**渲染/建模行为只能真机确认**；这也是这一阶段每一步都切得很小的原因。

---

## 2. 离删除 `Actor` 还差什么（**已全部完成**，见 §7）

`Actor` 现在只剩"**所有权 + 身份桥接**"两件事，行为已经全部在行里。按依赖顺序：

| # | 工作 | 量级 | 状态 |
|---|---|---|---|
| 1 | `parsescene.cpp` 收尾 | ~25 处 | ✅ glTF 导入的父子用 entity 栈，id 表删除 |
| 2 | `PropertyWidget.cpp` 剩余 `GetActor` | ~20 处 | ✅ Transform 分节直接读写 TransformManager 行 |
| 3 | `MaterialOps`/`RenderableOps` 的 `Actor&` 重载删除 | ~30 处 | ✅ 只剩 entity 形式 |
| 4 | `Scene` 的 actor API 与 `m_actorByEntity` 等删除 | ~90 处 | ✅ 只剩 `CreateEntity`/`RemoveEntity`/`HasEntity`/`FindEntityByName/Tag` |
| 5 | 删 `Actor.h/.cpp` | — | ✅ 已删，`Actor` 类型在代码里清零 |

### 2.1 `parsescene.cpp` 的具体情况

已改：`makeLight` 从 `Actor&` 改成 `::Ecs::Entity`（5 处调用改 `acN.GetEntity()`），**这一处未提交**。

还剩三处 `CreateActor`：

- **行 195**：由模型文件建 actor（`Ecs::SetModel` / `Ecs::SetMaterialAtIndex`）→ 改 `CreateEntity` + `Ecs::SetModel(scene, entity, model)` + `Ecs::SetMaterialAtIndex(scene, entity, 0, ...)`。
- **行 899 / 922**：场景读取时按 XML 建 actor，恢复父子用 `FindActorByID(parentActorIdx)`，并把 id 压栈（`parentStack`）。

**难点**：XML 里父节点存的是 **actor id**（`Actor::OnSerialize` 写 `m_parentID`）。改成实体后必须同时处理：

- 写入侧：把 `parent` 写成**实体 id**（`Ecs::Entity::getId()`）或"实体索引 + 1"；
- 读取侧：建一个临时 `id → Entity` 表恢复父子（`Ecs::SetParent`）；
- **兼容**：老文档里的 actor id 与实体 id 不是一回事。建议做法是升级文档版本号（`<scene version="2">`），读到旧版本时按旧规则映射，或直接不支持旧文档（需产品确认）。

父子恢复的现成 API：`Ecs::ParentOf` / `Ecs::ChildrenOf` / `Ecs::SetParent`（`MoonRender/include/Ecs/EntityInfoOps.h`）、`Ecs::NameOf` / `TagOf` / `ChildEntityByName`。

### 2.2 `Scene` 的所有权替换方案（第 4 步）

现在 `Scene` 用 `std::unordered_map<ECS::Entity, ECS::Actor*> m_actorByEntity` 既做**查找**又做**所有权**（`~Scene` 里 delete 这些对象）。

实体本身不是对象，`Scene` 不需要"拥有"任何东西——行归各 manager 所有。所以：

1. 删除 `m_actorByEntity` / `m_actorByEntityIndex` / `m_actorIdMap`；
2. `CreateEntity(name, tag)` 直接：`m_ecsScene.AddEntity(entity)` + 写 `EntityInfoManager` 行（name/tag/active）+ `TransformManager` 行；
3. `RemoveEntity(entity)`：递归子实体 → 各 manager `Destroy(entity)` → `m_ecsScene.RemoveEntity` → 调 `m_entityRemovedHook`；
4. `GetActor*`/`FindActor*` 全部改 entity 版（`GetEntityOfIndex`、`FindEntityByName/Tag` 已经存在）；
5. `Actor::OnSerialize/OnDeserialize` 搬成 `Scene::OnSerialize` 里按 entity + 行的自由函数。

### 2.3 迁移时的注意事项

- `Actor` 仍然为灯/相机/天球/大气提供 `SetActive`/`transform` 等**便捷转发**；这些在删除时都要改成行访问：
  - `Actor::SetActive` → `Ecs::SetActiveRecursive(scene, entity, flag)`
  - `Actor::transform` → `scene.GetTransformManager()` + `GetInstance(entity)`
- 拾取 id **绝不能**改成 `Entity::getId()`（32 位、带 generation）：shader 里是 float，只有 24 位尾数。必须继续用 `Ecs::GetEntityIndex`（17 位）。
- `Actor::GetID()` 还出现在文档格式与 `m_actorIdMap`；删除时要一并清理（见 §2.1）。

---

## 3. 已提交的提交链（`feature-ecs`，8 个）

| 提交 | 内容 |
|---|---|
`bbc6a513` | 拾取/选择/属性按 entity；Scene 去掉每帧对象循环；修三个调试期崩溃 |
`8f1d4b9e` | 形状脱离 Actor；删除 `TopoActor` |
`75062852` | 凸台首刀、草图颜色/透明度、树的拓扑行 |
`5ca270bb` | C 阶段 4d.9–4d.12 + 三个 bug（草图构建/材质行/树父节点） |
`885fff5d` | C 阶段 5–7：树与任务面板命令路径按 entity |
`b601a70d` | C 阶段 1–4：父子关系、`Scene` 只持 entity、`RemoveEntity` |
`9c05b37b` | S6 完成：删组件基础设施；`CTopoShape` 变句柄 |
`a6c71ddd` | 删 Model/Material/Geometry 组件；`CTransform` 变句柄 |

配套文档章节：`docs/FeatureRebuild.md` §4c.7–4c.13、§4d.1–4d.14（4d.13/4d.14 记了真机回归抓到的 bug 与定位方法）。

---

## 4. 血的教训（务必遵守）

1. **脚本化文本替换禁止用于改代码。** 本项目已发生三次事故，都是"编译通过但运行时炸"：
   - 替换文本里的撇号（`leaf's`）截断脚本字符串 → **整行 `domainId.push_back` 被吞掉** → merge 阶段 `std::vector::operator[]` 越界（调试构建才暴露）；
   - 替换命中注释块 → `MaterialOps.h` 里 `MaterialAtIndex` 的声明被吃掉；
   - 5 行花括号模式多匹配 → 删掉 4 个 `}`，只能 `git checkout` 重来。
   **代码改动一律用 `edit` 工具**（先读、唯一匹配、失败会说）；脚本只用于 grep/统计/BOM 审计。
2. **BOM**：`edit`/脚本写文件会掉 UTF-8 BOM，MSVC 报 `C2001/C2017`。每轮改完跑 BOM 审计并重编。
3. **`/m:1`**：`/m` 在沙箱下（命名管道被禁）会零输出 exit 1，别误判成 CMake 坏。
4. **静态初始化顺序**：`FQuaternion::Identity` 曾是动态初始化，被全局 `kDefaultCamera` 抢先读 → 零填充 → NaN → `ToMatrix4` 抛异常。凡是被其它 TU 的全局对象读的常量，必须常量初始化（`constexpr`）。
5. **销毁顺序**：`~Scene` 必须先 `DetachFromScene()` 再 `delete` actor；`TransformManager::SetParent` 现在对失效实例直接返回（调试断言的兜底）。
6. **空场景**：视图在 Home 页/刚关工程时也会 `Update`，`GetScene()` 可能为 `nullptr`（`CameraController` 与 `SceneView::Update` 已加保护，新增代码注意同样处理）。
7. **拾取 id 是实体索引**，不是实体 id、不是 actor id；`domainId` 只写不读（目前没有解码方），改动它不影响行为但**不要让它越界**。

---

## 5. 参考：Filament 的拾取实现（本地源码）

`D:\Project\C++\Qt-Filament\filament\`：

- `filament/include/filament/View.h`：`struct PickingQueryResult { utils::Entity renderable; float depth; math::float3 fragCoords; };` 与 `void pick(uint32_t x, uint32_t y, PickingQueryResultCallback cb, ...)`。
- `filament/src/details/View.cpp:1385`：读回拾取像素 → `int32_t identity = int32_t(a << 16u | (b << 8u) | g); pQuery->result.renderable = Entity::import(identity);`
- `libs/utils/include/utils/EntityManager.h:117`：`static constexpr const int GENERATION_SHIFT = 17;`（17 位索引 + 15 位 generation，和本仓库 `Ecs::kEntityIndexMask` 一致）。
- `libs/utils/include/utils/SingleInstanceComponentManager.h`：行式组件存储，本仓库 `Ecs::TransformManager` 等就是它的移植。

---

## 6. 接手后的第一步建议（2026-12-08 已执行完，保留作记录）

1. 跑一遍 §1.3 的验证，确认基线绿；
2. 提交 §2.1 里 `makeLight` 的改动（工作区里唯一未提交文件）；
3. 按 §2.1 → §2.2 → §2.3 推进，每一步保持"构建 + 三个测试 + 必要时真机确认"；
4. 每一步结束更新本文件的 §1/§2（以及 `docs/FeatureRebuild.md` 的对应 4d 小节）。

---

## 7. 收尾记录（2026-12-08）：`Actor` 删除完成

### 7.1 做了什么

`Actor` 只剩"所有权 + 身份桥接"，这一轮把两件事都搬进 `Scene` + 行，然后删掉类本身：

- **`Scene` 只剩 entity**：`CreateEntity` = `ManagerSet::CreateEntityWithTransform()` + `EntityInfoManager::Create()` + `Ecs::Scene::AddEntity`；`RemoveEntity` = 读子节点 → `ManagerSet::DestroyEntity`（所有行 + id）→ `m_entityRemovedHook` → 递归子实体；`CollectGarbages` = `Gc()` + 拾取索引表修剪。
- **`CTransform` 删除**：`Actor` 删掉后它是 dead code（全仓只剩它自己的 `.h/.cpp`，400 行）——它本来就是 `Actor::transform` 的句柄，数据在 `Ecs::TransformManager` 的行里，没有任何调用点还需要这个句柄。
- **删掉的 API**：`CreateActor`、`GetActor`、`GetActors`、`GetActorByEntityIndex`、`AddActor`、`DestroyActor`、`DelayDestroyActor`、`RemoveActor`、`FindActorByName/Tag/ID`、`FindActorsByName/Tag`、`GetAvailableID`、`m_actorByEntity*`、`m_actorIdMap`、`ForgetEntity`；`Actor::DestroyedEvent` 等四个静态事件一并消失。
- **新增**：`Scene::HasEntity(entity)`（成员 + 存活，替代 `GetActor(e) != nullptr`）、`Scene::FindEntityByTag`、`Scene::DestroyEntityRows`。
- **文档格式 v2**：`<scene version="2">`，`<parent>` = 文档内位置 + 1（0 = 无父）。读不到 version 2 就忽略 `<parent>`，老文件平铺加载。全仓没有 SaveScene，只有 `SceneManager::LoadSceneFromMemory`（读）和 `scene_test`（往返）碰它。
- **`MaterialOps`/`RenderableOps`**：`Actor&` 重载全删，entity 版补齐（含原来只有 Actor 转发版的可见性 flags / user matrix / `SetFrustumBehaviour` / `ModelBoundingBox`）。
- **其余调用点**：PreviewView、BvhService（`MeshInstance` 去掉 `Actor*`）、FeatureBody（`GetAnchor` → `GetScene` + `GetEntity`）、MoonDocument（body 的 `<Pose>` 按 entity）、PropertyWidget、树视图、SelectionManager、parsescene/io_occ_step、SceneView。
- **测试**：`Tools/SceneEcsTest/scene_test.cpp` 重写成 entity API（创建/行/父子/激活继承/序列化往返含父子恢复/移除释放行/后台销毁后的 Gc），`scene_bench.cpp` 同步。

### 7.2 验证

```powershell
cmake --build Build --target Moon --config Release -- /nologo /m:1   # exit 0
cmake --build Build\SceneEcsTest --config Release -- /nologo /m:1     # exit 0
ecs2_test.exe / scene_test.exe / moon_ecs_test.exe                    # 全 OK
```

**没做**：渲染/拾取/树/属性面板的真机回归（没有 Moon 侧无头测试，只能人工跑）。这是这次改动唯一的验证缺口，回归清单见 `docs/FeatureRebuild.md` §3/§4 对应条目。

### 7.3 这一轮踩的坑

1. **`edit` 工具会掉 UTF-8 BOM**：一轮改动下来 **22 个文件**掉了 BOM，`BvhService.cpp` 直接 `C2001 常量中有换行符`。BOM 审计必须**每轮**跑，不能只在最后跑一次：

   ```powershell
   # 对每个 ` M ` 的文件：HEAD 有 BOM 而当前没有 → 补回
   $files = git status --porcelain | Where-Object { $_ -match '^ M ' } | % { $_.Substring(3).Trim('"') }
   # （完整脚本见本轮会话；要点是 [System.IO.File]::ReadAllBytes + WriteAllBytes(BOM + bytes)）
   ```

2. **`ManagerSet::DestroyEntity` 先销毁行、再销毁 id**：`m_entityRemovedHook` 必须在它之后调；形状句柄 detach 读的是 Moon 侧 manager 的行，不受影响，但顺序写反会放大"实体已死、行还在"的窗口。
3. **`Ecs::Scene::HasEntity` 才是 `GetActor(e) != nullptr` 的等价物**：它同时查成员与存活。只查成员会让"已排队销毁"的实体继续被树/拾取当成活的。
4. **`~Scene` 现在销毁所有行**（以前只 detach info/transform）：因此 `PreviewView` 里 `m_scene` 仍必须最后声明（第一个销毁），否则预览的模型会活过场景。

### 7.4 命名与旧层的清理（2026-12-08 第二轮，已做）

先清"还看得见 actor/旧 ECS 字样"的债，全部是改名/删死代码，零行为变化：

- `ActorPropertyComponent` → `EntityPropertyComponent`（属性面板分节基类，内容本来就是 entity + 行名）。
- `SceneView::FitToSelectedActor` → `FitToSelectedEntity`；`HandleActorPicking` → `HandleEntityPicking`。
- `Core::ECS::Entity` / `ECS::XxxManager` → `Ecs::Entity` / `Ecs::XxxManager`（全仓）。
- **删掉 `MoonRender/include/Core/ECS/` 整个目录**：`Entity.h`（实体别名）+ 6 个 manager 兼容头；`Scene.h`/`SceneRenderer.h`/`GridRenderPass.h`/`scene_test` 改成直接 include `Ecs/*.h`。
- 文档：`docs/API.md` 的 §2.1/§2.2/§5.5–§5.7/§6/§7.1/§8 按 entity 重写；`docs/ECS-Refactor.md`、`docs/ECS-Handoff.md`、`docs/ECS-NewLayer.md` 顶部加"历史文档"注记（它们描述的是过程中的旧世界）。

**代码里现在只剩两处"旧名字"**：
- `Core::ECS::Components` 这个命名空间（`CTopoShape` / `HighLightOption`，Moon 侧自己的类），留给 D 阶段一起处理；
- `MoonDocument` 文档里的 `<Actor>` XML 元素名（`.moon` 文件里的历史格式，改它要带读兼容，收益为零，特意保留）。

注释里大量 "what Actor used to do" 是有意保留的历史说明。

### 7.5 真机回归抓到的第一个回归（与 `Actor` 无关，S5 遗留）

**症状**：在模型上选一个已有的面 → 任务栏提示 "offering 'Pad'" → 拖动箭头后 `[PadInteraction] there is no profile to build on`，随后刷屏 `Null shape` / `Generate Shape failed`，pad 为空。

**根因**：`FeatureOps::ProfileFace()`（[FeatureOps.cpp](Moon/feature/FeatureOps.cpp)）只处理了"profile 是草图"这一种。S5 把特征类换成自由函数时（提交 `4e16eac91`），旧 `FeatureBaseProfile::getProfileFace()` 里"没有草图时，profile 是基准形状上被拾取的子形状（`subValues[0]`）"那条分支没有搬过来——于是"在已有面上拉 pad"永远拿不到 profile，prism 从空 profile 建起，内核抛 `Null shape`，结果是空。

**修法**：把那条分支搬回来（`p_feature.getBaseTopoFaceShape()`，并按旧代码补上 "profile 是顶点" 和 "既没有草图也没有子形状" 两条明确报错 + 一条 `CORE_INFO` 说明 profile 来自子形状）；`ExecuteExtrude` 里加一句 `if (face.isNull()) return false;`，让失败停在有原因的地方，而不是内核深处的 `Null shape`。这也顺带修好了 revolve / helix 同一路径上的同一问题（它们都走 `ProfileFace`）。

**同款的第二处**：`FeatureOpsPipe.cpp` 里有一份自己的 `resolveProfileShape()`（同样是"只认草图"的拷贝），所以"在已有面上拉 pipe"会以同样方式拿到空 profile。已删掉那份拷贝，改成转调 `ProfileFace()`。

**顺手做的审计**：把 13 个旧特征类的 `execute()` 与对应 `FeatureOps*.cpp` 对比了失败分支数（`CORE_ERROR`/`CORE_WARN`）——**全部一致**（extrude 是我新加了一条空 profile 的早退，所以 +1）。也就是说 S5 搬迁丢的是"输入解析"这类辅助函数，几何主体和分支都在；除 `ProfileFace` 外没有发现第三处。

**验证**：Moon 构建 exit 0，三个无头测试 OK；**pad 的实际几何要真机再看一次**（日志里应出现 `... : the profile is the sub-shape 'Face_N' of the shape below`，随后 `[TopoRef]` 解析成功、`prism` 非空）。

### 7.6 D 阶段第一刀（原"可选"那项）：删 `Feature3D` / `DatumFeature`（2026-12-08）

D 阶段的目标是删掉 `Feature`/`FeatureBody` 句柄、call site 直接持 entity。这一刀先收掉**继承**：
`Feature3D` 和 `DatumFeature` 两个子类删除，`Feature` 成为唯一的类。

**为什么能删**：S5 之后 `FeatureOps::Create` 对所有类型都走 `MakeDataOnly`，而它造的就是
`Feature3D`——所以 `dynamic_cast<Feature3D*>` 对**每个** feature 都为真。全仓 5 处判断（revolve 的
base、`FeatureBody::getLastBaseFeature`、`moveFeature` 的 "stacked on the chain"、`FeatureTypeOf`
的兜底、文档读写的 sourcePath）本来就是恒真；把 `Feature3D` 的两个行为搬进 `Feature` 后，这些判断
按恒真化简，**行为不变**。

- `Feature` 增加 `sourcePath`（`Set/GetSourcePath`），`MirrorToFeatureData` 直接写行；
- `Feature::execute()` = "有 sourcePath 且形状为空时 `importStep`，否则 true"；
- `Feature::getToolShape()` = `FeatureOps::FeatureShape(*this)`（原来读 `toolShape` 成员的那条路径在
  S5 之后已经不可达：全仓没有直接 `new Feature` 的地方）；
- 7 处 `new Feature3D` → `new Feature`（`MakeDataOnly`、`Feature3D` 类型工厂、4 个 primitive、STEP 导入）；
- `DatumFeature`（空类、0 引用）一起删。

**验证**：Moon 构建 exit 0，三个无头测试 OK。

**真机要确认的三条**：① 打开带 STEP 导入件的文档（`source` 属性 → 重新 `importStep`）；
② 插入 primitive（Box/Sphere/Cone/Cylinder）；③ pattern/mirror 的 "feature 模式"（`getToolShape`）。

**没动**：`Feature` 本身（call site 仍是 `Feature*`）和 `FeatureBody`。剩下的是 444 处 `Feature*` +
335 处 `Feature&` 的 call site 迁移，需要单独排期（每刀都要真机回归）。

### 7.7 顺手修掉的第三个 S5 回归：pattern 的 "feature 模式"重复整个 body（2026-12-08）

`TransformHelper::BuildFeatureModeResult` 用 `original->getToolShape()` 取"要重复的材料"，`OriginalsList`
也用它判断一个特征能不能当原件。S5 之后每个 feature 都是 `Feature3D` 实例，而 `Feature3D::getToolShape()`
返回的是**结果形状**（整条链的 body），于是：

- pattern 的默认原件（base）恒非空 → 在 pad 上做极坐标阵列，默认重复的是**整个 body** 4 次，而不是那一刀料；
- "草图/基准/另一个变换不能当原件"的检查（`toolShape.isNull()`）永远不会触发。

**修法**：`Feature::getToolShape()` 恢复成"有 `toolShape` 缓存就返回它；没有、且类型是 `Feature3D`
（导入件/primitive）就返回整形状；其余返回空"——与 S5 之前各子类的行为逐条对齐（7 个 op 仍会往
`toolShape` 里写：extrude/revolve/helix/pipe/loft/chamfer/fillet）。

**真机要确认**：在一个 pad 上做极坐标/线性阵列（默认的 feature 模式），原件应是那一刀料、阵列后
body 上多出 4 个凸台；用草图做原件应被拒绝（面板提示没有可重复的材料）。

### 7.8 第四个 S5 回归：pocket / cut pipe / cut helix 不再是减法（2026-12-08）

`kOperations` 表里 `isSubtractive` 一列，S5 合成表时给 `ExtrudeFeature`/`PipeFeature`/`HelixFeature`
填了 `nullptr`（注释说"既有行为"）。对照 `4e16eac91^` 的旧类：

```cpp
bool ExtrudeFeature::isToolSubtractive() const { return addSubType == 1; }   // 同样适用于 Pipe/Helix
```

也就是说旧行为和 revolve/loft 一样——**pocket / cut pipe / cut helix 是减法**。填 `nullptr` 让它们变成
非减法，后果是阵列/镜像的 feature 模式把该切掉的料 **fuse 进去**（面板的预览颜色也跟着变错）。

**修法**：补 `ExtrudeIsSubtractive` / `PipeIsSubtractive` / `HelixIsSubtractive`（读 `addSubType`），
表里三行接上；`IsToolSubtractive` 的消费者只有 `TransformHelper`（选 fuse/cut）和三个 pattern/mirror
面板的 `isSubtractivePattern()`（预览样式），两处都随之恢复旧行为。

**真机要确认**：在一个 body 上做 pocket → 对它做极坐标阵列（feature 模式）→ 结果应是 N 个凹坑，
而不是 N 个凸台。

**顺带恢复的同类问题**：`SketcherFeature` 曾经用 `isRefineActive() override { return false; }`
关掉草图上的 refine；类删掉后这个开关丢了（草图的形状也会被 `makeElementRefine`，会重写下游引用的
面与 mapped name）。已按"类型是 `SketcherFeature` 就不 refine"恢复（`Feature::isRefineActive`）。

### 7.9 在已有面上画草图再做 pocket：`the pocket has no base shape to cut from`（2026-12-08）

**症状**：在一个 STEP 模型的面上面画封闭草图，再用这个草图做 pocket，日志报
`extrude: the pocket has no base shape to cut from` + `Generate Shape failed`。

**根因**：链是 `STEP 导入 → 草图 → pocket`。草图在画的时候把 base 设成了它所在的面所属的
feature（STEP 导入），而 pocket 的 base 由 `FeatureBody::setBaseFeatureFor()` 取"链上前一个"，
也就是**草图**。于是 `getBaseTopoShape()` 拿到的是草图的面，不是实体；S5 之后为"首刀 pad 融合"
加的那句"base 里没有 SOLID 就当没有 base"把它过滤成空——pad 还能靠 `resShape = prism` 活下来，
pocket 就走到"没有 base 可以切"的分支。

**修法**：新增 `FeatureOps::BaseSolidShape(feature)`——沿 base 链往下找**第一个含 SOLID 的形状**：
正常情况（base 就是 body）一步就命中；base 是草图时跳到草图下面的 body；一路都没有实体（画在
基准面上的首刀草图）返回空。`ExecuteExtrude` / `ExecuteRevolve` / `ExecuteHelix` / `ExecutePipe` /
`ExecuteLoft` 全部改用它。

**顺带的效果**：以前"在面上画草图再 pad"得到的是**孤立 prism**（不和 body 融合，body 与 prism 各画
一份）；现在会正常融合进 body。pocket / groove / cut helix / cut pipe / cut loft 同理。

**真机要确认**：① STEP 面上画草图 → pocket → 应切出凹坑、模型其余部分还在；② 同一草图做 pad →
应长出凸台并与模型是一体；③ 在基准面上画草图做首刀 pad → 仍然只是 prism（没有可融合的 body）。

### 7.10 这次工作区怎么落地（给 review / 提交的人）

工作区是 **80 改 + 11 删 + 1 新增文档**，全部未提交。它其实是四件事叠在一起：

1. **C 阶段收尾**：删 `Actor`、`Scene` 只持 entity、文档格式 v2、`CTransform` 删除；
2. **D 第一刀**：`Feature3D`/`DatumFeature` 删除，`Feature` 成为唯一的特征类；
3. **5 个 S5 回归修复**（§7.5–§7.9）：pad/pipe 的 profile、pattern 的 tool shape、草图 refine、
   pocket/cut 的减法语义、草图在面上时的 base 实体；
4. **命名/旧层清理**：`ActorPropertyComponent` → `EntityPropertyComponent`、
   `FitToSelectedActor` → `FitToSelectedEntity`、`Core::ECS::*` → `Ecs::*`、删
   `MoonRender/include/Core/ECS/`；外加测试重写（`scene_test`/`scene_bench`）与文档更新。

**建议一次提交**：这些改动互相依赖（删了 `Actor` 才能把 UI 改成 entity；D 的合并又建立在 C 之上），
拆开必然出现"中间态不能编译"，而项目约定要求每一步都能编译。一次提交 + 把上面 4 条写进 message 最稳。
如果一定要拆，唯一干净的拆法是**按子系统 + 依赖顺序**：

1. 引擎侧（`MoonRender/`：Scene / Ops / BvhService / 删 Actor）——单独提交也编译不过（编辑器还在用
   `GetActor`），所以只能和编辑器侧同一刀；
2. 所以实际上没有可拆点——除非先写一层临时的 `Scene::GetActor` 兼容垫片（不值得）。

**提交时的验证**（§1.3 那套）：

```powershell
cmake -S . -B Build
cmake --build Build --target Moon --config Release -- /nologo /m:1
cmake --build Build\SceneEcsTest --config Release -- /nologo /m:1
$env:PATH = "D:\Project\UseQt\Build\bin\Release;D:\Project\UseQt\Build\Extern\Release;" + $env:PATH
Build\SceneEcsTest\Release\ecs2_test.exe    # OK
Build\SceneEcsTest\Release\scene_test.exe   # OK
Build\SceneEcsTest\Release\moon_ecs_test.exe # OK
```

**已知没做的**（不算这次改动的缺陷，都是原有缺口）：
- primitive（Box/Sphere/Cone/Cylinder）**不随文档保存**：它们是 `Feature3D` 类型 + 烘焙好的形状，
  没有参数也没有 `source`，重开文档后形状为空。要修得先给它们参数（新的类型 + ops），属于功能；
- `CollectGarbages()` 在生产代码里没有调用点（只测试用）；
- 13 个 `FeatureOps*.cpp` 头注释里的 "plain Feature3D" 已改成 "plain Feature"（§7.6 的那条债清了）。

