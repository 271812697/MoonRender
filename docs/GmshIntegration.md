# Gmsh 体网格集成

> 状态：第一阶段完成（本机源码构建 + 封装 + 冒烟测试），还没有 UI 入口。
> 依赖位置：`Extern/gmsh/`；封装：`MoonMesh/`；验证：`Tools/GmshSmoke/`。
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

### 选项

| 字段 | 含义 |
| --- | --- |
| `maxElementSize` | 全局最大单元尺寸，必须 > 0 |
| `minElementSize` | 最小单元尺寸；0 表示交给 Gmsh 默认值；不能大于最大值 |
| `curvatureElementsPerCircle` | 映射为 `Mesh.MeshSizeFromCurvature`：曲面一整圈大约多少单元；0 关闭 |
| `order` | 1 = 线性 4 节点四面体；2 = 二次 10 节点四面体（角点在先，随后是 Gmsh 的边中点顺序） |
| `verbose` | 默认 false 不打印 Gmsh 日志；true 时输出到终端 |

### 返回数据

- `nodeCoordinates` 与输入几何同单位、同坐标系，没有额外缩放。
- `connectivity` 使用 0 基稠密下标；线性单元对应 Gmsh 元素类型码 4，二阶对应 11。
  只输出四面体；边界三角形等低维单元不会出现在结果里。
- `mesh.order` 与请求一致；`nodesPerTetrahedron()`、`tetrahedronCount()`、`nodeCount()`
  是现成的计数辅助函数。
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

已有：全局/曲率尺寸控制、线性/二阶四面体、多实体一起剖分、错误返回、线程串行化。

暂未暴露（后续在 `MoonMesh` 上扩展即可）：局部加密场（Box/Threshold 等）、
物理组/边界命名、按实体拆分网格、表面三角网格、六面体/棱柱、`.msh` 文件导出、
编辑器菜单/预览。

许可提醒：Gmsh 是 GPL v2+（仅有针对特定组件的组合例外，不是 LGPL 式的闭源链接
豁免），闭源分发 Moon 前需要评估；详见 `Extern/gmsh/LICENSE.txt`。

## 4. 验证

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

Release 与 Debug 两套 `GmshSmoke` 均全部通过。单元体积由四面体角点行列式计算，
BRep 体积由 `BRepGProp::VolumeProperties` 计算。
