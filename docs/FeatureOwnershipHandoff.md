# 几何任务系统交接：Feature 所有权、命令化与几何线程边界

> 日期：2026-12-18
> 分支：`feature-ecs`；基线提交：`9e30e1c4`
> 状态：**全部改动在工作区，未提交**。
> 设计背景与逐轮实现记录见 [SystemThreadSeparation.md](SystemThreadSeparation.md)（§5.4 是最后几轮的追加记录）；本文用于接手当前代码状态、边界、已知风险和下一步工作。
> 2026-12-18 接手更新：参数快照（M1）与拾取引用化/异步几何查询的第一步已完成，见 §9。

## 0. 先看这里

### 当前结论

- Feature 模型对象归几何后端 `FeatureStore` 所有；编辑器侧只保存 `FeatureHandle` / `FeatureRef`，不再保存 `Feature*`。
- 特征计算（execute / refine / commit / 依赖重建）在几何线程的单条 FIFO 命令流中执行。
- 草图对象 `SketcherObj` 归**业务侧** `SketcherObjManager`；几何编辑、约束编辑、GCS 求解、草图形状构建都留在业务侧。特征系统只接收草图最终的 `TopoShape`。
- UI 参数变化 -> 特征重算采用**单向触发**；参数拖动/预览/提交主路径已经改为录制命令后返回，不再同步等待几何结果。
- 还有一部分 **UI 读取** 仍同步等待：参数 getter、shape 查询、文档/STEP 读取等。它们是下一步工作，见 §7。

### 不要做的事

- **不要自动提交代码。** 只有用户明确说“提交”才执行 `git add/commit`；不要 push、rebase、amend、reset。
- 不要恢复已经删除的过渡桥：
  - `GeometryBindings` / `BindSketch` / `UnbindSketch` / `SketchHandle`；
  - `FeatureRef::Resolve()`、`GeometryService::FindFeature()`；
  - `FeatureOps::SketcherObjectOf` / `SketchObjectUnder` / `SketchHandleOf`；
  - `Feature::findBaseSketch()`；
  - Fillet/Chamfer 的自动缩半径重试循环。
- 不要把草图编辑、约束编辑、GCS 求解迁进几何线程。用户已经明确这些属于业务侧逻辑。
- 不要把草图 OCCT 计算（最终 wire/face、offset/wire、外部几何投影/截面、`seekTrimPoints` 等）迁进特征系统；它们目前是业务侧行为，不在几何线程分离范围内。
- 不要只用阅读代码下结论：改动 C++ 后必须真实编译并跑回归。

### 构建与快速回归

```powershell
# 新增/移动源文件后先重新生成工程
cmake -S . -B Build
cmake --build Build --target Moon --config Release -- /nologo /m:1

Build\SceneEcsTest\Release\scene_test.exe
Build\SceneEcsTest\Release\ecs2_test.exe
Build\SceneEcsTest\Release\moon_ecs_test.exe
```

Smoke（工作目录必须是 `Build/bin/Release`，不要设置 `MOON_RENDER_THREAD=0`）：

```powershell
$env:MOON_SHOT = "D:/Project/UseQt/Build/verify/check.png"
$env:MOON_SHOT_DELAY_MS = "7000"
Push-Location Build\bin\Release
.\Moon.exe D:\Project\UseQt\SketchExample\3.moon
Pop-Location
```

建议跑 `3.moon`、`1.moon`、`helix.moon` 和提前退出（`MOON_SHOT_DELAY_MS=1000`）。检查日志没有 `fatal` / `unknown feature` / `invalid feature` / `invalid linked` / `[Geometry]` / `invalid sketch` / `profile sketch`，并检查截图。

不要用 MSBuild 的 `/m`：起进程外工作节点需要命名管道，沙箱下会无输出直接失败；`/m:1` 可用。

## 1. 目标与已确认的边界

用户确认的最终边界：

1. **只把特征系统计算分离到几何线程**。草图业务侧的 OCCT 计算不迁移。
2. **UI 参数变化 -> 特征重算是单向关系**，UI 不需要等待重算结果；需要依赖前序结果的命令使用 S/R 结果句柄，或者把有依赖的逻辑合并成一个更大的后端命令。
3. **草图提交后才更新下游**：编辑草图期间只改业务侧 `SketcherObj`，不推送特征、不重算下游；点击 OK 时才把最终 `TopoShape` 写入草图特征并触发下游重算。
4. **Fillet/Chamfer 自适应重试循环已删除**：预览只执行一次，失败由用户调整参数；不再为它设计 feature-specific 命令。

架构原则：

- **单条 FIFO**：Feature 命令、查询、基础体、变换、导出、tessellation 都在同一个 `GeometryCommandQueue` / `GeometryCommandStream` 中按录制顺序执行。
- **S/R 结果句柄**：结果型录制命令立即返回 `GeometryResultHandle`；依赖前序结果的命令在录制时 retain 该句柄，Driver 读取后 release。等待是调用方的显式行为（`WaitResult` / `TakeResult` / `TakeOk` / `TakeShape`），不是录制命令的代价。
- **状态归后端，编辑器持 handle**：`FeatureStore` 拥有 `Feature*`；编辑器 UI 状态只保存 `FeatureRef`、`FeatureHandle` 或业务侧 `SketcherObj*`。
- **`SceneLock` 只保护 scene / ECS / FeatureManager / presentation**；它不决定几何命令顺序，也不做几何前后台门控。
- **commit 回传形状**：几何线程完成 commit 后通过 `FeatureCommitHandler` 把形状和 generation 交给 editor 侧；JobSystem apply job 在 `SceneLock` 下安装并录制 tessellation 命令。

## 2. 当前架构与职责边界

### 2.1 数据所有权

| 数据 | 归属 | 说明 |
|---|---|---|
| `Feature` 对象（参数、link、TopoShape、transform 缓存、execute/refine 行为） | 几何后端 `FeatureStore` | 创建/销毁用 `CreateFeature` / `DestroyFeature`；构造/析构在几何线程；`FeatureHandle` 由 store 分配。 |
| `SketcherObj`（曲线、约束、wire/face、选择状态、外部几何） | 业务侧 `SketcherObjManager` | 按 sketch feature handle 持有 `shared_ptr<SketcherObj>`；不进入 `FeatureStore`，特征 execute 不访问它。 |
| `FeatureBody` | 编辑器侧，只存 `FeatureHandle` 列表 | 依赖查询走后端 `QueryDependentFeatures`；`FeatureBody.cpp` 不再出现 `Feature*`。 |
| `FeatureManager`（ECS 行） | 编辑器侧，存 `FeatureHandle` | 只保留句柄接口；不再返回借用 `Feature*`。 |
| `FeatureEntity`（entity、名称/标签、pose、presentation、commit/apply、destroy） | 编辑器侧 | 几何后端通过 feature handle / generation 与它交互；apply job 只碰 scene/ECS。 |
| UI 持久 Feature 身份 | 编辑器侧 `FeatureRef` | 只含 `FeatureHandle`；没有 `Feature*` / `Feature&` / `Resolve()` 转换。 |
| 几何命令、队列、结果句柄、Driver、tessellation | 几何后端 `GeometryService` | 单几何线程 + 单 FIFO。 |
| 草图最终形状 | 草图特征上的 `TopoShape`（`SketcherFeature::m_profileShape` + `Feature::m_topoShape`） | 业务侧通过 `SetSketchResult` 交给特征系统；下游特征只读存的形状。 |

### 2.2 Feature 重算与提交

**同步组合桥（仍存在，主要给文档读取/工具）**

```
editor thread                                  geometry backend
-------------                                  ----------------
FeatureOps::ExecuteAndMakeDoneCommand
  -> PrepareCommit (entityTag + generation)
  -> record ExecuteRefineCommitFeature
  -> record RebuildDependents(targets, condition=parent result)
  -> TakeOk(handle)  [显式同步桥，等待]
                                                execute -> refine -> MarkShapeChanged
                                                NotifyFeatureCommit(handle, tag, gen, shape)
                                                  -> FeatureEntity::OnFeatureCommitted
                                                     -> JobSystem apply job
                                                        (SceneLock: generation check;
                                                         RequestTessellation)
                                                RebuildDependents: execute/refine/commit each target
```

- `FeatureOps::ExecuteCommand` / `RefineCommand` / `CommitCommand` / `ExecuteRefineCommitCommand` / `MakeDoneCommand` / `ExecuteAndMakeDoneCommand` / `RebuildDependentsCommand` 都返回 `GeometryResultHandle`。
- `FeatureOps::Execute` / `Refine` / `MakeDone` / `ExecuteRefineCommit` / `ExecuteAndMakeDone` / `RebuildDependents` 是对应的显式同步桥。
- 编辑器侧的 `FeatureOps::Create` 等仍需要等后端创建结果，才能拿到 `FeatureRef`；文档/STEP 读取也使用同步桥来检查成功与错误。

**异步单向重算（UI 主路径）**

```
UI parameter change
  -> FeatureOps::Set... (fire-and-forget 录制)
  -> FeatureOps::MakeDoneAsync / ExecuteAndMakeDoneAsync
       -> StartAsyncCommit: ReserveGeneration + body candidate handles
       -> record RecomputeFeature(handle, generation, execute?, candidates)
                                                geometry thread:
                                                  root execute (optional) + refine + commit
                                                  find transitive dependents in candidates
                                                  each dependent execute/refine/commit
                                                  NotifyFeatureCommit(handle, 0, generation, shape)
                                                     -> apply job -> tessellation command
```

- `RecomputeFeature` 是一个**无结果命令**；UI 不轮询、不接收回调。
- 几何服务未启动/测试的 inline 路径（`StartAsyncCommit` 的同步分支）仍走原有同步命令，保证离线工具和测试可用。
- `FeatureEntity::ReserveGeneration` 与 `PrepareCommit` / `RequestDiscretizationLocked` 共用全局单调序号 `g_generationSequence`；一次重算的根和下游共享同一个 generation。
- `FeatureCommitHandler` 收到 `FeatureHandle`；下游特征由后端通知时 `entityTag=0`，apply job 用 handle 解析 entity。
- apply job 对 generation 的规则是“当前值大于本次值则丢弃，否则写回当前值”；因此同一重算共享 generation、晚到的旧提交不会覆盖新结果。

### 2.3 预览链路（S/R 两命令）

预览不再同步 `FeatureOps::Execute` + `FeatureOps::PreviewShape`。当前路径：

```
ShapeHelper::previewShape()
  -> ensure preview entity / TopoShapePreview / material（UI 状态）
  -> FeatureEntity::PreviewFeature(feature, previewEntity)
       -> ReserveGeneration()
       -> g_generations[previewEntity] = generation   [关键：apply job 用它接受结果]
       -> A: GeometryService::ExecuteFeaturePreview(handle)
              runs feature->execute() on geometry thread
              result.shape = feature->getPreviewShape()
       -> B: GeometryService::RequestTessellation(A_handle, previewEntityTag, generation)
              Service retains A; Driver reads A result:
                A failed/no shape -> skip tessellation
                A ok with shape -> BuildTessellationShape(..., keepSourceShape=true)
       -> ReleaseResult(A_handle)
```

- B 是既有 S/R 消费方：A 的结果句柄在录制 B 时被 retain，B 执行时在几何线程读取。UI 不等待。
- `DiscretizationResult` 对由 result handle 触发的 tessellation 保存 `sourceShape` / `hasSourceShape`；`OnGeometryTessellationReady` apply job 把 loose TopoShape 写回预览 entity，再应用网格/拓扑。
- `FilletInteraction` / `ChamferInteraction` 预览不再重复调用同步 `FeatureOps::Execute`，统一走 `ShapeHelper::previewShape`。
- `DatumLineTask` 的自定义预览使用同一入口；`DatumPlaneTask` 复用 `ShapeHelper::previewShape`。

**已踩过的坑**：预览不显示但 OK 结果正确时，首先检查 `g_generations[previewEntity]` 是否在录制预览前写入；apply job 用 `current == generation` 校验 tessellation。

### 2.4 S/R 句柄语义

- `GeometryResultTable` 按引用计数管理结果；录制结果命令立即分配句柄，后端完成/失败时写入结果。
- 消费前序结果的命令（`TransformShape`、`BuildTessellationFromResult` 等）在录制时由 Service `Retain` 输入句柄，Driver 用 `InputResultLease` 在读取后 `Release`。
- `WaitResult` / `TryResult` 不释放调用方引用；`TakeResult` / `TakeOk` / `TakeShape` 等待并释放；`ReleaseResult` 显式释放。
- 命令依赖只有两种合法做法：
  1. 合并成一个更大的命令（例如 `RecomputeFeature` 把根特征和下游重建放在一个命令中）；
  2. 用结果句柄做 S/R 依赖（例如预览 A -> B 的 tessellation，或 `TransformShape` 消费 shape 句柄）。
- 不要在 UI 线程用“录制 A 后等待 A，再根据结果录制 B”的方式；这正是之前预览同步的根因。

### 2.5 草图边界与提交

- `SketcherObj` 归 `SketcherObjManager`（业务侧）；`SketcherFeature` 不再持有 `SketcherObj`，不再重写 `execute()` 从草图画形状。
- `SketcherObj::makeDone()` 在业务线程本地构建 wire/face（`BuildShapes()`）。
- 业务侧把最终形状提交给特征系统：
  - `SketcherObjManager::CommitFeatureShape(sketchFeature)` 组装显示形状（faces + free wires）和 profile face，录制 `SetSketchResult`；
  - `SketchTaskDialog::clickOk()` 顺序：
    1. `finishEdit()` -> `SketcherObj::makeDone()`；
    2. `CommitFeatureShape`（`SetSketchResult` 现在是 fire-and-forget）；
    3. `RefreshSketchDerivedFeatures`（重新计算 base sketch 指向该草图的 pattern/mirror 草图轴/方向/平面，并录制参数 setter）；
    4. `FeatureOps::ExecuteAndMakeDoneAsync`（单向 `RecomputeFeature`，触发下游重算）；
  - `MoonDocument::readBody` 在读取 `<Sketch>` 之前先 `addSketcherFeature` 创建业务对象，读完后 `CommitFeatureShape`；后续特征链仍按文档读取流程构建。
- `FeatureBaseProfile::getProfileFace()`、`PipeFeature::resolveProfileShape()` 只读 `SketcherFeature::GetProfileShape()`，再应用 sketch feature 的 pose；不再访问 `SketcherObj`。
- 编辑期间不更新特征、不重算下游；点击 OK 才提交并触发下游。取消不推送。
- 阵列/镜像的草图轴/方向/平面推导在业务侧 `SketcherObjManager::ApplySketchAxis` / `ApplySketchDirection` / `ApplySketchPlane`；`RefreshSketchDerivedFeatures` 在草图提交时刷新依赖草图的参数。

### 2.6 UI 参数写入与读取

**已经非阻塞的写入/触发**

- `FeatureOps` 中所有 `void Set...` 都只录制命令并立即 `ReleaseResult`:
  - 标量/向量/枚举/gp 参数；
  - link/shape/name/tag/sourcePath/Profile/UpToFace 等语义 setter；
  - `SetFeatureName/Tag` 仍同步更新 ECS 名称/标签行（编辑器显示用）。
- `FeatureOps::ExecuteAsync` / `RefineAsync` 用于 Cancel 恢复和 `ShapeHelper::clearPreviewShape`；只录制 execute/refine 后释放结果。
- `FeatureOps::MakeDoneAsync` / `ExecuteAndMakeDoneAsync` 用于 UI 提交；单向 `RecomputeFeature`。
- 参数拖动回调使用交互对象的本地值，不在 setter 后同步读取后端：
  - `FilletInteraction` / `ChamferInteraction` 缓存 `m_radius` / `m_size`，`GetRadius` / `GetSize` 本地返回；`placeHandles` 直接用 `QueryDraggerPlacement` 的结果；
  - `PadInteraction` 缓存 `ExtrudeType` / `ExtrudeDirType`，`GetNumber` 读取当前手柄 length/angle，`GetChoice` 使用本地值；
  - `RevolutionTask` 缓存 `angle` / `reverse` / `axisType` / `currentAxis`，角度拖动、轴/反向设置、箭头回调使用本地值。

**仍然同步的读取**

- `FeatureOps` 的参数 getter（约 111 处 `TakeResult`）在面板初始化、属性刷新、选择处理中同步等待。
- shape 查询（约 6 处 `TakeShape`，以及 `FeatureShape` / `BaseWorldShape` / `BaseTopoEdgeShapes` / `ComputeUpToFace` / `QueryCurveAxis` 等）仍同步等待；这些结果用于建立手柄、计算选中几何或面板显示。
- `FeatureOps` 中剩约 7 处 `TakeOk`：同步 Feature 链桥（`Execute` / `ExecuteRefineCommit` / `MakeDone` / `Refine` / `ExecuteAndMakeDone` / `RebuildDependents`）和 `MirrorApplyPlaneFromFace`。前者主要供文档读取、STEP 导入和工具/测试使用；`MirrorApplyPlaneFromFace` 在 `MirrorTask` 选择面时仍同步等待布尔结果。当前 UI 已无 `FeatureOps::Execute` / `Refine` / `PreviewShape` 同步调用。
- `MoonDocument` / `io_occ_step` 仍通过同步 `ExecuteAndMakeDone` 读取构建结果。
- 不能简单给参数 getter 加“编辑器侧缓存”：`DatumPlaneFeature`、`HelixFeature`、`MirrorFeature` 等 `execute()` 会回写派生参数（自动尺寸、长度/宽度/原点/法向、螺旋 pitch/height/turns/growth、拾取面的 mirror plane 等）。缓存若只跟随 setter，会在 execute 后变旧。

## 3. 已完成能力矩阵

| 能力 | 状态 | 说明 |
|---|---|---|
| S/R 结果句柄 + FIFO 命令流 | 完成 | `GeometryService` / `GeometryDriver` / `GeometryCommandStream` / `GeometryResultTable`；`TransformShape`、`BuildTessellationFromResult` 等保留输入句柄。 |
| Feature 后端所有权 | 完成 | `FeatureStore` + `CreateFeature` / `DestroyFeature`；构造/析构在几何线程；`FeatureHandle` 由 store 分配。 |
| 编辑器 Feature 身份句柄化 | 完成 | `FeatureBody` / `FeatureManager` / `FeatureEntity` / 树 / 文档 / TaskPanel / ShapeHelper / Interaction 全用 `FeatureRef` / `FeatureHandle`；无 `Feature*` 借用路径。 |
| 参数/链接/shape/pose/name/tag/base 命令 | 完成 | `FeatureParameters` 表 + `Get/SetFeature*`、`Get/SetFeatureShape`、`SetFeatureTransform`、`GetFeatureToolShape` / `GetFeaturePreviewShape`、Apply/UpToFace 等。 |
| 参数写入非阻塞 | 完成 | FeatureOps 所有 `void Set...` 只录制并释放结果；FIFO 保序。 |
| 依赖查询与下游重建 | 完成 | `QueryFeatureDependencies` / `QueryDependentFeatures`；`FeatureBody` 只做句柄查询；后端 `RecomputeFeature` 一次性重建根与传递依赖。 |
| UI 提交单向触发 | 完成 | `MakeDoneAsync` / `ExecuteAndMakeDoneAsync` -> `RecomputeFeature`；无结果、无轮询。 |
| commit / apply / tessellation | 完成 | `FeatureCommitHandler` + `FeatureHandle`；generation 全局序号；预览采用 S/R A/B 命令 + `DiscretizationResult.sourceShape` 写回 loose shape。 |
| 草图边界 | 完成（按用户边界） | `SketcherObj` 业务侧；`SketcherFeature` 只保存最终 `TopoShape` + `profileShape`；草图提交 `SetSketchResult` + `RefreshSketchDerivedFeatures` + 下游重算；无 `Feature::findBaseSketch`。 |
| 草图捕获修改 | 完成 | `RefreshSketchDerivedFeatures` 更新 base sketch 指向该草图的 pattern/mirror 参数；不依赖后端 execute 回读草图。 |
| Fillet/Chamfer 重试 | 已删除 | 预览只录制一次 preview 命令；失败由用户调整。 |
| UI 参数拖动本地化 | 完成 | Fillet/Chamfer/Pad/Revolution 本地镜像；拖动/预览回调不回读 FeatureOps getter。 |
| 参数 getter / shape 查询异步化 | 未完成 | 当前 UI 读取仍同步等待 FIFO；见 §7。 |
| 文档/STEP 异步加载 | 未完成 | 目前同步等待并用于错误上报。 |

## 4. 关键文件索引

### 几何/命令基础设施
- `Moon/core/geometry/FeatureStore.h/.cpp`：后端 Feature 所有权、handle 分配、类型/Feature3D 元数据；不再持有 SketcherObj。
- `Moon/core/geometry/GeometryDriverAPI.inc`：全部 Driver 命令声明（Create/Destroy、S/R、Feature 链、参数/链接/shape/apply、`RecomputeFeature`、`ExecuteFeaturePreview`、`ResolveFeatureSubShape` 等）。
- `Moon/core/geometry/GeometryDriver.h/.cpp`：命令实现、`ResolveFeature`（仅几何线程/inline）、`RecomputeFeature`、`ExecuteFeaturePreview`、`BuildTessellationShape`、commit 通知。
- `Moon/core/geometry/GeometryService.h/.cpp`：单几何线程 / FIFO / 录制 API、`ExecuteFeaturePreview`、`RecomputeFeature`、`RequestTessellation(GeometryResultHandle,...)`、结果辅助。
- `Moon/core/geometry/GeometryResults.h/.cpp`：`GeometryResult` + 引用计数结果表。
- `Moon/core/geometry/GeometryCompletion.h`：`FeatureCommitHandler`（带 `FeatureHandle`）、`FeatureCommitTarget`、`TessellationHandler`。
- `Moon/core/geometry/GeometryTessellation.h/.cpp`：`DiscretizationResult`（含 `sourceShape` / `hasSourceShape`）、`BuildDiscretization`。
- `Moon/core/geometry/GeometryHandles.h`：`FeatureHandle` / `GeometryResultHandle`；`SketchHandle` 已删除。
- 已删除：`Moon/core/geometry/GeometryBindings.h/.cpp`。

### Feature 模型/编排
- `Moon/feature/Feature.h/.cpp`：模型基类、`GetGeometryHandle`、`makeDone` 同步桥（内部）；Feature 不再持有 body / SketcherObj。
- `Moon/feature/FeatureOps.h/.cpp`：编辑器门面；Create/chain/参数/链接/shape/pose/name/tag/apply；`RecomputeFeature` 异步提交、preview A/B 辅助；同步桥仅保留给文档/工具。
- `Moon/feature/FeatureParameters.h/.cpp`：参数 id 与后端读写 dispatch。
- `Moon/feature/FeatureRef.h`：只含 `FeatureHandle` 的编辑器引用。
- `Moon/feature/FeatureLinks.h/.cpp`：originals / sections / profile link 包装。
- `Moon/feature/FeatureBody.h/.cpp`：body handle 列表、依赖查询、populate/rebuild/move；无 `Feature*`。
- `Moon/feature/FeatureManager.h/.cpp`：ECS entity <-> FeatureHandle 行；无借用 `Feature*` 接口。
- `Moon/feature/SketcherFeature.h/.cpp`：只保存最终形状和 `m_profileShape`；无 SketcherObj。
- `Moon/feature/FeatureBaseProfile.cpp`、`Moon/feature/PipeFeature.cpp`：profile 从 `SketcherFeature::GetProfileShape()` 获得。
- `Moon/feature/MoonDocument.cpp`：文档读写；sketch 注册/`CommitFeatureShape`；同步 `ExecuteAndMakeDone` 仍用于加载。
- `Moon/io/io_occ_step.cpp`：STEP 导入，同步 `ExecuteAndMakeDone`。

### 编辑器/核心
- `Moon/core/FeatureEntity.h/.cpp`：entity/presentation 桥、`OnFeatureCommitted`、`OnGeometryTessellationReady`、`PreviewFeature`、`ReserveGeneration`、`g_generationSequence`。
- `Moon/core/component/CTopoShape.*`、`TopoShapePresentation.*`：loose shape / presentation / topology children。
- `Moon/editor/UI/TaskPanel/ShapeHelper.*`：预览 entity 与回滚；`previewShape` 录制预览 S/R 命令；`clearPreviewShape` 使用 `RefineAsync` + `RefreshShapeDisplay`。
- `Moon/editor/UI/TaskPanel/{Pad,Fillet,Chamfer}Interaction.*`：本地参数镜像、手柄与预览；交互持久字段 `FeatureRef`。
- `Moon/editor/UI/TaskPanel/*Task.cpp` / `*Task.h`：DatumLine/DatumPlane/Helix/Loft/Pipe/Linear/Polar/Mirror/Revolution/Fillet/Chamfer/Thickness/SketchTaskDialog；持久 feature 字段 `FeatureRef`。
- `Moon/Sketcher/SketcherObj.*`、`SketcherObjManager.*`、`SketcherObjWidget*`：业务侧草图对象/编辑/形状提交。
- `Moon/feature/FeatureOps.cpp` 与 `Moon/editor/UI/TaskPanel/ExtrudeTaskDialog.cpp`：参数拖动回调已本地化。

### 文档
- `docs/SystemThreadSeparation.md`：设计背景 + §5.4 逐轮实现记录（最新到第十三轮）。
- `docs/FeatureOwnershipHandoff.md`：本文。

## 5. 验证与回归状态

最近一次验证（本轮代码改动后）：

- `cmake --build Build --target Moon --config Release -- /nologo /m:1`：通过。
- `scene_test`、`ecs2_test`、`moon_ecs_test`：通过。
- `3.moon`、`1.moon`、`helix.moon`、提前退出（1 s）smoke：通过；日志无 `fatal` / `unknown feature` / `invalid feature` / `invalid linked` / `[Geometry]` / `invalid sketch` / `profile sketch`。
- 已恢复编辑中丢失的 `Moon` 源文件 UTF-8 BOM；`docs/*.md` 保持无 BOM。

**未自动化覆盖的部分**：headless smoke 不点击 UI。改动过 UI 交互路径，建议人工验证：

1. Extrude/Pad：handle 拖动、角度/长度/方向/模式切换、UpToFace、OK/Cancel；
2. Fillet/Chamfer：edge 创建、radius/size 拖动、添加/删除边、预览、OK/Cancel/Abort；
3. Revolution/Helix/Loft/Pipe/Pattern/Mirror：参数变化、预览、Cancel 恢复、OK 提交下游；
4. SketchTaskDialog：新建草图、修改平面、提交后下游特征更新、取消；
5. 树中删除 feature chain、文档关闭/重新打开、STEP 导入；
6. 快速连续改参数时检查预览不会卡住/不显示，旧预览结果不会覆盖新结果。

## 6. 当前线程/生命周期不变量与坑

1. **编辑器不解析 Feature 指针**：`FeatureRef` 只有句柄；`FeatureStore::Find` 只在几何线程命令体和 inline 路径（服务未运行/测试）使用。编辑器不得新增 `Feature*` 长期字段。
2. **草图对象只在业务/UI 线程使用**：`SketcherObj` 由 `SketcherObjManager` 持有；特征 execute 只读特征上的 `profileShape`，不得重新引入 `findBaseSketch` 或后端访问 `SketcherObj`。
3. **S/R 句柄所有权**：录制消费前序结果的命令时，Service 要 retain；Driver 用 `InputResultLease` 等读取后 release；调用方可 `ReleaseResult` 自己的引用。不要让主线程在录制 A 后等待 A 再决定是否录制 B；要么合并成 C，要么录制消费 A 句柄的 B。
4. **generation 顺序**：`g_generationSequence` 是全局单调序号。`PrepareCommit`、`RequestDiscretizationLocked`、`ReserveGeneration` 共用它；`OnFeatureCommitted` 仅在当前 generation 不大于本次 generation 时接受，并把本次 generation 写入 `g_generations[entity]`；`OnGeometryTessellationReady` 用相等比较丢弃旧 tessellation。**预览必须在 `FeatureEntity::PreviewFeature` 里预先登记 `g_generations[previewEntity]`**，否则 apply job 会把结果丢掉（这是之前拉伸预览不显示的根因）。
5. **commit/preview 通知**：`NotifyFeatureCommit` 携带 `FeatureHandle`；后端下游重建用 entityTag=0，由 apply job 通过 `EntityOf(handle)` 找到 entity。不要假设 `entityTag` 永远非零。
6. **Feature 创建/销毁顺序**：后端创建 Feature 后，主线程挂 body/entity；销毁前先取消任务、RemoveFromScene/body/Sketch manager 清理，再 `DestroyFeature`。Feature 构造/析构不能碰 body/ECS/SketcherObjManager。
7. **参数 setter 异步、getter 同步**：所有 `void Set...` 是 fire-and-forget；不要假设 setter 返回时后端已经写入（但 FIFO 顺序保证后续命令看到写入）。当前 getter/shape 查询仍同步等待，若改异步需用 S/R 或快照设计，不要盲目加“编辑器参数缓存”：
   - `DatumPlaneFeature`、`HelixFeature`、`MirrorFeature` 等 execute 会回写派生参数；
   - 目前只有交互对象针对“UI 自己写入且不派生”的值做本地镜像（Fillet/Chamfer radius/size、Pad length/angle/direction/mode、Revolution angle/axis/reverse/axisType）。
   - fire-and-forget setter 不再把命令失败抛回编辑器；调用方应保证 `FeatureRef` 有效，失败通常在后续 getter / execute / 日志中体现。
8. **草图派生参数刷新**：草图平面/形状变化时，pattern/mirror 的草图轴/方向/平面需要在业务侧重新计算；`SketchTaskDialog::clickOk` 已调用 `RefreshSketchDerivedFeatures`。如果在别处改变草图平面，业务侧也要同步，不要放回 feature execute。
9. **预览 source shape**：`RequestTessellation(GeometryResultHandle,...)` 会通过 `BuildTessellationShape(..., keepSourceShape=true)` 把 `sourceShape` 放进 `DiscretizationResult`，apply job 才会写回预览 entity 的 loose shape；普通 shape/feature tessellation 不带 source shape。
10. **编码**：`Moon` 源文件使用 UTF-8 BOM；`docs/*.md` 无 BOM。用工具编辑 C++ 后如丢失 BOM 要恢复；读取中文源文件优先用 read 工具而不是默认编码的 `Get-Content`。
11. **构建工具**：不要用 `/m`；不要在已有构建进行时并发启动第二个构建（曾出现 LNK 假失败）。
12. **git**：不要自动提交或改写历史；`docs/API.md` 是预存修改，`docs/ECS现状.md` 是预存未跟踪文件，提交前排除，除非用户要求一起带。

## 7. 已知未完成 / 风险 / 下一步

### P0：参数与 shape 读取异步化（最大剩余项）

当前 `FeatureOps` 还有约 111 处 `TakeResult`（参数 getter/link/text/查询）、6 处 `TakeShape` 和 7 处 `TakeOk`（同步链桥/文档工具）。这是主线程仍会等 FIFO 的地方，尤其面板初始化/属性刷新/选择处理会排在 tessellation 后面。

可选方向：

- 方案 A：**参数快照**：后端为 feature 提供参数快照结果/更新通知；编辑器侧 getter 读快照，setter 更新快照，execute 后由后端回传派生参数。注意实现时要覆盖上述会回写参数的特征。
- 方案 B：**异步读取 + 完成回调**：用 S/R 结果句柄发起 getter/query，UI 收到结果再更新控件；需要设计 UI 线程的完成分发（不能用主线程同步等待，也不建议再做定时轮询）。
- 方案 C：对用户自己写入的参数，在对应 TaskPanel/Interaction 做本地镜像（已经对 Fillet/Chamfer/Pad/Revolution 做了一部分）；只适合 UI 自己持有、不依赖后端派生结果的值，不能覆盖所有 getter。

不要在没有完整快照/通知方案前，用“setter 更新缓存、getter 直接读缓存”的方式贸然替换所有 getter；`DatumPlane` / `Helix` / `Mirror` 的 execute 派生参数会让缓存陈旧。

### P1：剩余同步链与文档/STEP 加载

- `FeatureOps` 的 7 处 `TakeOk` 同步桥仍用于 `MoonDocument`、`io_occ_step` 以及工具/测试；如果要求 UI 完全不等待，需要给文档打开、STEP 导入设计完成事件/错误上报机制。
- `MirrorTask::onSelectFace` 仍通过同步 `FeatureOps::MirrorApplyPlaneFromFace` 等待布尔结果；它可改为录制一个后端命令，在结果 apply/job 中更新 mirror 平面参数，或使用 S/R 结果句柄。
- `ShapeHelper::rollBackToBase` 的 `FeatureOps::FeatureShape(feature).isNull()` 仍是同步 shape 查询（面板打开时一次）；可随后续 shape 查询异步化一起处理。
- 部分 task 面板在引用选择/属性刷新中仍读 `SubValues` / `ReferenceNames` / 参数 getter（如 DatumPlaneTask 的 support list、Fillet/ChamferTask 的引用列表）；这些在交互选择路径上，下一步可做面板本地引用缓存或异步结果。

### P2：清理与测试

- 现在 `FeatureOps::PreviewShape` / `Execute` / `Refine` 的同步版本在 UI 中已无调用点（仅保留给工具/测试/文档）；确认无外部调用后可缩小 API。
- 检查并清理 `ShapeHelper` / `Interaction` / `Task` 中已死的同步字段/注释（`getPreviewShape` 已删除；`m_previewShape` 已删除）。
- `docs/SystemThreadSeparation.md` 的 §1–§4 和 §5.1–§5.3 保留设计/历史；如果出现与最新边界不一致的描述，以本文和 §5.4 最后记录为准，并逐步清理旧“第一阶段边界”文字。
- 增加/恢复自动化验证（当前没有异步 UI/预览点击自动化）：建议至少补 S/R 结果消费、generation 旧结果丢弃、预览 A 失败后 B 不执行、关闭/早退时 pending 结果生命周期等测试。
- 人工 UI 回归清单见 §5；尤其测试预览连续拖动、草图提交触发下游、Cancel 恢复。

### 推荐推进顺序

1. 先确定参数读取方案（快照或异步结果），从属性面板/任务面板初始化路径开始迁移，不要使用会在 execute 后失真的 setter-only 缓存；
2. 把 shape 查询（BaseWorldShape/BaseTopoEdgeShapes/QueryCurveAxis/ComputeUpToFace 等）改为 S/R 结果句柄或一次更大的后端命令，避免 UI 直接等结果；
3. 处理文档/STEP 同步链，设计完成事件；
4. 最后清理旧同步 API、补异步/生命周期测试和 UI 回归。

## 8. 工作区与提交提示

- 当前没有提交；工作区有约 100 个 tracked 文件修改（`git diff --stat`），包含删除的 `GeometryBindings.h/.cpp`。
- 未跟踪新增源码：
  - `Moon/core/geometry/FeatureStore.h/.cpp`
  - `Moon/feature/FeatureParameters.h/.cpp`
  - `Moon/feature/FeatureRef.h`
- 预存的无关项（不是本轮改动）：
  - `docs/API.md`（已修改）
  - `docs/ECS现状.md`（未跟踪）
- `docs/FeatureOwnershipHandoff.md` 是本次交接文档（新增）。
- 若用户 review 后要求提交，建议按主题拆分：
  1. S/R 结果句柄 + 几何命令基础设施；
  2. Feature 后端所有权 + FeatureParameters/FeatureRef + 依赖查询；
  3. UI 句柄化 + 草图边界/形状提交；
  4. 单向重算/预览 S/R/取消路径与 UI 本地化；
  5. 文档更新。
- 提交前排除 `docs/API.md`、`docs/ECS现状.md`，除非用户要求一起带。

## 9. 2026-12-18 接手进度（参数快照 + 拾取引用化）

### 已完成

- **参数快照（M1，按设计 A）**
  - 新增 `feature/FeatureSnapshot.h/.cpp`：`FeatureSnapshot`（属性表值、`subValues`/`referenceNames`、`hasShape`/`hasToolShape`）与线程安全的 `FeatureSnapshotStore`（`Seed` / `NotePending` / `Apply` / `Erase` / 各类型 `TryGet*`；`pending == 0` 才读快照）。
  - `FeatureParameters::CaptureSnapshot`；`GeometryDriver::PublishFeatureSnapshot` 在参数 setter、apply/up-to-face、execute/preview、`RecomputeFeature`（root+所有 candidates）、`RebuildDependents`、`SetFeatureShape`/`SetSketchResult` 后、完成 result 前调用 `FeatureSnapshotHandler`；`CreateFeature` 在 result 里返回初始快照。
  - `GeometryService::GetFeature*` 在快照就绪时直接返回 completed result，否则保留原同步 Get fallback；所有参数 setter 在录制前 `NotePending`；`FeatureEntity::Initialize` 注册 handler，`Destroy`/`ClearBody` 删除条目，`PreviewFeature` 记录 execute pending；`FeatureOps::Create` 安装初始快照；`FeatureLinks` 的 3 个 setter 改为 fire-and-forget。
- **通用结果完成通知与主线程分发（M2a）**
  - `GeometryResultTable` 增加 `CompletionHandler` 钩子（`Complete`/`Fail`/`FailAll` 通知，`IsDone` 查询）；`GeometryService` 转发 `SetResultCompletionHandler`/`IsResultDone`。
  - 新增 `editor/UI/TaskPanel/GeometryResultCallbacks.h/.cpp`（`GeometryResultCallbacks`：`WhenReady`/`Cancel`/`CancelAll`，Qt queued invocation 到编辑器线程；`GeometryQuerySubscription` RAII 取消；失败文案与回调异常保护）。
- **拾取引用优先与异步查询（M2b，部分）**
  - 新增 `core/PickReference.h` 与 `ViewTool::getSelectedPickReference`；`ShapeHelper::onSelectEdge/Face/Vertex`、`FeatureInteraction::Attach`、`TaskSession::Offer` 改收 `PickReference`；`ShapeHelper::onSelectAny`/`SelectionTaskLauncher` 不再调用 `ViewTool::getSelectedTopoShape`。
  - 新后端命令：`QueryFeatureReference(feature, reference, kind)`（Shape/Exists/FacePlane/FaceNormal/CurveAxis，复用 `ResolveSubShapeRef`）、`MirrorApplyPlaneFromReference`、`QueryEdgeDressupPlacement`（对角线、最短边长度、两个 dragger 落点）；`GeometryResult` 增加 `points`/`directions`/`values`。
  - UI 迁移：`LinearPatternTask`/`PolarPatternTask`/`RevolutionTask`/`MirrorTask` 拾取回调异步化；`SelectionTaskLauncher` 面拾取先异步判断平面（带 pick generation 防过期结果）再 offer；`PadInteraction::Attach` 异步取平面；`FilletInteraction`/`ChamferInteraction` Attach 与手柄放置异步化；`ShapeHelper::rollBackToBase`/`OriginalsList` 使用快照 `hasShape`/`hasToolShape`。

### 仍待完成（下一步）

- 面板打开/编辑路径仍同步等待 shape 查询：
  - `PadInteraction::Begin` 的 task bar 路径与 `startOnExisting()`（`ProfileFace`+`QueryFacePlane/Normal`；offered pad 已跳过 `ProfileFace`）；
  - `FilletInteraction`/`ChamferInteraction` 的 `buildFeature`（task bar 路径）与 `safeInitialFilletRadius`（`BaseWorldShape`/`BaseTopoEdgeShapes`/`MeasureShape`）；
  - `RevolutionTask::Internal` 构造器（`ProfileFace`+`QueryProfileCenter`；其构造器 setter 后立即 getter 还会触发 snapshot pending fallback）；
  - `SketchTaskDialog::Internal` 构造器（`BaseTopoFaceShape`+`QueryFacePlane`）；
  - `ThicknessTaskDialog`（base world/face、measure、continuous edges、dragger placement）；
  - `ShapeHelper::getUpToFace`（`ComputeUpToFace`，当前无调用点）、`DrawSketchHandlerExternalGeometry::ResolveFeatureSubShape`、Primitive* 的 `TakeShape(TransformShape)`。
- `FeatureEntity::Destroy`/`ClearBody` 的 `DestroyFeature` 仍是 `TakeOk` 同步；`FeatureOps` 参数 getter 在“录 setter/execute 后立刻读”时因 `pending > 0` 仍回退同步 Get（快照设计的有意语义；若需彻底不等待需做属性级乐观更新或异步读取）。
- 面板/属性初始化中常见的“setter 后立即读回”仍会触发 pending fallback；是否引入属性级 optimistic overlay 或面板本地缓存需结合实际 UI 卡顿再决定。
- 建议先做一次人工 UI 回归（§5 列表，尤其拾取面板/offer、Fillet/Chamfer 手柄、Linear/Polar/Revolution/Mirror 拾取方向、Pad 面拾取、撤销/取消、连续快速切换选择），再继续迁移上列面板 shape 查询并补自动化测试（快照 store、结果回调取消/过期、`QueryEdgeDressupPlacement`）。

### 本次验证

- `cmake --build Build --target Moon --config Release -- /nologo /m:1` 通过。
- `scene_test`、`ecs2_test`、`moon_ecs_test` 通过。
- `3.moon`、`1.moon`、`helix.moon`、提前退出（1 s）smoke 通过，截图正常，日志无关键字错误。
- 已恢复本次修改的 `Moon` 源文件 UTF-8 BOM；`docs/*.md` 无 BOM。未执行任何 git 写操作。
