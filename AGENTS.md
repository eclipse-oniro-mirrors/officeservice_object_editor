# AGENTS.md — object_editor（对象编辑）

> 路径: `foundation/officeservice/object_editor` | 子系统: `officeservice` | SysCap: `SystemCapability.ContentEmbed.ObjectEditor` | 仅标准系统
>
> **维护规则**: 使用 agent 进行代码修改时，如新增代码结构或功能特性，必须同步更新本文档及 `docs/knowledge/` 下对应知识文档。
>
> 若子目录包含自己的 `AGENTS.md`，则该目录范围内的任务以子目录文档为准。

## 项目概要

**定位**: 对象编辑（OE）框架——嵌入式文档对象（OEID / OLE 复合格式）的注册、格式路由、会话建立与编辑回调；客户端 C API + OE Extension（type 511）+ 系统服务 SA 66528（`object_editor_service`）三层。

**构建与测试**（`./build.sh` 是 OpenHarmony 源码树顶层脚本，**不在本仓**；本仓检出路径必须为 `foundation/officeservice/object_editor`）：

```bash
# 从 OpenHarmony 源码树根执行，不是本仓：
./build.sh --product-name {product_name} --ccache --build-target object_editor
# 64 位 ARM：
./build.sh --product-name {product_name} --ccache --target-cpu arm64 --build-target object_editor
# 单个测试套（套名见 test/unittest/<module>/BUILD.gn）：
./build.sh --product-name {product_name} --build-target object_editor_client_test
```

测试布局：40 个 `ohos_unittest`（`test/unittest/<module>/`）+ 18 个 proxy fuzzer（`test/fuzztest/`）+ mock 体系（`test/mock/`）。**代码结构、构建目标清单、特性开关、服务身份、测试体系细节与参考文档**: 见 [架构设计及约束](docs/knowledge/architecture.md)。

## 知识路由

| 问题 | 先读 |
|---|---|
| 术语语义（OE / OEID / 会话 / diversion 等） | [术语表](docs/knowledge/glossary.md) |
| 业务定位、职责边界、输入输出与协作服务 | [业务背景](docs/knowledge/business-context.md) |
| 架构分层、代码结构、构建目标、服务身份、测试体系 | [架构设计及约束](docs/knowledge/architecture.md) |
| 修改代码前的 IPC/并发/生命周期/安全/格式约束 | [编码铁律](docs/knowledge/coding-standards.md) |
| 宪法条目的完整论据、锁序链与已知边界 | [宪法全文](docs/knowledge/constitution.md) |
| 三条 IPC 通道（Manager 9 命令 / Extension 7 命令 / Callback 4 命令） | `interfaces/innerkits/include/iobject_editor_manager.h` → `object_editor_manager_stub.cpp`（手写分发表） |
| 会话建立全流程（StartWork → SA 路由 → AMS 拉起 → Initial） | `client/src/object_editor_client.cpp` → `system_ability/src/object_editor_manager_system_ability.cpp` |
| StartUIAbility 校验（extensionToken/clientPid/存活连接匹配） | `object_editor_manager_system_ability.cpp`（StartUIAbility）→ `object_editor_connection.cpp`（`clientPid_`，DoConnect 记录） |
| 格式选择策略（默认应用/最新注册/diversion/通用包） | `GetObjectEditorFormat` + `HandleDefaultAppFormatPolicy`（`object_editor_manager_system_ability.cpp`） |
| 注册数据入库与 BMS 事件 | `database/src/object_editor_manager_database.cpp` → `object_editor_manager_utils.cpp`（`content_embed_config` 解析） |
| CFB 复合文档读写 | `document/src/storage.cpp`（`StorageIO::Load/Flush`）→ `dirtree.cpp` → `stream.cpp` |
| 共享 `Stream` 并发与所有权（`streamMutex_`/`Close`/`shared_ptr`） | `document/src/stream.cpp` → `document/src/pole.cpp`（`GetStream`/`DeleteEntry`/`~Storage`） |
| `StreamImpl::entry_` 读取与 `DirTree`/`ExtendEntry` 写入的锁对称 | `document/src/stream.cpp`（`entry_` 解引用全程持 `ioMutex_`）→ `document/src/storage.cpp`（`ExtendEntry`） |
| OEID 存储与序列化 | `document/src/object_editor_document.cpp`（`FlushOEid`）→ `document/src/utils.cpp` |
| Extension 生命周期与回调 | `frameworks/kits/extension/src/object_editor_extension.cpp` → `object_editor_extension_connect_stub.cpp`（OnConnect 交付的转发层，宪法 25）→ `extension_ability/src/object_editor_extension_stub.cpp` |
| 客户端回调分发与销毁竞态 | `client/src/object_editor_client_callback.cpp`（`DispatchFlagGuard`）→ `object_editor_extension_death_recipient.cpp`（`ExtensionDeathCtx`） |
| Extension 生命周期与回调 | `frameworks/kits/extension/src/object_editor_extension.cpp` → `extension_ability/src/object_editor_extension_stub.cpp` |
| 客户端回调分发与销毁竞态 | `client/src/object_editor_client_callback.cpp`（`DispatchFlagGuard`）→ `object_editor_extension_death_recipient.cpp`（`ExtensionDeathCtx`） |
| 空闲回收（Extension 20s / SA 600s） | `system_ability/src/object_editor_connection.cpp` → `object_editor_manager_system_ability.cpp`（`TimerThreadStopSA`） |
| Extension 连接建立与并发复用 | `object_editor_manager_system_ability.cpp`（`ConnectObjectEditorExtAbility`，`connectMutex_`）→ `object_editor_connection.cpp`（`StartConnect/DoConnect`） |
| 错误码 | `interfaces/kits/c/content_embed_common.h`（对外）+ `object_editor_err_code.h`（内部四族）+ `frameworks/ndk/src/object_editor_native_common.cpp`（映射表） |
| 权限/限流/调用方校验 | `object_editor_manager_system_ability.cpp`（`CallbackEnter`）+ `utils/src/object_editor_permission_utils.cpp` |
| DLP 拦截 | `common/src/object_editor_config.cpp`（唯一消费点，fail-closed） |
| 快照传递机制 | `frameworks/ndk/src/object_editor_proxy_capi.cpp`（GetSnapshot）+ `extension_capi.cpp`（SetSnapshot，PNG 走文件不走 parcel） |
| mock 体系 | `test/mock/`（链接期符号抢占 + gmock + `stub.h` 二进制补桩三种机制） |

**按任务类型定位**:

| 任务 | 起点 |
|---|---|
| 新增/修改 IPC 命令 | `iobject_editor_manager.h`（枚举+接口）→ stub → proxy → SA 实现（4 处同步，见宪法 1） |
| 新增 OE 服务端格式支持 | `content_embed_config.json` 字段 → `object_editor_manager_utils.cpp`（解析）→ RDB 表 |
| 修改复合文件格式行为 | `document/src/storage.cpp`（Flush 写序）→ 对应测试套 `test/unittest/document/` |
| 修复会话/回调竞态 | `client/src/object_editor_client_callback.cpp` → `object_editor_client.cpp`（`PrepareForDestroy`）→ `client/src/object_editor_extension_death_recipient.cpp`（死亡通知） |
| 调整生命周期/空闲策略 | `object_editor_connection.cpp`（20s）+ `object_editor_manager_system_ability.cpp`（600s） |
| 修复连接池并发/重复连接 | `system_ability/src/object_editor_manager_system_ability.cpp`（`ConnectObjectEditorExtAbility`） |
| 修复流/目录树并发（`entry_` 字段竞态） | `document/src/stream.cpp`（`StreamImpl` 读锁对称） |
| 新增 NDK C API | `interfaces/kits/c/` 头 → `frameworks/ndk/src/*_capi.cpp` → fuzzer（`test/fuzztest/frameworks/ndk/proxy/`） |

阅读路径：先查[术语表](docs/knowledge/glossary.md)统一语义，再读[业务背景](docs/knowledge/business-context.md)与[架构](docs/knowledge/architecture.md)定位模块，最后沿文中源码路径深入；修改实现前核对[编码铁律](docs/knowledge/coding-standards.md)。上述知识用于导航，具体行为仍需结合当前源码与实际配置确认。

**编辑任何文件前，先声明**: (1) 任务类别、(2) 已读文档（本文 + docs/knowledge 对应篇）、(3) 适用约束（项目宪法条目编号）。

## 项目宪法（专家约束）
> 条目编号全仓多处按编号引用（coding-standards、提交信息等），只追加、禁止重排；本表为压缩后的强制规则，完整论据、锁序细节与已知边界见 [宪法全文](docs/knowledge/constitution.md)。

1. **IPC 面四处同步**: `.idl` 无 GN 目标引用、stub/proxy 全手写——改 Manager IPC 面须同步 `iobject_editor_manager.h`（接口+`IObjectEditorManagerIpcCode`）、`object_editor_manager_stub.cpp`、`object_editor_manager_proxy.cpp`、SA 实现；Extension/Callback 通道同理。
2. **IPC 命令只追加**: 新命令追加到 `IPC_CODE_END` 前，禁止重排/删除既有枚举。
3. **接口令牌与命令校验前置**: proxy 一律 `WriteInterfaceToken`+`TF_SYNC`；stub 先校验 descriptor 与 code 范围再解 parcel；Extension 侧新命令必须校验 `GetCallingUid()==OESA_UID(7061)` 或 `callerTokenId`。
4. **回调锁外执行**: `callbackMutex_` 锁内只取指针/查表/置 `DispatchFlagGuard`；用户 C 回调锁外执行；回调内禁止调用会获取该锁的 API。
5. **禁止 detach 线程**: 新增长生命周期线程必须可 join；`TimerThreadStopSA` 的 detach+捕获 this 是已知缺陷，禁止复制。
6. **销毁顺序**: 持客户端指针的 death recipient 先 `RemoveDeathRecipient` 再销毁对象；`PrepareForDestroy` 分发中拒绝销毁的语义必须保留。
7. **OEID 字段语义**: OEID = 根目录项 CLSID（`DirTree` index 0），与 `Storage::Clsid()`（文件头 CLSID）不同字段，禁止混用；GUID 序列化按前 3 组小端反转。
8. **Flush 事务写序**: 目录树 → MiniFAT → FAT → DIFAT → Header 最后；失败仅回滚内存，序列中禁止插入落盘步骤；`RebuildAndFlush` 的验证步骤不可省略。
9. **DLP fail-closed**: DLP 查询失败一律按"在沙箱"处理。
10. **安全前置**: 服务端处理文件路径前必须 `SystemUtils::ValidateAndNormalizePath`；后缀过 `IsValidFileExt`；新 IPC 命令接入 `CallbackEnter` 权限矩阵与 50 req/s 限流；注册来源保持 `REGISTER_OBJECTEDITOR_EXTENSION` 准入校验。
11. **错误码转换**: 内部四族跨层必须经 `ConvertErrorToCode`/`ValidateErrorCode` 转 `CE_ERR_*`；禁止给 `SA_CONNECT_LIMIT_EXCEED` 叠加新语义。
12. **安全构建配置**: 生产库保持 `branch_protector_ret = "pac_ret"` + `sanitize { cfi; cfi_cross_dso }`，豁免需具体理由；DLP 代码必须 `#ifdef WITH_DLP` 包裹。
13. **禁止魔数**: 复用既有命名常量，新增数值常量一律命名定义。
14. **修改业务实现必须运行受影响测试套**（`test/unittest/<module>/` 对应 `ohos_unittest` target）；报告完成前给出已验证/未验证清单。
15. **StreamImpl 并发纪律**: 可变状态全部由 `streamMutex_`（recursive）保护、公有方法全程持锁并检查 `closed_`；锁序单向 `Storage::mutex_ → streamMutex_ → StorageIO::ioMutex_`；`DeleteEntry`/`~Storage` 放弃流所有权前必须先 `Close()`；`GetStream(reuse=true)` 不得复用已关闭流。
16. **Extension `objects` map 原子性**: 存在性检查+插入必须在同一 `objectsMutex` 临界区（`CreateObject` 锁外构造完对象再进单临界区）；回滚 erase 必须校验 `iter->second == object` 身份；onAttach/onDetach 锁外调用。
17. **SA 代理锁纪律**: `oeSAProxy_`/`deathRecipient_` 只在 `proxyMutex_` 下访问；`GetObjectEditorProxy` 无自锁（调用方必须持锁）；`LoadSystemAbilitySuccess` 先 `proxyMutex_` 发布、再 `loadMutex_` 置状态 + `notify_all`；`GetIObjectEditorManager` 禁止持 `proxyMutex_` 跨 samgr 调用与等待；`proxyMutex_` 与 `loadMutex_` 禁止嵌套。
18. **SA 状态监听器锁纪律**: `saStatusListener_` 只在 `listenerMutex_` 下访问（判空+赋值必须原子）；`listenerMutex_` 禁止与 `proxyMutex_` 嵌套，`SubscribeSystemAbility` 在 `proxyMutex_` 临界区外调用；锁链单向 listener `mutex_` → `proxyMutex_` → `listenerMutex_`。
19. **Extension 死亡通知调度纪律**: `OnRemoteDied` 解引用 `proxy_` 前必须在共享 `ExtensionDeathCtx` 内完成快照+`dispatchCount++`；用户回调与 IPC 锁外执行；销毁先过 `PrepareExtensionDeathCtxForDestroy`——`dispatchCount>0` 一律拒绝（禁止用等待），协调状态禁止只挂 `proxy->deathRecipient` 字段；`extensionDeathCtxMutex_ → ctx->mutex` 是唯一允许嵌套方向。
20. **SA 连接池 check-then-insert 原子性**: `CheckConnectionLimit` 查表 → `StartConnect` → `connectionMap_` 插入必须在同一 `connectMutex_` 临界区（锁序 `connectMutex_ → connectionMapMutex_`）；`connectionMapMutex_` 禁止跨 binder 等待持有；`StopObjectEditorExtension` 持 map 锁调 `StopConnect()` 属既有现状，禁止扩大到新代码。
21. **Extension 回调族字段读取锁对称**: `CallbackToOn*` 读 `object->clientCb`/`document` 前必须持 `objectsMutex` 拷快照，锁外调用 binder 回调；`CallbackToOnExtensionStopped` 的 map 快照与各对象 `clientCb` 拷贝同一临界区；入口对 `clientCb` 的前置纯空比较除外。
22. **StreamImpl entry_ 读取锁对称**: 解引用 `entry_` 的一切公有路径必须在 `streamMutex_` 之外全程同时持 `StorageIO::ioMutex_`，临界区覆盖整段决策（禁止只锁快照片段）；持 `ioMutex_` 期间禁止反向获取 `streamMutex_`/`Storage::mutex_`。
23. **CallbackToOnUpdate 句柄生命周期 pin**: 先扫描 `objects` map、命中后 pin `objectRef`（`shared_ptr` 局部）才允许读 `clientCb`/`document`，`objectRef` 活过整个 `OnUpdate` 调用；扫描 miss 必须告警拒绝且禁止解引用 `object`；字段读与 map 扫描同一 `objectsMutex` 临界区、binder 回调锁外。
24. **Stream 共享所有权**: `GetStream` 返回 `shared_ptr`；`DeleteEntry`/`~Storage` 只 `Close()` 并放弃自身引用，调用方持有的副本使已关闭流存活并快速失败；禁止把流所有权回收为独占、禁止缓存裸 `Stream*`。
25. **数据库 store_ 快照纪律**: `store_` 只在 `storeMutex_`（叶子锁）下读改，读侧经 `SnapshotStore()` 拷 `shared_ptr` 副本；流程入口取一次快照并显式传参，禁止辅助函数直读 `store_`；锁内禁 RDB/IPC 调用；`OpenDb` 先局部建表验证再发布。
26. **FileWatcher 线程回收纪律**: `threadCreated_` 只能在 `pthread_create` 成功后同一 `mutex_` 临界区内置位；`Stop` 锁内 `ClaimJoinTask()` 原子领取 join 任务、join 一律锁外；`running_` 重武装只能在 create 临界区内 join 完成之后；`Start` 持 `starting_` 单飞闩锁、fd 设置成功后才领取残留 tid。
27. **DirTree current_ 游标纪律**: 禁止多步游标复合操作（步骤间 `current_` 无保护）；按路径列举一律 `ListEntriesAt(path, result)`，相对路径锚定根。
28. **Proxy 回调字段锁纪律**: proxy 四个回调字段的读写必须在 `callbackMutex_` 下（经 `AcquireCallbackLock()` 短临界区）；死亡分发两锁独立短临界区、错误回调两锁外；禁止持 `callbackMutex_` 调用任何用户回调。
29. **Extension object 级回调字段锁纪律**: object 级回调字段写入必须经 `SetObjectCallbackLocked`（`objectsMutex` 短临界区）；读取必须在锁内拷局部快照、锁外只调用快照，禁止释放锁后重读字段再调用；回调一律锁外执行。
30. **object 级回调全字段锁覆盖**: 宪法 30 的纪律覆盖全部五个回调字段；`GetExtensionEditStatus` 的 map 级快照必须同时携带 `shared_ptr` 与函数指针；新增字段/读取点必须同构处理，新 Register 的公开头文件同步声明线程安全契约。
31. **Connection 定时器线程事务原子性**: `timerRunning_` CAS → join → `timerThread_` move 赋值整段（含析构 join）必须持 `mutexTimerRunning_`；锁内 notify 必须配 `cvTimer_` 自身的 `mutexTimer_`；锁序单向 `extensionProxyMutex_ → mutexTimerRunning_ → mutexTimer_`。
32. **Package watcher 回调锁外纪律**: `OnWatchedFileChanged` 在 `mutex_` 内只做 `packageData_`/`document_`/`clientCb_` 快照，`SaveData`/`LoadFromFile`/`OnUpdate` 必须锁外；`DoEdit` 的 `OpenFile` 同样锁外（锁内快照 `fileUri`）；`packageData_` 为 `shared_ptr`；Close/析构保持"锁内置空 `watcher_` → 锁外 `Stop()` join → 再销毁成员"顺序。
33. **SA 空闲退出定时器纪律**: `ResetStopSATimer` 的 notify 分支必须在 `mutexTimer_` 临界区内 store predicate + notify；锁序 `mutexCallback_ → mutexTimer_` 单向；`TimerThreadStopSA` 调 `UnloadSystemAbility` 前必须先释放 `mutexTimer_`。

## Git 提交规则

- **需用户批准**：`git commit` 前先询问；批准后使用 `git commit -s`。
- **Angular 格式**：`type(scope): subject`（feat/fix/docs/style/refactor/test/chore）。
- **共同署名**：每个提交信息追加 `Co-Authored-By: Agent`。

**完成标准**: 报告完成前：(1) 展示编译退出码 0（或说明未编译及原因）；(2) 展示受影响的 `object_editor_*_test` 套通过（或说明未运行）；(3) 若改了 IPC/错误码/DFX 路径，核对宪法 1/2/11 条同步情况；(4) 无法运行验证时，明确列出已验证/未验证项与残留风险。
