# CAE 前处理与网格生成：几何功能清单

> 状态：需求 / 范围清单（2026-12-21）。本文只列 CAE 前处理阶段需要哪些几何能力、范围边界和后续开发顺序，**不代表这些功能已经实现**。
>
> 相关文档：[GmshIntegration.md](GmshIntegration.md)（Gmsh 封装、网格任务面板、网格实体显示）、
> [FeatureModeling.md](FeatureModeling.md)（设计特征）。
>
> 编号约定：`G-xx` 是几何功能的稳定编号，后续拆分任务、写交接和验收时引用；`P0 / P1 / P2` 是建议优先级，不是现有功能状态。

## 1. 目标和边界

Moon 目前有的是**设计几何**：Feature 经过特征重建得到的 `TopoDS_Shape`。CAE 网格不能直接等同于设计几何：

- 导入或多次建模后的几何可能有缝隙、自由边、无效面、容差异常、碎面、小边；
- 分析不需要的小孔、圆角、倒角、凸台、logo、刻槽等会让网格极细或直接失败；
- 多个零件是否需要共形界面、是否合成一个区域、哪张面是入口/出口/固定面，设计树里通常没有表达；
- 网格尺寸大小不同，对“什么算小特征”的判断也不同，清理应当和目标网格尺寸挂钩。

因此需要在设计几何和网格之间加一层**分析几何（Analysis Geometry）**：

```
设计几何（Feature / Body）
        ↓  只做快照，不改动原 Feature
分析几何副本（G-01）
        ↓  体检 → 修复 → 简化 → 区域/分组
干净、可分组、可控制尺寸的分析几何
        ↓  交给 MoonMesh / Gmsh（现有网格入口）
面网格 → 体网格 → 质量检查
```

本文只覆盖“交给网格生成器之前的几何工作”，以及为网格提供输入的几何侧控制项。

- **不在本文**：材料/工况/约束设置、求解器、结果后处理、网格质量修复的后半段工具链。
- **不在本文**：网格生成器本身。三维/面/线网格的现有 Gmsh 接口见 [GmshIntegration.md](GmshIntegration.md)。
- **高层理想化（中面、梁、流体域提取等）**：列在最后的高级功能里，不阻塞第一版闭环。

## 2. 基本原则

1. **分析几何与设计几何分离。** 清理操作只作用于分析副本；原 Feature、原拓扑和原文档模型不被修改。任何时候可以“回到来源”或删除分析副本重来。
2. **先检查，再修复，再简化。** 不静默修复。每次操作给出操作前/后的有效性、拓扑数量和体积/面积变化。
3. **清理标准由网格尺寸和分析意图驱动。** 小边、小面、小孔、圆角等阈值通常是目标最大单元尺寸 `h` 的函数；改变网格尺寸后候选清单和警告也要跟着变。
4. **清理不能破坏面/边语义。** 已经建立的区域、边界组、局部尺寸组要在合并、分裂、去特征后保留或明确报告“哪些组受影响/丢失”，不能悄悄丢。
5. **确定性优先于自动修复。** 几何问题优先在 OCC 里显式处理；Gmsh 自带的 OCC 自动修复只作为最后的兜底，打开时要能报告它改了什么，不能拿它当作常规清理流程。
6. **每次操作可回退。** 操作失败不应破坏上一个有效状态；长操作要有进度/等待状态，至少不能无响应。

### 2.1 与场景/ECS 的接口边界

场景用 `Entity + CTopoShape` 表示几何对象，但**几何清理算法模块不依赖这套场景表示**。

- **模块归属：几何清理的接口和实现统一放在 `MoonGeomerty` 几何模块**（`Part::TopoShape` 所在的库），不新建独立的几何清理库，也不放进 `Moon/editor`、`Moon/core` 或 `toolInterface`。`Moon/editor` 中的 Ribbon/命令只作为 UI 调用方。
- 几何清理模块的公共接口只接收、返回 `Part::TopoShape`（以及它自己的选项/结果结构）；不依赖 `Ecs::Entity`、`Ecs::Scene`、`CTopoShape`、TreeView、Editor、TaskViewWidget 等。
- 从选择的 Entity 取 `CTopoShape::GetTopoShape()`（以及必要时的世界坐标快照）是命令层/桥接层的职责；清理模块不查询选择集，也不创建或销毁实体。
- `CheckShape` 是只读查询：输入 `const Part::TopoShape&`，输出结构化的检查结果（是否有效、错误列表、关联子形状等）；不弹窗、不写日志 UI、不改几何。
- 修改型操作返回新的 `Part::TopoShape`（或包含新形状和统计的结果结构），不原地改输入；分析副本、操作栈、结果写回与回退由上层负责。
- 需要把结果绑定到场景时，由 `toolInterface` 或 editor 命令层完成 Entity/CTopoShape 的创建或更新；这一步不属于几何清理模块。

## 3. 端到端流程

| 阶段 | 做什么 | 对应编号 |
| --- | --- | --- |
| G0 建立分析几何 | 从选中的 Feature/Body/Solid 取快照；单位、操作栈、状态 | G-01..G-05 |
| G1 几何体检 | 有效性、封闭性、容差、小特征、干涉、体积/面积 | G-10..G-19 |
| G2 修复 | 容差、缝合、`ShapeFix`、闭合壳→实体 | G-20..G-27 |
| G3 简化 | 合并共面、去特征、去小面/碎面 | G-30..G-36 |
| G4 拓扑与分组 | 布尔/分裂/共形、区域、边界组、映射 | G-40..G-47 |
| G5 网格控制准备 | 局部尺寸源、尺寸场组合、壁面/边界层组 | G-50..G-55 |
| M 网格生成（现有） | 面/线/体网格，任务面板配置参数 | 见 [GmshIntegration.md](GmshIntegration.md) |
| Q 网格质量检查（后续） | 负体积、自由边、畸变、失败面定位、重试 | 本文 §7，暂不编号 |

最小可用闭环（第一版建议）：

```
G-01 分析几何副本
  → G-10/11/12/13/18 体检报告
  → G-21 缝合 / G-22 ShapeFix / G-23 封闭壳建实体
  → G-30 合并共面 / G-31 手动去特征
  → G-40/41 布尔或 fragment / G-43/44 区域与边界组
  → 进入现有 MeshTaskDialog 生成网格
```

## 4. 几何功能清单

### 4.1 分析几何对象与输入

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 |
| --- | --- | --- | --- | --- |
| G-01 | 建立分析几何副本 | 常称 `AnalysisGeometry`。从选中的 Feature、Body 或 Solid 取当前世界坐标形状快照；保持引用来源；在树里单独成节点，不混进原设计 Feature。 | P0 | 还没有 CAE 分析几何类型；可以从 `Feature::getWorldTopoShape()` / `TopoShape` 复制快照。 |
| G-02 | 单位与均匀缩放 | 给分析副本标记长度单位（mm/m 等），支持整体缩放、平移、旋转等刚体变换；显示包围盒尺寸和体积变化，避免 mm/m 搞错。 | P0 | 当前网格坐标直接取几何世界坐标，没有单独的单位换算步骤。 |
| G-03 | 清理操作栈、撤销和重新开始 | 每次清理都以一条有参数的操作记录加入历史；支持撤销最后一步、重置回源几何、查看每步前后的体检摘要。 | P0 | TopoShape 底层有布尔/修复方法，但没有分析几何层的操作栈。 |
| G-04 | 分析几何状态和过期标记 | 标出 Active/过期/清理中；源 Feature 被修改后提示分析副本已过期，下游网格也标记需要重建，不能悄悄显示旧网格当新结果。 | P1 | 当前网格是生成时刻快照，没有来源失效机制。 |
| G-05 | 分析几何和操作栈的保存/恢复 | 保存当前分析副本、区域/边界组和操作栈（或至少保存重建所需信息）；重新打开项目可恢复。 | P1 | 当前所有网格只在运行期，关文档/重开不恢复。 |

### 4.2 几何体检（只诊断，不改几何）

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-10 | 拓扑统计 | 统计 solid / shell / face / wire / edge / vertex 数量、闭合实体数量、各实体类型和所属壳体；给出总包围盒。 | P0 | `TopExp_Explorer` / `TopExp` / `BRepBndLib`。当前没有报告界面。 |
| G-11 | 几何有效性检查 | 用 `BRepCheck_Analyzer` 判断形状和子形状；列出无效的 face/edge/wire/shell 及原因。 | P0 | TopoShape 内部有使用 `BRepCheck_Analyzer`，未作为用户报告。 |
| G-12 | 封闭性 / 流形检查 | 自由边、开放壳、非流形边、重复边；每个问题能定位到具体 edge/face。区分“封闭实体可体网格”和“开放壳只能面网格”。 | P0 | 可用 `TopExp::MapShapesAndAncestors`、自由边工具等 OCC 能力。Gmsh 目前只在调用时报没有 solid 之类的错误。 |
| G-13 | 容差报告 | 列出顶点/边/面的 tolerance 最大值、离群项和相对包围盒的比例；容差过大时警告并定位。 | P0 | `BRep_Tool::Tolerance` 可直接取；目前没有汇总。 |
| G-14 | 小几何特征检测（报告） | 按绝对阈值和相对目标网格尺寸 `h` 报告短边、小面、零面积/退化面、细长面（sliver）和尖锐夹角；每条问题带尺寸，供后续修复/简化选择。**只报告，不自动删。** | P0 | 需要自己遍历几何计算；这是“什么算小特征”的统一来源。 |
| G-15 | 面/实体方向检查 | 检查壳内外面方向是否一致、实体是否反着、相邻面法向是否冲突。 | P1 | OCC `ShapeFix`/`BRepCheck` 可辅助；当前无报告。 |
| G-16 | 自相交与实体干涉 | 面自相交、实体互相穿插/重叠/包含的检测；输出冲突对象对。 | P1 | 可用 OCC 布尔/自检工具（如 `BOPAlgo_ArgumentAnalyzer` 一类）实现，目前没有接入。 |
| G-17 | 重复/同域几何检测 | 发现重合面、重复壳、共面但没有合并的相邻面，给简化（G-30）提供候选。 | P1 | 需要开发；和 G-30 配合。 |
| G-18 | 质量属性报告与前后对比 | 体积、表面积、各区域体积、包围盒、质心。任何修复/简化前后都给出差异，超出阈值要确认。 | P0 | `BRepGProp`；GmshSmoke 已用于体积/面积校验。 |
| G-19 | 问题列表与定位 | 体检报告中的每项能点击选中/高亮对应子形状（face/edge/solid）；可复制/导出报告。 | P0 | 现有 SelectionManager 和 TreeView 的选择入口可复用。 |

### 4.3 修复（Heal / Repair）

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-20 | 修复容差设置 | 绝对容差 + 相对容差（随包围盒/网格尺寸），显示当前值；过大容差要警告并要求确认，记录本次使用的容差。 | P0 | 新功能；`BRepBuilderAPI_Sewing`、`ShapeFix_*` 接受 tolerance。 |
| G-21 | 缝合缝隙 | 把有间隙的相邻面/壳缝成连续壳；输出已缝边、仍开放的边和剩余间隙。`BRepBuilderAPI_Sewing`；可配合自由边检查验证。 | P0 | `TopoShape::sewShape(double)` 已有底层；未接入分析副本/报告。 |
| G-22 | 形状修复（ShapeFix） | 修复 wire 不闭合、face 无效、shell 问题、pcurve、方向、退化边等；可选修复类别，显示修复前后有效性。 | P0 | `TopoShape::fix()` 及 OCC `ShapeFix_Wire/Face/Shell/Solid` 已出现在底层；没有独立任务面板/选项。 |
| G-23 | 闭环壳建实体与方向修复 | 对已经封闭的 shell 构造 solid；处理反向实体；失败说明哪个壳没闭合。 | P0 | `BRepBuilderAPI_MakeSolid`、`TopoShape::fixSolidOrientation()`、`makeShell()`。 |
| G-24 | 删除内部多余线框 | 删除面内分析不需要的内部 wire（需要用户确认，可能改变孔的语义）。 | P1 | `ShapeUpgrade_RemoveInternalWires`、`TopoShape::removeInternalWires()` 已有底层。 |
| G-25 | 小边、退化边、小面修复 | 针对 G-14 的候选做小边合并/退化处理、小面修复；阈值可调，修复后重新体检。 | P1 | `ShapeFix` 的小边/小面/退化边选项，或 `ShapeFix_Shape` 组合。 |
| G-26 | 开放口补面 / 封口 | 把开放缺口用平面/曲面补片封起来，形成可体网格的闭合体；需要用户预览。 | P2 | OCC 补面/成形工具组合；自动补曲面不可靠，先只做简单平面口。 |
| G-27 | 一键修复建议 | 根据 G-10..G-14 的报告生成有顺序的建议修复链（如“先缝 0.01 缝 → 再 fix → 再建实体”），用户勾选后 dry-run 并预览。 | P2 | 依赖 G-03、G-20..G-25 先稳定。 |

### 4.4 简化 / 去特征（Defeaturing）

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-30 | 合并同域几何 | 合并共面/同曲面相邻面、共线相邻边，减少碎面；预览减少的 face/edge 数量和体积/面积变化。 | P0 | OCC `ShapeUpgrade_UnifySameDomain` 可作依据；`TopoShape::removeSplitter()` 已有，需确认与 CAE 合并语义一致。 |
| G-31 | 手动去特征 | 选择 face（或由它识别的小孔/凸台/圆角/倒角/刻字面），调用 `BRepAlgoAPI_Defeaturing` 移除；只改分析副本；失败回退。 | P0 | `TopoShape::defeaturing(const std::vector<TopoDS_Shape>&)` 已存在，基于 `BRepAlgoAPI_Defeaturing`；未接入任务面板。 |
| G-32 | 按网格尺寸筛自动候选 | 根据最大单元尺寸 `h` 和关联系数找候选：小孔（直径阈值）、圆角/倒角（半径/宽度阈值）、小凸台、刻槽、小碎面等；分类显示每个候选的尺寸和影响范围，用户确认后再删。 | P1 | 新功能；可复用 G-14 的小特征检测。不能只按尺寸盲删，应力集中圆角必须可排除。 |
| G-33 | 删除小面 / 碎面 / 细长面 | 处理 sliver face、碎面、零厚度面等；优先合并（G-30）或去特征（G-31），无法合并时提示重建/手工处理。 | P1 | 依赖 G-14；OCC 简化/成形工具组合。 |
| G-34 | 保护区域与简化前检查 | 支持把某些面/边界组标成“保护/不删”（如密封面、载荷面、入口面、有边界条件的面）；自动候选要跳过保护区域；删前给出体积/面积差异。 | P1 | 依赖 G-44 分组；新功能。 |
| G-35 | 删除内部空腔 / 不需要的内部壳 | 保留外部封闭壳体，删除对分析没有意义的内部空腔实体/壳（例如铸造空腔）；必须显示哪些实体会消失。 | P2 | 需要 shell/solid 类型和 containment 判断；OCC 布尔/拓扑工具可做，但要做确认。 |
| G-36 | 圆角/倒角链批量识别 | 识别一组连续圆角/倒角面并作为链条去特征（避免逐张面删导致失败）；保留用户取消保护的能力。 | P2 | 依赖 G-31/G-32；圆弧/柱面分类与邻接分析。 |

### 4.5 拓扑整理、区域和分组

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-40 | 分析副本布尔运算 | 在分析几何上做 fuse / cut / common；明确输入输出区域，操作保留来源映射；原设计几何不变。 | P1 | `TopoShape::fuse/cut/common` 已有底层；当前建模没有暴露为 CAE 清理操作。 |
| G-41 | GeneralFuse / fragment（共形界面） | 对相互接触/相交的多个体做 `generalFuse` 或 fragment，使界面共享面和边，为共形体网格准备；同时保留每个体的来源区域。可选择“保持独立区域”或“合并成一个区域”。 | P0 | `TopoShape::generalFuse` 已存在底层；需要 CAE 区域/映射包装。 |
| G-42 | 面 / 边分割、印迹（split / imprint） | 用一个面、曲线或工具面把目标面/边切成多块；用于把一张面分成入口/壁面、局部加密面、约束面等；操作后重新体检。 | P1 | OCC `BOPAlgo_Splitter` / `BRepFeat_SplitShape` 等；目前未见现成 CAE 包装。 |
| G-43 | 区域管理（Region） | 把 solid 或 shell 组织成有名字的分析区域（可含一个或多个实体，也可把 `generalFuse` 结果重新分组）；一个实体也可拆为多个区域；给出区域体积和材料/属性预留字段。 | P0 | 新功能；现在只有 Feature/Body 树，没有 CAE Region 概念。 |
| G-44 | 命名边界组（Boundary Group） | 给选中的 face/edge 集合起名（如 `inlet`、`outlet`、`wall`、`fixed_face`、`load_face`）；保存组内子形状引用和类型；后续供边界条件、约束、局部尺寸、边界层使用。 | P0 | 现有 SelectionManager 已可拿到 face/edge 叶子；还没有命名组/持久化。 |
| G-45 | 清理操作后的分组映射 | 合并、分裂、去特征、布尔、fragment 后，已有区域/边界组/局部尺寸组必须重映射；无法映射的组明确标成“受影响/丢失”，操作前可预览，不能悄悄丢。 | P0 | 新功能；是分析几何数据结构的核心约束。 |
| G-46 | 源面/边来源历史 | 每个分析面/边能追溯到源 Feature 的哪个面/边（用于设计变更后提醒、保留选择语义、调试）；至少要有来源引用表。 | P1 | 现有 TopoName/选择名称可作为参考；当前没有 CAE 来源映射层。 |
| G-47 | 装配接触与共享界面检测 | 自动发现接触/贴合的零件面、列出可共享界面，支持批量 fragment；保留各区域名称，避免只靠“看起来贴着”误判。 | P2 | 新功能；可在 G-41 之后做。 |

### 4.6 网格控制中需要几何侧提供的东西

> 全局尺寸、曲率单元数、单元阶次、2D/3D 算法、优化/平滑等已经在现有 `MeshTaskDialog` 和 `GmshMeshOptions` 里；这里列的是**还需要按几何位置控制**的能力。

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-50 | 按拓扑实体的局部尺寸 | 在 vertex / edge / face / solid 上指定尺寸（最大尺寸、可选最小尺寸或增长率）；能按区域选择多个对象；显示每个对象的尺寸标记/清单。 | P1 | 新功能；Gmsh 侧需配合局部尺寸场，当前 `GmshMeshOptions` 只有全局值。 |
| G-51 | 空间局部尺寸区 | 在分析几何附近放盒子/球/圆柱等尺寸区，区域内指定更粗或更细的尺寸；用于局部关注区、热源/载荷区等。 | P2 | 新功能；Gmsh 可用 Box/Sphere 等 size field，但需几何坐标系和优先级。 |
| G-52 | 尺寸场组合与预览 | 多个局部尺寸源重叠时定义取最小值/优先级；启用/禁用单个场；预览大致尺寸分布，重新体检小特征阈值时同步更新。 | P1 | 新功能；依赖 G-50、G-51 数据。 |
| G-53 | 局部尺寸到 Gmsh 接口的传递 | 把分析几何的 vertex/edge/face/region 组映射为 Gmsh 的尺寸字段/实体组，并处理清理操作后的 ID 变化；导出时报告哪些场没有生效。 | P1 | 需扩展现有 `MoonMesh/GmshMesher`（`GmshMeshOptions`/Gmsh model entity 选择）。 |
| G-54 | 壁面组与边界层准备 | 用 G-44 的 face 组作为壁面，配置边界层/膨胀层参数（层数、首层厚度、增长率等），供 CFD 结构化边界层网格使用。 | P2 | 新功能；当前 Gmsh 封装未暴露 BoundaryLayer 字段。 |
| G-55 | 按区域的网格策略 | 给不同 Region 设不同的尺寸/阶次/算法或“粗/中/细”预设，生成时按区域解析后传给 Gmsh。 | P2 | 依赖 G-43 和局部尺寸接口。 |

### 4.7 高级理想化与批量能力（后期）

| 编号 | 功能 | 说明 / 预期输出 | 优先级 | 现有基础 / 实现依据 |
| --- | --- | --- | --- | --- |
| G-60 | 虚拟拓扑 / 逻辑面合并 | 在不改真实 B-Rep 的前提下，把一组相邻碎面定义成供网格使用的“逻辑面”（例如一个圆角的多个分片当作一张面），用于控制尺寸和边界组；网格生成时隐藏内部虚拟边界。 | P2 | 新功能；可参考 G-30 的合并与 Gmsh 的离散曲线/面，不属于第一版。 |
| G-61 | 薄壁件中面抽取 | 对薄板/抽壳件提取中面，生成壳网格模型（2D）；保留厚度属性；与 3D 实体模型并存为不同分析配置。 | P2 | 新功能；OCC 只有底层曲面工具，无现成抽取流水线。 |
| G-62 | 梁/截面简化 | 细长结构抽取梁中心线和截面属性，生成 1D 梁网格模型。 | P2 | 新功能；不在第一版。 |
| G-63 | 流体域提取 | 从外包围盒/外部域减去固体，得到外部流道；或从封闭壳中抽取内部流体区域；保留独立固体区域并建立流体-固体界面组。 | P2 | 新功能；可用布尔 + G-41/G-43 组合。 |
| G-64 | 装配批量清理 | 对多零件装配按统一体检规则批量修复/合并/去特征，输出每个零件的处理报告；支持重复相同零件只处理一次。 | P2 | 依赖 G-01..G-45 稳定之后。 |

## 5. 当前基础和差距

| 已有 | 说明 |
| --- | --- |
| Gmsh 网格入口 | `MoonMesh/GmshMesher` 支持四面体、三角形、线段的体/面/线网格；`GmshMeshOptions` 支持全局尺寸、最小尺寸、曲率加密、阶次、2D/3D 算法、优化/平滑、日志。 |
| 网格任务面板 | `MeshTaskDialog` 可从 Ribbon 的体网格 / 面网格 / 线网格命令打开，编辑上述参数；确定/应用生成网格。 |
| 网格场景显示 | 网格生成后通过 `GeneratedMeshPresentation` 创建 ECS entity，挂 `Model`/`Mesh` 进 TreeView，并在视口显示；当前是运行期快照。 |
| 几何清理入口 | Ribbon 新增顶层「几何清理」页签，页内「几何检查」分组有 `检查形状 / Check Shape` 命令：命令层从选中 Entity 的 `CTopoShape` 取 `TopoShape`，调用 `MoonGeomerty` 的 `Part::CheckShape`，提供「同时检查几何」「精确检查边容差」两个选项和错误列表。 |
| 底层 OCC 能力 | `MoonGeomerty/TopoShape` 已有部分 CAE 清理相关接口：`fuse` / `cut` / `common` / `generalFuse`、`sewShape`、`fix`、`fixSolidOrientation`、`removeInternalWires`、`removeSplitter`、`defeaturing`、`makeShell`。这些是**底层能力**，不是已交付的 CAE 清理 UI。 |
| 选择系统 | 已经能选中 Feature / Body / Solid / Face / Edge 子形状，并有世界坐标解析逻辑，可直接作为清理命令的输入。 |
| 测试基线 | `Tools/GmshSmoke` 已有 Box、Box 减圆柱、单边圆角 Box、Compound、面网格、线网格以及算法选项的断言和体积/面积/长度校验，可复用为几何清理回归的夹具。 |

| 还缺的 | 对应编号 |
| --- | --- |
| 分析几何数据对象、操作栈、分析节点、过期标记 | G-01..G-05 |
| 体检报告与问题定位 | G-10..G-19 |
| 修复/缝合/建实体任务面板 | G-20..G-27 |
| 去特征、合并同域、简化候选与前后对比 | G-30..G-36 |
| Region / Boundary Group / 映射 | G-40..G-47 |
| 局部尺寸场、边界层与 Gmsh 侧传递 | G-50..G-55 |
| 中面、梁、流体域等降维和高级能力 | G-60..G-64 |
| 网格质量检查与几何清理闭环 | §7（后续另文列出） |

## 6. 建议的开发切片

| 切片 | 内容 | 完成标准 |
| --- | --- | --- |
| S1：可检查的分析副本 | G-01、G-02、G-03、G-10、G-11、G-12、G-13、G-18、G-19 | 从现有 Feature 建分析副本；打开体检面板列出问题并可点选；原 Feature 未被修改。 |
| S2：可修复的闭合体 | G-20、G-21、G-22、G-23、G-24 | 有缝/开放壳经缝合、fix、建实体后通过 G-11/G-12；前后体积/面积报告；失败可撤销。 |
| S3：可简化的网格几何 | G-30、G-31、G-32、G-33、G-34 | 可手动去小孔/圆角，能按 `h` 列候选；合并碎面；保护组不被误删；网格体积与清理后 BRep 一致。 |
| S4：区域和边界语义 | G-40、G-41、G-42、G-43、G-44、G-45、G-46 | 可做 fragment；能建立命名 Region 和 Boundary Group；拆/合后映射正确或在预览中报告丢失。 |
| S5：局部网格控制 | G-50、G-52、G-53（必要时先 G-51） | 给面/边/局部区指定尺寸；交接给 Gmsh 后网格局部确实变密/变粗；面/边组可作为边界条件或壁面复用。 |
| S6：后期理想化 | G-60..G-64 | 作为独立分析配置，不改变当前 3D 体网格路径。 |

第一版不建议同时做 S6。先把 S1–S4 打通，让“选择设计体 → 建分析副本 → 体检/修复/简化 → 分组 → 现有 Gmsh 网格 → 回看网格”成为可重复的闭环；局部尺寸在 S5 接入 Gmsh 时再扩展 `MoonMesh` 的选项结构。

## 7. 相邻但不在几何功能清单内的部分

下面这些属于流程上下游，不编 `G-` 号，但验收时必须一起考虑：

- **网格生成**：现有 `MeshTaskDialog` + `MoonMesh/GmshMesher` 已完成体/面/线网格、全局尺寸、曲率、阶次、算法、优化/平滑。后续局部尺寸场（G-53）需要扩展这里；在分析几何里选中的 Region/Boundary Group 也应成为网格实体的来源和统计单位。
- **网格质量检查**：建议以后单独列 `Q-xx`：负体积/翻转单元、自相交、自由面、重复节点、四面体体积/形状质量（aspect ratio/skewness）、各 Region 的单元数/体积、失败面定位、按尺寸或清理后重试。当前只有 Gmsh 成功/失败和统计日志，没有质量指标。
- **求解器输入**：Region、Boundary Group、局部尺寸组和分析几何生成时的来源映射，是未来导出边界条件、材料区和 `.msh` 的输入；本阶段先把它们的命名、持久化和映射做对。
- **网格持久化**：当前网格实体是运行期快照，不写入 `.moon`；分析几何和分组若要保存，需要和文档/重新生成策略一起设计（G-05 / G-04）。

## 8. 通用验收和测试夹具

每条几何操作至少满足以下验收项：

1. **原设计不变**：操作前后原 Feature 的形状、名称和文档状态一致；所有改动只在分析副本里。
2. **结果可信**：操作后的形状通过 `BRepCheck_Analyzer`；体积/面积相对变化和拓扑数量变化在报告中可见；超出阈值要提示。
3. **失败安全**：非法参数、无效选择、操作失败时保留上一个有效分析几何，给出明确错误，不产生半成品状态。
4. **下游可用**：清理后的分析几何可直接送入现有 Gmsh 网格入口；数据层体积/面积与 OCC 一致（复用 `GmshSmoke` 的校验方式）。
5. **语义保持**：已有 Region / Boundary Group / 局部尺寸组在操作后仍可用；不能保留时在操作前明确列出。
6. **可复现**：同一操作序列、同一容差、同一参数在同样输入上得到一致结果；日志记录每一步参数。

建议最少覆盖的回归例子（都以 `GmshSmoke` 现有夹具为基础）：

| 例子 | 验证点 |
| --- | --- |
| 20×12×8 Box | 有效实体：体检全绿，无需修复；清理后体积仍为 1920；默认/更改尺寸后仍能体网格。 |
| Box 减去 Ø8 圆柱 | 多面实体；能识别圆柱面/边、检查容差；清理前后体积对比；可作为小特征候选的例子。 |
| 单边 R3 圆角 Box | 圆角面可作为去特征候选；保护组里的面不能被误删；去圆角后的体积/面积有报告。 |
| 两个相邻/贴合的实体 | `generalFuse`/fragment 后共享界面；两个 Region 仍各自可识别；共形网格节点在界面一致。 |
| 有 0.01 间隙的两片壳 | 默认容差下 G-12 报告开放边；设置合理缝合容差后 G-21 成功闭合；结果有效，体积/面积变化可见。 |
| 共面分割的 box | G-30 合并同域后 face 数减少、体积不变；G-42 可以按工具面重新分割成需要的边界组。 |
| 带命名 face/edge 组的分裂操作 | 操作后 G-45 能重映射组；若某组对应面被去特征删掉，必须明确报告该组失效而不是静默变空。 |
| 非法容差 / 空选择 / 去掉所有支承面 | 返回失败或警告，分析几何保持操作前状态，可以继续执行其他操作。 |

## 9. 几何清理命令开发规范（以 CheckShape 为样板）

CheckShape 是第一个几何清理命令，后面的修复、简化、分区等命令按这一套分层和接口约定扩。

### 9.1 分层与依赖方向

| 层 | 放哪里 | 职责 | 不应依赖 |
| --- | --- | --- | --- |
| 几何算法 | `MoonGeomerty/`，如 `GeometryCheck.h/.cpp` | `Part::TopoShape` 的只读检查/修复/简化算法；选项、错误和统计结果 | ECS、Entity、CTopoShape、SelectionManager、Qt Widgets、TaskViewWindow、Editor |
| 选中几何桥接 | `Moon/editor/GeometryCleanup/`，如 `SelectedGeometry.h/.cpp` | 从 Selection 的 Entity 沿父链找到 `CTopoShape` 行，取 `TopoShape` 快照、名称、revision；把选择问题归纳成状态 | 具体几何算法（它只调用 `Part::TopoShape` 读取） |
| 命令 | `Moon/editor/Command/geometryCleanup/`，如 `CheckShapeCommand.*` | 把 Ribbon action 接到：当前 Scene → 选中几何桥接 → TaskViewWidget 任务面板；给出选择/空形状提示 | BRepCheck 直接调用、算法实现代码 |
| 任务面板 | `Moon/editor/UI/TaskPanel/`，如 `CheckShapeTaskDialog.*` | 继承 `ParamTaskDialog`，选项用现有 `BoolProperty`（InviwoRect 复选样式），由 TaskViewWidget 的确定/应用/取消驱动；结果区两个页签都是 `QTreeWidget`：按错误类型（顶层是状态、子项是可选中形状）和按形状（顶层是 Face / Vertex / Edge 类型父节点，下面可选中形状、再下面是错误类型）；形状项保存 1-based `TopExp::MapShapes` 索引，选中时发 `subShapeSelected(int)`；分支箭头和节点图标复用 TreeView 的 arrow_right/arrow_down、Geomerty/Model/CheckError 资源；调用几何模块的公共接口并格式化结果 | ECS 选择解析（由命令已完成并传入快照） |
| Ribbon 入口 | `Moon/editor/Toolbar/geometryCleanupToolbar.*` | 只创建分组、按钮、图标、语言标签和命令对象 | 检查算法、选择解析、报告文本生成 |
| 场景写回 | 未来的 `toolInterface` / editor 桥接 | 修改型几何操作成功后，创建/更新 Entity 的 CTopoShape；绑定结果 | 不反向依赖几何模块的 UI 或 ECS |

### 9.2 几何模块公共接口约定

- 对外只传 `Part::TopoShape`（或 `const Part::TopoShape&`）；不把 `TopoDS_Shape`、`CTopoShape`、`Ecs::Entity` 放进公共接口。
- 选项放在独立 `ShapeXxxOptions` 结构体，默认值逐项说明，并尽量对齐 SALOME/OCC 的语义；CheckShape 目前是 `checkGeometry=false`、`exact=false`，其中 `exact=true` 会自动启用几何检查。
- 结果放独立 `ShapeXxxResult`：CheckShape 使用 `valid`、按 `BRepCheck_Status` 分组的 `errors`、`fatalError`；子形状用 `TopExp::MapShapes(shape)` 的 **1-based** 索引，不能混用其他遍历顺序。
- 几何算法不弹窗、不写控制台、不查询选择；失败不把 OCC 异常裸抛给 UI，而是转成 `fatalError`。
- 修改型操作的约定（后续实现时遵守）：输入 `const TopoShape&` 不原地修改，返回新 `TopoShape`、`history`（modified/generated/deleted）和前后统计；无法保留的组必须报告。CheckShape 是只读查询，目前不需要 history。
- 不要让 `MoonGeomerty` include `Moon/editor` 或 `Moon/core` 的 ECS/Feature 头文件。

### 9.3 CheckShape 实际流程

```
「几何清理」页签 → 「检查形状 / Check Shape」
  → CheckShapeCommand::execute()
  → ResolveSelectedGeometry(*scene)
      要求恰好一个选择；沿父链找到 CTopoShape；
      返回 entityName、TopoShape 快照、revision 和状态
  → TaskViewWidget::setTaskDialog(CheckShapeTaskDialog(objectName, shape))
  → Part::CheckShape(TopoShape, ShapeCheckOptions)   // MoonGeomerty，纯几何
       BRepCheck_Analyzer(shape, checkGeometry || exact, false, exact)
       收集/按 status 分组错误 → ShapeCheckResult
  → 任务面板格式化报告；CORE_INFO 记录本次检查
```

命令不会修改 `TopoShape`、CTopoShape 或 Entity；以后如果增加“一键修复”等修改型命令，几何算法返回新 TopoShape + history，由选择桥接/工具接口决定如何写入场景，不能把 Entity 操作塞回 `MoonGeomerty`。

### 9.4 新增一条清理命令的检查清单

1. 先在本文的上方功能清单里确认对应 `G-xx`，明确它是只读检查还是修改型操作。
2. 在 `MoonGeomerty/` 新增该操作的 `TopoShape` 公共接口、选项、结果结构；不要引入 editor/ECS 类型。
3. 在 `Moon/editor/GeometryCleanup/` 复用或扩展选中几何桥接；需要选 face/edge 等子形状时，把解析逻辑放这里，不放几何模块。
4. 在 `Moon/editor/Command/geometryCleanup/` 写薄命令：选择/场景检查、调用桥接、打开对应的对话框或任务面板；不要直接调用 `BRepCheck_*` 或 OCC 运算。
5. 任务面板的参数用 `ParamTaskDialog` + 现有属性控件（如 `BoolProperty`、`SliderFloatProperty`）；新标签同步补进 `Language.cpp` 的 Parameters 字典。在 `Moon/editor/Toolbar/geometryCleanupToolbar.*` 只添加 Ribbon 入口和图标；语言标签用 `Language::SetLabel`。
6. 给几何公共接口加 headless 回归测试（参考 `Tools/GeometryCheckTest`）：有效实体、空形状、失败/错误形状、选项开关；测试链接 `MoonGeometry`，不启动窗口。
7. 用 Release 构建并把实际入口、选项、结果结构、测试结果补进本文第 5 节的现状表。

### 9.5 CheckShape 对应文件

- 几何接口：[MoonGeomerty/GeometryCheck.h](../MoonGeomerty/GeometryCheck.h)、[MoonGeomerty/GeometryCheck.cpp](../MoonGeomerty/GeometryCheck.cpp)
- 选中几何桥接：[Moon/editor/GeometryCleanup/SelectedGeometry.h](../Moon/editor/GeometryCleanup/SelectedGeometry.h)、[SelectedGeometry.cpp](../Moon/editor/GeometryCleanup/SelectedGeometry.cpp)
- 结果高亮桥接：[CheckShapeHighlight.h](../Moon/editor/GeometryCleanup/CheckShapeHighlight.h)、[CheckShapeHighlight.cpp](../Moon/editor/GeometryCleanup/CheckShapeHighlight.cpp)
- 命令：[CheckShapeCommand.h](../Moon/editor/Command/geometryCleanup/CheckShapeCommand.h)、[CheckShapeCommand.cpp](../Moon/editor/Command/geometryCleanup/CheckShapeCommand.cpp)
- 任务面板：[CheckShapeTaskDialog.h](../Moon/editor/UI/TaskPanel/CheckShapeTaskDialog.h)、[CheckShapeTaskDialog.cpp](../Moon/editor/UI/TaskPanel/CheckShapeTaskDialog.cpp)
- Ribbon：[geometryCleanupToolbar.h](../Moon/editor/Toolbar/geometryCleanupToolbar.h)、[geometryCleanupToolbar.cpp](../Moon/editor/Toolbar/geometryCleanupToolbar.cpp)
- 外部 overlay 注册：[immediateoverlayregistry.h](../Moon/editor/View/sceneview/immediateoverlayregistry.h)、[immediateoverlayregistry.cpp](../Moon/editor/View/sceneview/immediateoverlayregistry.cpp)
- 回归测试：[GeometryCheckTest](../Tools/GeometryCheckTest/geometry_check_test.cpp)

### 9.6 错误子形状的临时高亮（通用接口 + 外层可视化）

`TopoShapeView` 不包含检查业务，只提供离散化 mesh 的通用查询：

```cpp
using SubShapeMesh = TopoShapeView::SubShapeMesh;
bool TopoShapeView::GetSubShapeMesh(TopAbs_ShapeEnum type, int subShapeIndex,
                                    SubShapeMesh& out) const;
bool TopoShapeView::GetSubShapeMesh(const TopoDS_Shape& subShape,
                                    SubShapeMesh& out) const;
```

- `subShapeIndex` 是该类型自己的 **1-based `TopExp::MapShapes(shape, type)`** 索引（与 `GetTopoFace/Edge/Vertex` 的编号一致）；要从全形状 `TopExp::MapShapes(shape)` 索引得到它，先用目标形状调用第二个重载。
- `out.vertices` 是该子形状的顶点（shape 本地坐标），`out.indices`：face 是三角形索引（每 3 个一组），edge 是线段端点索引（每 2 个一组），vertex 是一个点（`{0}`）。
- 空 face/edge/vertex 被离散化跳过后，查询返回 `false` 且 `out` 为空，不能假设原始子形状索引等于 mesh child/range 索引。
- 对应关系由 view 内部保存的映射完成：face `domainIndexToFaceChildIndex` → `childMeshInfos`；edge `edgeRawToChildIndex` → `edgeIndexRanges`；vertex `vertexRawToChildIndex` → `vertexIndexRanges`。顶点/索引分别从 `faceMesh`、`lineMesh`、`vertexMesh` 读取并重映射为局部索引。

高亮本身在 editor 的 [CheckShapeHighlight](../Moon/editor/GeometryCleanup/CheckShapeHighlight.cpp)：检查完成后 `CheckShapeTaskDialog` 用 `errorSubShapesChanged(QVector<int>)` 发出全部出错子形状的 1-based `MapShapes` 索引并集（`RunCheck` 已按索引去重）；`CheckShapeHighlight::RebuildGeometry` 把所有目标展开为 faces/edges/vertices 的 OCC 索引映射，**按 OCC 形状身份二次去重**，再对每个唯一子形状调用一次 `GetSubShapeMesh`，避免同一面/边/顶点因多种错误或多个目标重复进入 overlay。**所有出错形状都用琥珀色常显**；选中一个形状项时，把该形状的子形状集合从 amber 集合中剔除，只以**红色、相同线宽/点大小/透明度**绘制一次，因此选中项只表现为颜色不同且透明度不叠加。绘制通过 `ImRenderer::drawTriangleList`、`drawLineList`、`drawPointList` 完成，回调注册在通用的 `ImmediateOverlayRegistry`，由 `ViewportOverlay::BeginGizmoFrame` 在 `ImRenderer::newFrame` 之后统一调用；`TopoShapeView` 不保存任何 error overlay 状态，也不改当前 selection/hover。

结果重建时 `CheckShapeTaskDialog` 先发 `subShapeSelected(-1)` 清掉选中项高亮，再发新的 `errorSubShapesChanged(...)` 重画全部错误形状；任务面板关闭时 `CheckShapeHighlight` 析构并注销回调；CTopoShape revision 变化时绘制前检查并清空，避免旧快照继续显示。

### 9.7 TopoDS_Shape 拓扑结构 2D 视图（QGraphicsScene）

「几何清理」页签 `几何检查` 分组新增 `拓扑结构 / Topology Structure` 命令，UI 链路是：

```
Ribbon 拓扑结构 → TopologyStructureCommand::execute()
  → ResolveSelectedGeometry(*scene)       // 复用 CTopoShape → TopoShape 快照桥接
  → TopologyStructureDialog(objectName, shape)  // QGraphicsView + QGraphicsScene
  → Part::BuildShapeStructure(shape)      // MoonGeomerty 的纯 TopoShape 数据接口
```

- 数据在 `MoonGeomerty/GeometryStructure.h/.cpp`：统计各类型唯一子形状数量，生成 `ShapeStructureLink` 关系，并用 `TopoDS_Iterator` 递归生成 `ShapeStructureNode` 出现树（Compound / CompSolid / Solid → Shell → Face → Wire → Edge → Vertex）。共享的 edge/vertex 在树中按每个父节点的出现重复显示，节点索引仍是各类型 1-based `TopExp::MapShapes(shape, type)` 的唯一索引。每个 `TopoDS_Edge` 还展开一个 `BRep_TEdge` 节点和 `BRep_TEdge::Curves()` 中每个 `BRep_CurveRepresentation`（节点类型名取自 `DynamicType()->Name()`，如 `BRep_Curve3D`、`BRep_CurveOnSurface`）；每个 `TopoDS_Vertex` 展开 `BRep_TVertex` 和 `BRep_TVertex::Points()` 中每个 `BRep_PointRepresentation`（可能为空）；每个 `TopoDS_Face` 展开 `BRep_TFace`，其下再展开 `BRep_TFace::Surface()` 的非空 `Geom_Surface` 具体类型节点（如 `Geom_Plane`、`Geom_CylindricalSurface`）。representation 节点记录列表 1-based 序号。
- UI 在 `Moon/editor/UI/TopologyStructureDialog.h/.cpp`：`QGraphicsView` + `QGraphicsScene` 从根形状向右按深度展开树，节点卡片参考 Inviwo NetworkEditor 的形式（深色圆角卡片、类型图标 + `#序号`、状态点、左右端口、按类型着色的贝塞尔连线；TopoDS 形状卡片不显示类型文字）；`BRep_TEdge` / `BRep_TVertex` 使用类名，curve/point representation 卡片使用具体类名 + 列表序号（如 `BRep_CurveOnSurface #2`）。鼠标滚轮以鼠标位置为中心缩放，按住鼠标中键拖拽平移，双击空白处适应窗口。右侧属性面板显示选中节点的类型、TopoDS 朝向（`TopAbs_FORWARD` / `REVERSED` / `INTERNAL` / `EXTERNAL`，非 TopoDS 节点显示 `—`）、TopoDS 的 `Closed`（`BRep_Tool::IsClosed`）、边的 `Degenerated` / `SameRange` / `SameParameter`（来自 `BRep_TEdge`，非边节点显示 `—`）、唯一索引/列表序号、树节点序号、父节点、子节点数和子节点列表。当前是只读查看，不改场景、选择集或 TopoShape。
- 选中 Entity 的解析在 `SelectedGeometry`：`shape` 始终是 CTopoShape owner 的根形状快照，`selectedEntityName` 是实际选中的 Entity 名，`displayShape` 是给结构视图显示的 TopoDS_Shape。若选中的是 `Face_i` / `Vertex_i` / `Solid_i` / `Shell_i` 等拓扑子实体，则解析成对应子形状（Face/Vertex 使用原始 TopExp 索引，Edge 使用离散化 child index 通过 `TopoShapeView::GetTopoEdgeByChildIndex` 反查，兼容跳过空 edge 的映射）；若选中的是普通 Feature/Body 实体则 `displayShape == shape`。
- 这是只读结构查看，不改场景、选择集或 TopoShape；后续如需特定显示需求再扩这一层。

---

*本文是范围清单，不是已经实现的功能说明。实现某条时，请在该条旁补充实际入口、参数、数据结构和测试结果，并保持编号不变。*
