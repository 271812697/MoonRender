# Gmsh 体网格集成

> 状态：本机源码构建 + 封装 + 冒烟测试完成；Ribbon 的「网格」页已有体网格 / 面网格 /
> 线网格三个命令：点击打开网格任务面板配置 Gmsh 参数，确定/应用后生成网格 entity 并在
> TreeView / 视口显示（运行期快照，尚未持久化）。
> 依赖位置：`Extern/gmsh/`；封装：`MoonMesh/`；验证：`Tools/GmshSmoke/`。
> CAE 前处理的几何清理范围另见 [CAEPreprocessingGeometry.md](CAEPreprocessingGeometry.md)。
> Gmsh 源码不入库：拉仓库后按 [Extern/gmsh/README.md](../Extern/gmsh/README.md)
> 把官方原包解压到 `Extern/gmsh/upstream/gmsh-4.15.2-source/`（该目录已被 gitignore）。

## 1. 为什么这样接

Moon 的几何是 OCC 7.9.3 的 `TopoDS_Shape`。Gmsh 自带 OCC 内核，但官方
预编译二进制用的是 OCC 7.8，而 `gmsh::model::occ::importShapesNativePointer`
是把 `TopoDS_Shape*` 直接交给 Gmsh 的 OCC 代码使用，两边 OCC 版本/ABI 必须
完全一致。

所以这里让 Moon 的 CMake 从本机的
`Extern/gmsh/upstream/gmsh-4.15.2-source/`（官方源码，不入库）直接构建出
`gmsh.dll`（上游 `shared` 目标，Release 用 `/MD`、Debug 用 `/MDd` 自动跟随
项目配置）；仓库里既不保存源码也不保存预编译二进制。它链接 Moon 已经在用的
那些 `TK*.dll`；没有第二套 OCC，也没有临时 BREP 文件中转。

## 2. 用法

`Moon` 已链接 `MoonMesh`，调用方只需要包含：

```cpp
#include "GmshMesher.h"   // MoonMesh/GmshMesher.h

const TopoDS_Shape& shape = feature->getWorldTopoShape().getShape();  // 任意 OCC 实体

MOON::Mesh::GmshMeshOptions options;
options.maxElementSize = 2.0;              // 模型单位（与几何坐标一致）
options.curvatureElementsPerCircle = 16;   // >0 时曲率处加密：整圈约 16 个单元
options.order = 1;                         // 1=4 节点四面体，2=10 节点二阶四面体

MOON::Mesh::GmshMeshResult result =
    MOON::Mesh::GmshMesher::GenerateTetrahedral(shape, options);

if (!result.success) {
    // result.error 是可直接展示/记录的英文原因，例如没有封闭体实体
} else {
    MOON::Mesh::TetrahedralMesh& mesh = result.mesh;
    // mesh.nodeCoordinates: double，x,y,z 交错；长度 = nodeCount()*3
    // mesh.connectivity:    uint32，0 基下标；order1 每四面体 4 个，order2 每四面体 10 个
    // Gmsh 节点 tag 已在封装内部映射成稠密数组下标，调用方不需要再查 tag。
}
```

面网格和线网格使用同一份 options，入口是 `GenerateSurface` / `GenerateCurve`：

```cpp
auto surface = MOON::Mesh::GmshMesher::GenerateSurface(faceOrSolidShape, options);
// surface.mesh: GmshSurfaceMesh（order1 每三角形 3 节点 / order2 每三角形 6 节点）

auto curve = MOON::Mesh::GmshMesher::GenerateCurve(edgeOrFaceOrSolidShape, options);
// curve.mesh: GmshCurveMesh（order1 每线段 2 节点 / order2 每线段 3 节点）
```

也可以传入 `TopoDS_Compound`（多个面/边/体合成一次剖分）。Gmsh 会剖分高维形状的边界：
传实体给 `GenerateSurface` 得到全部边界面的三角形，传给 `GenerateCurve` 得到全部边界边，
传面给 `GenerateCurve` 得到其边界边。如果形状里完全没有对应维度的实体（比如把边传给
`GenerateSurface`、把面传给 `GenerateTetrahedral`），返回 `success=false` 并说明缺什么。

### 选项

| 字段 | 含义 |
| --- | --- |
| `maxElementSize` | 全局最大单元尺寸，必须 > 0 |
| `minElementSize` | 最小单元尺寸；0 表示交给 Gmsh 默认值；不能大于最大值 |
| `curvatureElementsPerCircle` | 映射为 `Mesh.MeshSizeFromCurvature`：曲面一整圈大约多少单元；0 关闭 |
| `order` | 1 = 线性（4 节点四面体 / 3 节点三角形 / 2 节点线段）；2 = 二次（10 / 6 / 3 节点） |
| `algorithm2D` | `Mesh.Algorithm`：1 = MeshAdapt，2 = Automatic，5 = Delaunay，6 = Frontal-Delaunay（Gmsh 默认） |
| `algorithm3D` | `Mesh.Algorithm3D`：1 = Delaunay（Gmsh 默认），10 = HXT（本构建已启用 HXT） |
| `optimize` | `Mesh.Optimize`，是否运行 Gmsh 默认网格优化（默认 true） |
| `smoothingSteps` | `Mesh.Smoothing`，优化器的平滑步数（默认 1，>= 0） |
| `verbose` | 默认 false 不打印 Gmsh 日志；true 时输出到终端 |

### 返回数据

- `nodeCoordinates` 与输入几何同单位、同坐标系，没有额外缩放。
- `connectivity` 使用 0 基稠密下标。Gmsh 元素类型：线性四面体 4、二阶四面体 11；
  线性三角形 2、二阶三角形 9；线性线段 1、二阶线段 8。每种入口只返回自己那一维的单元。
- `mesh.order` 与请求一致；`TetrahedralMesh::nodesPerTetrahedron()/tetrahedronCount()`、
  `GmshSurfaceMesh::nodesPerTriangle()/triangleCount()`、
  `GmshCurveMesh::nodesPerSegment()/segmentCount()` 是现成的计数辅助函数。
- 输入可以有多个实体；当前所有体一起生成一张网格，尚未提供「按体/按面分组」的映射。
- 输入只有面/壳、没有三维实体时会返回 `success=false`，错误信息明确提到没有 solid。
- 失败不抛异常，统一从 `result.success` / `result.error` 判断。

### 生命周期 / 线程

- 封装层拥有 Gmsh 的 `initialize()/finalize()`（进程内一次）；不要在别处再调用
  Gmsh 的 initialize/finalize。
- Gmsh API 是全局状态、不可重入；`GenerateTetrahedral` 内部用互斥量串行化，
  可以安全地在工作线程里调用（并发调用会排队，不会并发进入 Gmsh）。
- 生成是同步且可能耗时的操作，不要放在渲染线程；UI 侧将来应丢进作业线程。
- 每次调用开始都会 `gmsh::clear()` 并重新设置选项，上一次的网格/选项不会影响下一次。

## 3. 当前的边界

已有：全局/曲率尺寸控制、线性/二阶四面体、三角形面网格、线段网格、多实体/面/边一起
剖分、2D/3D 算法与优化选项、错误返回、线程串行化。

暂未暴露（后续在 `MoonMesh` 上扩展即可）：局部加密场（Box/Threshold 等）、
物理组/边界命名、按实体拆分网格、六面体/棱柱、`.msh` 文件导出。

## 4. Ribbon 命令

「网格」页（与草图、几何、几何清理页并列）只有一个「网格划分」组，三个命令：

| 命令 | 选中的对象 | 调用的接口 |
| --- | --- | --- |
| 体网格 | 实体（Feature 行 / Body 行 / `Solid_k`） | `GenerateTetrahedral`，输出 4 节点四面体 |
| 面网格 | 面（`Face_k`）；也接受实体，剖分其全部边界面 | `GenerateSurface`，输出 3 节点三角形 |
| 线网格 | 边（`Edge_k`）；也接受面/实体，剖分其边界边 | `GenerateCurve`，输出 2 节点线段 |

实现位于 [Moon/editor/Toolbar/meshToolbar.cpp](../Moon/editor/Toolbar/meshToolbar.cpp) 和
[Moon/editor/UI/TaskPanel/MeshTaskDialog.cpp](../Moon/editor/UI/TaskPanel/MeshTaskDialog.cpp)：

- 从 `SelectionManager::getSelect()` 取全部选择（支持多选），解析叶子实体时使用所属
  Feature 的 `getWorldTopoShape()`，所以带位姿的实体网格坐标就是世界坐标。
- 多个对象用 `TopoDS_Compound` 合成一次剖分，连同对象数和包围盒对角线一起作为
  `MeshTaskRequest` 快照交给任务面板。
- 点击命令只打开任务面板，不立即剖分；面板的「确定 / 应用」才用当前参数生成，
  「应用」成功后保留面板便于继续调参（每次生成一个新实体）。
- 如果没有活动场景、没有选中可用对象、或已有其他任务面板，命令只给出提示，不打开面板。
- 默认参数：`maxElementSize = 包围盒对角线 / 16`，`minElementSize = 0`，
  `curvatureElementsPerCircle = 12`，`order = 1`，`algorithm2D = 6`，
  `algorithm3D = 1`，`optimize = true`，`smoothingSteps = 1`，`verbose = false`。
- 生成是同步的（显示等待光标）；成功不弹模态框，只在日志记 `[Mesh] ...`，结果体现在
  TreeView 新行和视口 mesh；失败弹窗显示 Gmsh 错误。
- 图标是 `Moon/resource/icons/model32/Mesh_Volume.svg`、`Mesh_Surface.svg`、`Mesh_Curve.svg`。

### 网格任务面板

`MeshTaskDialog` 继承 `ParamTaskDialog`，在 TaskViewWidget 右侧任务面板里显示：

| 分组 | 参数 | 控件 / 默认 |
| --- | --- | --- |
| 网格尺寸 `Mesh Size` | 最大单元尺寸 `Max element size` | 浮点滑块 + 数值框；默认对角线 / 16，范围约 [对角线/1000, 对角线×2] |
| | 最小单元尺寸 `Min element size` | 浮点滑块 + 数值框；默认 0，范围 [0, 对角线/2] |
| | 每圆周曲率单元数 `Curvature elements per circle` | 整数滑块；0..64，默认 12（0 关闭曲率加密） |
| | 单元阶次 `Element order` | 下拉：线性 / 二次，默认线性 |
| 网格算法 `Mesh Algorithm` | 2D 算法 `2D algorithm` | 下拉：MeshAdapt / Automatic / Delaunay / Frontal-Delaunay（默认最后一个）；体网格和面网格显示 |
| | 3D 算法 `3D algorithm` | 下拉：Delaunay / HXT（默认 Delaunay）；只有体网格显示 |
| | 优化网格 `Optimize` | 开关，默认开 |
| | 平滑次数 `Smoothing steps` | 整数滑块；0..10，默认 1 |
| | 输出 Gmsh 日志 `Verbose log` | 开关，默认关（映射 `GmshMeshOptions::verbose`） |

面板顶部用一行文字显示网格类型（体/面/线）、捕获的目标对象数和默认尺寸说明；参数名和
分组标题都在 `Language.cpp` 的 Parameters 字典里配了中文。`getParamValue/setParamValue`
按 `组名:参数名` 映射到 `GmshMeshOptions` 的字段，`clickOk/clickApply` 都调用同一套
`Generate()`：按当前控件值剖分 → 通过 `GeneratedMeshPresentation` 创建场景实体 +
Model/Mesh → 下一次生成自动取下一个 `… N` 名称。

### 场景实体与可视化

生成成功后，[GeneratedMeshPresentation.cpp](../Moon/toolInterface/GeneratedMeshPresentation.cpp)
在 ECS 场景里新建一个实体（identity transform，坐标已经是世界坐标的快照），
并通过 `GetTreeViewSync.Add(entity)` 让 TreeView 出现对应行。实体用 `EntityInfoManager`
的 tag 区分，树里戴和 ribbon 一致的图标：

| 命令 | 实体名（当前语言） | tag | Model 里的显示 mesh |
| --- | --- | --- | --- |
| 体网格 | `体网格 N` / `Volume Mesh N` | `GmshVolumeMesh` | 全部四面体边的去重线框（青色线段，内部边也可见） |
| 面网格 | `面网格 N` / `Surface Mesh N` | `GmshSurfaceMesh` | 三角形（材质槽 0，平面法线）+ 三角形边线框（槽 1，琥珀色） |
| 线网格 | `线网格 N` / `Line Mesh N` | `GmshCurveMesh` | 线段（绿色） |

细节：

- `Ecs::SetModel` 把 `Rendering::Resources::Model` 挂在实体的 RenderableManager 行上，
  `Model::AddMesh` 添加 `Rendering::Resources::Mesh`，并把 Model 注册为可绘制对象后由
  `SceneRenderer::ParseScene` 正常收集、绘制；`model->computeBoxAndShpere()` 和
  `Mesh::ComputeBoundingSphereAndBox()` 都算好了包围盒/球，视锥剔除走 `MESH_BOUNDS`。
- 面网格三角形用 `:Materials/Default.mat` 的独立实例（`u_Albedo` 调成蓝色，关背面剔除、
  开多边形偏移），线框用 `:Materials/CADLine.mat` 的实例（设置 `color` 和线宽）。
  体网格/线网格当前只画线框，没有做实心体绘制或透明外壳。
- TreeView 行是普通可 check 的实体行：取消勾选走既有的 `SetActiveRecursive`/active 路径
  隐藏，重新勾选显示；右键删除网格行时会先 `DestroyMeshModel` 释放 CPU 侧
  `Model`/`Mesh`（GPU buffer 走既有的延迟释放句柄），再销毁实体。
- 网格实体是**运行期快照**：不会写进 `.moon`，也不会随源 Feature 的后续改动自动重建；
  重新点命令会生成一个新的 `… N` 实体。
- `scene` 删除/关闭项目时由既有场景清理流程移除实体；重新打开项目不会恢复这些网格。

许可提醒：Gmsh 是 GPL v2+（仅有针对特定组件的组合例外，不是 LGPL 式的闭源链接
豁免），闭源分发 Moon 前需要评估；详见 `Extern/gmsh/LICENSE.txt`。

## 5. 验证

```powershell
cmake -S . -B Build
cmake --build Build --target Moon --config Release -- /nologo /m:1
cmake --build Build --target GmshSmoke --config Release -- /nologo /m:1
cmake --build Build --target GmshSmoke --config Debug   -- /nologo /m:1
Build\bin\Release\GmshSmoke.exe
Build\bin\Debug\GmshSmoke.exe
```

`GmshSmoke` 直接用 OCC 造几何，再经 `importShapesNativePointer` 交给源码内建的
Gmsh（产物在 `Build/Extern/gmsh/gmsh-build/<Config>/gmsh.dll`）：

| 用例 | 结果 |
| --- | --- |
| 20×12×8 Box，最大尺寸 4，一阶 | 305 节点 / 962 四面体，网格体积 = BRep 体积 = 1920 |
| Box 减去 Ø8 圆柱（曲面），曲率 16，最大尺寸 2.5 | 624 节点 / 2133 四面体，体积相对误差 0.26% |
| 30×20×10 Box 单边 R3 圆角，曲率 16，最大尺寸 2 | 1094 节点 / 4206 四面体，体积相对误差 0.019% |
| 二阶 Box | 1827 节点 / 962 四面体，每四面体 10 节点，体积精确 |
| 空形状 / 开放面 / 非法尺寸 / 非法 order | 全部返回失败；之后合法调用照常成功 |
| 先二阶再一阶 | order 与连通表尺寸都恢复正确，选项/状态不串 |
| 两线程并发调用 | 两次都成功，体积正确（内部互斥量生效） |
| 单面（平面）/ 两个面的 Compound | 43 节点 / 64 三角形，面积与 BRep 一致；二阶每三角形 6 节点 |
| 整实体传给 `GenerateSurface` | 全部边界面，总面积与 BRep 一致 |
| 单边 / 两个边的 Compound | 7 节点 / 6 线段，长度与 BRep 一致；二阶每线段 3 节点 |
| 整实体传给 `GenerateCurve` / 面传给 `GenerateCurve` | 全部边界边 / 面的边界边，长度与 BRep 一致 |
| 边传给 `GenerateSurface` | 返回失败并说明没有 surface（2D）实体 |
| `algorithm3D=10`（HXT）+ `optimize=false` + `smoothingSteps=0` | 体网格生成成功，体积与 Box 一致 |
| `algorithm2D=1`（MeshAdapt）+ 平滑步数 3 | 平面面网格生成成功 |

Release 与 Debug 两套 `GmshSmoke` 均全部通过。单元体积由四面体角点行列式计算，
BRep 体积/面积/长度由 `BRepGProp` 计算。Release 版 `Moon` 也实际启动检查了
Ribbon「网格」页：三个按钮和图标都出现，无活动场景时点击「体网格」会弹出提示框。

任务面板 + 场景实体的端到端检查（Release Moon，打开示例项目的临时副本）：选中
`Revolve` 实体 → 点「体网格」→ 任务面板出现（网格类型、目标数、全部参数分组）→ 保持
默认值点「确定」→ 日志记录 `体网格 1`：651 节点 / 2547 四面体 / 3633 条去重边，
TreeView 出现带图标的「体网格 1」行，视口出现青色四面体线框；选中同一实体再次打开
面板，把最大单元尺寸改为 12 后点「确定」→ 生成 `体网格 2`：231 节点 / 748 四面体 /
1167 条边，日志确认 `max 12`。
