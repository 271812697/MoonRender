# 任务系统与主线程分离：具体设计架构（设计草案）

> 状态：设计草案 + 实现进度（更新至 2026-12-18；当前工作区进度与交接见 [FeatureOwnershipHandoff.md](FeatureOwnershipHandoff.md)）。
> Filament 对照代码：`D:\Project\C++\Qt-Filament`（本地版本，commit `c097ab0`）。
> 本文写“一个任务系统怎么从主线程分离”的具体组件、所有权和线程边界，不规定业务命令字段/代码签名。
> **本轮范围：只落地几何任务系统**；BVH 构建、草图约束求解等其它任务系统不纳入本轮设计/实现。渲染线程保持现有实现，作为模板和通用环/队列的来源，不在本轮重做。
> 相关文档：[FeatureOwnershipHandoff.md](FeatureOwnershipHandoff.md)、[RenderThreadPlan.md](RenderThreadPlan.md)、[FeatureRebuild.md](FeatureRebuild.md)、[ECS现状.md](ECS现状.md)、[HANDOVER-render-thread.md](HANDOVER-render-thread.md)。

## 0. 结论

Filament 的分层可以总结为：

- **跨系统通用**：`CircularBuffer`（内存存储）和 `CommandBufferQueue`（生产者-消费者批次交接）。它们不知道 Driver、命令内容或任务系统。
- **每个任务系统具体实现**：`Driver`（本系统的方法、状态、资源）、`Dispatcher`（把 Driver 方法包装成命令执行函数指针的表）、`DriverAPI`（声明本系统命令集）、`CommandStream`（本系统的录制 API，持有本系统的 Driver 和 Dispatcher，把 API 方法展开成命令）。**CommandStream 也是系统具体组件，不是通用运行时组件**；它必须 `#include` 本系统的 `DriverAPI.inc`，方法集和 Driver/Dispatcher 类型都是本系统的。
- 可复用的**模板/机制**介于两者之间：命令头/`NoopCommand`/执行游走、`ConcreteDispatcher<ConcreteDriver>`、句柄表/age、批次消费循环等可以作为通用代码件，但实例化和命令集属于具体系统。

一个任务系统分离后的形态是：**任务系统 = 一个 Owner（service/engine，拥有队列、环形内存、CommandStream、Driver 和后端线程）+ 本系统 Driver/API/Dispatcher/CommandStream + 前端句柄对象**。主线程只持前端句柄、调 CommandStream 录制命令；后端线程取批次、沿命令链执行、进 Driver 方法；结果按 Driver API 的返回值/回调/完成/句柄交回。

本轮只把该形态用于几何系统：几何是第一个按 Filament 结构完整实现的 Driver 系统；渲染沿用现有命令流作为参考，不把渲染重构列为前置；其它任务系统不做。

## 1. 目标与当前问题

第一刀之前，`FeatureComputeService`（现已删除，由 `GeometryService` 取代）是过渡实现：用 job 队列 + 任意 lambda 完成了“几何不在主线程执行”，但没有系统边界：

- `RunSync([&]{ ... })` / `Enqueue([=]{ ... })` 可以捕获 `Feature*`、shape、entity/generation、`this`、JobSystem context 等；
- 操作集合不封闭，能访问哪些后端数据、生命周期多长、顺序如何、结果给谁全靠调用点约定；
- 这更像临时线程池用法，不是“某类系统的线程化”；调用点越多越难审计，问题常表现为 OCCT 崩溃或时序 bug。

目标：

1. 用 Filament 式“通用存储/队列 + 系统具体 Driver/Dispatcher/CommandStream”的结构分离一类任务系统。
2. 生产者只使用句柄类前端数据，不持有后端对象指针；命令是系统定义的方法调用记录（句柄 + 值参数），不是任意闭包。
3. 同一系统只有单后端线程、串行执行；不同系统在数据独立时各自一个线程；不做同系统并行/线程池。
4. 句柄/资源生命周期、顺序、结果与关闭语义明确。
5. 本轮只落地几何任务系统；渲染线程作为已有模板/参考，不为渲染增加新的改造目标；BVH、草图约束求解等其它系统不在范围内。

非目标：

- 不先造大而全的调度框架；共享的是队列/环形内存和少量模板，不是所有业务 API。
- 不把 Qt/ECS/Scene/UI 回调搬进 Driver 线程；不并行化同一系统的逻辑；不把 shape 锁作为兜底。
- 不重新引入 `DeferredDeleter`/`WaitForRenderIdle` 或“后端直接改前端”。
- 本轮不线程化 BVH 构建、草图约束求解，不新增其它任务系统。

## 2. Filament 类关系（对照本地代码）

### 2.1 角色

| 角色 | 本地 Filament 文件/类 | 职责 |
|---|---|---|
| 环形存储 | `backend/include/private/backend/CircularBuffer.h` / `CircularBuffer` | 预分配内存；`allocate` 推行写指针，`getBuffer` 返回当前批次并重置写指针。不知道 Driver/命令内容 |
| 批次交接 | `.../CommandBufferQueue.h` / `CommandBufferQueue` | 持有 `CircularBuffer`；生产者 `flush` 追加终止 `NoopCommand`、发布批次、环满等待；消费者 `waitForCommands` 取批次、`releaseBuffer` 归还；支持 `requestExit`/暂停 |
| 命令记录 | `.../CommandStream.h` 的 `CommandBase`、`CommandType<void (Driver::*)(ARGS...)>`、`Command<Method>`、`NoopCommand`、`CustomCommand` | 命令头存执行函数指针 `Execute`；命令体按值保存参数；`execute(Driver&)` 调用函数指针并通过 `next` 游走；`NoopCommand` 结束批次；`CustomCommand` 是 lambda 逃生口 |
| 分发表 | `.../Dispatcher.h` 的 `Dispatcher`；`src/CommandStreamDispatcher.h` 的 `ConcreteDispatcher<ConcreteDriver>` | `Dispatcher` 只有一组 `Execute` 函数指针（每个异步/返回型 Driver API 一个）；`ConcreteDispatcher<ConcreteDriver>::make()` 填表，表项是“解包命令 → 调具体 Driver 方法”的跳板 |
| 系统主体 | `.../Driver.h` 的 `Driver` + 具体 Driver（如 `src/opengl/OpenGLDriver`） | 本系统的方法、状态、资源；方法由 `DriverAPI.inc` 声明；`getDispatcher()` 返回分发表；`execute(batch)` 可包批处理逻辑 |
| 系统命令集 | `.../DriverAPI.inc` | 每个系统方法只写一次，分别展开成 Driver 接口、Dispatcher 表项、ConcreteDispatcher 跳板、Command 类型和 CommandStream 方法 |
| 录制 API | `.../CommandStream.h` / `CommandStream`（在 Engine 里以 `DriverApi` 出现） | 持有 `Driver&`、`CircularBuffer&`、`Dispatcher`（拷贝一份表）；把 DriverAPI 方法展开为“在环里构造 `Command<Driver::method>`，写入 Dispatcher 的执行函数指针和参数”；`execute(buffer)` 在消费者线程游走命令链；同步 API 直接调 Driver；返回句柄 API 调 `methodNameS()` 再录 `methodNameR` 命令 |
| 系统拥有者 | `src/details/Engine.h/.cpp` 的 `FEngine` | 持有 `mCommandBufferQueue`、`mDriverThread`、`mDriverApiStorage`（placement-new 的 `DriverApi`/CommandStream）和具体 Driver；初始化/线程循环/关闭 |

```
                         FEngine（Owner）
                 ┌──────────────┴──────────────────┐
                 │                                 │
        CommandBufferQueue                    CommandStream / DriverApi（具体）
                 │ owns                          ├─ Driver& (OpenGLDriver)
                 ▼                               ├─ Dispatcher (从 Driver::getDispatcher() 拷贝)
           CircularBuffer                        ├─ CircularBuffer&
                                                 └─ 写 Command<Driver::method> → 环
                 │                                 │
                 │ waitForCommands / releaseBuffer  │ execute(batch)：沿命令链
                 ▼                                 ▼
          后端线程（渲染线程） ──────────────▶ Command 执行函数指针
                                                   │
                                                   ▼
                                   ConcreteDispatcher<ConcreteDriver> 跳板
                                                   │ 解包参数 / 转具体 Driver
                                                   ▼
                                     具体 Driver 方法（OpenGLDriver）
```

### 2.2 一条命令的生命周期

1. 生产者调用 `CommandStream`（DriverApi）的方法。
2. `CommandStream` 在 `CircularBuffer` 里分配命令内存，构造对应 `Command<Driver::method>`：命令头执行函数指针来自 `Dispatcher` 的表项（`methodName_`），参数被移动/拷贝进命令体。
3. 生产者 `CommandBufferQueue::flush()`：追加终止 `NoopCommand`，发布一个批次；环空间不足时生产者等待。
4. 后端线程 `waitForCommands()` 取批次，对每个批次调用 `CommandStream::execute(begin)`：沿命令链逐条执行，直到 `NoopCommand`/null。
5. 命令头里的执行函数指针被调用；`ConcreteDispatcher<ConcreteDriver>` 生成的跳板把 `Driver&` 转成具体 Driver，解包参数，调用具体 Driver 方法。
6. 批次执行完 `releaseBuffer()`，生产者继续写。

### 2.3 Driver API 的形态

`DriverAPI.inc` 有三种声明：

| 形态 | 行为 | 用途 |
|---|---|---|
| 异步命令 | 生产者录命令，后端线程稍后调用具体 Driver 方法 | 绝大多数状态修改、重建、更新、绘制 |
| 返回句柄 | 生产者先调 `methodNameS()` 预留/返回句柄，再录 `methodNameR` 命令让后端构造对象 | 资源创建；句柄立刻交给前端，后续命令按顺序看到对象 |
| 同步 API | 不经过队列，生产线程直接调 Driver 虚方法 | 能力/格式等少数可安全直接查询的接口 |

另有 `CustomCommand` / `queueCommand(std::function)` 逃生口；当前仓库渲染也有 `CustomCommand` 和 `Driver::Enqueue(std::function)`。它是迁移期工具，不是新系统的命令基础。

### 2.4 通用部分 vs 系统具体部分（修正）

| 归属 | 组件 | 说明 |
|---|---|---|
| **跨系统通用** | `CircularBuffer`、`CommandBufferQueue` | 纯存储与批次交接；不含任务系统/命令语义 |
| **可复用模板/代码件** | 命令头/执行游走、`NoopCommand`、`ConcreteDispatcher<ConcreteDriver>`、句柄表/age、批次消费线程循环、完成/fence 工具 | 可以作为通用模板或公共代码存在，但按每个系统的 Driver/命令集实例化；不是“所有系统共用一个运行时命令流” |
| **系统具体** | 具体 `Driver`、`DriverAPI.inc`、`Dispatcher` 表、`CommandStream`、命令类型（`Command<Driver::method>`）、前端句柄/前端对象、系统 Owner（service/Engine）、结果/完成/apply 语义 | 换一个任务系统就要定义/生成这一整套；**CommandStream 属于这一层**，不是通用基础设施 |

关键点：

- Filament 的 `CommandStream` 通过 `#include "DriverAPI.inc"` 展开系统 API，持有本系统 `Driver&` 和 `Dispatcher`，构造本系统方法的命令；它和 `Driver`/`Dispatcher` 类型绑定，不是跨系统共享的运行时类。
- `Dispatcher` 的“表结构/填表模板”可以复用；表项本身由本系统 `DriverAPI.inc` 产生，指向本系统 Driver 方法，所以 Dispatcher 也是系统具体组件。
- 通用化不是“做一个万能 CommandStream/Driver”；而是**共享 `CircularBuffer` + `CommandBufferQueue`（以及少量模板/基础设施），每个系统拥有自己的 Driver/Dispatcher/CommandStream/命令集/前端句柄**。

### 2.5 Engine 如何拥有线程/队列/流

本地 Filament `FEngine` 给出了系统 Owner 的现成样板：

- 成员：`CommandBufferQueue mCommandBufferQueue`、`std::thread mDriverThread`、`DriverApi` 的存储、`Driver*`。
- `init()`：`DriverApi(*mDriver, mCommandBufferQueue.getCircularBuffer())`，即用 Driver 和环形内存构造 CommandStream。
- 驱动线程入口：`std::thread(&FEngine::loop, ...)`；`execute()` 中 `waitForCommands()` → 对每个批次 `getDriverApi().execute(begin)` → `releaseBuffer(item)`。
- 关闭：`flushCommandBuffer(mCommandBufferQueue)` → `requestExit()` → `mDriverThread.join()` → 销毁 CommandStream → Driver/JobSystem 清理。

一个任务系统的 Owner 可以按同样方式实现：持有队列、环形内存、CommandStream、Driver 和后端线程；对外只暴露前端句柄/命令 API。

### 2.6 当前仓库渲染实现对照

| Filament | 当前仓库 |
|---|---|
| `CircularBuffer` | [CircularBuffer.h](../MoonRender/include/Rendering/Backend/CircularBuffer.h)：已移植（简化环形内存） |
| `CommandBufferQueue` | [CommandBufferQueue.h](../MoonRender/include/Rendering/Backend/CommandBufferQueue.h)：已移植（flush 追加 Noop、批次发布/等待/释放、退出；无暂停/高水位等） |
| `CommandBase`/`CommandType`/`NoopCommand` | [CommandStream.h](../MoonRender/include/Rendering/Backend/CommandStream.h)：有命令头/参数/终止 Noop；但 `Execute`/`CommandType` 直接写死 `OpenGLDriver` |
| `Dispatcher`/`ConcreteDispatcher` | **缺失**：命令头直接放 `&OpenGLDriver::method` 生成的执行函数 |
| `Driver` + 具体 Driver | 角色名相反：`Rendering::Context::Driver` 是录制侧门面/拥有队列/流/Executor；`Rendering::Backend::OpenGLDriver` 才是 Filament 意义的 Driver（但当前没有抽象 Driver 基类和 `getDispatcher`） |
| `DriverAPI.inc` + 句柄返回 | [DriverAPI.inc](../MoonRender/include/Rendering/Backend/DriverAPI.inc)：已有三种宏形态、`CreateXxx` 预留 `ResourceHandle` + 后端构造命令、`Destroy*Object` |
| `CommandStream` | 当前 `Backend::CommandStream` 是渲染具体实现，但还不能作为其他系统模板：缺 Dispatcher，且 CommandBase/CommandType 与 OpenGLDriver 绑死 |
| Engine/Owner | `Rendering::Context::Driver` 兼做 Owner + 录制门面；需要拆出“系统 Owner/后台线程”和“录制 API”的清晰边界 |

在本轮只做几何的范围内，渲染的角色是**模板和通用基础设施来源**：

- 把 `CircularBuffer`/`CommandBufferQueue` 抽成/暴露为通用基础设施（必要时做机械移动），保持渲染行为和对外接口不变；
- 本轮不要求给渲染补齐 Filament 的 Dispatcher/Driver 抽象，也不改渲染 CommandStream 的结构；渲染现有命令流、句柄和销毁语义作为参考实现；
- 几何系统按 Filament 结构独立实现完整的 Driver/Dispatcher/CommandStream，使用通用环/队列；它是本轮唯一的新 Driver 系统；
- 以后如果要把渲染也对齐到同一 Driver/Dispatcher 结构，另开任务，不阻塞几何落地。

## 3. 一个任务系统的具体设计架构

下面用 `Xxx` 描述一个串行任务系统的通用形态；**本轮实现的只有几何系统（`Xxx` = `Geometry`）**，其它任务系统不在范围内。

### 3.1 组件与所有权

```
                       生产者（主线程 / JobSystem）
                          ├─ 前端句柄对象（只持 handle + 参数/状态）
                          └─ 调 XxxCommandStream 的 API（方法由 XxxDriverAPI.inc 生成）
                                      │
                                      ▼
                         XxxCommandStream（系统具体）
                         - 持有 XxxDriver&、XxxDispatcher、CircularBuffer&
                         - 每条 API 调用：在环里构造 Command<XxxDriver::method>
                           （执行函数指针来自 Dispatcher + 值/句柄参数）
                                      │
                                      ▼
                 CircularBuffer + CommandBufferQueue（跨系统通用）
                 - 生产者 flush 批次 / 满时反压
                 - 消费者 waitForCommands / releaseBuffer
                                      │
                                      ▼
                         XxxService / Owner（系统拥有者）
                         - 持有 queue/ring、CommandStream、Driver、后端线程
                         - Init/Shutdown 管理生命周期
                                      │ 后端线程循环
                                      ▼
                 XxxCommandStream::Execute(batch)
                   → 命令链 → Dispatcher 跳板 → XxxDriver::method
                                      │
                                      ▼
                         XxxDriver（系统主体）
                         - 本系统状态/资源（本轮：几何 TopoShape/缓存）
                         - 方法只在这个线程执行
                                      │
                                      ▼
                 结果/句柄/完成 → 生产者；或交 apply/其他系统
```

| 组件 | 系统具体性 | 职责 | 线程 |
|---|---|---|---|
| `CircularBuffer` | 通用 | 环形内存/竞技场；分配、交批次、重置 | 写入在生产者，读取执行在消费者（由队列保证交接） |
| `CommandBufferQueue` | 通用 | 生产者/消费者批次队列；flush、反压、等待、释放、退出/暂停 | 生产者和消费者各一侧 |
| `CommandBase`/`Command<Method>`/`NoopCommand` | 系统具体（布局/游走模板可复用） | 命令头（执行函数指针 + next 偏移）+ 参数；终止符；`Command<Driver::method>` 与本系统 Driver 绑定 | 构造于生产者，执行于消费者 |
| `XxxDriverAPI.inc` | 系统具体 | 本系统命令/方法声明；一次声明生成 Driver/Dispatcher/CommandStream/Command 类型 | — |
| `XxxDriver` | 系统具体 | 任务系统主体：方法、状态、资源；`GetDispatcher()`；`Execute(batch)` 钩子 | **仅后端线程** |
| `XxxDispatcher` / `ConcreteDispatcher<XxxDriver>` | 系统具体（填表模板可复用） | 每个异步/返回型 API 一项 `Execute` 函数指针；跳板解包参数、把 Driver& 转具体 Driver、调方法 | 初始化填表；命令执行时被调用 |
| `XxxCommandStream` | **系统具体** | 录制侧 API：持有 Driver&/Dispatcher/CircularBuffer；把每个 API 方法展开成命令；`Execute(batch)` 游走命令链；同步/返回句柄 API 特例 | 录制在生产者；`Execute` 在消费者 |
| 前端句柄对象 `XxxObject` / `XxxHandle` | 系统具体 | 保存句柄和轻量元数据/状态；方法只调 CommandStream；不持后端指针 | 生产者 |
| `XxxService` / Owner | 系统具体 | 拥有队列/环/流/Driver/线程；`Init`/`Shutdown`；消费循环；结果/完成通道；句柄表 | 生命周期间 |
| 结果/完成/apply | 系统具体 | 返回句柄、回调/fence、完成队列、结果句柄；应用回主线程/ECS/渲染 | 消费者生产结果，生产者/apply 处理 |

### 3.2 模块/文件布局（建议）

```
<common command infra>
  CircularBuffer.*
  CommandBufferQueue.*

<system X>
  XxxDriverAPI.inc          # 本系统命令集/方法声明（唯一契约）
  XxxDriver.h/.cpp          # Driver：状态、资源、方法、GetDispatcher、Execute 批处理钩子
  XxxDispatcher.h/.cpp      # ConcreteDispatcher<XxxDriver> 的表；或复用其模板
  XxxCommandStream.h/.cpp   # 本系统录制 API；持有 Driver/Dispatcher/Ring
  XxxHandles.h              # 本系统句柄类型（可选：句柄表）
  XxxFrontendObject.h/.cpp  # 持有句柄的前端对象；方法录命令
  XxxService.h/.cpp         # Owner：queue/ring/stream/driver/thread；Init/Shutdown；消费循环
  XxxResults.h/.cpp         # 完成/结果/apply 语义（如需要）
```

渲染的对应：`XxxDriver` = `OpenGLDriver`；`XxxDriverAPI.inc` = 渲染 `DriverAPI.inc`；`XxxDispatcher` = 待补齐；`XxxCommandStream` = 当前渲染 CommandStream/DriverApi；`XxxService` = 渲染 Engine/Driver 线程拥有者；前端句柄对象 = `Mesh`/`Texture`/`BufferObject`/`VertexArrayObject` 等。

### 3.3 各组件设计要点

**Driver（系统主体）**

- 拥有本系统全部真实状态/资源；只有后端线程调用它的方法（同步能力 API 除外）。
- 不碰 Qt/ECS/Scene/其他系统内存；不取 `SceneLock`；不直接修改前端对象。
- 方法集合 = 本系统命令集；由 `DriverAPI.inc` 声明。返回值/句柄/结果必须能序列进命令或通过完成通道交回。
- `GetDispatcher()` 返回本系统分发表；`Execute(batch)` 可包 Tracy/性能标记/批处理。
- 对无效/过期句柄做校验并返回错误/忽略，不 deref 前端指针。

**Dispatcher（函数指针表）**

- 只在初始化时由 Driver 填表（`ConcreteDispatcher<ConcreteDriver>::make()`）；CommandStream 构造时拷贝表。
- 每个表项对应一个异步/返回型 Driver API：跳板把 `Driver&` 转成具体 Driver、从 Command 解包参数、调用方法；返回型 API 走 `methodName##R`。
- 同步 API 不需要表项（直接虚调用）；`CustomCommand` 不走 Dispatcher 方法表（逃生口）。
- 系统可以有多个具体 Driver 实现时，迪斯帕彻表使 CommandStream/命令布局与具体实现解耦。

**CommandStream（系统具体录制 API）**

- 每条 DriverAPI 方法：在环里分配命令、构造 `Command<XxxDriver::method>`，写入 Dispatcher 对应执行函数指针 + 参数；或同步 API 直接调 Driver；或返回句柄 API 先 `S` 再录 `R`。
- 持有 `XxxDriver&`、`XxxDispatcher`、`CircularBuffer&`；不拥有 Driver/队列/线程（Owner 拥有）。
- 消费者用同一个 `Execute(buffer)` 沿命令链执行；执行只依赖 CommandBase 的执行函数指针和 `Driver&`。
- 命令参数只包含句柄和值/不可变描述；不捕获前端对象指针/任意闭包（`CustomCommand` 仅显式逃生口，不用于新系统）。需要结果时用返回句柄、请求号/完成/fence，或 API 明确声明的完成回调。
- 方法集/类型是系统具体的；通用代码最多把“分配命令/写头/游走”做成模板。

**前端句柄对象（生产者数据）**

- 前端对象持有句柄 + 参数/轻量状态；不持 Driver/后端资源/OCCT shape 对象指针。
- 对系统的调用只通过 `XxxCommandStream` 的方法；创建/更新/查询/释放都是命令。
- 句柄由句柄表/分配器管理（槽位 + 代际/age）；后端持有实际记录；旧句柄解析失败而不是悬空。
- 返回句柄 API：生产侧先预留句柄，后端命令按序构造对象；前端拿到的句柄可立即给后续命令使用。
- 释放：前端析构/Release 只提交释放命令；释放命令排在所有使用命令之后；后端处理时销毁后端对象并 bump age。
- 跨系统引用只传句柄；不传对象指针/不互相改数据。

**Owner / Service（系统线程拥有者）**

- 持有：`CommandBufferQueue`（内含 `CircularBuffer`）、`XxxCommandStream`、`XxxDriver`（具体）、后端线程、句柄/结果基础设施。
- `Init`：构造 Driver → 取得 Dispatcher → 构造队列/环 → 构造 CommandStream → 启动后端线程。
- 后端线程循环：`waitForCommands` → 对批次 `stream.Execute(begin)` → `releaseBuffer`；退出请求时安全结束。
- `Shutdown`：先停止生产（关闭文档/取消前端请求），`flush` 必要命令，`requestExit`，join；销毁 CommandStream → Driver/句柄表/资源。
- 前后端生命周期分开：生产者必须在前端句柄失效前停止录制；命令行中的句柄在释放命令前有效。
- 结果/完成：查询/重建等需要结果的操作通过请求号/fence/完成队列/结果句柄回传；不在 Driver 里直接调 UI/ECS。前台/后台调度属于系统自己的队列/命令策略（可合并/跳过过期后台命令），正确性不依赖锁。

### 3.4 结果、同步与线程边界

- **异步命令**：生产后返回；结果以后通过句柄状态/完成事件体现。
- **返回句柄**：创建型操作立刻拿句柄，后端按序构造；适合几何对象/形状/资源。
- **同步 API**：只给不碰共享后端状态的能力/状态查询；几何的 shape 计算/查询不能由主线程同步调 Driver（否则绕过单后端线程）。
- **需要结果的几何/任务操作**：异步命令 + 请求号/版本；后端写结果到完成通道/结果句柄；生产者可稍后处理或等待对应请求/fence。不要用 `RunSync(lambda)` 包计算；不要在后端直接改前端。
- **线程边界**：生产者（主线程/前端）只碰自己的前端句柄和 CommandStream 录制；后端线程只碰 Driver/后端状态；两者通过 `CommandBufferQueue` 和结果通道交接。后端不取 `SceneLock`；在 `SceneLock` 下的 apply 属于主线程/结果处理侧，不属于 Driver。
- **与现有渲染/JobSystem 的边界**：几何系统有自己的 Driver/Dispatcher/CommandStream/Owner/线程；与渲染、JobSystem 不共享可变数据，跨线程只传句柄/结果/命令；不允许几何 Worker 阻塞等待另一个系统或主线程。
- **JobSystem**：用于真正可并行的 CPU 工作/apply 安装；不是这种串行任务系统的 Driver/CommandStream 替代品。若 Driver 内部需要并行计算，可交 JobSystem 后把结果收回 Driver 状态，而不是让多个线程直接改 Driver 数据。

## 4. 几何任务系统映射

### 4.1 组件映射

| 通用/具体角色 | 几何系统实现 |
|---|---|
| `CircularBuffer`、`CommandBufferQueue` | 直接复用通用基础设施 |
| `GeometryDriver` | 几何系统主体（后端线程独占）：持有 `TopoShape`、特征/形状缓存、离散化中间数据；提供重建/离散化/查询/预览/导入/释放等方法；`GetDispatcher()` |
| `GeometryDriverAPI.inc` | 几何命令集声明（方法只在文件里写一次，生成 Driver/Dispatcher/CommandStream/Command） |
| `GeometryDispatcher` / `ConcreteDispatcher<GeometryDriver>` | 函数指针表：解包几何命令参数，调 `GeometryDriver` 方法 |
| `GeometryCommandStream` | 几何录制 API（生产者/主线程/前端对象使用）：持有 `GeometryDriver&`、`GeometryDispatcher`、`CircularBuffer&`；方法集来自 `GeometryDriverAPI.inc`；`Execute(batch)` |
| `GeometryHandle` / 前端几何对象 | 前端句柄 + 参数/状态；不持 `TopoShape*`/`Feature*`；方法录几何命令 |
| `GeometryService` / Owner | 拥有几何队列/环、GeometryCommandStream、GeometryDriver、后端线程；`Init`/`Shutdown`；消费循环；句柄表/结果通道 |
| 结果/完成 | 查询/预览/重建结果通过句柄、请求号/完成队列、fence 回传；离散化/拓扑结果交 apply/渲染前端 |

### 4.2 几何命令集（概念层面）

- 创建/参数更新/重建/释放几何对象或形状句柄；离散化（网格构建）；STEP/草图面/偏移/基础体构造。
- 查询/测量：面/边属性、截面、距离、子形状、预览参数——带请求号/版本，结果通过完成通道或结果句柄。
- 交互预览：创建/更新/取消/释放；后台可与合并策略配合，只保留最新请求。
- 命令载荷：几何句柄、上游形状句柄、参数/不可变快照；不捕获 `Feature*`、`TopoShape*`、控件指针、闭包。
- 同步 API 只限于不访问共享 shape 的能力/状态（例如某些静态配置），不作为几何查询通道。

### 4.3 与 Feature/ECS/渲染/当前 Service 的边界

- 主线程保留 UI、ECS/Scene、Feature 文档模型（第一阶段）与呈现；`GeometryDriver` 持有几何计算状态/资源；两端只通过句柄、命令、结果交接。
- 离散化/重建结果：由几何后端产生结果/句柄/不可变描述，主线程或 JobSystem 在 `SceneLock` 下应用到 ECS/呈现；随后走渲染系统的句柄/命令模型交给渲染线程。
- Feature/body rebuild 的依赖编排放在主线程还是几何 Driver，是落地前要拍板的边界；无论哪种，不能出现主线程和 Driver 同时改同一个 Feature/依赖图。
- 原来的 `FeatureComputeService` lambda job 接口已移除，由几何 `GeometryCommandStream` + `GeometryDispatcher` + `GeometryDriver` 取代；当前只有一条几何后端线程，不再存在第二个 OCCT 线程。
- 当前渲染 `Context::Driver`（录制门面）和 Filament Driver（系统主体）命名相反。本轮不改渲染结构；几何系统按 Filament 语义独立实现 `GeometryDriver`（后端主体）、`GeometryDispatcher`、`GeometryCommandStream`（录制侧）和 `GeometryService`（Owner），不依赖渲染现有的 Driver/CommandStream 命名。渲染的 Dispatcher/Driver 对齐如需要，另开任务。

## 5. 几何系统落地顺序（本轮范围）

### 5.1 范围与前置

- 本轮只落地几何任务系统：`GeometryDriver` / `GeometryDriverAPI.inc` / `GeometryDispatcher` / `GeometryCommandStream` / 几何句柄 / `GeometryService`。
- 渲染线程保持现有实现和行为，只作为模板/参考；本次最多把 `CircularBuffer`/`CommandBufferQueue`（以及必要的命令头/Dispatcher 模板）抽成通用基础设施供几何复用，不要求给渲染补 Dispatcher 或重写渲染 CommandStream。
- BVH 构建、草图约束求解不做线程化、不写进本轮代码；草图里涉及 OCCT 形状构建/偏移的部分仍归几何命令集。

### 5.2 步骤

1. **通用基础设施**：抽出/复用 `CircularBuffer` + `CommandBufferQueue`（+必要的命令头/Dispatcher 模板/句柄基础）；保持渲染回归和现有行为不变。
2. **几何 Driver/Dispatcher/CommandStream/Service**：定义几何命令集、几何句柄、结果/完成语义、Feature 模型边界；实现 `GeometryDriver`、`GeometryDriverAPI.inc`、`GeometryDispatcher`、`GeometryCommandStream`、`GeometryService` 和唯一几何后端线程；把原 `FeatureComputeService` 的 lambda 调用点（execute/refine/离散化/STEP/草图面）迁移为几何命令；删除闭包跨线程、`Feature*` 捕获；保证只有一个 OCCT 线程。
3. **把主线程剩余几何工作命令化**：TaskPanel 查询/预览、选择子形状、交互基础体/offset、导出等接入 `GeometryCommandStream`；短查询/长任务分别用请求/等待或异步完成；后台命令合并/取消。
4. **结果与异步**：长重建/预览不再让主线程空等；查询/重建结果走请求号/完成通道/结果句柄；旧结果按版本丢弃；离散化/拓扑结果经主线程或 JobSystem 在 `SceneLock` 下 apply。
5. **验证**：几何 smoke/压力（`3.moon` 等）、STEP/草图几何/任务面板手动回归、句柄/过期请求测试、关闭/早退、线程归属断言；测量主线程阻塞和队列延迟。

### 5.3 迁移原则

- 几何系统按 Driver/Dispatcher/CommandStream/句柄等具体组件实现，不再把任意 lambda 作为系统边界。
- 一次只保证一个当前 OCCT 后端；旧 `FeatureComputeService` 与新 `GeometryDriver` 不能同时存在两个 OCCT 线程。
- 命令顺序/句柄释放顺序显式；不在后端通过共享内存改前端；不把 `SceneLock` 变成调度中心。
- 不改渲染命令流的行为；渲染若以后要对齐 Filament 的 Driver/Dispatcher 结构，另开任务。

### 5.4 实现状态（2026-12-17）

已落地：

- **通用基础设施**（`MoonRender/include/Core/Command/` + `src/Core/Command/`）：
  - `CircularBuffer`：环形命令存储；
  - `CommandBufferQueue`：FIFO 生产者/消费者批次队列，只传递 `[begin, end)` 字节区间和释放；批次结束由消费者按 `end` 判断，队列不写终止命令，也不知道命令类型；
  - 系统只有一条命令流：`GeometryService` 持有单个 `CommandBufferQueue` + 单个 `GeometryCommandStream`；Feature/Sketch 命令、查询、基础体、导出和 `BuildTessellation` 全部按录制顺序进入这条 FIFO，worker 按同一顺序执行。
  - `BuildTessellation` 与其它几何操作一样在录制方（主线程或持 SceneLock 的几何调用线程）按串行语义录制，不再有 primary/secondary 两档队列和调度优先级；SceneLock 不参与决定命令顺序。
  - 渲染现有命令流保持原样，未改行为。
- **几何系统**（`Moon/core/geometry/`）：
  - `GeometryHandles.h`、`GeometryBindings`、`GeometryResults`：FeatureHandle/SketchHandle/GeometryResultHandle、代际式句柄表与引用计数结果表；
  - `GeometryDriverAPI.inc`：命令集包含 feature/sketch 执行与查询、只读几何查询（平面/法向/曲线轴/测量/距离/子形状/连续边/相邻面/拖拽位置/向上到面/轮廓中心）、基础体创建、形状变换、导出和后台 `BuildTessellation`；
  - `GeometryCommand.h`、`GeometryDispatcher.h`、`GeometryCommandStream`、`GeometryDriver`：CommandBase 执行函数指针 + 参数、ConcreteDispatcher 函数指针表、具体录制 API、Driver 方法；录制 API 的 `Execute(begin, end)` 按批次范围结束遍历，环里不再写 Noop 终止命令，`CommandBufferQueue` 也没有 BatchTerminator 回调；
  - `GeometryService`：Owner（队列/环/CommandStream/Driver/单后端线程）、Init/Shutdown、句柄绑定、引用计数结果表和 tessellation 完成回调；
  - `GeometryTessellation`：`DiscretizationResult` 与 `BuildDiscretization` 从 FeatureEntity 搬到几何后端。
  - `GeometryQueries`：只读查询的纯几何实现（`GeometryQueries.h/.cpp`），Driver 命令和 service 的离线 fallback 共用；前端不直接调用 OCCT 算法。
- **迁移**：
  - `FeatureOps::Execute/BaseSolidShape`、`Feature::getWorldTopoShape/refineResultShape`、`FeatureBody::rebuildFeature`、`HelixTask`、`SketcherObj::makeDone`、`io_occ_step`、`FeatureEntity` 离散化请求全部改走几何命令；
  - Feature/SketcherObj 持有并绑定 GeometryHandle；命令只带句柄/值；
  - 后台 tessellation 命令只携带 OCCT `TopoDS_Shape` 句柄、entity tag 和 generation，完成后经 `OnGeometryTessellationReady` 交 JobSystem apply；不再有闭包捕获 `Feature*`/entity；
  - `FeatureComputeService` 文件已删除。
  - `SceneLock` 只保护 scene/ECS 和离散化 apply，不再向几何服务提供前台/后台门控；几何命令的唯一顺序来源是 FIFO 录制顺序。
  - 说明：实现中曾短时间用 primary/secondary 两条队列复刻旧 `FeatureComputeService` 的后台门控；确认 `BuildTessellation` 在没有线程分离时本来也是主线程串行几何逻辑的一部分后，已收敛为单条 FIFO 命令流。
- **查询/交互命令迁移（第二刀）**：
  - `Feature::getBaseTopoFaceShape(s)/getBaseTopoEdgeShape(s)`、`FeatureOps::ProfileFace`、`CTopoShape::GetTopoFace/Edge/Vertex` 改走后台查询命令；
  - TaskPanel 与选择/交互路径迁移：`FilletInteraction`、`ChamferInteraction`、`PadInteraction`、`LinearPatternTask`、`PolarPatternTask`、`RevolutionTask`、`SelectionTaskLauncher`、`SketchTaskDialog`、`ShapeHelper::getUpToFace`、`ThicknessTaskDialog`；基础体 `PrimitiveBox/Cone/Cylinder/Sphere` 的 OCCT 创建与变换、`exportFile` 的 STL/STEP 导出也走命令；
  - 这些 UI 文件里主线程只剩纯元数据（`ShapeType`/`isNull`）、gp 值类型构造、预览 shape 存储与 Feature/Sketcher 模型调用，不再执行 OCCT 算法；
  - `QueryFacePlane` 对非 face 的闭合边/线框 profile 仍走 `findPlane`（Pad 从闭合边生长）；`ComputeUpToFace` 保留原异常类型/文案，但只在后端持有 shape 副本（现在没有 UI 调用点，若以后接命名引用需补 element map 往返）；`RevolutionTask` 对一般曲线的轴改为中点切线（原实现漏了 0.5，属修正）。
- **S/R 结果句柄 + 非阻塞录制 API（第三刀）**：
  - `GeometryService` 所有结果型录制方法立即返回 `GeometryResultHandle`，不再在方法内部 `Wait`；`WaitResult`/`TryResult` 不释放调用方引用，`TakeResult`/`TakeOk`/`TakeShape` 显式等待并释放，`ReleaseResult` 归还引用；
  - 结果表改为引用计数：录制侧持有创建引用，消费前序结果的命令在录制时 `Retain`、Driver 读取后 `Release`；`TransformShape` 已改成接收前序 shape 结果句柄，`RequestTessellation(GeometryResultHandle, ...)`/`BuildTessellationFromResult` 支持由 tessellation 消费查询结果句柄，`ExportShape` 变成无结果句柄的异步执行命令；
  - 基础体改为 `MakeBox → TransformShape(handle)` 链式录制，`exportFile` 不再等待导出结果；其余旧调用点用显式 `Take*` 暂时保留同步行为（下一步 UI 异步化和所有权迁移会逐步移除这些显式等待）；
- **Feature 链 C 命令（第四刀）**：
  - Driver 命令：`ExecuteFeature`（只执行）、`RefineFeature`（只 refine）、`CommitFeature`（只 mark + commit 通知）、`ExecuteRefineCommitFeature`（execute → refine → commit）、`MakeDoneFeature`（refine → commit）、`RebuildDependents`（按主线程给出的有序 target 列表重建依赖，带条件结果句柄，父链失败则跳过）；
  - `FeatureOps` 组合层：`ExecuteCommand`/`RefineCommand`/`CommitCommand`/`ExecuteRefineCommitCommand`/`MakeDoneCommand`/`ExecuteAndMakeDoneCommand`/`RebuildDependentsCommand` 返回结果句柄；对应 bool 版本是显式同步桥（execute-only / execute+refine+commit / makeDone / execute+makeDone / rebuild-dependents）；
  - Commit 不再走 `Feature::ShapeCommitCallback` 与主线程回调：主线程录制 commit 命令时用 `FeatureEntity::PrepareCommit` 预留 entity tag + generation（generation 顺序等于录制/命令顺序）；几何后端 commit 命令把提交后的 shape 副本和 token 交给 `FeatureEntity::OnFeatureCommitted`，后者用 JobSystem apply job 在 `SceneLock` 下校验 generation 并录制 `BuildTessellation`。apply 侧不再读取 Feature shape，较旧 commit 的 job 会因 generation 不匹配被跳过，避免旧 shape 覆盖新结果；
  - 依赖重建由 `FeatureBody::getDependentsToRebuild()` 在主线程算出传递依赖顺序并准备 entity tag，再由 `RebuildDependents` 命令在几何线程逐个 execute/refine/commit；`FeatureBody::populateFeature`/`rebuildFeature` 与 `Feature::makeDone` 已改成命令记录/同步桥，不再有主线程递归 makeDone 和逐层等待；
  - 调用方迁移：文档读取、STEP 导入、DatumLine/DatumPlane/SketchTaskDialog 的提交改为 `FeatureOps::ExecuteAndMakeDone`；基础体和 ShapeHelper 恢复提交走 `Feature::makeDone`（refine+commit+依赖重建）；预览/取消/自适应重试仍只调用 execute-only 的 `FeatureOps::Execute`。
- **Feature/Sketcher 模型所有权（第五刀，第一段）**：
  - Feature 模型对象移到后端：`FeatureStore` 拥有 `Feature*`、分配 `FeatureHandle`；创建和销毁分别是 `CreateFeature`/`DestroyFeature` 命令，构造函数/析构函数在后端线程执行。`Feature` 构造函数不再绑定句柄或自动加入 FeatureBody；`GeometryBindings` 的 Feature 部分删除。
  - SketcherObj 随其 `SketcherFeature` 一起归后端所有（`shared_ptr` 在 SketcherFeature 内），创建/销毁都在后端；SketchHandle 的 bindings 表暂时保留给草图命令，等 Sketcher UI 迁到句柄后删除。
  - 前端核心数据改为句柄：`FeatureBody` 内部存 `FeatureHandle` 列表（`getFeatures()` 变成按需解析的兼容视图），`FeatureManager` 的 ECS 行存 `FeatureHandle`，`FeatureEntity` 通过句柄做身份/提交/销毁；`FeatureEntity::Destroy`/`ClearBody`、任务面板和树不再 `delete Feature*`，而是摘除场景/body 后发送 `DestroyFeature`。
  - 过渡访问桥：`GeometryService::FindFeature(handle)` 供仍直接读写参数的 FeatureOps/UI 和草图 UI 取借用指针；`FeatureOps` 的 197 个访问器和 UI/Sketcher 面板尚未改为句柄查询/更新命令，所以 Feature 链目前仍必须同步等待，且主线程不能与正在执行的后台命令并发访问模型（commit/tessellation 后台 job 不碰 Feature/Sketcher）。
  - 下一段：FeatureOps 参数/link 走句柄查询/更新命令、UI 改持 `FeatureHandle`；SketcherObjManager/草图工具改 `SketchHandle`；然后删掉借用桥和 Feature 链同步桥，Feature 链才真正非阻塞。
  - 验证：Release 构建、三单测、`3.moon`/`1.moon`/`helix.moon`/Feature3D STEP 文档/提前退出均通过，模型和拓扑节点显示正常（截图尺寸随窗口状态变化，不涉及几何缺失）。
- **Feature 参数命令（第五刀，第二段）**：
  - 纯模型参数访问器从 FeatureOps.cpp 抽到后端 `FeatureParameters`（`feature/FeatureParameters.h/.cpp`，由访问器表生成）；75 组 getter/setter 对覆盖 float 14、double 8、int 20、bool 12、`FVector3` 16、枚举 5（DatumPlaneMapMode/HelixMode/HelixAxisMode/PipeMode/PipeTransition）；
  - 新增命令 `GetFeatureFloat`/`SetFeatureFloat`、`GetFeatureDouble`/`SetFeatureDouble`、`GetFeatureInt`/`SetFeatureInt`、`GetFeatureBool`/`SetFeatureBool`、`GetFeatureVector`/`SetFeatureVector`；载荷只有 feature handle + property id + 值，后端解析 Feature 并通过属性表读写字段；枚举以 int 表项适配；
  - 新增前端 `FeatureRef`（`feature/FeatureRef.h`，只含 `FeatureHandle`）；上述访问器签名改为 `FeatureRef`，现有 UI 传 `Feature&`/`Feature*` 通过隐式转换继续编译，后续面板可直接持 `FeatureRef`/`FeatureHandle`；前端访问器录制命令并等待，文档读写/面板参数读写走命令而不是主线程解引用后端 Feature；
  - 仍是借用/直连的部分：Apply/UpToFace 操作（含 ExtrudeUpToFace 的 reference/names/setTarget）、LinearDirection 多参数、shape/pose/name/type/sketch 辅助函数，以及 UI 仍持 `Feature*`、直接调用 `Feature` 方法（如 subValues/referenceNames/getBaseFeature/makeDone）；这些未清掉前 Feature 链仍保持同步；
  - 参数访问器目前是同步等待（`TakeResult`），且与其它几何命令共用同一条 FIFO：UI 读取会排在 tessellation 之后。下一段 UI 改持句柄后，面板应改为读快照/缓存或用异步结果回调，避免滑动参数时被队列拖慢；
  - 验证：Release 构建、三单测、`3.moon`/`1.moon`/`helix.moon`/提前退出通过，无 unknown feature property/异常日志，截图正常；FeatureRef 版本回归同样通过。
- **Feature 几何/链接参数命令（第五刀，第三段）**：
  - gp 类型参数迁入后端表：`GetFeatureVec`/`SetFeatureVec`（ExtrudeDirection）、`GetFeatureAxis`/`SetFeatureAxis`（RevolveAxis/PolarAxis）、`GetFeaturePlane`/`SetFeaturePlane`（MirrorPlane）；轴/平面拆成 origin + direction/normal 值，前端重建 `gp_Ax1`/`gp_Ax2`；
  - link 参数迁入后端表：`GetFeatureLink`/`SetFeatureLink`（HelixAxisFeature/PipeSpine/ExtrudeUpToFaceFeature/Profile）、`GetFeatureLinks`/`SetFeatureLinks`（Originals/Sections），`GeometryResult` 增加 `features` 句柄列表；`FeatureLinks` 的 GetOriginals/SetOriginals/GetSections/SetSections/GetProfile/SetProfile 改为命令包装，link 数据不再由前端直接改字段；
  - 链接 getter 仍返回借用 `Feature*`（由后端句柄经 `FindFeature` 解析）以保持 UI 兼容；下一步 UI 持 `FeatureHandle`/`FeatureRef` 后改为直接传句柄；
  - 仍是借用/直连：`ExtrudeUpToFaceReference/Names`、`SetExtrudeUpToFaceTarget`、`ApplyExtrudeUpToFace`、`PolarApplySketchAxis`、`LinearApplySketchDirection`、`MirrorApplySketchPlane/PlaneFromFace`、`LinearDirection/SetLinearDirection`、shape/pose/name/type/sketch、base Feature 字段（subValues/referenceNames/baseFeature），以及 UI 直接 Feature 方法；SketcherObjManager/草图 UI 仍持借用指针；
  - 验证：Release 构建、三单测、`3.moon`/`1.moon`/`helix.moon`/提前退出通过，无 unknown property/invalid link 日志，截图正常。
- **base Feature 字段/类型查询 + UI 持 FeatureRef（第五刀，第四段）**：
  - 新增命令 `GetFeatureSubValues`/`SetFeatureSubValues`、`GetFeatureReferenceNames`/`SetFeatureReferenceNames`；`BaseFeature` 加入 link 表，经 `GetFeatureLink`/`SetFeatureLink` 读写；`GeometryResult` 增加 `text/strings/stringLists`；
  - `FeatureStore` 创建时记录不可变类型名；`GeometryService::FeatureType`/`FeatureOps::FeatureType`/`FeatureOps::IsType` 改为 store 元数据查询，不再解引用 Feature；`TaskViewWidget` 面板分派与文档 writer 也走该查询；
  - `FeatureRef` 增加过渡转换（`Resolve()` 经 `FindFeature` 借用、`Feature*`/`Feature&`/`->`/`*`），handle-only 的参数访问器不经过它；`FeatureRef` 只存句柄；
  - UI 持久字段改为 `FeatureRef`：`ShapeHelper`、`FeatureInteraction::GetFeature`、Pad/Fillet/Chamfer interaction 的 `m_feature`、DatumLine/DatumPlane/Helix/Loft/Pipe/Linear/Polar/Mirror/Revolution/Thickness/SketchTaskDialog 的 Internal feature 字段、FilletTask/ChamferTask 的 `feature()`；
  - 编辑器与 `MoonDocument` 中约 140 处 `getSubValues/setSubValues/getReferenceNames/setReferenceNames/getBaseFeature/setBaseFeature` 直连改为 `FeatureOps` 命令；文档读写和面板基础字段读写不再直接改后端 Feature；
  - 仍是借用/直连：OriginalsList 与 pattern originals/Loft backupSections 的 `vector<Feature*>`、树/属性/文档里的临时 `Feature*`、`FeatureBody::getFeatures()` 兼容视图、link getter 返回的借用指针、`FeatureEntity` 的 Feature&/Feature* 接口、shape/pose/name/tag/body/makeDone/execute/refine/getProfileFace 等直接 Feature 方法、Apply/UpToFace、SketcherObjManager/草图 UI；`FeatureRef::Resolve` 和这些未迁路径仍用 `FindFeature` 借用桥；
  - Feature 链仍同步：主线程仍有这些借用访问；下一步把 shape/name/tag/Apply 等命令化并把 Originals/link 列表、FeatureEntity、草图侧改为句柄，才能删掉借用桥与同步桥。
  - 验证：Release 构建、三单测、`3.moon`/`1.moon`/`helix.moon`/提前退出通过，无未知属性/无效链接/异常日志，截图正常。
- **Feature 侧收尾（第五刀第五段进行中，2026-12-18 接手）**：
  - 修复九个面板 Cancel 时直接 `delete Feature*` 的回退（绕过后端 `DestroyFeature`），统一走 `FeatureEntity::Destroy(FeatureRef)`；
  - 补齐 DatumLine/Thickness/Loft/Feature3D sourcePath/Linear 方向/ToolSubtractive 访问器，并新增 `Get/SetFeatureText`、`Get/SetFeatureStrings` 通用命令；
  - 新增 shape/pose 命令 `GetFeatureShape`、`SetFeatureShape`、`GetFeatureToolShape`、`GetFeaturePreviewShape`、`SetFeatureTransform`、`BuildFeatureTessellation`，以及 `SetExtrudeUpToFaceTarget`/`ApplyExtrudeUpToFace`/`PolarApplySketchAxis`/`LinearApplySketchDirection`/`MirrorApplySketchPlane`/`MirrorApplyPlaneFromFace`；
  - `FeatureOps` chain 函数改收 `FeatureRef`；`BaseFeature` 返回 `FeatureRef`；新增 `BaseWorldShape`/`BaseTopoFaceShape(s)`/`BaseTopoEdgeShape(s)`/`ToolShape`/`PreviewShape`/`Refine`/`FeatureSourcePath`；基础体改为 `SetFeatureShape`；
  - `FeatureEntity` 的 entity/commit/destroy/active/pose/discretization 接口改走 `FeatureRef`/`FeatureHandle`；`Create` 改收 handle + name/tag + body；新增 `SetEntityName/Tag` 与 `NameOf/TagOf`（ECS 行镜像）；姿态缓存由 `SetFeatureTransform` 命令写入后端，`SyncAllPoses` 只遍历 handle；
  - `RequestDiscretization` 发 `BuildFeatureTessellation` 命令，由后端读取 Feature shape，编辑器不再解引用 Feature；
  - 任务面板/Document 的 Thickness/DatumLine/Loft 等去除具体类 `dynamic_cast`，名称与 base shape 查询改走 `FeatureOps`；`MoonDocument` 的 source 属性读写改走 `FeatureSourcePath`；
  - 仍是借用/直连：`FeatureOfEntity`、`ViewTool::getSelectedFeature`、Originals/Sections/pattern 列表、部分 shape/sketch/preview 方法以及树/文档/FeatureBody 的局部 `Feature*`；`FeatureRef::Resolve`、`FindFeature` 和 Feature 链同步桥仍未删除。
  - 验证：Release 构建、三单测、`3.moon`/`1.moon`/`helix.moon`/提前退出通过；截图与日志无新增错误。
  - **继续迁移（第三轮）**：`FeatureLinks`/`FeatureOps` 的 link 与列表 API 全部改为 `FeatureRef`/`std::vector<FeatureRef>`；`FeatureOps::Create` 返回 `FeatureRef`；`FeatureBody` 公开 API 改为 handle（`addFeatureHandle`、`removeFeature(FeatureHandle)`、`populateFeature(FeatureRef)`、`getFeatureRefs`、`Containing`），删除 `getFeatures()` 与 Feature 的 `m_body`；`FeatureEntity::FeatureOfEntity`/`ViewTool` 选中接口改为 `FeatureRef`；树选择信号与 `kFeatureRole` 改为传/存 handle；`MoonDocument` 全部改用 `FeatureRef` 列表；`SketcherObjManager` 内部与查询接口改为 `FeatureRef`；新增 `GetFeatureToolShape`/`GetFeaturePreviewShape` 命令，`CTopoShape::GetShapeCopy()` 经 `GetFeatureShape` 取后端拷贝；删除 `FeatureRef` 的隐式 `Feature*`/`Feature&`/`->`/`*` 转换与 `FeatureManager` 的借用查找接口，只保留显式 `Resolve()`（草图辅助/离线兜底）。剩余借用集中在 `FeatureBody` 依赖图、草图 `SketcherObj*` 和 `Feature::execute` 内部；Feature 链同步桥因此仍保留。
  - **依赖图查询后端化（第四轮）**：新增 `QueryFeatureDependencies(FeatureHandle)`（直接依赖句柄）与 `QueryDependentFeatures(origin, candidates)`（一次命令返回传递依赖的候选，保持链顺序）；`FeatureStore` 记录 `Feature3D` 归属，新增 `GeometryService::IsFeature3D(FeatureHandle)` 元数据查询；`FeatureBody` 的 `getDependentsToRebuild`/`moveFeature`/`getLastBaseFeature`/`setBaseFeatureFor`/`removeFeature` 全部改走句柄与后端查询，删除 `FeatureBody.cpp` 的 `ResolveFeature`/`DependenciesOf(Feature*)`，该文件不再出现 `Feature*`；`FeatureOps::CollectDependentTargets` 直接使用句柄查询结果。当前唯一剩余的显式借用是草图辅助（`SketcherObjectOf`/`SketchObjectUnder` 返回 `SketcherObj*`）、草图外部几何的 `ResolveSubShapeRef` 主线程路径和离线 `ProfileFace` 兜底；由于草图工具/`SketchTaskDialog` 仍直接操作 `SketcherObj*` 而几何线程的 feature execute 也访问 sketch，Feature 链同步桥仍需保留到 sketch UI 改为 `SketchHandle`（M2）。
  - **SketchHandle 归后端（第五轮）**：`FeatureStore` 创建 `SketcherFeature` 时分配 `SketchHandle` 并维护 feature↔sketch 映射；删除过渡表 `GeometryBindings` 与 `GeometryService::BindSketch/UnbindSketch`，`BuildSketch` 经 `FeatureStore` 解析；新增 `ResolveFeatureSubShape` 命令供草图外部几何使用，`ProfileFace` 直接走 inline-safe 的 `QueryProfileFace`；`SketcherObjectOf`/`SketchObjectUnder` 改为 `FeatureStore` 查草图对象；删除 `FeatureRef::Resolve()` 与 `GeometryService::FindFeature()`。当前编辑器侧已无任何从 handle 解析借用 `Feature*` 的路径。剩余 M2 工作：草图 UI（`SketcherObjManager`/`SketchTaskDialog`/`SketcherObjWidget`/`ConstraintGroups`/绘制工具/`SketchPicking`/`SmartDimension`）仍直接操作借用 `SketcherObj*`，在 `SketchHandle` 服务接口完成前 Feature 链同步桥保留。
  - **草图 UI 会话身份（第六轮）**：`FeatureStore` 增加 `FindSketchHandle(FeatureHandle)`，`GeometryService` 增加 `SketchHandleOf`/`FindSketchObject(SketchHandle)`，`FeatureOps::SketchHandleOf(FeatureRef)`；`SketcherObjManager` 增加 `GetCurrentActiveSketchHandle()`/`GetLastSketchHandle()`；`SketchTaskDialog` 保存 `SketchHandle` 并统一经 `FindSketchObject(handle)` 访问草图对象；`SketcherObjWidget` 构造函数改为 `SketchHandle` 并暴露 `sketchHandle()`（内部仍缓存借用 `SketcherObj*`）。绘制工具/`ConstraintGroups`/`SketchPicking`/`SmartDimension`/`SketchToolbar` 仍通过 `GetCurrentActiveSketcherObj()` 取借用指针，草图几何/约束/求解仍在 UI 线程直接操作 `SketcherObj`，Feature 链同步桥原因不变。
  - **草图边界回正（第七轮）**：按用户澄清，草图重要的是最终 TopoShape，几何编辑/约束编辑/GCS 求解属于业务侧，不进入特征系统。`SketcherFeature` 不再持有 `SketcherObj`、不再重写 `execute()`；`SketcherObj` 由业务侧 `SketcherObjManager` 按 sketch feature handle 持有，`makeDone()` 在业务线程本地算形状。新增几何命令 `SetSketchResult(handle, shape, profileShape)`，业务侧 `SketcherObjManager::CommitFeatureShape` 在 `SketchTaskDialog::clickOk` / `MoonDocument::readBody` 推送最终形状；`FeatureBaseProfile::getProfileFace`、`PipeFeature::resolveProfileShape` 读取 `SketcherFeature::GetProfileShape()`。删除 `Feature::findBaseSketch`、`FeatureOps::SketcherObjectOf/SketchObjectUnder/SketchHandleOf`、`FeatureStore` sketch 映射、`GeometryService::FindSketchObject/SketchHandleOf/BuildSketch`、`GeometryDriver::ResolveSketch/BuildSketch`、`GeometryHandles::SketchHandle`；阵列/镜像的草图轴/方向/平面推导移到业务侧 `SketcherObjManager`，特征 execute 不再从草图重新读取。几何线程的 Feature execute 已不访问草图对象；FeatureOps 仍是同步 API，但同步原因不再是草图数据竞争。
  - **草图提交刷新依赖（第七轮补充）**：`SketchTaskDialog::clickOk` 在 `CommitFeatureShape` 之后、`ExecuteAndMakeDone` 之前调用 `SketcherObjManager::RefreshSketchDerivedFeatures(sketch)`，只更新 base sketch 指向该草图且轴/方向/平面类型仍为草图推导的 pattern/mirror 参数；随后草图 commit 的 `RebuildDependents` 使用新参数重算下游。编辑期间不推送、不重算，提交才更新。
  - **范围收窄与重试删除（第八轮）**：用户确认最终目标只把**特征系统计算**分离到几何线程；草图业务侧 OCCT（最终形状构建、offset/wire、外部几何投影/截面、`seekTrimPoints` 等）不迁入几何线程，留在草图业务侧。删除 `FilletInteraction::roundByCurrentRadius` / `ChamferInteraction::chamferByCurrentSize` 的自适应减半重试循环：预览只调用一次 `FeatureOps::Execute`，失败直接返回 false；不再做 feature-specific 重试命令，不再为这部分预留工作量。
  - **特征重算单向触发（第九轮）**：用户明确 UI 参数变化 → 特征重算是单向关系，UI 不需要等结果。`FeatureOps` 的 94 个纯参数 `void Set...` 改为录制后 `ReleaseResult`（fire-and-forget，FIFO 保证顺序），link/shape/name/tag 等语义 setter 保留同步。新增几何命令 `RecomputeFeature(handle, generation, execute?, candidates)`：几何线程一次完成根特征和所有传递依赖候选（execute 可选、refine、commit），每个提交通过 commit handler 送回形状，无结果句柄；`MakeDoneAsync`/`ExecuteAndMakeDoneAsync` 只录制这条命令并立即返回，`ShapeHelper`、DatumLine/DatumPlane/SketchTaskDialog OK、基础体创建改走它。commit handler 增加 FeatureHandle，依赖特征由后端按 handle 解析实体（entityTag=0）；generation 改为全局单调序号，一次重算的所有提交共享同一序号，apply 时按“大于等于当前”写回，晚到的旧提交/旧 tessellation 被丢弃。参数 getter、shape query/preview、link/shape/name setter、文档读取/STEP 导入仍同步等待。
  - **预览链路 S/R（第十轮）**：参数变化后的 `ShapeHelper::previewShape()` 不再 `Execute` + `PreviewShape` 同步等待，也不再在主线程拷贝 shape 后调 `discretizationShape()`；它只确保预览 entity/材质，然后由 `FeatureEntity::PreviewFeature` 录制 S/R 命令链：A=`ExecuteFeaturePreview(handle)` 返回结果句柄（结果 `shape` 为 feature 的 preview TopoShape，失败时 `ok=false`）；B=`RequestTessellation(A_handle, previewEntityTag, generation)` 由 Service 保留 A 句柄；几何线程执行 B 时读取 A 的结果，成功且带 shape 才离散化，并把来源 TopoShape 随 `DiscretizationResult` 交给 apply job 写回预览 entity 的 loose shape 和网格/拓扑。不再引入预览专用 handler。`DatumLineTask` 自定义预览改走同一入口，Fillet/Chamfer 预览删除了重复的同步 `FeatureOps::Execute`。剩余同步：参数 getter、shape query、link/shape/name setter、文档/STEP 读取、任务 Cancel 的 `FeatureOps::Execute`+`RefreshShapeDisplay` 恢复路径。
  - **UI 写入/取消路径去等待（第十一轮）**：上一轮保留的 13 个语义 setter 也改为 fire-and-forget（`SetFeatureName/Tag` 仍同步更新 ECS 行）；`FeatureOps` 中所有 `void Set...` 现在都不再 `TakeOk`。新增 `ExecuteAsync`/`RefineAsync`，DatumLine/DatumPlane/Helix/Loft/Pipe 的 Cancel 恢复和 `ShapeHelper::clearPreviewShape` 改为异步 execute/refine + 非阻塞 `RefreshShapeDisplay`；`FeatureOps::Execute`/`Refine` 在 UI 中已无同步调用。剩余同步 UI 读取：参数 getter（`TakeResult`）和 shape 查询（`TakeShape`/Base shape/up-to-face）。
  - **参数热路径读回去除（第十二轮）**：`FilletInteraction`/`ChamferInteraction` 拖动 radius/size 时不再 setter 后立即 getter 读回，改用本地计算值更新另一支手柄；`RevolutionTask` 缓存 angle/reverse/axisType/currentAxis，参数变化、`setAxis`/`setSketcherAxis`、箭头旋转回调都使用本地值，避免 setter 后同步 getter。面板初始化、选择处理和属性刷新仍有同步参数/shape 读取；下一步做参数快照/缓存或异步结果。
  - **拖动回调本地化（第十三轮）**：`FilletInteraction`/`ChamferInteraction` 增加 `m_radius`/`m_size` 本地副本，`GetRadius`/`GetSize`、`Begin`、预览阈值、`placeHandles`、构建/附着路径不再回读；FilletTask/ChamferTask 的 `refreshRadius`/`refreshSize` 回调不再调用 FeatureOps getter。`PadInteraction` 缓存 `ExtrudeType`/`ExtrudeDirType`，`GetNumber` 直接读手柄 length/angle，`GetChoice`、`SetVisible`、`syncHandleDirection` 使用本地值，ExtrudeTaskDialog 的拖动回调不再访问 FeatureOps getter。参数拖动主路径已无同步 getter 等待；剩余同步读取集中在面板初始化、引用/选择处理、shape 查询和文档/STEP 导入。
- **验证**：Release 构建、`scene_test`/`ecs2_test`/`moon_ecs_test`、`3.moon` 连续多次、`1.moon`/`6.moon`/`helix.moon`/`loft.moon`/提前退出、Feature3D 读取 STEP 文档，均通过且截图正常；另用临时自测 hook（验证成功后已移除）覆盖了 `MakeBox/MeasureShape/QuerySubShape/QueryFacePlane/QueryFaceNormal/QueryCurveAxis/QueryAdjacentFacesFromEdge/QueryDraggerPlacement/QueryContinuousEdges/ComputeUpToFace/TransformShape/QueryDistance/MakeCylinder/Sphere/Cone/ExportShape STL`，并用临时 S/R 自测验证了非阻塞录制、`TryResult`/`WaitResult`/`TakeResult`、输入句柄 `TransformShape` 的引用保留与释放。
- **参数快照与拾取引用化（第十四轮，2026-12-18）**：
  - 新增 `feature/FeatureSnapshot.h/.cpp`：`FeatureParameters::CaptureSnapshot` 捕获全部属性表、`subValues`/`referenceNames`、`hasShape`/`hasToolShape`；后端在参数 setter、apply/up-to-face、execute/preview、recompute/rebuild、shape/sketch 结果等命令后（完成 result 之前）调用 `FeatureSnapshotHandler`；`CreateFeature` 在 result 里带回初始快照。
  - 编辑器侧 `FeatureSnapshotStore` 以 handle 为键保存快照与待确认命令计数：`Seed`（Create）、`NotePending`（录制参数命令前）、`Apply`（几何线程 handler 在自身 mutex 下直接应用，按 revision 丢弃旧快照并递减 pending）、`Erase`（Destroy/ClearBody）；`GeometryService::GetFeature*` 在 `pending == 0` 时直接返回快照结果，否则保留原同步 Get 命令语义；所有参数 setter 改为 NotePending + 录制；`FeatureLinks` 的 3 个 setter 从 `TakeOk` 改为 fire-and-forget。`FeatureOps::Create` 安装初始快照；`FeatureEntity::PreviewFeature` 记录 execute pending；`FeatureEntity::Initialize` 注册快照 handler。
  - `GeometryResultTable` 增加通用完成通知钩子（`IsDone`/`SetCompletionHandler`），`GeometryService` 转发 `SetResultCompletionHandler`/`IsResultDone`。新增编辑器侧 `GeometryResultCallbacks` + `GeometryQuerySubscription`：接管 result 句柄，几何线程完成时经 Qt queued invocation 在编辑器线程（`MoonApplication::notify` 的 SceneLock 内）调用回调，支持取消与失败文案；回调异常在分发器内捕获记录。
  - 拾取改为**引用优先**：新增 `core/PickReference.h` 与 `ViewTool::getSelectedPickReference`（纯 ECS 查询，不取 shape）；`ShapeHelper::onSelectEdge/Face/Vertex`、`FeatureInteraction::Attach`、`TaskSession::Offer` 改收 `PickReference`；`ShapeHelper::onSelectAny`、`SelectionTaskLauncher` 不再调用 `getSelectedTopoShape`。`SelectionTaskLauncher` 对面拾取使用一条异步 `QueryFeatureReference(..., FacePlane)` 查询判断是否平面，带 pick generation 防止快速切换拾取/清空后的旧结果；Edge/Vertex 规则直接按引用类型处理。
  - 新增后端查询：`QueryFeatureReference(feature, reference, kind)`（Shape/Exists/FacePlane/FaceNormal/CurveAxis，复用 `ResolveSubShapeRef` 的名字解析）、`MirrorApplyPlaneFromReference(mirror, base, reference)`、`QueryEdgeDressupPlacement(feature)`（给出 base 对角线、最短选中边长度、第一条选中边两侧的面上的两个 dragger 落点；`GeometryResult` 增加 `points`/`directions`/`values` 复合字段）。`GeometryResult` 亦增加 `parameterSnapshot` 返回初始快照。
  - 已迁移的 UI 路径：`LinearPatternTask`/`PolarPatternTask`/`RevolutionTask`/`MirrorTask` 的拾取回调改为按引用异步查询后应用；`PadInteraction::Attach` 异步取拾取面平面；`FilletInteraction`/`ChamferInteraction` 的 Attach 与手柄放置改用 `QueryEdgeDressupPlacement`（task bar 的 `buildFeature` 仍有同步查询，见下）；`ShapeHelper::rollBackToBase` 与 `OriginalsList` 的 shape 判空改用快照 `hasShape`/`hasToolShape`（快照暂不可用时回退同步 getter）。
  - 验证：Release 构建、`scene_test`/`ecs2_test`/`moon_ecs_test`、`3.moon`/`1.moon`/`helix.moon`/提前退出 smoke 与截图均通过，日志无 `fatal`/`invalid feature`/`[Geometry]` 等关键字；未提交。
  - 仍待迁移：面板打开/编辑路径的同步 shape 查询（Pad task-bar/编辑路径的 `ProfileFace`+`QueryFacePlane/Normal`、Fillet/Chamfer `buildFeature` 的 base shape/边测量、Revolution 构造器的 `ProfileFace`+`QueryProfileCenter`、SketchTaskDialog 构造器的 `BaseTopoFaceShape`+`QueryFacePlane`、ThicknessTaskDialog 的一串 base/face/measure/edges/dragger 查询）、`ShapeHelper::getUpToFace`（当前无调用点）、`DrawSketchHandlerExternalGeometry::ResolveFeatureSubShape`、Primitive* 的 `TakeShape(TransformShape)`、`FeatureEntity::Destroy/ClearBody` 的 `DestroyFeature` TakeOk，以及参数读后写（setter 后立刻 getter）仍因 pending 回退到同步 Get 命令的设计性等待；`MoonDocument`/STEP 同步桥按 P1 处理。

第一阶段边界（下一刀继续）：

- Feature/Sketcher 对象已归后端（FeatureStore/所属 SketcherFeature）；FeatureBody 仍由编辑器拥有但只存句柄。75 组标量/向量/枚举属性、gp 轴/平面、主要 link、base Feature 字段（subValues/referenceNames/baseFeature）已走 `GetFeature*/SetFeature*` 命令，类型查询走 store 元数据；UI 持久字段（ShapeHelper/Interaction/TaskPanel Internal）已改持 `FeatureRef`。Apply/UpToFace、shape/pose/name/tag/body/sketch、Originals/Loft sections 列表、FeatureEntity 和草图 UI 仍通过 `FindFeature` 借用，SketcherObjManager 仍存借用 `Feature*`/`SketcherObj*`。
- 剩余主线程 OCCT 调用集中在草图交互：`DrawSketchHandlerOffset.cpp`（wire/offset 构造）、`DrawSketchHandlerExternalGeometry.cpp`（投影/截面）、`SketcherObj::seekTrimPoints`（Geom2d 投影）和调试工具 `TopoNameDebug.cpp`（附录 A）；下一步按同一命令集迁入。
- Feature 链命令已落地，但同步桥（`FeatureOps::ExecuteAndMakeDone`、`MakeDone`、`Feature::makeDone`、面板/文档调用点）仍会在主线程等链结束；原因是 FeatureOps/UI 仍通过借用指针直接访问后端拥有的 Feature/Sketcher 模型，主线程继续运行会与几何线程并发。需要先把参数/link 读写和 UI 状态改成句柄查询/更新命令，才能去掉同步桥。
- 仍留在主线程的依赖分支：Fillet/Chamfer 的自适应半径/尺寸重试循环（execute-only 结果决定参数回退和下一次录制）、ShapeHelper 预览（UI 需要预览 shape 才能显示）、文档打开的回调式同步返回。这些要么做成 feature-specific 的 C 命令，要么等 UI 改成完成回调驱动。
- 下一刀（第五刀第五段）：Originals/Loft sections 改 `FeatureRef` 列表、FeatureEntity/tree/document 句柄接口、shape/name/tag/Apply 命令化、SketcherObjManager/草图 UI 改 `SketchHandle`；然后删掉 `FindFeature` 借用桥、Sketch bindings 和 Feature 链同步桥，再处理剩余草图交互 OCCT 和自适应重试。
- 渲染仍用原有命令流；通用 `CircularBuffer`/`CommandBufferQueue` 暂由几何系统使用，渲染以后可迁移到同一套通用核心。

## 6. 风险与约束

| 风险 | 说明 | 方向性规避 |
|---|---|---|
| 把 CommandStream 当通用框架 | 抽出一个万能 CommandStream，结果又变成闭包/大而全 | 明确 CommandStream 系统具体；只共享环/队列/模板；每系统自己的 DriverAPI/CommandStream |
| Dispatcher/CommandStream 与具体 Driver 缠死 | 通用代码依赖具体 Driver 或命令集 | 用 `Driver` 基类/模板参数/每系统生成；Dispatcher 表由具体 Driver 填 |
| 只是换皮 | 命令载荷仍带闭包/裸指针 | 载荷只允许句柄 + 值/不可变描述；`CustomCommand` 仅逃生口 |
| 句柄失效/悬空 | 后端释放后前端仍引用，或旧命令指向复用槽位 | 句柄表 + 代际/age；后端校验；释放命令排在使用之后 |
| 顺序/依赖不清 | 多命令/多句柄靠时序猜测 | 同队列 FIFO、同句柄顺序；跨线程只走结果/消息，不阻塞 |
| 主线程等待/队列积压 | 长任务仍等待或后台命令堆积 | 请求/完成/fence；系统队列优先级/coalesce/取消；测量 |
| 死锁 | 主线程持 SceneLock 等系统；Driver 又取 SceneLock/等主线程 | Driver 不取 SceneLock/不等前端；apply 在系统外 |
| 过渡期双 OCCT 线程 | 旧 lambda service 与新 GeometryDriver 并存 | 同一时刻只保留一个 OCCT 后端；旧接口只做迁移/转发 |
| 数据所有权混乱 | Feature 模型、几何缓存、渲染资源跨线程直接共享 | 先定 Feature/几何/渲染边界；各自持有；跨边界句柄/消息 |
| 过度设计 | 先建通用调度/框架，拖慢几何落地 | 先通用环/队列 + 几何实现；渲染保持现状；公共模板等确有需要时再抽 |

## 7. 待拍板

第一刀已定的部分：

- 通用层边界：`CircularBuffer`/`CommandBufferQueue` 作为通用基础设施；`CommandBase`/`CommandStream`/`Dispatcher`/`Driver` 属于具体系统（几何按此实现）。
- 几何 Driver 职责：Feature/Sketcher 模型已归后端（FeatureStore/所属 SketcherFeature）；FeatureBody 存句柄；Driver 负责计算、结果和离散化。
- 命令集/句柄：第一批命令与 FeatureHandle/SketchHandle/GeometryResultHandle 已按上述落地。
- 只读查询/交互/基础体/导出：已按 `GeometryQueries` + Driver 查询命令迁入几何后端。
- 结果/同步：录制 API 立即返回结果句柄（S/R 非阻塞），需要值的调用方显式 `Wait/Take`；`BuildTessellation` 作为同一条 FIFO 中的命令录制、用完成回调 + JobSystem apply；当前无 shape 锁，也不再分 primary/secondary。
- Feature 链：execute/refine/commit 及依赖重建已是可组合命令；commit 通过几何线程回调 + JobSystem apply，不再有主线程 ShapeCommitCallback/递归 makeDone。
- Feature/Sketcher 所有权（第五刀第一段）：Feature 对象和 SketcherObj 已由后端拥有，创建/销毁走命令，FeatureHandle 由 FeatureStore 分配；FeatureBody/FeatureManager/FeatureEntity 改存句柄。FeatureOps/UI/草图 UI 仍借用指针，Feature 链仍同步等待，下一段迁移。
- Feature 参数命令（第五刀第二段）：75 组 float/double/int/bool/FVector3/枚举参数已迁到 `FeatureParameters` 表 + `GetFeature*/SetFeature*` 命令；UI 调用点未改，仍是 `Feature&` 包装取 handle。link/gp/Apply/shape/type/name、UI 句柄化与草图仍待迁移。
- Feature 几何/链接命令（第五刀第三段）：gp 轴/平面（4 组）和 link（HelixAxis/PipeSpine/ExtrudeUpToFace/Profile/Originals/Sections）已迁到 `GetFeatureVec/Axis/Plane/Link/Links` 命令；链接 getter 仍返回借用指针。Apply/UpToFace、shape/type/name/base 字段、UI 句柄化与草图仍待迁移。
- base 字段/类型/UI 持 FeatureRef（第五刀第四段）：`Get/SetFeatureSubValues`、`Get/SetFeatureReferenceNames`、`BaseFeature` link 命令完成；`FeatureStore` 记录类型，`IsType/FeatureType` 走元数据；`FeatureRef` 增加过渡借用转换；ShapeHelper/Interaction/TaskPanel 持久字段改持 `FeatureRef`，编辑器/文档基础字段读写走命令。shape/name/tag/Apply、Originals/Loft sections 列表、FeatureEntity 与草图仍待迁移。
- `FeatureComputeService`：已删除，由 `GeometryService` 取代。

1. **通用层边界**：除 `CircularBuffer`/`CommandBufferQueue` 外，哪些模板/工具要抽公共（命令头/执行游走、`ConcreteDispatcher`、句柄表、线程循环、完成/fence）？放哪里？
2. **Feature 链异步化下一步**：Feature/Sketch 所有权与句柄化、依赖查询已完成后端化，草图对象归业务侧、特征系统只收最终 TopoShape；剩下把 `FeatureOps`/UI 的同步等待改为结果句柄 + 完成回调，再删除同步桥。
3. **剩余特征系统主线程计算**：FeatureOps/TaskPanel/ShapeHelper 的同步等待异步化、Feature 链 commit/rebuild 与文档打开异步化；草图业务侧 OCCT 不在分离范围。
4. **异步与合并**：后台 tessellation 命令合并/取消、长重建异步化、哪些查询保留同步等待。
5. **渲染与通用层**：是否将渲染命令流也迁到 `Core::Command` 通用队列，以及是否抽共享的命令头/Dispatcher 模板。

## 8. 参考

### 本地 Filament（`D:\Project\C++\Qt-Filament`，commit `c097ab0`）

- `filament/filament/backend/include/private/backend/CircularBuffer.h`
- `filament/filament/backend/include/private/backend/CommandBufferQueue.h`
- `filament/filament/backend/include/private/backend/CommandStream.h`
- `filament/filament/backend/include/private/backend/Dispatcher.h`
- `filament/filament/backend/include/private/backend/Driver.h`
- `filament/filament/backend/include/private/backend/DriverAPI.inc`
- `filament/filament/backend/src/CommandStream.cpp`
- `filament/filament/backend/src/CommandBufferQueue.cpp`
- `filament/filament/backend/src/CommandStreamDispatcher.h`
- `filament/filament/backend/src/opengl/OpenGLDriver.cpp`（`getDispatcher`）
- `filament/filament/src/details/Engine.h/.cpp`（Owner：队列/流/Driver/线程）

### 仓库现有实现

- 通用命令基础设施：[CircularBuffer.h](../MoonRender/include/Core/Command/CircularBuffer.h)、[CommandBufferQueue.h](../MoonRender/include/Core/Command/CommandBufferQueue.h)（`src/Core/Command/` 为实现）
- 几何系统：[GeometryService.h](../Moon/core/geometry/GeometryService.h)、[GeometryDriver.h](../Moon/core/geometry/GeometryDriver.h)、[GeometryDriverAPI.inc](../Moon/core/geometry/GeometryDriverAPI.inc)、[GeometryDispatcher.h](../Moon/core/geometry/GeometryDispatcher.h)、[GeometryCommandStream.h](../Moon/core/geometry/GeometryCommandStream.h)、[GeometryTessellation.h](../Moon/core/geometry/GeometryTessellation.h)
- 只读查询实现：[GeometryQueries.h](../Moon/core/geometry/GeometryQueries.h)、[GeometryQueries.cpp](../Moon/core/geometry/GeometryQueries.cpp)
- 句柄/结果：[GeometryHandles.h](../Moon/core/geometry/GeometryHandles.h)、[GeometryBindings.h](../Moon/core/geometry/GeometryBindings.h)、[GeometryResults.h](../Moon/core/geometry/GeometryResults.h)
- 渲染现有命令流（未改）：[CircularBuffer.h](../MoonRender/include/Rendering/Backend/CircularBuffer.h)、[CommandBufferQueue.h](../MoonRender/include/Rendering/Backend/CommandBufferQueue.h)、[CommandStream.h](../MoonRender/include/Rendering/Backend/CommandStream.h)、[DriverAPI.inc](../MoonRender/include/Rendering/Backend/DriverAPI.inc)
- 渲染现有门面/执行器：[Driver.h](../MoonRender/include/Rendering/Context/Driver.h)、[OpenGLDriver.h](../MoonRender/include/Rendering/Backend/OpenGLDriver.h)

## 附录 A：主线程几何工作扫描（已完成/剩余）

已迁入几何后端（2026-12-17 第二刀）：

- `Moon/editor/UI/TaskPanel/`：`ShapeHelper.cpp`、`PadInteraction.cpp`、`FilletInteraction.cpp`、`ChamferInteraction.cpp`、`ThicknessTaskDialog.cpp`、`LinearPatternTask.cpp`、`PolarPatternTask.cpp`、`RevolutionTask.cpp`、`SelectionTaskLauncher.cpp`、`SketchTaskDialog.cpp`
- `Moon/core/component/CTopoShape.cpp` 的 `GetTopoFace/GetTopoEdge/GetTopoVertex`
- `Moon/Interactive/Widgets/Primitive{Box,Cone,Cylinder,Sphere}.cpp` 的 OCCT 创建/变换
- `Feature::getBaseTopo*Shape(s)`、`FeatureOps::ProfileFace`、`exportFile.cpp` 的导出

仍在主线程（下一步）：

- `Moon/Interactive/Widgets/DrawSketchHandlerOffset.cpp`：wire / offset 构造
- `Moon/Interactive/Widgets/DrawSketchHandlerExternalGeometry.cpp`：外部几何投影与截面
- `Moon/Sketcher/SketcherObj.cpp` 的 `seekTrimPoints`（Geom2d 投影）等在草图编辑路径上的 OCCT 调用
- `Moon/core/TopoNameDebug.cpp` 等调试/诊断工具
- 其它事件处理中直接出现的 `TopoDS_Shape`/`BRep*` 调用（继续按 grep 扫描）

> 范围更新（2026-12-18）：上面“仍在主线程”的草图业务侧 OCCT 调用不纳入几何线程分离范围，继续留在草图业务侧；分离目标只包含特征系统计算与 FeatureOps/UI 异步化。

不在本轮范围：草图约束求解（`Sketch::solve()`/planegcs 等）、BVH/路径追踪数据构建；它们不线程化，不纳入本轮设计/实现。草图中构建/偏移 OCCT 形状的部分仍属于几何命令集。

## 附录 B：`FeatureComputeService` 的移除与第一阶段边界

- 原 `FeatureComputeService`（单例 + 单 worker + lambda job 队列）已删除；由 `GeometryService`（同形态的 Owner，但命令由 DriverAPI/Dispatcher/CommandStream 构成）替代。
- 第一阶段 Feature/Sketcher/FeatureBody/文档模型仍由主线程拥有；`GeometryBindings` 让几何后端在前台命令中借用它们，命令和后台 tessellation 不携带 `Feature*`/`SketchObj*`。
- 下一阶段如果继续收拢所有权，应把 Feature/Sketcher 计算状态或形状所有权迁到几何后端，去掉前台借指针，并迁移附录 A 的剩余草图交互/调试 OCCT 调用。
