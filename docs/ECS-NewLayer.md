# 新 ECS 层（`Ecs`）

> **历史文档（2026-12-08 注）**：这一层已经替换掉旧实现——`Core::ECS` 只剩 Moon 侧的
> `Core::ECS::Components`（`CTopoShape` 句柄与 `HighLightOption`）；`Core/ECS` 下的实体别名和
> manager 兼容头都已删除。当前状态见 `docs/FeatureRebuild.md` §4d.15。

这是按 filament 形状重写的一层 ECS，**独立于旧的 `Core::ECS`**：旧代码先不动，工程照常编译，
新层先自己跑通、自己验证，再逐块替换旧实现。

代码位置：

| 文件 | 内容 |
| --- | --- |
| `MoonRender/include/Ecs/Entity.h` | `Ecs::Entity = utils::Entity`（只有 id + generation）、`GetEntityManager()`、`IsAlive()` |
| `MoonRender/include/Ecs/ManagerSet.h` + `src/Ecs/ManagerSet.cpp` | **拥有 manager、创建实体**；`CreateEntity/DestroyEntity/Gc`。由 `Core::Context` 持有（引擎级，进程里一个），`Scene` 只持引用 |
| `MoonRender/include/Ecs/Scene.h` + `src/Ecs/Scene.cpp` | **只是实体集合**：`AddEntity/RemoveEntity/HasEntity/GetEntities/Gc/Clear` |
| `MoonRender/include/Ecs/TransformManager.h` + cpp | 12 列 SoA（local/world TRS、矩阵、parent/firstChild/next/prev） |
| `MoonRender/include/Ecs/RenderableManager.h` + cpp | 3 列 SoA（model、custom bounds、frustum 行为） |
| `MoonRender/include/Ecs/LightManager.h` + cpp | 指针列，manager 拥有 light payload |
| `MoonRender/include/Ecs/CameraManager.h` + cpp | 指针列，manager 拥有 camera payload |
| `MoonRender/include/Ecs/MaterialManager.h` + cpp | 指针列，manager 拥有 material payload |
| `MoonRender/include/Ecs/PostProcessManager.h` + cpp | 指针列，manager 拥有 `PostProcessStack` |
| `MoonRender/include/Ecs/TransformRef.h` | 把 `ITransform` 接口接到 SoA 行上的适配器（camera/light 读位姿用） |

## 形状

```
Entity     = 32 位 id + generation（没有对象、没有组件列表、没有 Actor）
ManagerSet = 组件 manager 的拥有者（Transform/Renderable/Light/Camera/Material/PostProcess/…），
             也负责创建 id 和销毁组件行；引擎级，`Core::Context` 持有（角色 = filament 的 FEngine）
Scene      = std::vector<Entity> —— 只是"这个场景里有哪些实体"，持 ManagerSet&
Manager    = Entity --(一次哈希)--> Instance --(下标)--> 列
```

**manager 不在 Scene 里**：同一个实体可以同时属于多个场景，它们看到的是同一份组件行。
Scene 的增删成员不创建/销毁任何组件：

```cpp
Ecs::ManagerSet managers;                             // 引擎级：进程里一个
Ecs::Entity e = managers.CreateEntityWithTransform(); // id + transform 行

Ecs::Scene a(managers), b(managers);
a.AddEntity(e);
b.AddEntity(e);                                     // 同一个实体，两个场景，一份组件

auto& tm = managers.GetTransformManager();
tm.SetLocalPosition(tm.GetInstance(e), { 1, 2, 3 }); // 两个场景都看得到

managers.GetLightManager().Create(e, tm);            // component 由 manager 建行
a.RemoveEntity(e);                                  // 只离开场景 a：组件和场景 b 都不受影响
```

约定：

- **实体由 ManagerSet 创建/销毁**；`DestroyEntity` 释放它的所有行并回收 id。场景里残留的成员项在下一次
  `Scene::Gc()` 时清掉（`HasEntity` 同时检查存活，所以立刻就是 false）。
- **组件由 manager 显式创建**（`manager.Create(e)`），没有"实体自带默认组件"这回事；
  `ManagerSet::CreateEntityWithTransform()` 只是常见场景的便利函数。
- **销毁父实体不会销毁子实体**：`TransformManager::Destroy` 把子节点变根节点并保留世界位姿。
- **`Scene::m_entities` 的删除是 swap-with-last**（O(1)），删除会打乱顺序；顺序不是契约。

## 与 filament 的对应

| filament | 这里 |
| --- | --- |
| `utils::Entity` / `EntityManager` | 直接复用（vendored，逐字节一致） |
| `utils::SingleInstanceComponentManager<Ts...>` / `StructureOfArrays` | 直接复用 |
| `FEngine`（拥有各 manager） | `Ecs::ManagerSet` |
| `FScene::mEntities` | `Ecs::Scene::m_entities`（+ `m_entityIndex` 做 O(1) 删除） |
| `FTransformManager` | `Ecs::TransformManager`（SoA + 侵入式父子链表） |
| `FRenderableManager` | `Ecs::RenderableManager` |
| `FLightManager` | `Ecs::LightManager`（payload 重，指针列） |
| camera 组件 | `Ecs::CameraManager`（同上） |
| material 组件 | `Ecs::MaterialManager`（同上） |
| `FScene::addEntity/removeEntity` | `Ecs::Scene::AddEntity/RemoveEntity`（只动成员表） |

## 验证

`Tools/SceneEcsTest` 里有新旧两套测试，互不影响：

```powershell
cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
cmake --build Build/SceneEcsTest --config Release
Build\SceneEcsTest\Release\ecs2_test.exe        # 新层，打印 OK
Build\SceneEcsTest\Release\scene_test.exe       # 旧层，打印 OK
Build\SceneEcsTest\Release\ecs2_bench.exe 20000
```

`ecs2_test` 覆盖：实体 id/存活、同一实体在两个场景里共享组件、transform 行读写、父子世界变换传播、
renderable 列、light/camera 通过 `TransformRef` 实时读到 transform 列、material payload、
post-process stack（manager 拥有、可读写 settings）、**离开场景不销毁组件**、
`DestroyEntity` 后 `HasEntity` 立即为 false / `Gc` 清成员、销毁父实体后子实体保位姿变根节点、
`ManagerSet::Gc` 回收外部销毁的实体、`Clear` 只清成员。

`ecs2_bench`（20000 实体，Release，本机）：

| 阶段 | 每实体 |
| --- | --- |
| create（id + transform 行 + 设位置） | 0.43 µs |
| 加场景成员 + renderable 行 | 0.13 µs |
| 读 world position | 0.00 µs |
| 写 local position | 0.08 µs |
| renderable 查找 | 0.00 µs |
| destroy（ManagerSet 释放所有行） | 0.06 µs |
| 整场景 Gc（20000 个成员） | 0.39 ms |

5k 与 20k 的每实体耗时一致，是线性的。

## 迁移进度

1. **新层落地 + 测试**（完成）。
2. **旧 Scene 的存储换成新层**（进行中）：
   - 旧的五个 manager 实现（`Core/ECS/Managers/*.cpp`）已删除；`Core::ECS::TransformManager`
     等变成 `Ecs::*` 的别名（`Core/ECS/Managers/*.h` 只剩 include + using）；
   - 旧的 `Core::SceneSystem::Scene` 持有一个 `Ecs::ManagerSet&`（引擎级，`Core::Context` 拥有；
     2026-12-04 之前它是 Scene 的成员、叫 `Ecs::World`），manager getter 全部转发，并暴露
     `GetManagers()`；
   - `CCamera`/`CLight` 的 `Attach` 改成传 `TransformManager&`；
   - `PostProcessManager` 建好并接进 `ManagerSet`；`CPostProcessStack` 变成句柄（attached 时读写
     manager 的行，detached 时用 staging；payload 是 move-only 所以 staging 用 unique_ptr）；
   - 旧层 `scene_test` 和新层 `ecs2_test` 都通过。
   待做：~~`TopoShapeManager`~~ **已完成**（2026-12-04 晚）：`Part::TopoShapeManager` 挂在
   **`MOON::EcsContext`**（Moon 侧进程级，和 `Core::Context` 平级），`CTopoShape` 变成句柄。
   `CBatchMesh{Line,Point,Triangle}` 已按要求删除（颜色逻辑搬进 `CTopoShape`）。
3. 渲染/拾取/取景改为直接读 `Ecs::Scene` + `Ecs::ManagerSet` 的列。
4. 编辑器树/选择集改成 `Entity`，删掉 `Scene::GetActor` 这类桥。
5. 删除 `Actor`/`AComponent`/`ComponentStore`/`ComponentRegistry`/旧 manager。

每一步都保持 `cmake --build Build --target Moon` 可构建，并用两个测试同时回归。
