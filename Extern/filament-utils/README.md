# filament-utils (vendored)

`utils` 库是 [Filament](https://github.com/google/filament) 的一部分（Apache-2.0，见 `LICENSE`）。
这里放的是它的**原样副本**，用于 MOON 的场景 ECS 重构：

| 文件 | 作用 |
| --- | --- |
| `include/utils/StructureOfArrays.h` | `StructureOfArraysBase<Allocator, Elements...>`：单块内存的列存容器 |
| `include/utils/SingleInstanceComponentManager.h` | 实体 id → 密集 slot 的组件管理器，建立在上面的 SoA 上 |
| `include/utils/Allocator.h` + `src/Allocator.cpp` | Arena / Linear / Pool / FreeList 分配器体系 |

**一个字符都没有改。** 升级方式见文末。

## 来源

```
D:\Project\C++\Qt-Filament\filament\libs\utils\        (utils 库)
D:\Project\C++\Qt-Filament\filament\third_party\robin-map\tsl\   (tsl::robin_map / robin_set)
```

拷贝时按 `#include` 关系做了闭包（从上面三个头出发，加上每个头对应的 `src/<同名>.cpp`），
所以这里的东西全部是“抄来的”，只有下面这些**依赖**是为了让它们能编译/链接而一并带上的，
不是我们自己的实现：

- `compiler.h` / `debug.h` / `memalign.h` / `Mutex.h`（+`generic`、`linux`）/ `algorithm.h` / `bitset.h`
  / `Hash.h` / `Slice.h` / `compressed_pair.h` / `PrivateImplementation*.h` / `StaticString.h`
  / `CString.h` / `string.h` / `FixedCapacityVector.h` —— 头文件依赖
- `Entity.h` / `EntityInstance.h` / `EntityManager.h` + `src/EntityManager.cpp` + `src/EntityManagerImpl.h`
  —— 实体 id 与 `EntityManager`（`SingleInstanceComponentManager::gc()` 需要 `isAlive()`）
- `Log.h` / `Logger.h` / `ostream.h` / `sstream.h` / `CallStack.h` / `Panic.h` + 它们的 `.cpp`
  —— `Allocator.cpp` 用了 `slog.d` 和 `assert_invariant`（后者会调 `utils::panic`）
- `include/tsl/*` —— `SingleInstanceComponentManager` 的 `tsl::robin_map<Entity, Instance>`

没有带上的东西（需要时再按同样方式补）：`JobSystem`、`Path`、`Profiler`、`AsyncJobQueue`、
`WorkStealingDequeue`、`Systrace`、`android/darwin` 专用分支等。

## 编译

`Extern/CMakeLists.txt` 里注册了静态库 `filament_utils`：

```cmake
if(NOT TARGET filament_utils)
    add_subdirectory(filament-utils)
endif()
```

需要的地方：

```cmake
target_link_libraries(你的目标 PUBLIC filament_utils)
```

平台相关说明：

- `FILAMENT_UTILS_TRACK_ENTITIES` 默认 `false`；`FILAMENT_USE_ABSEIL_LOGGING` 未定义，
  所以不依赖 absl。
- Windows 下 `CallStack` 走 `HAS_EXECINFO == 0` 分支（不采集栈帧），不依赖 dbghelp。
- `utils::Mutex` 在非 Android 平台上就是 `std::mutex`（`generic/Mutex.h`）。

## 升级

这些文件是**逐字节**的上游副本，升级时直接覆盖、不要就地修改：

```powershell
Copy-Item <filament>\libs\utils\include\utils\StructureOfArrays.h   .\include\utils\ -Force
Copy-Item <filament>\libs\utils\include\utils\Allocator.h           .\include\utils\ -Force
Copy-Item <filament>\libs\utils\src\Allocator.cpp                   .\src\ -Force
# ...
```

如果上游新增了 `#include`，按上面的闭包规则把新文件带过来，并更新本文件里的清单。
