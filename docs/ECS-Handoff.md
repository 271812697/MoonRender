# ECS 重写：交接文档

> **历史文档（2026-12-08 注）**：这是 ECS 数据层那一轮的交接计划。里写的"还没动：`Actor`、`AComponent`、
> `ComponentStore`、`ComponentRegistry`"**已经全部完成**（四者都已从代码里删除）。
> 当前状态见 `docs/FeatureRebuild.md` §4d.15 和 `docs/ECS-C阶段交接.md` §7；本文保留作为过程和坑的记录。

> 给下一个会话的计划书。当前会话上下文快满了，这里记录**目标、已完成的、没做的、坑**，
> 让下一个会话可以直接接着干，不需要重新调研。
>
> **2026-12-05 更新**：ECS 数据层（本篇）之后，用户又决定重做**特征系统**
> （"特征系统的核心是 TopoShape 而不是 Actor，彻底换成 entity + 数据 manager"）。
> 那部分有自己的交接文档：**`docs/FeatureRebuild.md`** —— 接手特征相关的工作先读它。
>
> 项目根目录：`D:\Project\UseQt`（Windows，MSVC / VS 17 2022，CMake 多配置，`Build/` 为构建目录）。

---

## 0. 用户要什么

> "把现在的 Actor/Scene/Component 这些废弃掉，完完全全按照 Filament 的 Entity、Scene、组件、
> 组件管理器重写我们的 ECS。Entity 只有 id 以及 id 相关的方法，Scene 里面是一堆 Entity，
> 各种组件 Manager 负责给 entity 创建组件到 SoA。"

后续澄清过的三点（已确认，不要再问）：

1. **新写独立一层，旧代码先留着不动**，工程始终可构建；新层验证跑通后再逐块替换旧 ECS。
2. 第一批 manager：**Transform + Renderable + Light + Camera + Material**（已完成），
   之后给**剩下的每个组件各建一个 manager**（进行中，见第 5 节）。
3. 新层第一版**不做场景序列化**，只保证内存中创建/查询/销毁 + 测试。

另外一条硬要求（来自用户）：

> "scene 里面是 entity 的合集，你不要把 manager 放到 scene 里面，我一个 entity 可以在不同的 scene 中。"

所以：**manager 属于 World（引擎级），Scene 只是 `std::vector<Entity>`**。

---

## 1. 当前的形状（已经落地）

```
Entity     = 32 位 id + generation（utils::Entity / utils::EntityManager，vendored 自 filament）
ManagerSet = 组件 manager 的拥有者（引擎级，Core::Context 持有），也负责创建/销毁实体
Scene      = std::vector<Entity>（+ m_entityIndex 做 O(1) 删除），只是成员表，持 ManagerSet&
Manager    = Entity --(一次哈希)--> Instance --(下标)--> 列
```

```cpp
Ecs::ManagerSet managers;                             // 引擎级：进程里一个
Ecs::Entity e = managers.CreateEntityWithTransform(); // id + transform 行
Ecs::Scene a(managers), b(managers);
a.AddEntity(e); b.AddEntity(e);                       // 同一个实体，两个场景，一份组件
auto& tm = managers.GetTransformManager();
tm.SetLocalPosition(tm.GetInstance(e), {1,2,3});
managers.GetLightManager().Create(e, tm);             // 组件由 manager 建行
a.RemoveEntity(e);                                    // 只离开场景 a，组件不动
```

关键约定：

- 实体由 **ManagerSet** 创建/销毁；`ManagerSet::DestroyEntity` 释放它的所有行并回收 id。
  ManagerSet 由 `Core::Context` 拥有（进程里一个），`Scene` 只持引用 —— 它的角色就是
  filament 的 `FEngine`（`FScene` 里是 `FEngine& mEngine`），只是不叫那个名字。
- 场景里残留的已销毁实体：`Scene::HasEntity()` 立刻返回 false（检查存活），成员项由 `Scene::Gc()` 清。
- 组件由 manager **显式创建**（`manager.Create(e)`）；`CreateEntityWithTransform()` 只是便利函数。
- 销毁父实体不会销毁子实体（`TransformManager::Destroy` 把子节点变根节点，保留世界位姿）。
- `Scene::m_entities` 的删除是 swap-with-last，删除会打乱顺序，顺序不是契约。

---

## 2. 新层的文件

`MoonRender/include/Ecs/` + `MoonRender/src/Ecs/`，命名空间 `Ecs`：

| 文件 | 内容 |
| --- | --- |
| `Entity.h` | `using Entity = utils::Entity`、`GetEntityManager()`、`IsAlive()`（`utils::Entity` 本身没有 isAlive） |
| `ManagerSet.h/.cpp` | 拥有 manager；`CreateEntity()`（只给 id）、`CreateEntityWithTransform()`、`DestroyEntity()`、`Gc()`。**名字原来是 `World`**，2026-12-04 改名（"World" 让人以为是场景/关卡）；它同时从 `Scene` 的成员搬到了 `Core::Context`（角色 = filament 的 `FEngine`） |
| `Scene.h/.cpp` | `AddEntity/RemoveEntity/HasEntity/GetEntities/GetEntityCount/Gc/Clear/GetManagers` |
| `TransformManager.h/.cpp` | 12 列 SoA：local/world TRS、local/world matrix、parent/firstChild/next/prev；`GetWorldMatrices()` |
| `RenderableManager.h/.cpp` | 3 列 SoA：`Model*`、custom bounding sphere、`EFrustumBehaviour` |
| `LightManager.h/.cpp` | 指针列，manager 拥有 `Slot{ TransformRef, Rendering::Entities::Light }` |
| `CameraManager.h/.cpp` | 指针列，manager 拥有 `Slot{ TransformRef, Rendering::Entities::Camera }` |
| `MaterialManager.h/.cpp` | 指针列，manager 拥有 `MaterialData`（`MaterialList` + userMatrix + visibilityFlags） |
| `PostProcessManager.h/.cpp` | 指针列，manager 拥有 `PostProcessStack` |
| `ReflectionProbeData.h/.cpp` | 反射探针的 payload：cubemap / framebuffer / UBO / capture 状态 + 三个嵌套枚举（原来都是 `CReflectionProbe` 的成员）；GPU 资源**首次使用时**才分配 |
| `ReflectionProbeManager.h/.cpp` | 指针列，manager 拥有 `ReflectionProbeData` |
| `EntityInfoManager.h/.cpp` | 编辑器数据：name / tag / activeSelf（指针列，manager 拥有 `EntityInfo`）。`IsActive(entity)` 沿 `TransformManager` 的 parent 列算祖先链 —— 这是渲染/取景/BVH 每帧要问的"这个实体开着吗"。`Actor` 的 name/tag/active 现在都转发到这里（detach 后落回 staging 成员） |
| `TransformRef.h` | `ITransform` 适配器：持有 **Entity**（不是 Instance，行会搬家），每次访问 `GetInstance(entity)` 解析 |

所有 manager 的公共接口统一为：
`Create(Entity[, 额外参数]) / Destroy(Entity) / HasComponent / GetInstance / GetComponentCount /
GetEntity(Instance) / GetEntities() / Gc(utils::EntityManager&)`，与 filament 的 manager 对齐。

`TransformRef` 专门解决"相机/灯光要 `ITransform`，而位姿在 SoA 列里"：它按实体解析行，
所以行被 swap 之后也不会指向错的行。

---

## 3. 旧代码现在的状态

- 旧的五个 manager 实现（`MoonRender/src/Core/ECS/Managers/*.cpp`）**已删除**；
- `MoonRender/include/Core/ECS/Managers/*.h` 只剩**别名**：
  ```cpp
  namespace Core::ECS { using TransformManager = ::Ecs::TransformManager; ... }
  ```
- 旧的 `Core::SceneSystem::Scene` 内部（2026-12-04 乙之后）：
  ```cpp
  Ecs::ManagerSet& m_managers;              // 引用，不拥有：引擎（Core::Context）持有
  ECS::TransformManager& GetTransformManager() { return m_managers.GetTransformManager(); }
  Ecs::ManagerSet& GetManagers();
  ```
  构造要传 `Ecs::ManagerSet&`（`SceneManager`、`PreviewView`、两个测试都改了）。
  其余 `GetRenderableManager/GetLightManager/GetCameraManager/GetMaterialRendererManager/
  GetPostProcessManager/GetReflectionProbeManager/GetEntityInfoManager` 同样转发。
- `CCamera` / `CLight` 的 `Attach` 现在多收一个 `TransformManager&`（新 manager 需要它建 `TransformRef`），
  组件公共接口没变。
- 旧的 `ComponentStore` / `ComponentRegistry` / `Actor::m_components` 仍然存在（Actor 仍拥有
  "组件对象"，但组件的数据已经在 manager 里）。

**还没动**：`Actor`、`AComponent`、`ComponentStore`、`ComponentRegistry`、编辑器树、序列化。

---

## 4. 验证方式（每步都要跑）

```powershell
# 主工程
cmake -S . -B Build                      # 新增/删除源文件后必须重跑（CMake 用 GLOB）
cmake --build Build --target MoonRender --config Release -- /nologo /m:1
cmake --build Build --target Moon --config Release -- /nologo /m:1

# 无头测试（链接已构建的 MoonRender.lib，不需要 GL 上下文）
cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
cmake --build Build/SceneEcsTest --config Release -- /nologo /m:1
Build\SceneEcsTest\Release\ecs2_test.exe      # 新层，打印 OK
Build\SceneEcsTest\Release\scene_test.exe     # 旧层，打印 OK
Build\SceneEcsTest\Release\moon_ecs_test.exe  # Moon 侧 manager 模板（EcsManager<T>），打印 OK
Build\SceneEcsTest\Release\ecs2_bench.exe 20000
Build\SceneEcsTest\Release\scene_bench.exe 20000
```

最近一次全绿（2026-12-04 晚，**乙（ManagerSet 提到引擎级）**做完之后重跑）：

- `MoonRender` 0 error；`Moon` 0 error，产出 `Build/bin/Release/Moon.exe`；
- `scene_test` OK、`ecs2_test` OK（都打印 `OK`，exit 0）；
- 两个 bench 都能跑（5000 实体：`ecs2_bench` create 0.44 µs/entity、`scene_bench` create 2.71 µs/entity）；
- 编码审计：改动文件 0 个非法 UTF-8；BOM 已按第 6 节的脚本补齐。
- **注意**：`Tools/SceneEcsTest` 链接的是 `Build/MoonRender/Release/MoonRender.lib`，改了
  `MoonRender` 就得先构建 `Moon`（或 `MoonRender`）再跑测试，否则测的是旧库。
- **注意**：`Core::SceneSystem::Scene` 现在必须带 `Ecs::ManagerSet&` 构造；
  想要独立存储的地方（比如测试里再 load 一份）就自己再建一个 ManagerSet。

性能基线（Release，本机，20000 实体）：

| 新层 `ecs2_bench` | 每实体 |
| --- | --- |
| create（id + transform 行 + 设位置） | 0.43 µs |
| 加场景成员 + renderable 行 | 0.13 µs |
| 读 world position | 0.00 µs |
| 写 local position | 0.08 µs |
| renderable 查找 | 0.00 µs |
| destroy | 0.06 µs |
| 整场景 Gc | 0.39 ms |

| 旧层 `scene_bench`（存储已换新 manager） | 每实体 |
| --- | --- |
| create（Actor + 组件 + 事件） | 2.52 µs（2026-12-04 晚复测 3.17 µs，机器状态差异） |
| destroy | 4.03 µs → **1.99 µs**（成员表换成 `Ecs::Scene` 之后，删除从 O(N) `std::remove` 变成 O(1) swap-with-last） |
| `Scene::Update` 一帧（20000 actor） | 0.386 ms（复测 0.433 ms） |

这些数字用来检测回归：新层每项应该保持线性（5k 与 20k 每实体耗时一致）。

---

## 5. 没做完的：给每个剩余组件各建一个 manager

用户明确要求："给它们各建一个 manager"。剩下的组件类（`CReflectionProbe` 已完成）：

> **用户已确认（2026-12-04）**：`CBatchMeshLine` / `CBatchMeshTriangle` / `CBatchMeshPoint`
> 这三个组件**没啥用、已废弃**，**不要给它们建 manager**，随旧层（`Actor`/`AComponent`/
> `ComponentStore`）一起删掉即可。第 7 节的第 2 步因此取消。
>
> **2026-12-04 晚：三个组件已经删除**（`MoonRender/{include,src}/Core/ECS/Components/CBatchMesh*.{h,cpp}`
> 都不在了）。它们唯一还活着的行为是"给 TopoActor 的子 domain 上色"，按用户要求搬进了
> `CTopoShape`（`SetDomainColors/SetDomainCandidates/SetDomainSelectColor/SetDomainHoverColor/
> ClearDomainHoverColor` + `OnUpdate` 里的 `ApplyDomainColors`）；线段的查询改由
> `CTopoShape::EdgeLineSegments` 用现成的 `edgeIndexRanges` 做；拾取侧原来按这三个组件选
> fallback 材质的判断，换成一个新的小标记组件 `CTopoRenderAnchor`（只存 `ELayer::Faces/Edges/
> Vertices`，不写进文档）。`BvhService` 里两条依赖它们的拾取分支也一起删了（见 §8 ②）。

| 组件（现在都在旧的 `ComponentStore` 里） | 要建的 manager | 状态 / 要点 |
| --- | --- | --- |
| `CReflectionProbe`（`Core/ECS/Components/CReflectionProbe.h`） | `Ecs::ReflectionProbeManager` | **已完成**（payload = `Ecs::ReflectionProbeData`，组件只剩句柄）。原来的 payload 是 GPU 资源：`Rendering::PingPongFramebuffer`、`std::array<shared_ptr<Texture>,2>`、`CircularIterator`、`unique_ptr<BufferObject>`、capture 状态、序列化属性；嵌套枚举 `ERefreshMode/ECaptureSpeed/EInfluencePolicy` 与 `CaptureRequestDesc` 都已搬进 Ecs，组件里留 `using` 别名 |
| ~~`CBatchMeshLine`~~ | ~~`Ecs::BatchMeshLineManager`~~ | **已删除**（2026-12-04 晚，见上） |
| ~~`CBatchMeshTriangle`~~ | ~~`Ecs::BatchMeshTriangleManager`~~ | **已删除**（同上） |
| ~~`CBatchMeshPoint`~~ | ~~`Ecs::BatchMeshPointManager`~~ | **已删除**（同上） |
| `CTopoShape`（**在 Moon 侧**：`Moon/core/component/CTopoShape.h`） | `Part::TopoShapeManager` | **已完成（2026-12-04 晚）**。payload = `Part::TopoShapeData`（`Moon/core/component/TopoShapeData.h`，原来的 `CTopoShapeInternal` 整个搬过去）；manager 在 `Moon/core/component/TopoShapeManager.h/.cpp`；挂载点 = **`MOON::EcsContext`**（`Moon/core/EcsContext.h/.cpp`，函数内静态单例，和 `Core::Context` 平级 —— 与 `Ecs::ManagerSet` 对称，因为 `Part::TopoShape` 是 Moon 类型，而 `ManagerSet` 在 MoonRender）。`CTopoShape` 现在只剩 `m_manager/m_instance/m_staging` + 行为，数据访问统一走 `D()` |

### 建 manager 的标准配方（照抄现有代码即可）

1. **Manager**：照 `Ecs/CameraManager.h/.cpp` 复制改：
   ```cpp
   using Base = utils::SingleInstanceComponentManager<Payload*>;
   struct Sim : public Base { using Base::gc; SoA& GetSoA() {...} };
   template<size_t E> decltype(auto) At(Instance i) { return mManager.GetSoA().template elementAt<E>(i); }
   ```
   `Create` 里 `At<0>(i) = new Payload(...)`；`Destroy` 里 `delete` + `mManager.removeComponent(e)`
   （swap-with-last：指针列本身跟着搬，没问题）；`~Manager` 里遍历 `1..getComponentCount()` 删除；
   `Gc` 用 `mManager.gc(em, [this](Entity dead){ Destroy(dead); })`。
2. **接进 ManagerSet**：`ManagerSet.h` 加 include/成员/getter；`ManagerSet.cpp` 的 `DestroyEntity`
   和 `Gc` 各加一行。（Moon 侧的 manager 不在这里，见上面那行的挂载点决定。）
3. **组件变句柄**（照 `CPostProcessStack` / `CLight` / `CCamera`）：
   ```cpp
   Ecs::XManager* m_manager = nullptr;
   Ecs::XManager::Instance m_instance = 0;
   std::unique_ptr<Payload> m_staging;      // payload move-only 时用这个；可拷贝就直接存值
   Payload& D() { return attached ? *m_manager->GetPayload(m_instance) : *m_staging; }
   void OnAttachToScene(Scene&) override;   // manager.Create + 搬迁 staging
   void OnDetachFromScene() override;       // 搬迁回 staging + manager.Destroy
   ```
   然后把组件 cpp 里的 `mInternal->x` 换成 `D().x`（PIMPL 的成员搬到 Ecs 的 payload 结构里，
   去掉 `mSelf` 回指）。
4. **测试**：在 `Tools/SceneEcsTest/ecs2_test.cpp` 里加 `world.GetXManager().Create(e)` +
   读写断言 + `DestroyEntity` 后行数归零的断言。
5. **构建验证**：第 4 节的命令全跑一遍。

### 之后的步骤（迁移计划）

3. 渲染/拾取/取景直接读 `Ecs::Scene` + `Ecs::ManagerSet` 的列（它们现在已经是 entity-first，
   只差换存储）。
4. 编辑器树/选择集改成 `Entity`，删掉 `Scene::GetActor` 这类桥。
5. 删除 `Actor` / `AComponent` / `ComponentStore` / `ComponentRegistry` / 旧 manager。

---

## 6. 环境与踩过的坑（重要，别再踩）

### 构建 / 提交规则（AGENTS.md）

- **不要自动 `git add/commit/push`**。只有用户明确说"提交"才动 git 写操作。
- git 命令要加 `-c safe.directory="D:/Project/UseQt"`（仓库目录与当前用户不一致）。
- 构建用 `-- /nologo /m:1`，**不要用 `/m`**：沙箱禁止命名管道，`/m` 会一个输出都没有直接 exit 1。
- 新增/删除源文件后先 `cmake -S . -B Build`（CMake 用 `GLOB_RECURSE ... CONFIGURE_DEPENDS`）。

### 文本文件编码（已经踩过两次事故）

- 这台机器上 PowerShell 的 `Set-Content/Out-File` 会按**本地代码页（GBK）**写文件，把含中文的
  文件写坏（变成非法 UTF-8、甚至吞掉换行导致代码被注释掉）。
- **已经踩到过**：`MoonRender/include/Ecs/World.h`（现在叫 `ManagerSet.h`）被写坏过（注释里的框线字符 `├──` 被截成
  `E2 94`、几行被吞掉合成一行）。它照样能编译（只在注释里），但 `read` 工具会报 invalid UTF-8。
  已重写修复。**要恢复这种文件**：先用 write 工具写到 `$env:TEMP`，再 `Copy-Item -Force` 覆盖，
  然后跑下面的严格 UTF-8 校验。
- **已经踩到过（2026-12-04 晚）**：用 PowerShell 做**按索引取字符**的批量替换
  （`$pair[0]`/`$pair[1]`）把 `Tools/SceneEcsTest/scene_bench.cpp` 变成了 `C`→`o`、`E`→`c`、
  制表符→`C` 的三重替换（脚本里 `pairs=@(@('a','b'))` 被 PowerShell 展平成字符串数组，
  `$pair` 于是是整串、`$pair[0]` 是首字符）。**该文件是 untracked，没有 git 备份，只能重写。**
  结论：**批量替换只用完整字符串做 key，绝不用 `$x[i]` 取字符；改 `Tools/` 下未跟踪的文件前
  先 `git add` 或先备份。**
- **又踩到一次（2026-12-05 上午，代价更大）**：同一个习惯把 `Moon/feature/FeatureBody.cpp`
  **写成 2 字节**（脚本里某次 `Replace` 的 key 退化成单个字符、`GetBytes` 拿到的已经是残串，
  最后的 `WriteAllBytes` 把 21 KB 覆盖掉了）。可用的恢复路径只有
  `git show HEAD:<path>`，于是**当天所有对那个文件的改动全部要重做**。三条结论：
  1. **源文件（`.cpp/.h`）一律用 `edit` 工具改**，PowerShell 只用来读、构建、跑测试、做审计；
  2. 真要脚本化改源码，先用 `git add` 把当前状态暂存（或 `Copy-Item` 备份），确认能恢复再动；
  3. `WriteAllBytes($p, $enc.GetBytes($t))` 之前**先断言 `$t.Length` 和原文件字节数同量级**，
     `$t` 为 `$null`/短串时立刻停手 —— 一次误写就把未提交的工作抹掉了。
- **两个 PowerShell 细节**（都是 2026-12-05 卡住的坑）：
  - 通过 `-Command` 传进来的 **here-string 用 LF**，而工作区源码是 CRLF，于是多行
    `$t.Contains($old)` 全部 MISS；要匹配就先 `$t = $raw.Replace("\r\n","\n")`，改完再换回来。
  - 函数里用 `$script:t` 在 `-Command` 场景下不可靠（可能读到不存在的变量），
    **不要用函数封装"改文件"这类动作**，平铺写、每步 `Contains` 断言。
- **含非 ASCII 的文件（尤其 `docs/*.md`）只能用编辑器的 write/edit 工具写**，不要用 PowerShell。
- 纯 ASCII 的 `.cpp/.h` 用 PowerShell 改是安全的，但改完仍建议跑一次"严格 UTF-8 校验"。
- 校验脚本（改动文件里找非法 UTF-8）：
  ```powershell
  $strict = [System.Text.UTF8Encoding]::new($false, $true)
  git -c safe.directory="D:/Project/UseQt" status --porcelain | % { $_.Substring(3).Trim('"') } |
    ? { $_ -match '\.(cpp|h|hpp|inl|md)$' } | % {
      $p = Join-Path "D:\Project\UseQt" $_
      if (Test-Path $p -PathType Leaf) { try { $null = $strict.GetString([IO.File]::ReadAllBytes($p)) } catch { "BAD: $_" } }
    }
  ```

### UTF-8 BOM：**不要把 BOM 弄丢**（2026-12-04 踩过）

仓库里不少 `MoonRender` 文件是**带 UTF-8 BOM** 的（`git show HEAD:<path>` 前三个字节是
`EF BB BF`）。MSVC 在本机默认按代码页 936 编译，**BOM 是它认出"这文件是 UTF-8"的唯一线索**；
一旦 BOM 被去掉，文件里的中文就按 GBK 解释——注释通常还能过，但**字符串字面量直接炸**：
`error C2001: 常量中有换行符`、`C2017: 非法的转义序列`（GBK 尾字节撞上 `\` / `"`）。

`write`/`edit` 工具（以及 PowerShell 的 `ReadAllText`+`WriteAllText`）**都会写不带 BOM 的 UTF-8**，
于是出现"我明明只改了一行，整个文件却编译不过"。修法：

```powershell
# 先看 HEAD 有没有 BOM，再决定是否补回
cmd /c "git -c safe.directory=D:/Project/UseQt cat-file -p HEAD:<path> > $env:TEMP\blob.bin"
# 补 BOM（字节级，不做任何重新编码）
$b = [IO.File]::ReadAllBytes($f)
$new = New-Object byte[] ($b.Length + 3); $new[0]=0xEF; $new[1]=0xBB; $new[2]=0xBF
[Array]::Copy($b, 0, $new, 3, $b.Length); [IO.File]::WriteAllBytes($f, $new)
```

**要安全地改带中文的文件**：用 `edit`/`write` 工具改完**立刻补回 BOM**；或者做纯字节级替换
（`[Text.Encoding]::GetEncoding(28591)` 把字节 1:1 映到字符串，`.Replace(...)` 后再写回字节）——
这样 BOM 和非 ASCII 字节都不会被动。

> **2026-12-04 晚实测：问题比想象的广。** 一查发现**有 50 个文件的 BOM 已经没了**（两个会话里
> 每次 `edit`/`write` 都悄悄剥掉了它；只有 `BvhService.cpp` 因为带中文**字符串字面量**真的编译不过，
> 其余只是被 MSVC 当 GBK 读注释，暂时"看起来正常"）。所以**每次改完代码、构建前**跑一遍下面这段
> 批量修复，比逐个补要靠谱（它只给"HEAD 有 BOM 而工作区没有"的文件补，纯字节级，不重新编码）：

```powershell
$root = 'D:\Project\UseQt'; $tmp = Join-Path $env:TEMP 'blob.bin'
$changed = git -c safe.directory=$root status --porcelain | % { $_.Substring(3).Trim('"') } |
  ? { $_ -match '\.(cpp|h|hpp|inl|md)$' }
$fixed = @()
foreach ($rel in $changed) {
  $p = Join-Path $root $rel
  if (-not (Test-Path $p -PathType Leaf)) { continue }
  cmd /c "git -c safe.directory=D:/Project/UseQt cat-file blob HEAD:$rel > `"$tmp`" 2>nul" | Out-Null
  if (-not (Test-Path $tmp)) { continue }
  $head = [IO.File]::ReadAllBytes($tmp)
  if ($head.Length -ge 3 -and $head[0] -eq 0xEF -and $head[1] -eq 0xBB -and $head[2] -eq 0xBF) {
    $cur = [IO.File]::ReadAllBytes($p)
    if (-not ($cur.Length -ge 3 -and $cur[0] -eq 0xEF -and $cur[1] -eq 0xBB -and $cur[2] -eq 0xBF)) {
      $new = New-Object byte[] ($cur.Length + 3)
      $new[0]=0xEF; $new[1]=0xBB; $new[2]=0xBF
      [Array]::Copy($cur, 0, $new, 3, $cur.Length); [IO.File]::WriteAllBytes($p, $new)
      $fixed += $rel
    }
  }
  Remove-Item -LiteralPath $tmp -Force
}
"BOM restored: $($fixed.Count)"; $fixed
```

新建的文件（untracked，HEAD 里没有）要么只写 ASCII，要么自己补 BOM。

### C++ 坑

- **命名空间陷阱**：在 `Core::ECS` 里写 `Rendering::X` 会解析成 `Core::Rendering::X`，
  要用 `::Rendering::X`。
- **循环包含会让 MSVC 前端 ICE**：`Actor.inl` include `Scene.h`、`Scene.h` include `Actor.h`
  会直接 C1001。这就是为什么旧代码有 `ComponentRegistry`（不依赖 Actor/Scene 的 store 注册表）。
  新层没有这个问题（`Ecs` 不依赖 `Core::ECS`）。
- **SICM 的 `elementAt` 会断言 index != 0**（0 是保留的 dummy 行）；直接读列时用
  `GetSoA().template elementAt<E>(i)`，或者保证 instance >= 1。
- **`Tools::Utils::CircularIterator`（以及继承它的 `PingPongFramebuffer`）里存的是 `std::span`**，
  指向它包住的那个数组。它自己不可移动/可移动都会留下悬空 span，所以**不要把带 CircularIterator
  成员的 payload 放进会被移动的对象里**（manager 行的 payload 会在 staging 与行之间 move）。
  `ReflectionProbeData` 因此把 ping-pong 状态改成了下标 `m_cubemapIndex`（原先是
  `++m_cubemapIterator; ++m_framebuffers;`）。以后搬 batch mesh 之类含迭代器的 payload 时注意。
- **`utils::Entity` 没有 `isAlive()`**，用 `Ecs::IsAlive(e)` 或 `EntityManager::isAlive`。
- **`FMatrix4` 是行主序**、`float data[16]`，平移在 `data[3]/data[7]/data[11]`（测试里别写成 `data[3][0]`）。
- **`CHECK(...)` 宏里不能有模板逗号**（如 `stack.Get<A, B>()`），先把值赋给局部变量再 CHECK。
- **性能坑（已修，别再引入）**：`CTransform::Attach` 曾经用
  `Open/CommitLocalTransformTransaction` 包住三个 `SetLocal*`，而 commit 会
  `ComputeAllWorldTransforms()`，导致创建 N 个 actor O(N²)（20k: 9515 ms）。现在 attach 直接逐个 set。
  新层没有事务路径。
- 旧层 `Scene::DestroyActor → ForgetEntity` 对 `m_entities` 用 `std::remove`，是 O(N)/次
  （20k destroy 约 80 ms）。新层已经用 swap-with-last 修掉，旧层还没改。

### 测试注意

- `Tools/SceneEcsTest` 不在主构建里（`Tools/CMakeLists.txt` 没引用它），它是独立工程，
  消费已构建的 `Build/MoonRender/Release/MoonRender.lib` 和 extern 的静态库。
- 链接需要：`opengl32 ws2_32 dbghelp`（tracy）+ `zlibstatic`（assimp），见该目录的 CMakeLists。
- 测试进程用 `std::_Exit(0)` 跳过 Scene 析构（析构会碰 GPU 资源），所以"打印 OK"就是通过标识。

---

## 7. 建议的下一步顺序

1. ~~`Ecs::ReflectionProbeManager` + `CReflectionProbe` 句柄化（第 5 节的配方）。~~ **已完成**
   - 新文件：`Ecs/ReflectionProbeData.h/.cpp`（payload）、`Ecs/ReflectionProbeManager.h/.cpp`；
   - `World` 加成员/getter，`DestroyEntity`/`Gc` 各加一行；
   - `CReflectionProbe` 只剩句柄（`m_manager`/`m_instance`/`m_staging`），公开接口没变，
     枚举是 payload 枚举的 `using` 别名，`ReflectionRenderFeature`/`ReflectionRenderPass`
     一行没改（它们用的私有 `_PrepareUBO`/`_GetTargetFramebuffer` 等仍在，转发给 payload）；
   - **两个有意的行为变化**：① GPU 资源改成**首次使用**才分配（`EnsureResources`），否则 manager
     建行就需要 GL context，无头测试没法建探针行；② ping-pong 状态从两个 `CircularIterator`
     改成下标（原因见第 6 节 span 的坑）。detach/attach 时 payload 整体 move，资源跟着走。
   - `ecs2_test` 覆盖：建行/读写全部属性/`RequestCapture(true)` → 6 个面/`Destroy`，
     以及 `DestroyEntity` 与 `World::Gc` 之后行数归零。
2. ~~`Ecs::BatchMesh{Line,Point,Triangle}Manager` + 三个组件句柄化。~~ **取消**：用户确认这三个
   组件已废弃，不建 manager，随旧层删掉（见第 5 节）。**2026-12-04 晚三个组件已删除**，
   颜色逻辑搬进 `CTopoShape`，拾取用的标记换成 `CTopoRenderAnchor`（详见 §5 与 §8 ②）。
3. ~~`Part::TopoShapeManager`（Moon 侧）+ `CTopoShape` 句柄化，决定 Moon 侧的挂载点。~~
   **已完成（2026-12-04 晚）**，挂载点选的是 **Moon 侧进程级 `MOON::EcsContext`**：
   - 新文件：`Moon/core/component/TopoShapeData.h`（payload，原 `CTopoShapeInternal`）、
     `TopoShapeManager.h/.cpp`（指针列 + `utils::SingleInstanceComponentManager`，形状照
     `Ecs::ReflectionProbeManager`）、`Moon/core/EcsContext.h/.cpp`（函数内静态单例，
     和 `Core::Context` / `Ecs::ManagerSet` 平级）；
   - `CTopoShape` 只剩 `m_manager / m_instance / m_staging` + 行为：`OnAttachToScene` 建行并把
     staging 拷进行，`OnDetachFromScene`（和析构）把行拷回 staging 再释放行；
     205 处 `mInternal->x` 全部改成 `D().x`；
   - **删掉了 `TopoActor::topoShape` 这个缓存裸指针**（行会在 attach/detach 之间搬），
     `TopoActor::GetTopoShape()`/`setTopoShape()` 改成每次解析；
     `Feature`/`DatumLineFeature`/`DatumPlaneFeature`/`ThicknessFeature` 里直接写
     `topoShape->x` 的 6 处改成 `GetTopoShape().x`；
   - **风险提示**：`CTopoShape` 需要 OCC + GL，没有无头测试，这一半只做了**编译验证**，
     运行时行为要开编辑器点一遍（面/边/点拾取、颜色、离散化、序列化）。
4. **第 4 步（进行中，2026-12-04 勘查过）**：渲染/拾取/取景读新层 → 编辑器 `Entity` 化 → 删旧代码。
   详见下面的「## 8」。**§8 的 ① 和 ② 都做完了**：
   `GizmoBehaviour`、场景树、`PropertyWidget`、`SceneView` 选择接口都改成 Entity（①）；
   `AView` 的 Actor 选择接口删掉换成 Entity 版、`CameraController` 读 manager、
   `CBatchMesh*` 删除（②）。只剩 §8 ③（删 `Actor` 本身，CAD 特征系统，范围外）。
5. **场景表换成 `Ecs::Scene`（2026-12-04 晚，第 4 步继续）**：`Core::SceneSystem::Scene` 原来自己
   维护 `std::vector<Entity> m_entities`，现在换成一个 `Ecs::Scene m_ecsScene` 成员 ——
   `CreateActor/AddActor` → `AddEntity()`，`ForgetEntity` → `RemoveEntity()`（O(1) swap-with-last，
   原来这里是 O(N) 的 `std::remove`），`GetEntities()`/四处遍历 → `m_ecsScene.GetEntities()`，
   `CollectGarbages` 末尾加 `m_ecsScene.Gc()`。
   **注意**：`Ecs::Scene` 之前只有测试在用，现在编辑器这条路径真的走它了（`scene_test` 仍在验证
   `GetEntities()` / `GetActor()` 的一致性）。顺序不再是严格创建序（删除是 swap-with-last）。


---

## 8. 第 4 步的现场勘查（2026-12-04）

要澄清一件事：`docs/ECS-Refactor.md` 的完成度表说「拾取/渲染迁移 ✅ 全部 entity-first」，
**实际只到"数据"的一半**：每个循环确实是 `Scene::GetEntities()` + manager 列，但循环体里还在
问 `Scene::GetActor(entity)` 拿 `IsActive` / tag / BatchMesh 组件。逐项如下。

### 已经完成的

| 位置 | 状态 |
| --- | --- |
| `SceneRenderer::ParseScene` | **数据全部走 manager**：`RenderableManager`（model/bounds/frustum 行为）、`TransformManager`（world matrix）、`MaterialManager`（材质表/visibilityFlags/userMatrix）。Actor 只剩 `IsActive()` 与 `actor` 字段本身 |
| `SceneView::GetSceneSphere`（取景：整场景） | 模型球来自 `RenderableManager`，位姿来自 `TransformManager` 的列。Actor 只剩 `IsActive()` |
| `SceneView::GetSelectionSphere`（取景：选中项） | 沿 `TransformManager` 的 parent 列向上找第一个有 renderable 行的祖先，世界矩阵/缩放都来自列。选中身份现在是 `Ecs::Entity`（见下表），这里通过 `GetActor(entity)` 解析一次 |
| `FindActiveLights` | 实体 + `LightManager` 行；Actor 只用来判 `IsActive()` |
| `SceneDrawableDescriptor` | 原先持有 `Core::ECS::Actor&`，现在只有 `Entity entity` + `bool isSkybox`。视锥剔除/排序改用同一个 drawable 上 `EngineDrawableDescriptor.modelMatrix`（平移在 `data[3]/[7]/[11]`），两个 section pass 用 `isSkybox` 跳过天空球。**渲染 pass 从此不再从 descriptor 里拿 Actor** |
| `PickingRenderPass` | 用 `desc.entity` → `p_scene.GetActor(entity)` 本地取 Actor（BatchMesh 分支与 `PreparePickingMaterial` 仍是 Actor 语义），`MayTouchPickRegion` 改用 `EngineDrawableDescriptor.modelMatrix` |
| 拾取身份（`HitRes`/`RectPickRes`/`PointPickRes`） | 三个结果结构里的 `int actorId` 换成 `Ecs::Entity entity`；`BvhService::MeshInstance` 存 `entity`（原来存 `int64_t actorID`），`HzbCuller::InstanceKey` 同样换成 entity。**GPU 拾取**的 id 像素改成写"实体下标 + 1"（`Ecs::GetEntityIndex`，17 位，24 位像素装得下；0 保留给"什么都没画"），解码用新加的 `Scene::GetActorByEntityIndex`（`m_actorByEntityIndex`，与 `m_actorByEntity` 同步维护）。`PreparePickingMaterial` 因此不再需要 Actor |
| 编辑器选择身份 | `MOON::SelectID` 从 `size_t actorId` 换成 `Ecs::Entity entity`（默认 `operator==` + 按 `entity.getId()` 哈希），`SelectionManager`/`ViewTool`/`treeViewpanel`/`HelixTask`/`LoftTask` 都改成 `scene->GetActor(id.entity)`；`PickingRenderPass::PickingResult` 的对象分支从 `OptRef<Actor>` 换成 `Ecs::Entity`，`SceneView`/`SelectWidget`/`DrawSketchHandlerExternalGeometry` 在边界处用 `GetActor(entity)` 解析回编辑器对象。`SceneView::mTargetActorId` 换成 `mTargetEntity`。**顺带收益**：实体 id 带 generation，选择集里残留的"已销毁对象"不再可能命中复用同一个 id 的新对象 |
| 编辑器数据 + active（`Ecs::EntityInfoManager`） | name/tag/activeSelf 搬进 manager；`Actor` 的 `GetName/GetTag/IsActive/SetActive` 变成转发（detach 时落回 staging），序列化也走访问器。`IsActive(entity)` 沿 transform 父链算，所以渲染侧不再需要 `GetActor(entity)->IsActive()`：`ParseScene`（含 `isSkybox` 的 tag 判断）、`FindActiveLights`、`GetSceneSphere`、`HasFrameableContent`/`HasTrianglesToQuery`、`FindMainCamera`、`BuildSceneBvh`、`computeBoundingBox`、`FindPostProcessStack` 全部改成读 manager。**后处理栈也改成直接从 `PostProcessManager` 取行**，不再经 `CPostProcessStack` 句柄 |
| 反射探针渲染路径 | `ReflectionDescriptor` 从 `vector<reference_wrapper<CReflectionProbe>>` 换成 `struct Probe { Entity entity; ReflectionProbeData* data; TransformRef transform; }`（每帧重建，指针只保证当帧有效），`PrepareProbe/SendProbeData/BindProbe` 与 `ReflectionRenderPass` 全部改用 payload 行 + `TransformRef` 取位姿。**`CReflectionProbe` 的 5 个私有 friend 辅助函数（`_PrepareUBO`/`_GetTargetFramebuffer`/…）随之删除**，组件只剩公开的编辑 API。`PrepareUBO` 改成 `const`（只读设置，GPU 对象本来就是 `mutable`）。**`SceneRenderer.cpp` 里已经没有任何 `GetActor`/`GetComponent`** |
| 高亮/选中描述符（`DebugSceneDescriptor`） | `OptRef<Actor> highlightedActor/selectedActor` 换成 `Ecs::Entity highlightedEntity/selectedEntity`；`SceneView::m_highlightedActor` 换成 `m_highlightedEntity`（拾取结果直接赋值，不再解析 Actor；只有"点击选中"这一个边界用 `GetActor`）。`PointRenderPass` 改读 `RenderableManager`（model）+ `TransformManager`（world matrix），不再经 `CModelRenderer`。gizmo 仍然吃 `Actor&`（`GizmoBehaviour::StartPicking`），由 `SceneView` 在边界处解析 |
| `Scene` 数据访问收尾 | `BuildSceneBvh`/`computeBoundingBox` 的材质与位姿改成 `MaterialManager` 行 + `TransformManager` 列（不再 `CMaterialRenderer` 句柄 / `actor->transform`）；`Scene::FindMainCamera` 改为返回 `Rendering::Entities::Camera*`（`CameraManager` 的行），不再是组件指针 |

### 还没做的（按难度排）

1. ~~**编辑器"视图"仍以 `Actor*` 为键**~~ **2026-12-04 晚做完**。原来的清单是
   `EntityTreeModel`/`treeViewpanel` 的树行、`PropertyWidget::m_selectedActor`、
   `DebugSceneDescriptor`、`GizmoBehaviour`、`Feature*`/`TopoActor`。逐项：

   | 项 | 现在 |
   | --- | --- |
   | `GizmoBehaviour` | 不再持有 `Actor*`：`StartPicking(TransformManager&, Entity, …)`，pose 按实体在 transform 列里解析（行会搬家，所以每次解析），`Actor.h` 已从它的头文件里去掉 |
   | `SceneView` 选择 | 新增 `SelectEntity/GetSelectedEntity/UnselectEntity/HasSelectedEntity`，`mTargetEntity` 是唯一真身；`SelectActor/GetSelectedActor/IsSelectActor` 保留为 AView 的编辑器 API，全部转发到实体版（所以 §8 的 ② 里那一条只剩"删掉转发"） |
   | `EntityTreeModel` | 行键是 `Entity`（`UserRole` 存 32 位 identity，`entityToItem` 用 `utils::Entity::Hasher`）；名字/tag/active 读 `EntityInfoManager`，层级读 `TransformManager` 的 parent/firstChild/next 列；`kFeatureRole` 仍然只存 `Feature*` 且只用于比较（不跟随） |
   | `TreeViewSync` | 队列里是 `Entity`（不是 `Actor*`）。顺便修掉一个隐性风险：id 带 generation，被回收的 id 不会再命中新对象 |
   | `TreeViewPanel` | 信号/操作是 `Entity`：`setSelectEntity`/`itemHovered`/`itemLeave`/`highlightByEntity`；`OnActorSelected/Hovered/HoverLeaved` 改成 `OnEntity…` |
   | `PropertyWidget` | `m_selectedActor` → `m_selectedEntity`；组件列表是"transform 句柄（还在 Actor 上）+ 每个 `ComponentStore` 的行"，顺序与 `Actor::GetComponents()` 一致；`setSelectedActor(Actor*)` 保留为转发 |
   | `DebugSceneDescriptor` | 本来就已经是 Entity（§8 上表），这次没动 |
   | `Feature*` / `TopoActor` | **没动**，它们是 CAD 特征系统的继承链（见下面第 3 条）。树里用到 Feature 的地方（右键菜单、重命名、删特征链、特征排序）现在都在边界处 `ActorOf(entity)` 解析一次 |

   三个踩过的点（下个会话改别处时注意）：

   - **transform 的子节点是"新→旧"**：`InsertNode` 把新节点插在链表头，所以
     `firstChild→next` 走出来的顺序和创建顺序相反。场景树原来按创建顺序显示，
     所以 `ChildrenOf()` 里 `std::reverse` 了一次。
   - **`Actor::SetActive` 不只是置位**：它会 `RecursiveSetActive` 到所有子孙、还会跑
     OnEnable/OnDisable。树上的"眼睛"必须仍然走 Actor（有 Actor 就走，没有才退回
     `EntityInfoManager::SetActiveSelf`），否则父节点关掉时子节点不会再跟着关。
   - **没进场景的 Actor 没有 EntityInfo 行**（`SetScene` 才 `Create`）。所以树读名字的顺序是
     "info 行 → 没有就问 Actor"，否则刚构造、还没进场景的 Feature 会显示空名字。
2. **渲染里剩下的 Actor 桥**（都已经是编辑器语义，不是数据）——**② 做完了（2026-12-04 晚）**：
   - ~~`PickingRenderPass` 的 BatchMesh 分支~~ **已删除**（连同三个 `CBatchMesh*` 组件本体）。
     三个分支原来按 `actor->HasComponent("CBatchMesh…")` 选 fallback 材质，现在按
     `CTopoRenderAnchor::ELayer`（Faces/Edges/Vertices）选，而且是**从组件 store 按实体取**的，
     这一处不再有 `GetActor`。三层的拾取状态（面关剔除、线放宽深度且不写深度、
     点按材质的 `u_PointSize`）逐字保留。
   - ~~`Editor::Rendering::OutlineRenderFeature` 遍历 actor 树画描边~~ **已改成读 manager 行**：
     `DrawOutline(Scene&, Entity, …)`，模型/材质读 `RenderableManager`+`MaterialManager`，
     位姿读 `TransformManager`，active 读 `EntityInfoManager`，子树走 transform 的
     firstChild/next。**注意它本来就是死代码**（`DebugSceneRenderer.cpp` 里的
     `AddFeature<OutlineRenderFeature>` 是注释掉的，`DrawOutline` 没有调用者），这次只是把它
     改成新层的写法，没有接线。
   - ~~`SceneView::GetSelectedActor/SelectActor`~~ **已删除**：`exportFile` 和 `viewertitlebar`
     改成"选中实体 + 组件 store"。`AView` 的那四个 Actor 虚函数（`GetSelectedActor`/
     `SelectActor`/`UnselectActor`/`IsSelectActor`）删掉，**换成实体版放在 `AView` 上**
     （`GetSelectedEntity/SelectEntity/UnselectEntity/HasSelectedEntity`，默认无选择），
     `SceneView` override 它们；`AView.h` 不再出现 `Actor`。
     连带改的：`CameraController` 原来通过 view 拿 Actor（`MoveToTarget(Actor&)`、
     `GetActorFocusDist`），现在 `MoveToTarget(Entity)`、`GetEntityFocusDist(scene, entity)`
     全部读 manager；顺手删掉了没人调的 `LockTargetActor/UnlockTargetActor/GetTargetActor`
     和 `m_lockedActor`。
   - **`CBatchMesh*` 的删除**（用户同意，见 §5）：唯一还活着的行为"给子 domain 上色"
     搬进 `CTopoShape`；线段查询搬到 `CTopoShape::EdgeLineSegments`；`BvhService` 里
     依赖它们的两条拾取分支一起删（`PointPick` 那条本来就解引用空的 root BVH，是潜在崩溃；
     `RectPick` 那条对一个返回空结果的 stub 做特判，删掉后拓扑面走通用的 mesh BVH，
     原来的特殊处理反而挡住了拾取）。
   - 顺带清掉的：`DebugSceneRenderer.h` 里 `Actor.h`/`CModelRenderer.h`/灯光组件的 include
     和 `CalculateUnscaledModelMatrix(Actor&)`（无调用者）；`SceneView::Update` 的灯光骨架
     改成用新的 `Scene::FindEntityByName()` + `TransformManager::SetWorldPosition`，
     逐帧路径上不再经过 Actor。

3. **删除 `Actor` 本身**：`TopoActor`/`Feature`/`Feature3D` 继承链是 CAD 特征系统的基类，
   `docs/ECS-Refactor.md` 已把它列为「范围外」；`Actor` 还持有场景文件里的 `id`（序列化的
   `parent` 引用）。删它等于重做特征系统 + 改场景文件格式，不是 ECS 层的事。

### 结论（给决策用）

**`SceneRenderer.cpp`（核心渲染器）里已经没有任何 `GetActor` / `GetComponent`**，渲染 pass 只剩
`PickingRenderPass` 的 BatchMesh 分支（废弃组件，随组件一起删）。可绘制物、灯光、探针、后处理、
取景、BVH、active、高亮/选中全部读 manager 行；拾取结果与选择集是 Entity。

编辑器侧（2026-12-04 晚之后）：场景树、属性面板、选择接口、gizmo、描边特征、导出/线框按钮
也都以 `Entity` 为键。`Moon/renderer` 里对 Actor 的引用只剩三处：
`SceneView` 的 `Actor::DestroyedEvent` 订阅（清掉悬空的悬浮高亮）、`SceneView` 转发的
`AView` 四件套、`PickingRenderPass` 的 BatchMesh 分支。其余 `GetActor`/`Actor&` 全部集中在
CAD 特征系统（`Feature*`/`FeatureBody`/`MoonDocument`/`TopoShapeActor`/`CTopoShape`/
`ShapeHelper`/`ViewTool`/`SelectionManager` 解析拓扑子对象那一圈），属于「范围外」。

`ComponentStore`/`ComponentRegistry` 不算旧债：它们是"组件句柄对象"的存储（`SICM<T*>`），
属性面板正在用这些句柄的 public API 编辑 manager 行。

每步保持：两个测试 OK + `Moon` 可构建 + 编码审计干净。

