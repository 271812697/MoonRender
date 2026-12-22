# TopoShape 所有权与 ECS 关系

本文记录 `TopoShape` 从 Feature 中剥离后的实际代码边界。历史重构记录中关于“Feature 拥有形状”“TopoShapePresentation 拥有 loose shape”的描述以本文件为准。

## 1. 两个独立、可选的关系

| 组件管理器 | 行内容 | 含义 |
| --- | --- | --- |
| `MOON::FeatureManager` | `Feature*`（不拥有） | entity 参与参数化建模，有一个建模步骤/重算节点 |
| `MOON::TopoShapeManager` | `CTopoShape*`（拥有） | entity 拥有一个已提交的拓扑形状 |

两者都挂载在 `MOON::EcsContext`：

```cpp
auto& features = GetEcsContext.GetFeatureManager();
auto& shapes = GetEcsContext.GetTopoShapeManager();
```

- 参数化建模 entity 通常同时有 `Feature` 行和 `CTopoShape` 行。
- 几何清理、直接建模、导入、临时预览 entity 只需要 `CTopoShape` 行，不需要伪造 Feature。
- 基准、草图等 Feature 也可能暂时没有形状行，两个关系互不强求。

## 2. 权威形状只有一份

`MOON::CTopoShape`（`Moon/core/component/CTopoShape.h/.cpp`）持有：

- `Part::TopoShape m_shape`：entity 当前已提交的形状；
- `std::uint64_t m_revision`：每次 `Replace()` 递增。

`TopoShapeManager` 是形状组件的唯一所有者。组件在稳定堆对象里，manager 行只保存指针；这样增删其它行时不会搬动昂贵、主要依赖拷贝语义的 `Part::TopoShape`。公开读取只有 `const Part::TopoShape& GetTopoShape()`；修改只能经 manager 提交：

```cpp
shapes.Attach(entity, std::move(shape));        // 建行；已有行则提交替换
shapes.ReplaceShape(entity, std::move(next));   // 只替换已有行
shapes.Remove(entity);
CTopoShape const* row = shapes.Find(entity);
```

`Attach` / `ReplaceShape` 每次成功调用都会推进 revision。`TopoShapePresentation` 与 `TopoShapeView` 不再决定形状来自谁，它们只读这一行。

## 3. Feature 只保留计算与预览暂存

`Feature`（`Moon/feature/Feature.h/.cpp`）不再有最终 `m_topoShape`，也不再有显示层观察的 `ShapeRevision`。

它保留：

- `m_pendingShape` + `m_hasPendingShape`：一次 `execute()` 产生的待提交结果（工作 scratch）；
  - 原特征实现里的 `setResultShape()` / `GetPendingShape()` 写的是这个 scratch；
  - `makeDone()` 先 refine，再通过 `FeatureEntity::CommitPendingShape()` 把 scratch 提交到 entity 的 `CTopoShape`，成功后清空 scratch。
- `m_previewShape`：任务面板拖动参数时显示的预览/工具体，经 `getPreviewShape()` 访问；它不是 entity 的最终形状，不参与下游重算读取。

Feature 与 ECS 的联系仍集中在外部桥 `core/FeatureEntity.*`：

- `Create()`：创建 entity 后同时挂 `FeatureManager` 与 `TopoShapeManager`（初始为空形状行），再建立显示 view。
- `FindShape(feature)`：从 `feature -> entity -> CTopoShape` 读取已提交形状。
- `CommitPendingShape(feature)`：把 pending scratch 交给 manager 的行，成功后清空 scratch。
- `RemoveFromScene()`：销毁 entity tree，释放显示 view，再移除 `CTopoShape` 行与 `FeatureManager` 行。

上游/下游依赖仍是 Feature 间的领域关系；重算时上游 Feature 已经 `makeDone()` 的提交可由 `Feature::getWorldTopoShape()` 从对应 entity 的 `CTopoShape` 读到。未挂接 entity 的脱离构造场景才回退到 pending scratch。

## 4. 显示层只认 TopoShapeManager

- `MOON::TopoShapePresentation`（`core/component/TopoShapePresentation.*`）只拥有、驱动每个 entity 的 `TopoShapeView`，不拥有形状。
- `Core::ECS::Components::TopoShapeView`（旧的 `CTopoShape` 显示/拾取逻辑改名而来）持有网格、拓扑叶子 entity、颜色、拾取/悬停等派生状态。它不再有 `m_looseShape`，`GetTopoShape()` 返回只读 manager 行里的形状。
- `TopoShapeView::SyncShape()` 只比较 `CTopoShape::GetRevision()`，变了就重新离散化并返回 `true`；没有 FeatureManager 查询。
- `TopoShapePresentation::Update()` 每帧对各个 view 调 `SyncShape()`；`Refresh()` 在当前 revision 未变时也允许强制重离散化一次。

所以 Feature 结果、导入形状、清理/直接建模形状、预览形状的显示/上色/拾取都走同一条路径。

## 5. 预览与提交

预览使用独立的临时 entity 和它自己的 `CTopoShape` 行，不碰正式 entity 的形状：

1. Feature 的 `execute()` 写 pending（计算候选）和 `m_previewShape`（预览工具形状）；正式 `CTopoShape` 不变。
2. `ShapeHelper::previewShape()` 把预览形状 `Attach` 到临时预览 entity 的 `CTopoShape`，再让展示 view 从其行离散化。
3. 确认：`makeDone()` 将 pending 提交到 feature entity 的 `CTopoShape`；随后清掉预览 entity、view 和它的形状行。
4. 取消或结束面板：`ShapeHelper::clearPreviewShape()` refine 仍存在的 pending，并通过 `FeatureOps::RefreshShapeDisplay()` 做一次显式提交+刷新；随后释放预览 entity、view、行。新建的 Feature 仍按原逻辑删除。

`FeatureOps::Execute()` 本身只执行计算/生成 scratch，不提交形状。`FeatureOps::RefreshShapeDisplay()` 显式调用 `CommitPendingShape()` 后刷新 view；`makeDone()` 是带 refine 和下游传播的主提交点。只读查询 `FeatureOps::FeatureShape()` 返回已提交形状的 const 引用，脱离 entity 时才回退 pending。

## 6. 直接形状实体的用法

不涉及 Feature 的流程：

```cpp
Ecs::Entity entity = ...;
shapes.Attach(entity, std::move(result));      // 只有 TopoShapeManager 行
TopoShapePresentation::Instance().Ensure(engine, scene, entity, name);

// 后续几何清理/直接编辑产生新形状：
shapes.ReplaceShape(entity, std::move(nextResult));
// 下一帧 Update()，或立即 Refresh()，view 看到 revision 变化后重建网格和拓扑子实体
```

关闭/销毁这种 entity 时，除了原有的 `TopoShapePresentation::Release(entity)`，还要调用 `TopoShapeManager::Remove(entity)`，避免留下悬挂的 entity 行。

## 7. 回归验证

无 GPU/窗口的 manager 回归目标默认随工程配置生成（可设 `-DMOON_BUILD_TOPOSHAPE_TESTS=OFF` 关闭）：

```powershell
cmake -S . -B Build
cmake --build Build --target TopoShapeManagerTest --config Release -- /nologo /m:1 /v:minimal
ctest --test-dir Build -C Release -R "^TopoShapeManagerTest$" --output-on-failure
```

`Tools/TopoShapeManagerTest/topo_shape_manager_test.cpp` 用真实 OCC 顶点构造 `Part::TopoShape`，覆盖空形状建行、`Attach` 原位替换、稳定组件指针、revision 递增、`ReplaceShape`、`Remove` 幂等、`Gc` 清死 entity 行。

窗口/文档路径用工程既有 `MOON_SHOT` 自动退出来做冒烟启动：

```powershell
$env:MOON_SHOT = "D:\Project\UseQt\Build\verify.png"
$env:MOON_SHOT_DELAY_MS = "8000"
Build\bin\Release\Moon.exe SketchExample\6.moon
```

2026-12-22 的 Release 验证：`SketchExample/6.moon`（草图+拉伸）和 `SketchExample/1.moon`（17 个特征，含拉伸/圆角/倒角）自动加载、重建、渲染并退出，无 `[W]`/`[E]` 日志。`SketchExample/2.moon` 的加载期 `Pipe`/`Fillet` 重试告警与重构前已有的 Debug 可执行文件逐项一致（各 3 条警告、9 条错误），不属于本次回归。
