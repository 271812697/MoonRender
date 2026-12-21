# Gmsh 4.15.2（本机构建，源码不入库）

Gmsh 是外部依赖：本仓库**不保存它的源码，也不保存预编译二进制**。Moon 的
CMake 在构建时把本机的 Gmsh 4.15.2 源码编成 `gmsh.dll`。拉取仓库后，每个
人自己准备一份 Gmsh 4.15.2 源码放到下面这个指定位置即可：

```text
Extern/gmsh/upstream/gmsh-4.15.2-source/
```

`Extern/gmsh/upstream/` 已在仓库根目录的 [.gitignore](../../.gitignore) 中忽略，
不会出现在 `git status` 里；`Extern/gmsh/` 下的 `CMakeLists.txt`、`README.md`、
`LICENSE.txt` 是集成层，仍然入库。

## 拉取仓库后的准备

1. 下载官方源码包 <https://gmsh.info/src/gmsh-4.15.2-source.tgz>。
   - SHA-256：`BE3F66F225D27BA9FA014F07E83169285DA8A051B0E8AB7103D88066B39BDD3E`
   - SHA-512（与 vcpkg port 登记值一致）：`9e05267e3d2bae54eeab21b384ab5cc85383e8040ed622ff859485fabd3dc9fc4b5a87d9d58acf3fc5573471d9c3c8e0831df4f44ae196d1a26ecbe9c613753c`
2. 解压到指定目录（压缩包顶层就是 `gmsh-4.15.2-source/`）：

   ```powershell
   # 在仓库根目录执行
   New-Item -ItemType Directory -Force Extern\gmsh\upstream | Out-Null
   tar.exe -xzf C:\path\to\gmsh-4.15.2-source.tgz -C Extern\gmsh\upstream
   Test-Path Extern\gmsh\upstream\gmsh-4.15.2-source\CMakeLists.txt   # 应为 True
   ```

3. 之后正常配置和构建即可。如果忘了放源码，`cmake -S . -B Build` 会直接报
   `FATAL_ERROR`，提示下载地址和期望的完整路径。

不需要改源码，也不需要手工打补丁——官方原包解压即可。

## 为什么必须从源码编

Moon 通过 `gmsh::model::occ::importShapesNativePointer` 把 OCC 7.9.3 的
`TopoDS_Shape*` 直接交给 Gmsh，两边必须使用同一套 OCC 头文件/导入库/编译器/CRT。
官方预编译 SDK 内嵌 OCC 7.8，不满足这个条件。源码内建后，Gmsh 和 Moon 在同一次
CMake 配置里编译：Release 用 `/MD`，Debug 用 `/MDd`，C++ API 的 `std::vector`
跨 DLL 参数也天然匹配。

## 目录

| 路径 | 入库？ | 说明 |
| --- | --- | --- |
| `upstream/gmsh-4.15.2-source/` | 否（gitignore） | 自己下载解压的 Gmsh 官方源码，约 70 MB / 4589 个文件 |
| `CMakeLists.txt` | 是 | 固定 Gmsh 编译选项、传 OCC 路径、`add_subdirectory` 接入，并导出 `moon_gmsh` 目标 |
| `LICENSE.txt` | 是 | Gmsh 许可证（GPL v2+，附特定组件组合例外） |
| `README.md` | 是 | 本文件 |

## 怎么构建

放好源码后，不需要额外命令：

```powershell
cmake -S . -B Build
cmake --build Build --target GmshSmoke --config Release -- /nologo /m:1
cmake --build Build --target GmshSmoke --config Debug   -- /nologo /m:1
cmake --build Build --target Moon      --config Release -- /nologo /m:1
```

[CMakeLists.txt](CMakeLists.txt) 会：

1. Gmsh 4.15.2 的 CMake 会把 `DEFAULT` 强制改回 ON，所以**显式固定它全部
   option**：先把 `opt(...)` 声明的 79 个 `ENABLE_*` 全部置 OFF，再打开
   `OCC`、`BUILD_SHARED`、`MESH`、`EIGEN`、`BLOSSOM`、`HXT`、
   `TINYOBJLOADER`、`TINYXML2`，并设 `GMSH_RELEASE=ON`。
   `TINYOBJLOADER` / `TINYXML2` 必须 ON：Gmsh 4.15.2 的 `GModelIO_OBJ.cpp`
   会无条件包含这些头文件。
2. 临时把 `ENV{CASROOT}` 指向项目 CMake 已找到的 `OpenCASCADE_DIR`（即 Moon
   使用的 OCC 7.9.3），并在 `add_subdirectory` 后还原环境变量。
3. 把顶层项目继承下来的 `CMAKE_AUTOMOC/AUTOUIC/AUTORCC` 临时关掉，Gmsh 不用 Qt。
4. `add_subdirectory(upstream/gmsh-4.15.2-source <binary>/Extern/gmsh/gmsh-build EXCLUDE_FROM_ALL)`：
   - Gmsh 自带的 `gmsh.exe` 可执行目标不参与默认构建；
   - 它上游的 `shared` 目标（Windows 输出 `gmsh.dll` + 导入库）在 MoonMesh 依赖它时构建；
   - 产物在 `Build/Extern/gmsh/gmsh-build/<Config>/`，不进仓库。
5. 定义 `moon_gmsh`（INTERFACE）目标封装上游的 `shared`：传给消费者 Gmsh 的
   `api/` 头文件目录和 `GMSH_DLL` 宏（`gmsh.h` 需要它才会出现 `__declspec(dllimport)`）。

上游库 target 叫 `shared`（`OUTPUT_NAME` 是 `gmsh`，产物才是 `gmsh.dll`），
`gmsh` 是上游命令行程序 target。上游的 `shared`/`gmsh` target 通过 `FOLDER`
属性归入 VS 解决方案的 `Extern/gmsh` 文件夹。

[MoonMesh/CMakeLists.txt](../../MoonMesh/CMakeLists.txt) 链接 `moon_gmsh`；
[Moon/CMakeLists.txt](../../Moon/CMakeLists.txt) 和
[Tools/GmshSmoke/CMakeLists.txt](../../Tools/GmshSmoke/CMakeLists.txt) 在 POST_BUILD
时用 `$<TARGET_FILE:shared>` 把对应配置的 `gmsh.dll` 拷到可执行文件旁边。

如果改过 OCC 路径（`OpenCASCADE_DIR`），重新运行 `cmake -S . -B Build` 会重新
探测 Gmsh 使用的 OCC 头文件/库。升级 Gmsh 或 OCC 后需要重新配置并重新构建。

## 上游源码与生成文件

放进去的 `gmsh-4.15.2-source/` 保持官方原样，**没有任何本地补丁**。Gmsh 的
CMake 在配置时有两个输出副作用，都已处理为不影响仓库：

- 在调用 `cmake` 的当前工作目录生成 `cmake_options.texi`（通常是仓库根）；
  该文件名已加入 `.gitignore`。
- 在 `upstream/gmsh-4.15.2-source/doc/texinfo/version.texi` 重写版本文件；
  这个目录本身已被 gitignore。

另外我们设了 `GMSH_RELEASE=ON`，避免 Gmsh 在 Moon 的 git 仓库里取 commit
作为自己的版本号。

以后升级 Gmsh：下载新版本源码放进 `Extern/gmsh/upstream/` 对应目录，更新
`CMakeLists.txt` 的 `_moon_gmsh_source` 和 option 列表（如果新版本新增了
`opt(...)`），重新配置、构建并运行 `GmshSmoke` 验证。

## 许可证

Gmsh 采用 GNU General Public License v2 或更高版本，只有针对与 Netgen、METIS、
OpenCASCADE、ParaView 等特定组件组合的有限例外（见 `LICENSE.txt`），不是
LGPL 式的闭源链接豁免。闭源分发 Moon 前需要评估；源码中包含的第三方组件
（contrib 等）也保留各自的许可声明。
