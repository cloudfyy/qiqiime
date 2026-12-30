# TODO

## 词典管理待办（2026-11-29）

- [x] **用户词条导入来源记录与管理（第一阶段）。**
  同一用户词库内以原始文件名（忽略大小写）和规范化有效词条 SHA-256 识别重复导入，
  稳定来源 ID 与显示名称分离；目录、BOM、换行和注释不影响匹配，同码词条顺序仍参与指纹。
  来源及编码/原词条关联保存于同目录独立 `user_dict.qsrc`，与主词库共用写锁并分别原子替换，完整备份及合并/覆盖恢复保留独立来源条目；
  既有、来源未知和手工更改的词条受保护，外部改写时保守处理，不回溯猜测历史来源。
  管理窗口支持查看、改名、仅移除来源记录，以及保留草稿/选择的主题、字号和 DPI 更新。
  普通文本导出不携带来源；不迁移旧嵌入注释格式，旧版没有侧车文件时保留词条并视为来源未知。
  Settings 的替换系统主词库是外部只读引用，不合并到用户词库，因此不使用 `.qsrc` 导入来源。

- [x] <a id="dict-import-source-removal"></a> **按导入来源删除用户词库数据。**
  复用第一阶段的来源记录及“编码 + 原词条”关联；
  同一词条可属于多个来源，导入前已有、手工更改或明确保留的词条不被连带删除。
  在现有管理入口提供按来源删词，执行前说明实际删除和保留的数量；
  仅移除目标来源独占的词条，不修改系统词库或其他来源。
  复用已实现的写锁、元数据校验、跨进程同步和完整备份；
  历史无来源记录的数据标为“来源未知”，不猜测归属或按原文件匹配自动清理。
  覆盖跨库重复、重复导入、手工编辑、写入失败/中断、并发修改及备份恢复；
  来源窗口新增独立删词入口，保留原有“仅移除来源记录”行为。预览凭据绑定
  规范化词库路径、稳定来源 ID、完整来源关联和保护状态，写锁内复算；有变化
  返回真实 `ERROR_REVISION_MISMATCH`，不按旧预览删词。生产默认用户词库经
  Broker 执行；写入/发布失败不宣称成功，刷新实际数据并提示可能已部分更新。
  x64/x86 的来源删除/双语确认、词典管理、引擎、跨进程同步、Broker Store
  和数据协议回归已通过；覆盖最后一个共享来源、跨库复制、只读主文件/元数据、
  部分写入后恢复、外部改写及 ZIP 合并/覆盖恢复。

- [x] <a id="dict-legacy-zip-batching"></a> **旧版无来源元数据 ZIP 的用户词条批量恢复。**
  复用既有批量写锁、持久化及同步发布，覆盖本地与 Broker 合并/覆盖，
  通常不再逐条重写词库或发送请求。保留置顶/屏蔽顺序、重合词条保护及屏蔽后的来源关联清理；
  Broker 合并在任何写入前做真实编码预检，协议上限不支持整批时明确记录并沿用
  旧逐条兼容通路；覆盖超长词条的部分失败及超出批量报文的有效大备份，不引入新限制。
  失败仍报告真实 HRESULT、整批词条失败数和可能的部分写入，刷新实际数据后可显式重试。
  x64/x86 的恢复、来源删除、跨 runtime 刷新、元数据失败/恢复及相关引擎、
  同步、Broker、设置传输回归通过；词典管理测试同时隔离桌面 TSF 配置通知。
  同一 8 条合成旧 ZIP、每架构前后各 360 样本，P95 从约 450/574 ms
  降至 136/146 ms（x64/x86）。共享机器与私有注册表路由的观测值不是生产延迟保证；
  复测沿用[现有基线](dev.md#tool-and-input-memory-performance-baselines)，保留优化前报告。

- [x] **卸载词库时删除导入来源信息。**
  卸载不增加第三个选项：选择“删除当前用户词典数据”时，同时删除默认
  `user_dict.qsrc`、用户词库、词频、已知编译缓存及同步文件。
  默认保留词库时保留 `.qsrc`；仍不删除外部自定义词库、导出、备份或其他未知文件。
  复用现有隔离清理 fixture，验证四种选项组合、外部文件保留及重复执行。
  MSI 与 ZIP 清理统一覆盖已知缓存、旧版词频及其同步目录、备份恢复生成的受管主词库；
  诊断报告及未知文件保留。

- [ ] <a id="dict-shared-primary-optimization"></a> **主词库共享快照审计。**
  已将替换系统主词库抽象为独立只读 `primary_dict.qdict.sync` 通道，
  与用户词库复用目录 ACL、Broker 发布、版本化 snapshot/journal 和只读读取；
  两者数据适配器分开：用户词条可增量修改，主词库只整份替换。
  2026-12-12 用户实测：UWP `com`（`lpacCom`）和 `reg`（`registryRead`）
  可读取已发布的主词库快照，`zero` 不能读取共享快照，符合零能力宿主使用内置词库
  的预期。当时仅验证了基础读取分流。后续保存复测曾遇到配置已写入、快照发布返回
  `0x800706BE`；
  同期 Broker 在通知过程中激活了安装的 IME，随后在 `qiqiime.dll` 中崩溃。
  改为不激活 TIP 的通知后，新日志中 Broker 未再崩溃，但创建同步通道返回
  `0x80070005`。通道 ACL 改为显式授权当前用户 SID，避免提权进程的默认文件
  所有者变化导致普通 Broker 无权访问；已有 journal 在读取前按写锁修复 DACL，
  不删除或重置不可读数据。后续一次保存及发布均成功；`reg` 在第一次修订找不到
  目录，收到只新增目录的第二次修订后未重读。现独立绑定后发的目录，下一次
  开始输入时读快照，不打断已有组合。该次 `com` 的 DCOM 本地激活另被系统拒绝，
  未拿到新版配置；按[包级权限诊断](uwp.md#deployment-and-permissions)单独排查。
  2026-12-13 用户实测：UWP `reg` 已能收到更新后的自定义主词库。
  重装 MSI 后，`com` 测试包先前手工添加的 AppID 和文件权限条目均已不在。
  快照发布到修订 846 时，`com` 仍停在 844；Windows 再次记录 Broker 本地激活被拒绝。
  恢复包级授权后，该机器上仅重启 Broker 无效，注销重登后探针一度读到修订 848，
  但权限条目仍在时又出现本地激活拒绝。完整复测中，设置保存至修订 853，快照发布至
  854，VS Code 已应用 854；`com` 收到两次 TSF 通知，五次刷新均返回 `0x80070005`，
  仍停在 848。发布后独立探针也在创建 Broker 时失败，对应 Windows DCOM 10016。
  拒绝首次恢复的时间与另一 Broker 实例启动相邻，尚未证实是交接所致。
  已修正 Broker 的 COM 初始化，显式传入 AppID；独立进程验证旧传参读取了机器默认
  访问策略，修正后按 AppID 读取认证级别和访问权限，未改变 DCOM 权限条目。
  安装包含修复的版本并重启后，系统自动启动的 Broker 已运行，`com` 启动探针仍被拒绝
  本地激活，说明桌面交接不是复现的必要条件。重装已移除手工包级权限；当前宿主令牌的
  静态 `AccessCheck` 仍通过 AppID 和机器级 ACL，不能替代实际激活结果。
  恢复包级授权后，`com` 首次启动 Broker 时成功读取修订 858；换成另一 PID 后，同一
  `com` 进程在本地激活时报 `0x80070005`，包级授权仍在。后一个 Broker 的完整性为
  Medium（8192），但 `TokenElevation` 为真，且父进程是已提升的 Windows Terminal。
  随后的未提升对照中，`com` 通过 DCOM 启动 Low Broker 并读到修订 860；普通打开
  Settings 后 PID 不变，探针仍成功。保存时 Settings 直接启动未提升的 Medium Broker，
  发布成功至修订 862，但同一 `com` 进程随后在创建 Broker 时返回 `0x80070005`，
  对应新的 Windows DCOM 10016；包级授权未变。管理员提升不是复现的必要条件。
  相同授权下，从普通 Settings 首次读取时由 DCOM 启动的未提升 Medium Broker
  也复现了本地激活拒绝；绕开交接的直接启动仍不能解决。该结论限于实测 Windows
  11 `26300.10188` 和当前 Broker 注册，不能单凭结果确定 Windows 内部拒绝规则。
  [独立 COM 激活夹具](../tests/hosts/uwp/README.md#standalone-lowmedium-com-activation-test)
  已复现：保持独立测试 AppID 和包级授权不变，UWP 可激活和读取未提升的 Low
  服务（4096）；切到未提升的 Medium 服务（8192）后，桌面仍可读取同一进程，
  UWP 的 `CoCreateInstance` 返回 `0x80070005`，对应测试 CLSID 的 Windows 10016
  本地激活拒绝，未调用 `IStream::Read`。复现不依赖正式 Broker、词库或自定义代理。
  `lpacCom` 配置读取改走独立的 Low COM 入口；它和桌面写入端点共享同一正式存储与
  x64/x86 代理，但各自有 CLSID、AppID 和生命周期。2026-12-13 用户用本地 x64
  `1.5.0` MSI 和新版 `com` 宿主验收通过：启动探针读取成功；桌面保存并发布后，
  同一个 Low 进程读到新修订，下一次组词使用自定义主词库；仅停止 Low 后，`com`
  能在 Medium PID 不变的情况下启动新的 Low 进程并读取最新修订。
  同一来源文件重复发布尚未单独记录；本次不新增 Low 到 Medium 的写入转发，
  UWP 持久写入单独验收。
  卸载只删除受管快照，不删除外部原文件。

- [x] <a id="common-module-boundaries"></a> **拆分 `common`，先建立依赖边界再移动目录。**
  保留一份配置字段定义，先分出 `qiqi_win`、`qiqi_log`、`qiqi_ui` 和
  `qiqi_cfgmodel`；再拆配置 wire、client、registry reader/writer、
  skin data/read/write、同步快照与 ZIP/备份格式。
  `config` 的类型与 schema 不能依赖 UI 或注册表写入；AppContainer 只读路径、
  Broker 客户端缓存和注册表写入必须是不同 target。
  skin 数据不得包含 `theme` / HWND 依赖；同步快照与 ZIP 归档不得隐式访问
  Broker、全局配置或窗口交互。引擎和 `CompleteBackup` 改为接收配置、路径和
  同步目录，发布注册表地址由 Settings、词典管理器或 IME service 编排。
  实施顺序为：先拆 CMake target 和函数，不改 include 路径；解除
  `skin → theme`、`snapshot → config client`、`backup → UI` 三条反向依赖；
  再拆配置模型/客户端/后端；最后移动目录并删除兼容聚合。
  新文件名保持简短、不使用下划线；禁止 `engine` 依赖 Broker client/registry
  writer/UI，禁止 Broker 依赖 client/UI，禁止 storage 依赖全局配置或弹窗。
  完成标准是 `qiqi_common` 聚合层可删除，x64/x86、Engine、ChangeSync、Broker、
  Settings、DictManager、Skin 和 Installer 回归保持不变。
  第一阶段边界已建立：日志/指标/trace 为 `qiqi_log`，控件/窗口、skin
  appearance 和备份提示为 `qiqi_ui`；`skin` 数据头不再包含 theme，
  `sharedsnapshot` 不再包含配置或 Broker 发布 API，高对比度查询位于独立
  `contrast`；CMake 配置期禁止 common/engine/Broker store 直接链接 UI。
  第二阶段已提取 `cfgtypes`、`cfgschema`、`cfgmodel` 到 `qiqi_cfgmodel`：
  类型、默认值、校验、字段集合及设置合并不再依赖 registry/client/UI，
  `config.h` 只保留配置后端与路径协调入口，字段定义仍唯一。
  registry reader/writer 已提取到 `qiqi_cfgreg`，包括值读取写入、事务、
  revision/commit trace、字段 schema 和配置加载保存；它不依赖 client 或 UI。
  skin 纯数据、调色板/目录校验已提取到 `qiqi_skindata`；二进制配置
  snapshot/request 编解码已提取到 `qiqi_cfgwire`，不依赖 registry、client
  cache 或 UI，原 wire version、字段顺序和校验不变。
  `qiqi_win` 已拥有 AppContainer 能力与文件/系统工具，`qiqi_brokerctrl`
  已拥有 Broker handoff/process 控制；`IsProcessAppContainer` 归入前者。
  skin registry catalog、初始化、发布与 snapshot 已提取到 `qiqi_skinreg`，
  不再由 `qiqi_common` 编译实现。
  `qiqi_cfgclient` 已拥有版本缓存、同步/异步 COM、Broker handoff、AppContainer
  route、worker 通知与 snapshot 提交；不再依赖 `config.h`、common 或 UI。
  默认词库路径、同步目录名、bundled data 解析已提取到 `qiqi_paths`；
  config/skin registry ACL 刷新已归入 `qiqi_skinreg`，`config.cpp` 不再持有
  文件解析或 DACL 实现。
  `config.cpp/h` 已成为独立 `qiqi_config` façade，承担 Load/Save 协调、
  同步目录发布编排及成功后的 skin ACL 调用，不再编入 `qiqi_common`。
  同步 journal/channel 与共享快照分别为 `qiqi_changesync`、
  `qiqi_sharedsnapshot`；配置 JSON、ZIP、备份格式、导入来源元数据及高对比度
  查询分别为 `qiqi_cfgjson`、`qiqi_zip`、`qiqi_backup`、
  `qiqi_dictimports` 与 `qiqi_contrast`，均不依赖 common/UI/client。
  云端 CI 于 `a65450b1` 暴露：`qiqi_common` 已只有头文件时，干净
  Release 构建不生成 `qiqi_common.lib`；本地旧 RelWithDebInfo 产物会掩盖该
  链接错误。剩余 Broker/工具/测试消费者必须直接链接已拆出的 target，
  之后删除 `qiqi_common`，不能靠保留空静态库规避。该清理已完成，并由
  x64/x86 干净 Release 全量构建复验。
  配置同步目录 registry-only 写路径已成为 `qiqi_cfgsync`；Broker Store
  直接链接 registry/sync/wire/skin，不链接 client、facade 或 common。
  UI、Engine、Broker Store、工具和测试均已移除 `qiqi_common` 聚合链接，
  `qiqi_support` 只提供 header 及生成版本目录；旧 target 已删除。
  x64/x86 干净 Release 全量构建不再要求空的 `qiqi_common.lib`。
  Engine/CompleteBackup 的全局配置与发布时序重构继续由
  [WubiEngine 拆分](#wubi-engine-runtime-split) 管理，不算入 target 拆分门槛。

- [x] <a id="wubi-engine-runtime-split"></a> **拆分 WubiEngine 的数据、同步、查询和输入会话。**
  WubiEngine 保留现有输入 API，内部逐步委托给 `DictionaryState`、
  `DictionaryStore`、`DictionaryRuntime`、`CandidateQuery` 和 `InputSession`；
  只拆职责，不先改 FSM、虚拟键或候选顺序。
  `DictionaryState` 成组拥有用户词、置顶、屏蔽、词序及主/扩展映射引用，
  并复用现有 `SwapDictionaryState` 语义；同步暂存不再构造临时 `WubiEngine`。
  Store 只接收明确路径和共享目录，负责加载、写锁、导入来源、journal/snapshot
  与同步版本；Runtime 提供词典工具和输入法共同 API，不读取全局配置、
  不主动发布 Broker 地址。
  CandidateQuery 返回对齐的原始、提交、显示候选快照，不持有分页或当前选择；
  InputSession 持有编码、FSM、模式、候选快照、分页与选择，不持有文件路径或
  同步版本。复杂转换去重必须保持三类候选的索引映射一致。
  词典管理器、完整备份和 Settings 主词库发布改用 DictionaryRuntime，
  不再为词典操作实例化完整输入状态机。Full-code、拼音和转换资源先由协调层
  加载，再只传入有效只读索引；加载失败不改变已生效选项。
  实施顺序为先提取 DictionaryState，再提取 Store/Runtime，随后 Query，
  最后收缩 Session；置顶、删除、屏蔽与延迟学习保持当前时序，
  不把 edit session 获准等同于宿主提交成功。
  `DictionaryState` 已提取为独立状态所有者，包含用户、置顶、屏蔽、
  词序覆盖层和主/扩展/活动映射引用；同步暂存已直接复制并交换该状态，
  不再构造临时 `WubiEngine`。`DictionaryStore` 已承接明确路径、词库状态
  变更、journal/snapshot、导入来源和同步版本；`DictionaryRuntime` 承接查询、
  主词库加载和输入/工具共同 API，不读取全局配置。目录发布通过显式注入的
  adapter 完成，词典管理器、完整备份和 Settings 主词库发布不再构造 FSM。
  `CandidateQuery` 已承接精确、通配、补全、拼音和输出转换查询，返回严格
  对齐的原始、提交及显示候选快照。`InputSession` 已承接编码、FSM 状态、
  输入模式、候选快照及
  分页/选择，WubiEngine 只协调候选查询、只读索引、动作处理和词典操作；
  InputSession 不依赖 Store、UI、配置客户端或文件路径。
  新文件名保持简短、无下划线；禁止 InputSession 依赖 Store/UI/config client，
  禁止 Store 访问全局配置或 UI。
  完成标准是词典管理和备份不依赖 FSM，同步不创建完整引擎，Engine、TSF、Tool、
  ChangeSync 与跨架构 AppContainer 回归保持不变。

## 工具体验与响应性待办（2026-12-01）

以下项来自源码审计，尚未以真实数据量完成交互测量。
继续沿用现有原生 Win32、主题、DPI、owner-data、设置草稿合并和有界采集机制；
不先更换 UI 框架，也不重做已经存在的 7 页设置模型。

- [x] <a id="tools-operation-feedback"></a> **T01 / P1：修正工具操作反馈与草稿保护。**
  设置保存、IME 通知和主词库快照发布必须分别报告结果，不能把“配置已写入”
  统一表述为完全成功；失败保留草稿和真实 HRESULT，明确哪些写入已经生效。
  词典管理器 Reload 改用 `ReloadAllResult()`，区分成功、部分加载和失败，
  不再固定报告“已重新加载”。搜索框或来源框获得焦点时不得静默取消脏编辑，
  需明确提供保存、保留草稿或放弃操作。

- [x] <a id="dict-manager-context"></a> **T02 / P1：保留词典管理器的选择、焦点与滚动上下文。**
  `RebuildRecords()` 当前会重新生成行 ID，选择恢复应使用来源、编码及原词条
  等稳定身份，不依赖瞬时数值 ID。筛选、保存、置顶、删除、屏蔽和外部刷新后
  按优先级恢复当前/邻近行与顶部可见项；保存后定位新词或已修改词条。
  搜索先以 100–200ms 合并 `EN_CHANGE`，再按真实大词库测量决定是否后台过滤。
  删除和系统词屏蔽必须明确提示语义及受影响数量。

- [x] <a id="log-monitor-follow"></a> **T03 / P1：分离日志采集、列表刷新与自动跟随。**
  用户向上滚动或查看详情时停止自动跟随，但继续采集和保留选择；
  显示新增事件数量，提供“回到最新”入口。当前筛选不变时只匹配新增事件并移除
  已淘汰 ID，筛选变化才全量重建；UI 每次消费设置记录数或时间预算。
  优化不能静默丢事件，仍显示队列淘汰、ETW 丢失、解码失败及分配错误。
  `TraceDepth()` 缓存先测量，若加入则必须绑定事件淘汰和采集代次，不能无限增长。

- [x] <a id="tools-async-operations"></a> **T04 / P2：把设置校验与备份传输移出 UI 调用链。**
  复用现有 `SaveSnapshotAsync` 和模块 worker，按“捕获草稿与版本 → 后台校验/执行
  → UI 应用结果或保留草稿”拆分；工作线程不访问 HWND。每个异步操作携带
  窗口生命周期标识和单调操作序号，过期结果不得误投已关闭/重开的窗口。
  保存中禁止重复提交；关闭窗口不撤销已经落盘的写入，也不把它解释为保存取消。
  设置仍共用一个跨页草稿，备份/恢复完成后再更新已应用基线。

- [x] <a id="tools-operation-state"></a> **T05 / P2：抽取小型共享操作状态，不统一窗口基类。**
  复用 `Idle / Running / Succeeded / Failed / Partial` 展示、后台完成消息、
  窗口代次校验、阶段、HRESULT、写入影响和重试语义；各工具保留自己的模型、命令和布局。
  成功优先使用状态栏，失败保留草稿并提供错误详情，避免只有模态弹窗。
  `Partial` 必须说明已完成与失败阶段，不能掩盖配置已保存、通知失败等不同状态。

- [x] <a id="tools-a11y-usability"></a> **T06 / P2：补齐工具关联说明与辅助功能回归。**
  设置页说明全码练习为何禁用补全等选项关系，不改变现有 7 页结构。
  自绘行内编辑/删除、日志详情和候选跟随操作需补等价键盘命令、可区分的
  无障碍名称和焦点顺序；结合 Narrator/UIA、主题、高对比度、文本缩放、
  多显示器 DPI 和跨屏焦点进行回归，不只验证颜色。
  已通过原生 HWND UIA 属性与列表单元文本补齐名称/帮助/快捷键，
  并覆盖 `F2`/`Enter`/`Esc`/`Tab`、`F6`、`Ctrl+End` 和详情分隔条键盘路径。

- [x] <a id="tools-responsiveness-measurement"></a> **T07 / P2：建立工具响应性测量基线。**
  固定词典记录数、日志批次/文本长度、筛选条件、架构和 UI 自动化环境，
  记录搜索重建、列表重建、后台队列消费、设置校验、ZIP 导入/导出及 TraceDepth
  的 P50/P95/P99、最大值和丢失/截断计数。先测量后决定缓存、索引和后台化范围。
  `QiQiToolsBenchmarkTest` 使用隔离配置和隐藏原生窗口测量真实同步阶段；
  完整模式每项 3 轮、每轮 120 样本，另有预热，不设共享机器耗时门槛。
  现代 ZIP 为含来源元数据的 1,000 条词条，旧格式 ZIP 单独标记为 8 条，
  不作同规模比较；队列饱和和预览截断检查实际计数。
  x64/x86 Release 的完整基线、快速检查及相关设置/日志工具回归均已通过。
  阶段测量不包含防抖等待、定时器调度和绘制，不替代真实交互验收。
  命令与限制见[开发说明](dev.md#tool-and-input-memory-performance-baselines)。

## 输入法工程借鉴待办（2026-12-24）

汇总此前的输入法工程对照分析；
[librime](https://github.com/rime/librime) 和
[小狼毫](https://github.com/rime/weasel) 分别作为引擎和 Windows 前端参考。
[青石五笔](https://github.com/Vincentkeio/qingshi-wubi) 作为五笔产品体验参考，
重点对照方案切换、候选顺序控制、设置即时生效和恢复保护。
只借鉴工程机制，不代表已完成同机性能比较，也不将建议标为已实现。
先修正确性、建立基线，再根据数据优化；本组优先级不替代既有稳定性和真实宿主验收排期。

### P1：正确性与可审计基线

- [x] <a id="ime-e01"></a> **E01：收紧学习成功边界。**
  核对并将词频/偏好更新绑定到实际宿主文本写入成功，而不是请求入队、
  edit session 获准或外层回调返回成功；同一成功提交只学习一次。
  覆盖写入失败、取消、过期、重入和重复通知，未实际写入时不得学习。
  写入成功但后续清理失败应分别诊断，不用总 HRESULT 掩盖已发生的写入或重复学习。
  composition commit 现在返回 `SetText` / `InsertTextAtSelection` 的真实写入结果，
  deferred phrase learning 只在结果严格为 `S_OK` 时执行；`S_FALSE`、写入失败、
  过期或未执行上下文均不学习。caret、selection 或 `EndComposition` 的后续失败
  保持独立诊断，不撤销已确认写入；action、range、finish 及重入边界回归覆盖
  成功一次学习、失败不学习和写入后回调失效。

- [x] <a id="ime-e02"></a> **E02：候选全量回放与排序变更审计。**
  为极点、海峰分别建立全部有效编码及前缀的确定性候选基线；
  在隔离数据中固化置顶优先、短码习惯、单字位置固定和仅词组动态调整等既有规则。
  输出首选变化率、短码变化、精确码降级、可见候选集合变化及位置移动；
  固定词库、生成工具和结果指纹，词库/排序升级时提供可复现差异报告。
  变化门槛由基线数据审定，不照搬对方频率阈值；超出门槛须显式审查，不能自动更新基线。
  `QiQiCandidateReplayTest` 使用默认繁转简输出配置，穷举 Jidian/极点扩展及
  Haifeng 的全部有效编码前缀，紧凑 JSONL 分别固化原始、提交与可见候选；
  `manifest.json` 固定输入词库/转换索引 SHA-256、查询配置、记录数及结果指纹。
  独立规则基线覆盖置顶优先、屏蔽、动态词频仅调整词组、短码优先于补全和
  单字模式位置。CI 只执行严格比较（阈值为零），输出首选、短码/精确码、
  候选集合、可见集合与位置移动统计；更新只通过显式
  `qiqi_update_candidate_replay_baseline` target，基线不进入安装包或发行附件。

- [x] <a id="ime-e03"></a> **E03：补齐输入链路测量与可复现查询基准。**
  复用[现有 ETW/Metrics](metrics.md)，补齐按键、查词、edit session、
  实际上屏、清理与候选呈现的生产埋点；请求受理不算实际操作成功。
  记录扫描量、候选数量、缓存命中及截断原因，分别测精确、补全、通配、反查和多过滤路径。
  固定合成输入、词库指纹、架构及冷/热缓存条件，报告 P50/P95/P99、最大值和失败/不完整样本。
  关联[已有分配与队列滞留测量](#input-path-allocation-metrics)，不重复创建同类任务；
  比较 metrics 开/关开销，复用现有关注线，不把关注线或无样本当成性能保证。
  Metrics 协议升级为 v2，`KeyCallback / CandidateQuery / CandidateUpdate /
  EditSession / Commit / Cleanup` 已接生产路径；上屏只在真实写入严格
  `S_OK` 后记成功，过期、拒绝、重排队、请求失败及清理取消分别记录。
  Event 增加 work item、候选数、映射词典缓存命中/缺失与候选上限截断计数，
  Log Monitor 聚合、详情和 JSON 导出同步支持；输入文本、编码与候选内容不采集。
  `QiQiQueryBenchmarkTest` 固定极点词库/扩展、`conv/full/pinyin` 数据指纹，
  对精确、补全、通配、反查及多过滤执行 10 warmup + 120 样本，比较 metrics
  关闭与私有 ETL 开启结果并报告 P50/P95/P99/max、冷/热进程缓存、失败、
  不完整、截断和 P95 开销比。`QiQiInputMetricsEtwTest` 验证真实 mock-host
  key → query → edit → presentation → commit/cleanup 关联与成功语义。
  合成基准不是宿主或全链路性能保证；跨进程、慢消费者及真实宿主仍属验收边界。

### P2：候选、查询与学习机制

- [x] <a id="ime-e04"></a> **E04：统一候选身份与来源。**
  明确原词条、词库来源、编码、排序依据、显示文字和提交文字的边界；
  同文候选合并后仍保留来源及原始身份，供编码提示、诊断和后续学习访问。
  默认沿用当前首个原词条作为操作对象，不擅自改为对全部来源同时删词、置顶或调频。
  四码唯一性仍按原始精确候选判断，拼音反查保持不转换；
  用[回放基线](#ime-e02)及同词跨库、转换重合、翻页/选词回归守住既有行为。
  `CandidateSnapshot` 已增加与候选索引对齐的紧凑 `CandidateIdentity`：
  保存首个来源、来源位掩码、真实 packed code、来源序号和排序依据，不复制词条文字。
  精确、补全、通配、拼音及输出转换会传播并合并来源；转换冲突保留首个原词条，
  Learning / Pin / Delete 在补全态使用候选真实编码，而不是当前输入前缀。
  临时英文与拼音反查使用独立来源标记；日志只允许非敏感的来源状态和计数，
  不记录候选、编码或用户词条。候选回放、查询基准和选词/提交回归验证顺序不变。

- [x] <a id="ime-e05"></a> **E05：为高扫描成本查询增加预算与完成状态。**
  基于[测量结果](#ime-e03)确定扫描量和时间预算，优先覆盖通配、反查及过滤较多的查询；
  复用统一检查逻辑，在长循环中检查预算，不能只限制返回 50 项或只在入口检查 deadline。
  明确区分完整空结果、还有候选、分页裁剪、扫描截断和时间耗尽；
  部分结果不得伪装为完整结果，原始精确候选唯一性未完整核验时不得自动上屏。
  覆盖稀疏匹配、全部被过滤、预算边界及唯一性判断，不宣称硬实时保证。
  `CandidateQueryBudget` 已统一用于映射词典、用户/内置词典、通配、补全、
  输出转换及拼音二分查找/结果遍历；默认扫描预算为 16,384 项、软时间预算为
  5 ms，生产时钟每 64 个检查点采样一次。返回快照和统计明确区分候选数上限、
  扫描预算和时间预算；完整空结果只在查询确实结束时成立。四码唯一自动上屏、
  重码提醒和空码清理仅接受完整原始精确查询，候选/统计指标不包含输入文字。
  Metrics 协议已升级到 v3，Log Monitor 聚合、详情和 JSON 导出分别展示三种截断；
  定向测试覆盖部分/空结果截断、确定性时钟、拼音预算、50 项上限、身份索引对齐，
  以及唯一性或空结果未完整核验时不改变组合语义。

- [x] <a id="ime-e06"></a> **E06：学习持久化离开输入关键路径。**
  在[学习成功边界](#ime-e01)落实后，让内存偏好及时生效，持久化合并批处理；
  不把延后到 edit session 当成后台保存，也不简单增加一个独立写文件线程。
  保留现有跨进程同步、修订和冲突处理语义，防止旧快照覆盖新更新。
  实现前明确保存失败诊断/重试、正常退出刷新及异常退出可接受的丢失窗口。
  覆盖并发更新、写入失败和退出边界，并用[输入链路测量](#ime-e03)验证关键路径成本。
  已由 Windows system thread pool worker 合并持久化队列：词频、置顶和删除/屏蔽
  仍立即更新内存候选状态，但词库 I/O 与 DCOM 只在 Flush 后执行；队列失败保留，
  正常 deactivate、store 析构及显式工具操作均刷新。普通桌面与 `lpacCom`
  客户端统一经 `IQiQiDataBroker` 处理权威用户词典、词频及主词库发布，
  AppContainer 仍只读取 Broker 发布的共享 snapshot/journal。
  Backup Restore、词库导入来源改名/删除和备份覆盖恢复使用语义化请求，
  Broker 根据最新磁盘文档合并而非接收客户端最终路径或陈旧快照；
  用户明确选择的导出/诊断位置仍由相应进程直接读写。
  `PublishSnapshot` 为大跨度替换旋转 ChangeSync baseline，词频 result 回带
  committed version；输入指标、Pipeline、Composition Boundary 及候选回放
  回归确保 defer/flush 边界未改变候选、提交及 cleanup 语义。

- [ ] <a id="ime-e07"></a> **E07 / 有条件：评估按需分页、版本化快照与前缀预计算。**
  仅在[测量](#ime-e03)证明候选合并、去重、过滤或重复查询是热点后实施；
  以[候选身份](#ime-e04)和[预算/完成状态](#ime-e05)为前提，首屏按需生成、翻页继续并复用已产生结果。
  明确词库、配置/过滤/转换、学习、置顶和屏蔽变化的失效条件，保证同一查询已呈现顺序稳定。
  不以首屏数量判断四码唯一性，不伪造 TSF/UILess 所需的总数或分页状态；
  是否突破现有总候选上限另行确认，不顺带实施 [W14 第十候选](#wubi-w14)。
  前缀预排序索引仅在收益成立时增加，同时审计排序、构建时间和资源体积；不预设 Trie 更快。

- [ ] <a id="ime-e08"></a> **E08 / 先确认语义：评估学习衰减与显式撤销。**
  在[成功边界](#ime-e01)和[候选身份](#ime-e04)明确后，区分手动置顶、累计偏好与近期偏好；
  确认衰减规则、撤销范围及跨进程持久化语义，保留仅词组调频和单字位置固定的约束。
  评估增加“固定原始候选顺序”偏好，关闭显式选词带来的动态词组调频但不影响手动置顶；
  明确默认值及设置/备份迁移语义，不引入基于隐式使用次数的学习。
  置顶不参与衰减；撤销只回退学习记录，不修改宿主正文，不把任意 Backspace 推断为删除刚提交的词。
  覆盖偶然误选、撤销后的排序/同步及私密上下文不学习；不直接套用 Rime 的三秒退格窗口。

### P3：词典发布与配置维护

- [ ] <a id="ime-e09"></a> **E09：完善词典导入、编译与发布流程。**
  复用现有 `.qdict`、只读映射及缓存机制，补齐源词库指纹、产物格式和工具版本，
  明确依赖变化及重建原因；新资源完整校验后再发布，失败保留旧资源并显式报错。
  不在按键路径重编译，不覆写仍被映射的资源；在安全输入边界刷新。
  覆盖坏产物、编译/发布失败、旧映射仍在使用及多进程刷新，
  并通过[候选回放](#ime-e02)审查词库升级结果。

- [ ] <a id="ime-e10"></a> **E10 / 先确认语义：评估默认值与用户覆盖分层。**
  保留强类型、注册表、GUI 和现有导入导出机制，不改成任意 YAML 配置；
  区分“继承默认”与“已自定义”，评估单项恢复、默认值升级和旧配置迁移。
  升级不覆盖用户显式选择，备份/恢复保留覆盖语义，不破坏现有缺失字段处理规则。
  有限应用级选项另行确认范围，区分初始状态与强制状态，不持续覆盖用户手动切换。

- [ ] <a id="ime-e11"></a> **E11 / 先确认事务边界：评估备份恢复的失败保护。**
  复用完整 ZIP 的整包预校验、现有恢复执行器和部分成功诊断；评估恢复前创建可恢复检查点，
  以及在受控文件写入失败时的有限回滚。配置、Broker 发布和本地文件不是一个原子事务，
  不宣称跨资源全局回滚；若不能安全回滚，必须保留真实失败阶段、已生效操作和重试建议。
  覆盖写入前失败、写入后失败、刷新失败及恢复检查点本身失败；不自动覆盖或删除用户数据。

- [ ] <a id="ime-e12"></a> **E12：验证常用设置保存后的即时生效边界。**
  对照青石的候选样式热加载，验证已保存的候选外观及输入行为能否通过现有配置修订/通知
  在安全输入边界更新，不要求重新部署或重启服务；设置页样例预览不算真实候选窗生效。
  若当前路径已满足则补齐回归证据，不重复实现；若不满足，只修补受影响字段并保留正在输入的组合。
  覆盖通知延迟/失败、宿主焦点切换、候选窗重绘及设置草稿取消，失败时不得伪报已应用。

### 实施边界与共同完成条件

- 保持现有 FSM、预测阶段不查词/不推进状态/不编辑文档，以及候选窗消失和组合生命周期策略；
  借鉴查词、排序/过滤、注释与输出转换的职责边界，不复制插件框架。
- 游戏兼容按具体宿主问题验证；不照搬将组件放入系统目录或增加 IMM 兜底的安装策略。
- 不以此安排常驻服务端重构、通用 YAML/Lua 管线或另一套 JSONL 日志；
  引入参考代码、词典或语料前分别核实许可证，不把架构参考当成数据使用许可。
- 运行时诊断只记录非敏感计数、耗时与真实失败码；回放使用授权随包词库及隔离合成数据，
  不读取个人词库或记录真实用户输入、候选正文和剪贴板。
- 每项沿用[已有共同完成条件](#后续实现的共同完成条件)及[验证规则](dev.md#required-validation-by-change-scope)；
  先确认标注的行为/预算，再实施并验证，不因参考项目已有类似功能就直接标为完成。

## 五笔功能核对与排期（2026-11-19）

本节对照常用五笔功能清单核实当前源码，不把规划、词库覆盖范围或相似功能算作已实现。
“已做”表示已有实际处理路径；“部分”表示基础能力已有，但所列开关或扩展仍缺失；
“未做”表示当前引擎、配置、按键及数据中未见对应实现。本次只整理文档，
未运行功能测试，也不代表新增真实宿主验收。

核对依据：[配置类型与默认值](../src/common/config/cfgtypes.h)、
[设置控件](../src/tools/settings/controls.cpp)、
[引擎处理](../src/ime/engine/engine.cpp)、
[查词与造词](../src/ime/engine/dictutil.cpp)、
[按键映射](../src/ime/fsm/keymap.h)、
[状态转移](../src/ime/fsm/transitions.h)、
[保留热键注册](../src/ime/svc/service.cpp)及
[服务按键处理](../src/ime/svc/keyhandler.cpp)。
已有回归依据包括[简码、上屏、补全和选词测试](../tests/ime/engine/input.cpp)、
[临时英文及标点测试](../tests/ime/engine/modes.cpp)、
[词组取码与扩展字符测试](../tests/ime/engine/dict/external.cpp)。

### 核心功能矩阵

| 功能 | 状态 | 当前能力与缺口 |
| --- | --- | --- |
| 一级、二级、三级简码；关闭后仅全码 | 已做 | W03 全码练习默认关闭；开启后只显示可核验的精确全码。仅关闭“编码补全”仍可提交简码。 |
| 四码唯一自动上屏 | 已做 | `auto_commit_4code` 默认开启；不含 `z` 通配符且只有一个精确候选时提交，可为单字或词组。 |
| 词语联想 | 未做 | 提交后没有关联词候选。现有 `dynamic_phrase_freq` 仅调整同编码词组的最近选择顺序，不是联想，见 W12。 |
| 二字、三字、四字及多字词组输入 | 已做 | 支持码表词组；造词取码规则已有 2+2、1+1+2、前三字及末字首码。 |
| 单字模式 | 已做 | 候选窗口页可选严格单字筛选，默认关闭，多字自造词和置顶词仅隐藏，见 W02。 |
| 临时拼音、拼音反查五笔码 | 已做 | “输入习惯”可将首码 `z` 改为离线单字拼音反查；默认仍为临时英文，编码中的 `z` 仍作通配，见 W05。 |
| 编码提示、字根拆分提示 | 部分 | 已有可关闭的后续编码提示及通配结果编码提示；W13 拆字提示默认关闭，开启后在普通五笔和 `z` 反查中随单字高亮显示，覆盖 6,763 个 GB2312 汉字。编码提示也未绑定 `Ctrl+Shift+J`。 |
| 以形查音 | 已实现 | 候选窗口页可显示单字带声调拼音和多音字读音；`~` 保持中文标点用途，不作为查询入口，见 W09。 |
| 简入繁出、繁入简出 | 已实现 | 输入习惯页可选简体中文（默认）或繁体中文，见 W10。 |
| 五笔拼音混输、纯五笔切换 | 部分 | 已有独立的单字拼音反查，没有混输消歧及纯拼音模式，见 W11。 |
| 造词、删自造词 | 已做 | `Ctrl+=` 对符合长度/取码条件的剪贴板词组造词；支持删除用户词、屏蔽系统词、固定候选及词库管理器编辑。 |
| 全角/半角、中英文标点 | 已做 | 已有模式、默认配置及 `Shift+Space`、`Ctrl+.` 热键。 |
| 翻页、二三候选 | 部分 | 已有 `-`/`=`、PageUp/PageDown、可选上下键翻页及 `;`/`'` 二三候选；缺自定义/逗号句号翻页（W07）和 `0` 选第十候选（W14）。 |
| 以词定字 | 已做 | 默认关闭；开启后 `[` / `]` 取当前高亮词组首字 / 末字，其他情况沿用标点，见 W04。 |
| GB2312 / GBK / Unicode 生僻字集开关 | 已实现 | 候选窗口可独立选择 GB2312、GBK 或“当前词库”，见 W08；切换主词库仍不等于切换字符集。 |

另外已做：第五码顶字、独立编码补全、可选词组动态调频、横/竖排候选。
这些能力保留，不作为上述缺项的替代。

### 按键与输入流派核对

以下绑定来自不同输入法或用户配置，并非 Windows / Rime / Fcitx5 的统一标准。
分别核对“功能是否存在”和“该键是否绑定”，不直接照搬可能冲突的默认值。

| 按键 / 操作 | 当前行为或缺口 |
| --- | --- |
| Space / Enter | 已支持三选一，默认空格提交高亮候选、回车输出编码；另可选回车清码或回车选字、空格清码，见 W01。 |
| Esc / Backspace | 已有：取消组合 / 删除最后一个编码；删到空时结束组合。 |
| `1`～`9` / `0` | 已有当前页第 1～9 候选选择；每页最多 9 个，`0` 不选第十个，见 W14。 |
| `;` / `'` | 已有当前页第二/第三候选选择，默认开启；对应候选不存在时不提交。 |
| `-` / `=`、PageUp / PageDown | 已有上一页/下一页；上下键可配置为翻页。 |
| `,` / `.` 翻页及自定义翻页键 | 未做；当前逗号句号走标点路径，不能直接改默认，见 W07。 |
| 轻按 Shift / `Ctrl+Space` | 已有中英文切换；可关闭 Shift 轻按切换，Shift 组合键不是切换操作。 |
| CapsLock 切换中英文 | 可在「输入习惯」开启，默认保留系统大写锁定/英文直通。开启后独立于轻按 Shift，并沿用未完成输入策略，见 W06。 |
| `Shift+Space` / `Ctrl+.` | 已有全半角 / 中英文标点切换。 |
| `Ctrl+Shift+F` | 未绑定，繁简转换本身也未做，见 W10、W07。 |
| `z` 拼音反查 | 可将中文空闲时的首码 `z` 改为拼音反查；默认临时英文及码中通配不变，见 W05。 |
| Ctrl + Backtick（反引号）方案菜单 | 未做；用户可自行提供 98、新世纪等主词库，但切换主词库不等于自动切换方案，见 W15。 |
| `Ctrl+Shift+H` | 未绑定；字根拆分功能待 W13，之后才能绑定。 |
| `Ctrl+Shift+J` | 未绑定；编码提示已有设置项，快捷切换待 W07。 |
| `Ctrl+Shift+D` / `Ctrl+Shift+U` | 未绑定；分别依赖 W02 单字模式、W08 字符集开关，再由 W07 接入。 |
| `Shift+Delete` | 未作为删词键；已有 `Ctrl+Delete` 删除当前高亮候选对应的用户词或屏蔽系统词，别名待 W07。 |
| `~` 以形查音 | 未做；当前中文标点模式下是 `～`，新入口需处理冲突，见 W09、W07。 |
| `Ctrl+Shift+M` 打开设置 | 未绑定；已有菜单打开设置的入口，快捷键待 W07。 |
| `Ctrl+Shift+X` / `Ctrl+Shift+W` | 未绑定；当前只有纯五笔，混输切换依赖 W11，再由 W07 接入。 |
| `Ctrl+=` | 已有剪贴板快捷造词，不是新的待实现功能。 |
| `Ctrl+Shift+1`～`9` | 已有删除对应用户词或屏蔽对应系统词；另有 `Ctrl+1`～`9` 固定置顶。 |

### 建议执行顺序

本排期只针对本次功能清单，不覆盖原有稳定性任务；已有的未完成输入丢弃、
宿主兼容性及生命周期回归优先处理。P1 优先补齐常用纯五笔能力，
P2 补充可配置性及数据能力，P3 为较大扩展或暂缓项。
同级按序推进，但没有依赖的调研可并行，不要求机械串行。
本表是任务索引，不重复创建下方已有 TODO，也不表示功能已获运行时验收。

| 顺序 | 优先级 | 任务 | 主要依赖 / 排序理由 |
| --- | --- | --- | --- |
| 1 | P1 | [W01 空格/回车三种模式](#wubi-w01)（已完成） | 三选一设置，保留旧默认。 |
| 2 | P1 | [W02 单字模式](#wubi-w02)（已完成） | 候选限额和四码唯一判断前筛选。 |
| 3 | P1 | [W03 全码练习](#wubi-w03)（已完成） | 仅允许可核验的精确全码，不改词库或 FSM。 |
| 4 | P1 | [W04 以词定字](#wubi-w04)（已完成） | 默认关闭，使用 `[` / `]`；只作用于尚未上屏的高亮词组。 |
| 5 | P1 | [W05 离线拼音反查五笔码](#wubi-w05)（已实现） | 默认保留临时英文；开启后首码 `z` 查单字及五笔码。 |
| 6 | P2 | [W06 可选 CapsLock 中英切换](#wubi-w06)（已实现） | 复用统一模式切换与未完成输入策略，保留默认英文直通。 |
| 7 | P2 | [W07 快捷键配置及兼容预设](#wubi-w07) | 统一处理快捷键、翻页别名和冲突；功能不存在时不注册空操作。 |
| 8 | P2 | [W08 字符集 / 生僻字过滤](#wubi-w08)（已实现） | 使用独立只读位图，在候选截断前统一过滤所有查询路径。 |
| 9 | P2 | [W09 以形查音 / 拼音提示](#wubi-w09)（已实现） | 复用 W05 的读音数据阶段；不依赖混输或字根绘制。 |
| 10 | P2 | [W10 繁简输出转换](#wubi-w10)（已实现） | 通用繁简转换，保留原词条与四码唯一上屏规则。 |
| 11 | P3 | [W11 五笔拼音混输](#wubi-w11) | 在 W05 数据基础上另做拼音词库、歧义与排序；不是打开反查开关即可完成。 |
| 12 | P3 | [W12 词语联想](#wubi-w12) | 独立于动态调频和混输；需定义提交后候选及隐私边界。 |
| 13 | P3 / 数据许可门槛 | [W13 字根拆分提示](#wubi-w13) | 复用已有调研 TODO；许可未厘清前不导入拆分数据或字形。 |
| 14 | P3 | [W14 第十候选与 `0` 选词](#wubi-w14) | 当前五笔高频选择已有 `;`/`'`；扩到十项需同步配置、UI、TSF 和索引边界。 |
| 15 | P3 / 暂缓、待确认 | [W15 98 / 新世纪及方案菜单评估](#wubi-w15) | 先核实数据权利链；方案适配、隔离及菜单仍待评估，不默认随包分发或承诺实现。 |
| 16 | P3 / 可选 | [W16 Emoji 输入](#wubi-w16) | 独立触发与数据，不改变五笔默认候选；先确认入口、语法及隐私边界。 |

### 新增缺项 TODO

W01、W02、W03、W05、W06、W07、W13 复用下方既有条目及验收要求；
本次只新增尚未单独跟踪的缺项。既有简码/单字任务的优先级以上表为准。

- [x] <a id="wubi-w04"></a> **W04 / P1：以词定字。**
  采用 Fcitx5 键位：`[` 取首字，`]` 取末字。在“输入习惯”开启（默认关闭）。
  仅在五笔组合时处理无修饰键与高亮多字候选，取原词的 Unicode 字符，不读取
  显示后缀、不提升原词排序，也不回改已上屏文本。其他情况保留原有标点逻辑。
  FSM 将首字、末字归为两个按键事件，共用取字动作和现有结束组合路径，不新增状态。
  注册表使用 `PhraseCharSelection`（DWORD 0/1），ZIP 使用布尔值
  `phrase_char_selection`。

- [x] <a id="wubi-w08"></a> **W08 / P2：字符集 / 生僻字过滤。**
  候选窗口提供独立于主词库的 GB2312 / GBK / 当前词库选项，默认不限制字集。
  `charset.idx` 由固定海峰 `GBK.tab` 与 `GBSimplified.tab` 源生成，保存
  6,763 个 GB2312 和 21,004 个 GBK CJK 成员；BMP 扫描复用两位位图，
  GB2312 同时属于 GBK，补充平面表意字在两种受限模式均隐藏。
  过滤只约束 CJK 表意字，ASCII、标点、数字和 Emoji 保持原行为；
  词组任何表意字不符就整体隐藏，用户词、置顶词与系统词一视同仁。
  精确、补全、通配、拼音反查均在候选数量截断及分页前过滤，四码唯一上屏
  使用同一精确结果；配置保存、注册表、ZIP、热更新及 UIA 双语标签已接线。
  受限模式开启时验证只读索引，失败保留旧有效模式并报告真实 HRESULT；
  索引不存在不影响默认的“当前词库”模式。回归覆盖 50 项截断、混合词组、
  生僻/补充平面、用户/置顶词、拼音和唯一四码自动上屏。

- [x] <a id="wubi-w09"></a> **W09 / P2：以形查音 / 拼音提示。**
  复用 W05 经许可核实的字音数据及索引，为五笔候选提供可选读音标注或查询入口；
  不再引入一套重复数据加载器，也不依赖字根拆分。
  `pinyin.idx` v2 保留 v1 正向表，并增加 Unicode scalar 到 NFC、UTF-8
  带声调读音的逆向区；新版可读 v1，v1 仅能提供 `z` 反查，无法开启提示。
  “候选窗口”设置默认关闭“显示单字拼音提示”；启用后只标注单个候选字符，
  多音字显示全部现代普通话读音，缺失记录不生成注解，不推测词组语义消歧。
  显示形式为 `候选(code)〔zhōng / zhòng〕`，繁简转换后再查读音。
  原候选、上屏、学习、搜索、CandidateIdentity 和 Search/UILess 原文不包含注解；
  UIA 名称保留读音供 Narrator 朗读。`~` 继续仅作为中文标点，不新增查询入口。
  回归覆盖 v1 兼容、同形多音、补充平面字符、缺失数据、热切换、
  Settings/ZIP/复位和候选显示/提交分离。

- [x] <a id="wubi-w10"></a> **W10 / P2：繁简输出转换。**
  选择“简体中文（默认） / 繁体中文”。使用随包的 OpenCC 通用字词数据只读转换；
  优先匹配最长词组，一对多取词表列出的首项，不替换台港地区用词。五笔候选显示和上屏一致，
  分页前合并相同输出，按当前排序保留首个原词条供删词、置顶和调频使用。四码唯一和重码
  提示仍按原始精确候选计算；不改写词库、原始编码、拼音反查或临时英文。
  设置及 ZIP 保存 `output_conversion`，不改 FSM；`Ctrl+Shift+F` 留给 W07。
  真实 SearchHost 与 Feedback Hub 的只读文件验收仍需在部署后完成。

- [ ] <a id="wubi-w11"></a> **W11 / P3：五笔拼音混输及纯五笔切换。**
  在 W05 的单字反查之外单独确认拼音词组输入范围、拼写规则、同串编码消歧、
  候选来源排序及四码自动上屏条件，不能让拼音候选意外改变五笔盲打行为。
  补齐相应词库许可和本地索引，保留纯五笔为现有默认。
  模式切换入口及组合中切换策略先确认；相关快捷键由 W07 管理。
  覆盖纯五笔回归、同码冲突、翻页/选词、用户词、临时英文及受限/私密上下文。

- [ ] <a id="wubi-w12"></a> **W12 / P3：词语联想。**
  作为独立开关设计，建议默认关闭；不把前缀编码补全或最近选词排序当作联想。
  明确根据刚提交内容产生关联词还是待补后缀，以及选择时是否补写、如何避免
  重复输出。先确认数据来源/许可和是否学习；不读取无关宿主文本。
  定义 Esc、继续编码、切英文、离开输入框时的联想清理规则，
  保持现有候选消失策略及私密上下文不学习约束。
  覆盖连续提交、取消、跨输入框、无联想结果及关闭后完全恢复旧输入行为。

- [ ] <a id="wubi-w14"></a> **W14 / P3：第十候选与 `0` 选词。**
  保留现有默认每页 5 个；如扩展上限到 10，同步修改配置范围、设置选项、
  候选编号/点击、引擎索引、TSF/UILess 候选及相关页大小边界，不能只放宽配置。
  明确主键盘/数字小键盘 `0` 的选词范围，保持临时英文、非组合态和不足十项时
  的既有行为。覆盖首/末页、恰好十项、第十项提交和鼠标/键盘的一致性。

- [ ] <a id="wubi-w15"></a> **W15 / P3，暂缓：评估 98 / 新世纪五笔及方案菜单。**
  用户提供的 98、新世纪等码表可通过词库设置作为主词库加载；这不表示随包提供
  这些码表，也不自动切换内置简码、造词规则或全码参考。
  先核实每份码表/词库数据本身的来源、再分发许可和权利链；仓库代码许可证不自动覆盖数据。
  若批准多方案，再核实取码/造词规则、方案专属用户词与调频隔离、配置迁移及 TSF 展示方式，
  并用各方案的候选回放基线验证切换；最后考虑 Ctrl + Backtick 等菜单入口。
  未确认前不导入码表，也不把热键或菜单本身当成多方案实现。

- [ ] <a id="wubi-w16"></a> **W16 / P3，可选：Emoji 输入。**
  设计为独立的显式入口和可关闭设置，默认不启用；先确认是否使用短码、中文关键词、
  专用热键或其中组合，避免抢占五笔编码、中文标点及现有快捷键。
  Emoji 数据及关键词不混入五笔词库，使用经授权、可再分发且版本固定的只读数据；
  记录 Unicode/数据版本、名称、分类与许可，不读取宿主正文或根据真实输入自动学习。
  候选必须复用现有数字选字、翻页、Esc、离开输入框和候选消失语义，但提交完整
  Unicode 标量序列；覆盖肤色、ZWJ 组合、区域指示符旗帜、变体选择符和缺失字体回退。
  Emoji 查询不参与五笔候选去重、字符集过滤、四码自动上屏、调频或删词操作；
  中文关键词或英文短码均需先明确冲突及空结果行为。新增专用候选来源/索引度量，
  并覆盖设置保存、UIA 名称/朗读、横竖布局、DPI、候选长度和独立模式切换回归。
  已生成[只读目录](../data/emoji.tsv)并实现[独立检索](../src/ime/engine/emoji.cpp)：
  支持常用、分类、中英文及首选读音的无调连写拼音。
  [独立会话](../src/ime/svc/emoji.cpp)已接通按键分流、分页、取消及 TSF 完整序列提交，
  不修改五笔 FSM；失焦清除查询，不写入宿主。面板复用[候选窗](../src/ime/ui/candobj.cpp)的
  焦点、DPI 与无障碍路径，另设表情网格、分类和定位。输入习惯中的表情开关和
  快捷键页中的热键开关都默认关闭；启用后复用现有浮动工具条，并从后台加载目录。

### 后续实现的共同完成条件

- 新增设置复用共享配置字段、设置草稿/保存/通知及导入导出机制，补齐中英双语；
  不靠只改注册表或只有菜单入口宣称完成。
- 保持当前默认行为，尤其是 `z` 临时英文/通配、二三候选、空格/回车和 CapsLock。
  上表标注“先确认”的语义留到对应实现前决定，不在本次整理中擅自定案。
- 候选过滤/转换与精确查词、补全、通配、唯一上屏、分页及各提交入口保持一致；
  复用现有 UTF-16 字符拆分及提交路径，显示提示不进入实际上屏文本。
- 每项附针对新增行为的 x64/x86 回归；真实宿主专项验证按受影响路径执行。
  完成 C++ 任务时核对 RAII、复用/DRY、Core Guidelines/GSL 及缺失的边界测试。
  按[现有验证规则](dev.md#required-validation-by-change-scope)使用云端 lint，
  保留真实失败码，不记录真实输入、候选内容或剪贴板文本。

## Code review follow-up (2026-11-18)

These are tracked findings and proposals. Completed code changes are marked
below; the user confirmed the tracked real-host and MSI uninstall/reinstall
acceptance complete on 2026-12-07. Fix boundary regressions
first, then consolidate exit policy/test isolation, and only afterward consider
layout/painting refactors. Keep changes small and independently verifiable.

### High priority: boundary regressions

- [x] Allow service SIDs for default-retention machine uninstall without
  authorizing personal-data deletion. The automated installer test covers
  LocalSystem with both options off, including reboot bookkeeping, and rejects
  service SIDs when either deletion option is selected.
- [x] Verify recorded quarantine targets independently of the current
  ProfileList entry. The pending check uses the protected job's original volume
  location and still validates volume, path, ACL, reparse and file identities.
  Tests cover remaining and removed targets after profile relocation/deletion;
  `Complete=1` alone does not clear pending work.
- [x] Keep unpublished Settings language changes out of the caller config.
  [Transfer tests](../tests/tools/settings/transfer.cpp) cover Import and
  Restore Defaults, both refresh messages, and Cancel without changing the
  caller's configuration or saved registry values.
- [x] On a dedicated test machine, verify real SYSTEM-initiated silent
  uninstall with both options off, and real reboot/reinstall with quarantined
  files and a removed or relocated profile. The x64/x86 automated installer
  tests do not replace these checks. Manual acceptance was confirmed complete
  by the user on 2026-12-07.

### Targeted design consolidation

- [x] High priority: centralize composition exit policy as a small immutable
  value plus the existing coordinator, rather than adding a class hierarchy.
  Review [current termination](../src/ime/comp/finish.h),
  [captured cleanup](../src/ime/comp/cleanup.cpp), and
  [service exit entries](../src/ime/svc/composition.cpp). Make exit reason,
  preserve/discard policy, write authority, and operation results explicit.
  Preserve three distinct paths: active cleanup may request a write session
  and call `EndComposition`; host termination may erase only within its supplied
  callback cookie and must not end again; removed contexts permit no edits.
  Retain epoch/composition guards, at-most-once operations, actual HRESULTs,
  deferred-record ownership, and COM release/reentrancy ordering. Do not force
  all three mechanisms into one unconditional cleanup pipeline.
  `CompositionExitPolicy` now fixes exit reason, preserve/discard mode and write
  authority; `CompositionExitOutcome` retains each actual HRESULT independently.
  Owned cleanup, host termination and removed-context routes keep their distinct
  permissions and are covered by x64/x86 lifecycle regressions.
- [x] High priority: separate Settings baseline loading, draft rendering, and
  acceptance/persistence. Add a narrowly scoped draft-render operation shared
  by import, Restore Defaults, and DPI recreation, with a non-mutating language
  renderer also used by theme refresh. Draft rendering changes neither
  `baseline_config` nor the caller's bound configuration; only explicit
  load/accept operations may replace their respective state. Remove duplicated
  baseline save/restore around control population in
  [transfer](../src/tools/settings/transfer.cpp) and
  [window handling](../src/tools/settings/window.cpp). Preserve validation,
  confirmation, cancellation, save-failure, preview, and notification behavior.
- [x] Complete [Settings draft refresh](../src/tools/settings/binding.cpp)
  failure handling beyond the Space/Enter combo. Detect failures in other
  draft-bearing controls and keep the last applied baseline and revision. If
  an update stops partway, restore the previous draft or block saving until
  a retry applies the complete draft. Extend the [save regressions](../tests/tools/settings/save.cpp)
  to verify that a mixed draft cannot be saved and the same revision can be retried.
- [x] Consolidate the Settings language combo mapping into one small table of
  `UiLanguage` values and localized label fields. Reuse it for initial
  population, language refresh, and reading/writing the selection. Preserve
  option order and selection when relabeling; do not introduce MVVM.
- [x] High priority: keep installer cleanup policy/plan, execution outcome,
  diagnostic history, and remaining work separate, using plain records and
  functions. Validate a deletable user identity only for selected per-user
  cleanup; machine reboot bookkeeping is independent. Persist self-contained
  quarantine identities sufficient for later pending checks without requiring
  a live original profile. Use the two installer findings above as acceptance
  cases; preserve all existing consent, identity, path, and upgrade protections.
  `CleanupPlan`, `CleanupOutcome`, `CleanupDiagnostic` and
  `CleanupRemainingWork` are now separate records. Pending target checks rebuild
  quarantine paths from the persisted volume GUID/serial and file identity, not
  the original live or saved profile path. The x64/x86 installer actions suite
  covers machine-only restart work, mapped-file quarantine, first-error history,
  and pending inspection after `Profile` state is removed.
- [x] Isolate the [service fixture](../tests/ime/svc/flow.cpp) with per-run
  registry keys and temporary directories, restoring prior overrides and
  environment values while keeping the borrowed subkey string alive.
- [ ] Medium priority: consolidate repeated test registry/environment setup
  using the shared [ConfigRegistryFixture](../tests/common/configfixture.h)
  approach where appropriate. Isolate every module accessing configuration
  before constructing services or loading the tested DLL. Aborting assertions
  bypass destructors: safety must come from isolation, never from restoring
  real preferences.
  - [x] Settings 全套及所有独立测试入口在 COM/配置访问前启用统一私有注册表和
    临时 `LOCALAPPDATA`，禁用输入法自动激活，并用进程内计数回调隔离桌面 TSF
    配置通知；词典管理器复用同一注册表 fixture。专项回归覆盖冲突的
    合成缓存、窗口配置与保存、嵌套恢复及外层配置/数据保留。x64/x86 的 Settings、
    隔离专项、独立边界入口、Common、DictManager 和导入回归均已通过；
    其余模块继续按需迁移。
- [ ] Medium priority: build on the existing
  [CompositionLayoutTask and query/result split](../src/ime/comp/layout.h) to
  clarify first-edit and matching-key-release rechecks. Separate bounded
  diagnostic probing from [presentation orchestration](../src/ime/svc/composition.cpp).
  Retain one-shot scheduling, target/composition/epoch checks, and diagnostics
  inside valid TSF read sessions. Do not retain edit cookies, move host COM
  queries to background threads, or add input delays/debounce timers.
- [x] Share the [candidate paint model](../src/ime/ui/candpaint.cpp), line
  geometry, DPI padding, and color roles between Direct2D and GDI. Both backends
  use the same frame data, including on fallback, while retaining their native
  text alignment, buffering, and diagnostics. Skin regressions cover multiline
  text and padding alongside selection, paging, and viewport behavior.

Refactoring constraints: do not expand the engine's key-processing FSM for TSF
lifecycle concerns, collapse legitimately overlapping lifecycle flags into one
flat state, or introduce a global event bus. Preserve `CompositionLifecycleState`
member destruction order and CandidateUI's distinct object/HWND teardown rules.
Add focused regressions with each change; use affected x64/x86 builds/tests and
the existing cloud lint workflow, not a new local full-lint pass. Static review
and modeled tests do not certify real hosts or installer upgrade/reboot flows.

## IME skins

### Confirmed design and implemented first-phase source

- [x] Define all 21 bilingual skin names, each Chinese name having two characters,
  and all 42 Light/Dark palettes. See the [design catalog](ime-skins.md).
- [x] Complete the [per-skin colors and state diagrams](ime-skin-palettes.md):
  background, outer border, code title, candidate text, selected background/text/
  border, empty-message text, and enabled/disabled page text. Illustrate first
  page, last page, and empty candidates for both variants of every skin.
- [x] Provide the [registry design template](ime-skins.reg): 21 stable skin IDs,
  42 complete variants, and 13 explicit color fields per variant (546 values).
  Check data/diagram consistency and design contrast. This does not mean the
  reference template has been imported into the real user configuration.
  The source loader and desktop initialization now implement this contract.
- [x] Confirm [theme-combination rules](ime-skins.md#82-皮肤选项与主题模式):
  theme chooses brightness; skin chooses color family. Windows high contrast
  takes precedence, then app high contrast; both bypass skins without clearing
  the selection. Explicit Light/Dark selects that variant. The approved candidate
  automatic-source policy now uniformly uses App mode, including File Explorer
  and system search surfaces. Host detection and Windows-mode exceptions are
  deferred below. Default skin preserves existing colors.

### Phase 1: Implement the complete pure-color skin feature

Execute the following dependent steps in order; add focused regressions with
each behavior change rather than postponing all testing until the final gate.

- [x] Implement the [registry catalog contract](ime-skins.md#84-注册表配置契约).
  Store `ImeSkinId` as REG_SZ, separate from versioned `Skins\Catalogs`
  definitions and `Skins\ActiveCatalog`. Use REG_SZ for names/identifiers and
  REG_DWORD for schema/order and all 13 RGB24 roles; no packed REG_BINARY
  structure or serialized whole-skin string. Colors are `0x00RRGGBB` with a
  zero high byte, not COLORREF's channel order; convert explicitly for rendering.
  Keep the documented stable IDs and bilingual names, not A/B figure numbers
  or translated display names, as persistence identities.
- [x] Initialize the 21 complete Light/Dark definitions through the desktop
  settings flow, preserving existing catalogs and user preferences. IME reads
  must not create missing keys, change ACLs, or bypass restricted-host access.
  Validate schema, encoding, names/order, both variants, all required field
  types/ranges and contrast before publishing a value snapshot. Do not mix
  incomplete skins with fields from another palette. Diagnose real API failures
  and malformed configuration explicitly.
- [x] Publish catalog updates by staging and validating a new complete catalog
  before switching `ActiveCatalog` and updating the existing configuration
  sequence. Callers retain the established configuration-notification flow.
  On write/validation failure, preserve the old catalog, skin
  selection and effective colors; do not automatically delete catalogs that
  existing readers may still use. Resolve/copy colors outside Paint and cache
  the validated snapshot instead of querying registry fields during drawing.
- [x] Add `ImeSkinId` to the shared configuration field and synchronization
  mechanisms. Default missing legacy selections to `default`; reject invalid
  selections on save. Keep skin, theme, text scale and Comfort mode independent.
  Theme changes retain the skin ID; skin changes retain the theme. Preserve
  both preferences across high-contrast entry/exit. Reuse shared color resolution
  for candidate UI, the IME custom quick menu and candidate-style preview.
- [x] Use App mode for the candidate popup and candidate-style preview in all
  hosts, without adding Windows system-surface detection. Keep custom quick
  menus on their existing Windows-mode rule. Manual themes/high contrast stay
  unchanged; the source-policy boundary remains separate from skin loading.
- [x] Apply every required candidate color in Direct2D and GDI: bottom surface,
  outer border, code title/page information, ordinary candidate text, selected
  row background/text/border, empty-message text, and enabled/disabled page text.
  Keep `EmptyText`, `PageEnabledText` and `PageDisabledText` explicitly defined
  even when values equal other roles. Keep candidate numbers the same color as
  their row in Phase 1. Empty candidates must have no fake selection or paging.
- [x] Apply the same skin family to the IME custom quick menu: background,
  border, text, hover/current item, check marks, disabled state, separators and
  keyboard-focus cues. Keep hover, checked and focus states distinct. Do not
  reuse candidate-selection text or title accents indiscriminately for menus.
  Leave native scrollbars system-rendered in Phase 1.
- [x] Add Default plus five common choices and More to candidate settings.
  More opens an owned window with all 21 skins and current-theme sample cards;
  preserve a non-common current selection in the quick dropdown.
  Preview the edited selection without starting composition or recoloring the
  settings window. Preview must obey high-contrast priority, including when
  showing Light/Dark pairs. Save through the existing acceptance/notification
  flow; cancellation must not persist display edits, and failed saves must
  preserve stored values and report the actual error.
- [x] Refresh on saved configuration and system theme/high-contrast changes on
  each window's owning thread. Color-only updates must not steal focus, clear
  composition, change selection, repaginate or move the input caret. Do not set
  the host process's preferred theme. Preserve Direct2D failure diagnostics
  and equivalent pure-color GDI fallback behavior.

### Phase 1 acceptance

- [x] Isolate skin-only regressions in **QiQiSkinTest**, reusing the existing
  runner, retained traces, watchdog and private registry/LOCALAPPDATA fixture.
  Run the collection on x64/x86; default UI/Common/Settings no longer execute
  skin-specific cases. General configuration projections remain in place.
- [x] Verify all 42 variants and 546 explicit fields against the design data,
  including RGB24 conversion, isolated-registry round trips, missing/invalid
  IDs, wrong types/ranges/schema, missing Light/Dark roles, denied reads/writes,
  staged-update failure, and configuration notification/snapshot refresh.
  `QiQiSkinTest` first compares the design table, C++ built-in source and UTF-16LE
  registry template by stable ID, display name, order, variant and all 546
  explicit fields. Native cases verify RGB24 round trips, strict registry shape
  and malformed data, preserve the last-good snapshot on failures, exercise
  denied read/write and transactional publication failure, and assert that a
  configuration notification updates the live candidate appearance without
  changing page, selection or composition. The expanded collection passed
  serial Release runs on x64 and x86.
- [x] Verify first/last/empty candidate states, code title and paging colors,
  selected border, menu hover/check/disabled/focus states, and preview/save/
  cancel behavior. Check text roles at least 4.5:1 and selected-border versus
  ordinary background at least 3:1; do not substitute the decorative outer
  border for that measurement. Preserve the existing app high-contrast 7:1
  target and Windows system-color behavior.
  `QiQiSkinTest` now inspects the candidate paint model and real Direct2D/GDI
  frames for first, last and empty states, including title, candidate, selected
  background/text/border, enabled/disabled paging and empty-message roles.
  The custom-menu test paints hover, checked gutter, disabled text and keyboard
  focus, then verifies Windows system high-contrast colors. Settings coverage
  checks preview pixels plus cancel/save persistence boundaries. Every Light
  and Dark palette is checked explicitly at 4.5:1 for text and 3:1 for the
  selected border; skin-resolved app high contrast is checked at 7:1 and the
  Windows path is checked against system colors. Serial Release runs passed on
  x64 and x86.
- [x] Complete the environment and host matrix:
  - [x] Automated: cover all four Windows/App mode combinations, explicit
    Light/Dark, candidate/preview App-mode behavior with and without a host
    relationship, unchanged Windows-mode custom menus, system/app high-contrast
    entry/exit, horizontal/vertical layout, long candidates, paging, DPI/text
    scaling, Comfort mode, clipping and small-work-area scrolling. `QiQiSkinTest`
    reuses the existing display, layout and constrained-viewport cases with a
    real skin snapshot; the settings preview and Windows-mode menu are checked
    across the same source matrix. Serial x64/x86 `QiQiSkinTest`,
    `QiQiSettingsTest`, `QiQiUilessTest`, `QiQiCompositionLifecycleTest`, and
    restricted-input diagnostics passed.
  - [x] Real hosts: separately record Notepad or another ordinary editor, VS
    Code, Explorer address/search/rename, Start/taskbar search, a restricted
    input host, and a host-rendered UILess surface. Record only environment,
    architecture, DPI, theme, skin and pass/fail observations; do not log real
    input, candidate text, window titles or screenshots containing private
    content. Simulated callbacks and native TSF test hosts do not satisfy this
    sub-gate. The user confirmed the real-host acceptance, including the
    Feedback Hub skin and supported UWP synchronization retests below,
    complete on 2026-12-07.
    - [x] **Feedback Hub: candidate skin not applied** (reported 2026-11-21;
      target fix 2026-11-22). In QiQi Settings > Candidates, `Follow Windows` with
      `Peach Blossom` shows a pink preview, but Wubi candidates in Feedback Hub's
      **Summarize your feedback** field still show the default blue highlight.
      The retained log confirms `show_own_ui=true`, so Feedback Hub uses QiQi's
      own popup rather than host-rendered UILess UI. SearchHost hot-reloaded the
      skin while Feedback Hub had been constructed after the saved skin and only
      saw an unchanged config sequence; its `ime_skin_snapshot_` was never
      initialized. Constructor initialization now reuses dynamic settings setup.
      Search/taskbar user retest reads the latest saved skin; the user confirmed
      the Feedback Hub manual acceptance complete on 2026-12-07.
      Local log export: `C:\temp\qiqi-ime-events.log` (last modified 2026-11-21
      21:13 local time).
      - [x] **Runtime configuration Broker (implemented 2026-11-23):**
        the signed `QiQiIMEConfigBroker.exe` is the runtime authority for the
        real desktop-user configuration, skin catalog, revision, and user
        dictionary synchronization directory. Production clients no longer
        choose a registry path by readability and never fall back to package-
        private HKCU. They keep a process-local last-valid snapshot; key,
        focus, layout, and painting paths perform no DCOM. Native asynchronous
        COM calls refresh after the existing
        `kGuidCompartmentConfigVersion` wake-up, and explicit Settings, Quick
        Settings, backup, and dictionary writes use expected-revision saves.
        A failed Broker refresh retains the prior snapshot and returns the real
        HRESULT. Product registration is HKLM; x64 installs register both
        native and WOW64 interfaces/proxies. The implementation and validation
        matrix are documented in
        [config-broker.md](config-broker.md). Real-host Broker acceptance for
        Feedback Hub/UWP/Full Trust/LPAC was confirmed complete by the user on
        2026-12-07, separately from unit, x86/x64, synchronous, and native-async
        DCOM tests.
    - [x] **2026-11-28：UWP 宿主未应用用户词条排序。** 同一用户的复测中，
      SearchHost 和打包 Full Trust 宿主按预期把用户词条排在首位，UWP
      AppContainer 测试宿主仍采用默认顺序。用户提供的本机诊断导出：
      `C:\temp\qiqi-ime-events-user-dict.log`（不纳入仓库）。
      初步定位：该测试包的令牌没有 `lpacCom` 或 `registryRead`，手动 Broker
      探针在激活处返回 `0x80070005`。IME 按预期使用内置配置，不得到用户词库
      同步地址。导出区间没有捕获该包的冷启动，但后续调频均未请求；Full Trust
      已成功应用词库快照和 Broker 修订。不能据此判定其他 UWP 宿主也无法同步。
      隔离回归覆盖真实 AppContainer 令牌：`registryRead` 从冷启动读取快照并
      把置顶词排首位；零能力明确跳过同步，不把空能力列表误报成无效数据。
      真实支持宿主的 `lpacCom` / `registryRead` 复验已由用户于 2026-12-07
      确认完成；不记录真实输入或候选，不扩大生产权限。
- [x] Update user/developer documentation to distinguish implemented surfaces
  from design-only features; automated color checks do not certify all hosts
  or accessibility. Do not generate MSI packages unless explicitly requested.

### Phase 2 and exclusions

- [ ] Add tool-window skins in a later phase, with tool-specific color-role
  mappings rather than applying candidate colors indiscriminately.
- [ ] After Phase 1 acceptance, design/validate gradients, rounded corners,
  subtle separators and ordinary shadows with consistent Direct2D/GDI behavior,
  window bounds and hit testing. Colored glow remains deferred.
- [ ] Separately evaluate candidate-number/hint colors, candidate page-button
  hover/pressed states and native scrollbar adaptation; these require additional
  drawing/state/accessibility work, not just more palette entries. The Emoji
  scrollbar already uses the native geometry and paints the active skin.

### Deferred candidate host adaptation

- [ ] Evaluate Windows-mode exceptions for positively identified and real-host-
  validated taskbar/Start search or other specific system input surfaces.
  Current candidates and previews uniformly use App mode; no detection is
  implemented in this change. Classify the actual TSF context's UI, never an
  entire process solely by executable name, Microsoft signature, AppContainer
  identity or immersive flags. File Explorer address/search/rename fields and
  unknown/null contexts must remain on App mode. Document supported Windows
  versions, identification evidence and real-host results for every exception.
  Cache outside Paint and invalidate on context/host changes; reuse existing
  window information, bound probes, and avoid per-keystroke process/signature/
  UI Automation work. Diagnose actual detection failures without input text or
  window titles. App mode is not an application's private per-window theme.
  Validate source-switch correctness and detection counts/timings before enabling
  any exception.

Standalone tools and their menus retain App-mode themes for now; tool skins are
planned for a later phase. The floating status bar and its tooltips share the
candidate skin, using App mode when following Windows. Candidates
and their previews currently use App mode in all hosts. Custom quick menus
keep their existing Windows-mode rule. Do not recolor taskbar brand/mode icons, host composition text/
underlines, system dialogs, Windows-hosted TSF menus or host-rendered UILess
candidates. Skin editors and external images/scripts/skin packs require
separate design approval.

## Tracked follow-up

- [ ] **2026-12-30：只读宿主的界面语言菜单提示。**
  Windows 11 搜索框可以正常输入，但 `SearchHost.exe` 走 `registryRead`
  配置通路，点击「切换界面语言」会在客户端调用 Broker 前被拒绝
  (`0x80070005`)。复用[现有能力分流](config-broker.md)，在只读宿主的菜单中
  明确提示用户到桌面设置切换界面语言，不放宽写入权限。
  验收覆盖 Windows 搜索和可写桌面宿主；菜单第一项中英文输入模式及其快捷键保持不变。

- [ ] **2026-11-28 RAII／安全修复：补齐验证。** 在可独占剪贴板的交互式
  Windows 会话串行复跑 x64/x86 的 `QiQiCommonTest`、`QiQiTsfUiTest`、
  `QiQiCompositionLifecycleTest` 和 `QiQiDictManagerTest` 完整套件；
  专项回归通过不代表这些套件已通过。用真实 UWP 宿主复验 Broker 配置刷新和
  `full.idx` 只读加载，不扩大 AppContainer 权限。真实安装、卸载与重启检查
  沿用[现有 MSI 验收项](#high-priority-boundary-regressions)；推送后复跑云端 lint。

- [ ] **2026-11-28：Windows 系统触摸键盘与触控兼容性。**
  区分笔记本触控板（Touchpad）、系统触摸键盘（Touch keyboard）及触屏候选操作。
  先补齐基础兼容，再评估可选增强；键盘 UI 交给 Windows，不自研软键盘，
  不顺带扩展五笔引擎的手写、滑行输入能力。
  - [x] **优先：候选窗避让触摸键盘。**
    不再在宿主根 HWND 上注册通知。候选窗口只在请求自绘时，通过自身 STA 消息
    队列查询 `IFrameworkInputPane::Location`，从显示器工作区扣除键盘屏幕区域，
    保持“下方优先、必要时翻上”策略。完整遮挡时暂时隐藏候选，仍能在键盘收起后
    恢复；失焦、取消或宿主接管后停止查询。查询失败保留本次呈现最后一次有效区域，
    没有有效结果时用普通工作区；不增加权限，不由 IME 移动宿主或开关键盘。
    `QiQiCandidateInputPaneTest` 覆盖停靠/浮动、全遮挡恢复、失败/无效矩形、
    负坐标、混合 DPI、宿主替换、停止查询和 COM 计数。
    真实触摸设备与宿主验收仍由下一项单独完成；其他 IME UI 如需避让另行复用几何。
  - [ ] **优先：基础输入及真实宿主验收。**
    在 Windows 10/11 的桌面及 UWP/AppContainer 宿主验证字母、空格、回车、
    退格、中英文切换，以及键盘展开/收起时的组合与焦点生命周期。
    覆盖屏幕底部输入框、停靠/浮动键盘、多屏和混合 DPI；保留现有未完成输入
    策略，不抢宿主焦点，不由 IME 强制弹出键盘或增加 AppContainer 权限。
    添加针对遮挡几何及相关输入行为的隔离回归，真实触摸设备验收另行记录，
    不以鼠标模拟、单元测试或 TSF 类别声明代替。
  - [ ] **后续：触控板及触屏候选交互。**
    复验现有点选、右键及双指滚动通路，不接管系统保留的多指手势。
    触屏区分点按与滑动，支持取消并防止误选或重复提交；触控优化参考
    44×44 有效像素的点击目标及至少 4 有效像素的可见间距。
    保留键盘/鼠标既有行为，不以永久放大全部桌面候选窗代替触控适配。
  - [x] **提供首选触摸键盘布局接口。**
    正常构建通过 `ITfFunctionProvider` 提供系统内置简中优化布局偏好，不新增
    设置，也不强制应用布局或改变五笔引擎。识别 `VK_PACKET` 的 `0xF003`
    下一页及 `0xF004` 上一页，只在实际按下时翻页，已识别的私用字符不上屏。
    Windows 11 `26300.10188` 从任务栏打开键盘时未查询奇奇或原版 Sample IME；
    待遇到实际采用优化布局的宿主，再核验输入、中英及翻页。不把布局切换等同于
    系统触摸键盘承载候选。
  依据：[微软 IME 触摸键盘要求](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements#ime-and-touch-keyboard)、
  [首选布局接口](https://learn.microsoft.com/en-us/windows/win32/api/ctffunc/nf-ctffunc-itffngetpreferredtouchkeyboardlayout-getlayout)及
  [触控点击目标指南](https://learn.microsoft.com/en-us/windows/apps/develop/input/touch-interactions#hit-targets)。

- [x] <a id="wubi-w05"></a> **W05 / P1：离线拼音反查五笔码。**
  “输入习惯”提供 `EnableZPinyinLookup`（默认关闭），ZIP 字段为
  `enable_z_pinyin_lookup`。开启后，中文空闲时首码 `z` 进入独立反查状态。
  输入无声调的单字全拼（`v` 代表 `ü`）；候选显示当前词库中可用的最长五笔码，
  没有编码则显示 `(-)`。空格、回车或数字选字后回到五笔，`Esc` 取消，
  不改变首码 `z` 的默认临时英文行为、码内通配及未完成输入策略。
  [Unihan 单字索引](../THIRD_PARTY_NOTICES.md#unicode-unihan-pinyin-index)为
  双架构共用只读文件，不依赖网络、词组库或额外 AppContainer 权限。
  真实 UWP 宿主复验仍按[权限说明](uwp.md)进行；简拼、模糊音、词组和混输另行排期。
  - [ ] <a id="wubi-w13"></a> **W13 / P3 (data/license-gated):**
    Track a separate optional Pinyin/Wubi candidate annotation for the bundled Wubi data
    root decomposition (research 2026-11-19). Weasel itself renders only Rime
    candidate comments. The available example pipeline stores one character's
    roots, full code, readings and character-set marker in a compiled reverse
    dictionary, maps the root sequence to Private Use Area glyphs with a custom
    font, then writes the result to each candidate comment from a Lua filter.
    That example's `wb_spelling` data says its split data came from unspecified
    online material and names no original author; its root font lacks an embedded
    copyright/license field, and the repository has no declared license. Treat
    the architecture as reference only, not as redistributable source data.
    The approved GB2312 repertoire of 6,763 single characters is maintained in the
    [Excel workbook](../data/wubi86-decomposition.xlsx) and validated by the
    [data generator](../scripts/generate_wubi86_decomposition.ps1). Both
    architectures map the same external TSV read-only, independently of the
    active dictionary. `show_wubi_decomposition` is default-off and annotates only
    the highlighted, reviewed single character in the IME-drawn candidate popup
    during ordinary Wubi input and `z` lookup. The text-only pilot leaves candidate strings, ordering,
    and commits unchanged. Before importing external split data, verify its
    source/provenance and compatible redistribution license. Reuse
    neither general IDS decomposition nor code-to-key guesses as substitute
    evidence. Prefer generated, read-only SVG root glyphs/paths over a required
    installed PUA font so DPI, fallback and high-contrast behavior stay controlled;
    cache the validated snapshot outside Paint. The pilot shows root sequence,
    taken positions, full/short codes and the reviewed rule explanation; it does
    not guess absent splits. Verify root-name variants, component
    order, simplified/full-code behavior, supplementary characters, missing
    records and ordinary font fallback. Measure data and binary size, cover the
    visible list geometry/clip/paging/accessibility behavior, and record separate
    licenses/notices for the split data and glyph artwork. Phrase/sentence split
    rendering, PUA-font installation, stroke coloring and animation remain later
    work. The pilot does not establish production data coverage or host support.

    - [ ] **Offline stroke-highlight reference pilot (20 GB2312 characters):**
      Candidate outlines: [Hanzi Writer Data](https://github.com/chanind/hanzi-writer-data),
      from [Make Me a Hanzi](https://github.com/skishore/makemeahanzi), under
      the [Arphic Public License](https://github.com/chanind/hanzi-writer-data/blob/master/ARPHICPL.TXT).
      The upstream tree `68d10a4b21150cae5e1ebbd223eed289cf32d90c` has JSON
      files for all 6,763 GB2312 Han characters. File coverage does not
      verify stroke order or provide Wubi root mappings. Retain the license
      and identify modifications if redistributing processed outlines.
      Verify the provenance and redistribution terms of a per-stroke outline
      dataset, and pin its glyph and stroke-order version. Independently map
      each root used for coding to its stroke indices; allow nonconsecutive
      indices and leave unused strokes gray without guessing their roots.
      Include 器 (skipped roots), 优 (nonconsecutive strokes), 鼎 (selected
      roots only), and a last-stroke identifier case (label, not highlight).
      Verify the highlights and codes, and measure annotation time before
      expanding beyond the pilot. Use the
      [website annotation tool](../site/wubi.html) to mark
      strokes and preview take order independently of the IME. Review the
      draft mappings offline before adding graphics or animation to the runtime.

- [x] Investigation closed as an accepted host compatibility limitation
  (user decision, 2026-12-07): unfinished code becomes ordinary text when
  switching between VS Code's chat input and code editor in either direction
  with **Discard unfinished input** enabled. Switching to another application
  cleared the preedit in the same retest. The VS Code trace shows termination
  of the current composition while the window still has focus and a successful
  `SetText` call; success does not prove that the original input field changed.
  The first 2026-12-07 user retest reproduced both directions. Three captured
  terminations requested discard and returned `S_OK` from `SetText` but did not
  include range-empty observations. The termination callback now logs
  `range-before-discard` / `range-after-discard` with the actual `IsEmpty`
  HRESULT and `empty=0/1` (`-1` means unknown), without reading text. Each
  probe is followed by the existing epoch/composition guard.
  The subsequent `vscode2` capture contains five terminations with
  `IsEmpty: 0 -> 1` and `SetText=S_OK`. The user confirmed that chat/editor
  switches within VS Code retain text in both directions, while switching to
  Notepad or Log Monitor discards it. A user-authorized one-shot debugger
  capture reproduced the residual text, confirmed a host-owned
  `CInputContext::TerminateComposition` / `CACPWrap::OnLockGranted` call path,
  and detached automatically without a dump or text capture. The loaded IME
  matched its local DLL/PDB. The exact Electron PDB was unavailable from
  public symbol servers, so Code's nearest-export labels are not treated as
  resolved function names.
  Source comparison with the matching Chromium `150.0.7871.250` finds that
  [`CancelComposition` suppresses client-text publication during its TSF lock](https://github.com/chromium/chromium/blob/150.0.7871.250/ui/base/ime/win/tsf_text_store.cc#L703).
  This explains a possible host-owned synchronization boundary, but does not
  prove the exact captured Code branch. The user accepted this as a host
  compatibility limitation and ended further investigation on 2026-12-07.
  This closes the investigation, not the underlying behavior as fixed.
  No IME-side workaround or deletion after ownership ends is planned.
  The Chrome comparison retest exposes a separate failure after refocus:
  `SetText`, `SetSelection` and `GetTextExt` return `TF_E_INVALIDPOS`
  (`0x80040200`), but the old presentation path still publishes candidates
  through the window-corner fallback. Failed preedit writes now stop caret/
  attribute/placement work, suppress only the current candidate presentation,
  and propagate the real HRESULT to the edit callback. The owned composition
  remains available for a later successful normal update. The Chrome runtime
  result remains unverified; this boundary fix does not establish that the
  original first-input discard issue is fixed.
  Automated validation passed the x64/x86 composition-lifecycle and native
  UILess collections, including rejected-write recovery in the service path.
  The x86 full TSF/UI collection passed; the x64 full collection still stops
  at the separate [quick-menu keyboard/dismissal assertion](../tests/ime/ui/menufocus.cpp).
  Its retained failures are not counted as a pass
  and no unrelated menu behavior was changed.
  1. User retest completed: both in-window directions and external-application
     switching have distinct results.
  2. Range-state and native host-termination capture completed; the exact Code
     cancel/confirm branch remains unconfirmed. A cleared TSF buffer is not
     evidence that the original renderer input was updated.
  3. Further host-side confirmation and IME changes are not scheduled.
     Preserve candidate dismissal and never simulate Backspace or delete
     already committed text.

- [x] Fix Log Monitor status-text flicker without reducing its 100 ms drain
  frequency. Ordinary, diagnostic, and Metrics status controls now receive
  `SetWindowTextW` only when their text changes, including while capture is
  stopped. Focused GUI regressions count `WM_SETTEXT` on unchanged ticks and
  retain language/view/error refresh coverage.

- [x] Fix MSI uninstall failure when optional current-user data cleanup encounters
  a mapped user-dictionary cache (reported in 1.1.1 on 2026-11-16).
  Main-branch implementation now includes the two-choice wizard, protected
  same-volume quarantine, boot-session gate, and isolated regressions.
  Manual acceptance of real Windows Settings/full/basic/reduced entry,
  elevated completion and actual reboot/reinstall was confirmed complete by
  the user on 2026-12-07. Earlier source/fixture-only checks did not generate or
  install MSI packages.
  ETW recorded `Uninstall::RemoveDataFile` returning `0x80070005`; the
  `RemoveUserData` action exited with code 1, causing MSI error 1722, final
  status 1603, and rollback. Read-only inspection found the remaining
  `user_dict.qdict` in use by multiple hosts; an isolated reproduction of the
  current deletion API failed while mapped and succeeded after unmapping.
  This concerns the personal user dictionary/cache, not the three bundled
  default dictionaries (`wubi86_jidian.txt`, `wubi86_jidian_extra.txt`, and
  `wubi86_haifeng.txt`): normal MSI uninstall removes those bundled files
  regardless of the personal-data options. Keep that payload removal separate
  from two independent, unchecked-by-default uninstall choices:
  1. Delete the initiating user's configuration only; preserve dictionary data.
  2. Delete the initiating user's QiQi-managed dictionary data: the personal
     user dictionary, known compiled dictionary caches, phrase-frequency data,
     and known synchronization files; preserve configuration unless option 1
     is also selected.
  Compiled caches here include known QiQi-generated caches of bundled
  dictionaries in current-user managed locations, not just `user_dict.qdict`.
  Preserve external/custom-path source dictionaries, exports, backups,
  unrecognized files, and other users' data. Do not scan drives or delete by
  extension alone. Capture and validate cleanup locations before deleting
  configuration so either choice and their combination remain correct.
  Implement an interactive uninstall wizard with three stages:
  1. Data choices: show the two independent options above on the first page,
     explain the default retention and irreversible deletion scope, and let
     the user cancel before deactivation, unregistration, or data deletion.
  2. Uninstall progress: start only after explicit confirmation; remove the
     program and perform only the selected personal-data cleanup, retaining
     the choices throughout the operation.
  3. Completion: distinguish program removal failure from successful removal
     with complete, reboot-pending, or incomplete personal-data cleanup.
     When a restart is required, explain why and prompt the user to save work
     and restart Windows; do not force an immediate restart or require routine
     manual file deletion.
  Cover interactive entry from Windows Settings as well as MSI maintenance,
  not just the authored full-UI dialog. Provide Chinese/English text and
  verify the actual full/basic/reduced entry flows. Silent install/uninstall
  must not show a wizard; retain explicit choices, the same safety checks,
  accurate logs, and documented success/restart-required/failure exit statuses.
  Define backward compatibility for `QIQI_REMOVE_USER_DATA`. Upgrade removal
  must not opt in to either choice.
  Agreed plan: attempt immediate cleanup first. For a cache still mapped/in
  use, safely rename it to a unique pending-deletion name without replacing
  another file, then use an appropriately elevated operation to call
  [`MoveFileExW`](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-movefileexw)
  with a null destination and `MOVEFILE_DELAY_UNTIL_REBOOT`. Schedule only
  that isolated old cache, never its reusable original pathname, so reinstall
  or resumed use before reboot cannot cause newly created user data to be
  deleted. Preserve initiating-user ownership and path/reparse-point checks
  across elevation; do not resolve personal data from the elevated account.
  No resident cleanup process or routine manual deletion should be required.
  Distinguish files actually deleted, deletion successfully scheduled, and
  incomplete cleanup; successful scheduling is not proof of boot-time deletion.
  Clearly tell the user when program removal is complete but personal-data
  cleanup requires a restart; do not force an immediate restart.
  Persist this product's pending-restart state separately from removable user
  preferences and MSI-owned files, so uninstall and option 1 cannot erase it.
  Keep the initiating-user identity, validated pending-deletion targets, and
  reliable boot identity sufficient for the next installer to check the state
  across elevation, architecture, and UI-language changes.
  Before a subsequent install changes files or registration, check pending
  state left by QiQi uninstall. If the required system restart has not occurred,
  explain why and block installation until the user restarts Windows; cover
  full/basic UI and silent installs with explicit diagnostics and a documented
  non-success exit status. Logging off is not a system restart, and unrelated
  software's generic pending-reboot flags must not alone block QiQi installation.
  After a verified restart, validate the isolated pending targets are gone
  before clearing the marker and permitting installation. If cleanup is still
  incomplete, report the actual problem and preserve the state rather than
  claiming success or repeatedly demanding restarts without diagnosis.
  Report rename/scheduling/state-persistence failures explicitly rather than
  claiming success or rolling back the entire uninstall solely because optional
  cache cleanup is incomplete. Do not treat every access-denied error as a
  mapped-file failure or weaken permission/path validation.
  Preserve actual HRESULT/Win32 diagnostics without logging dictionary contents
  or private paths. Add isolated immediate/mapped deletion, rename/scheduling
  failure, reboot-pending reporting, original-path reuse, partial-cleanup,
  all four configuration/dictionary option combinations, and preservation of
  external source dictionaries/backups and default-retained personal data.
  Cover same-boot installation refusal, verified-restart cleanup checks,
  pending-state survival after configuration deletion, unrelated pending-reboot
  flags, marker read/write failures, first-page defaults and pre-execution
  cancellation, choice preservation, completion/restart messages, and actual
  Settings/full/basic/reduced/silent and Chinese/English installer paths.
  Use fixtures or mocked scheduling/boot identity, not real reboot deletion
  of personal files; preserve upgrade guards. MSI rollback must not imply
  deleted personal data was restored. These changes do not alter any already
  installed `v1.1.1` package's cached uninstall sequence.

- [ ] Deferred: Investigate taskbar input-indicator disappearance and theme-aware icons.
  Follow the [research and validation record](input-indicator.md). The registered
  brand resource now uses the documented white box, black glyph, and 1px
  half-opaque black frame; its DLL resource ID and registration index are unchanged.
  Validate the updated brand in the actual taskbar and Win+Space switcher,
  including light/dark/high-contrast backgrounds, DPI, focus changes, and IME
  switching. Mode-icon theme refresh and disappearance remain separate checks.
  The prepared transparent black/white assets are not registered brand icons.
  Do not treat fixed-color contrast designs, resource generation, or the
  unsuccessful public `SetIcon`/`SetIconMode` probe as proof of automatic
  brand-color inversion.

- [ ] Audit and validate compatibility with the Windows-style Shell.
  Record manual results using the [offline interactive checklist](shell-checklist.html).
  Existing TSF, `UIELEMENTENABLED`, and `IMMERSIVESUPPORT` registration is
  a starting point, not proof of complete compatibility. Check the actual
  taskbar/Win+Space experience, focus and IME switching, desktop and
  AppContainer/restricted hosts, DPI, and supported Windows versions.
  Record real-host results separately from unit tests and category declarations.

- [x] Immediately after the current source-file split is complete, build two
  dedicated installable IME host fixtures for restricted/package validation.
  Keep these as opt-in integration hosts, not default CTest dependencies:
  - **UWP / AppContainer host:** create the smallest C++/WinRT XAML package
    that contains an editable `TextBox`. Do not declare `runFullTrust`, broad
    filesystem/registry access, networking, process or device capabilities.
    Display and log `TokenIsAppContainer`, package identity and package scope.
  - **Packaged full-trust host:** create a Win32/WinUI packaged host with a
    normal editable control, package identity and `runFullTrust`, similar to
    Feedback Hub. Do not disable MSIX registry virtualization. Its own test
    action may seed a known QiQiIME value in the package-private registry to
    reproduce stale/shadowed configuration while leaving all real user settings
    untouched; log that `TokenIsAppContainer=false` and package identity is
    present.
  Both hosts must expose TraceLogging/ETW and a persistent diagnostic export
  suitable for Log Monitor, without recording entered text, candidate contents,
  clipboard data, window titles or filesystem/user paths. Record startup,
  package/token state, TSF activation/deactivation, focus changes, compartment
  notification values, preserved-key registration/replacement, config/skin
  sequence observations, selected skin ID, and actual HRESULT/API errors.
  Exercise first-load skin, hot skin change, host restart, UWP-supported
  compartments/preserved keys, and the desktop-only status/thread/language-bar
  sinks separately so unsupported contracts are distinguishable from failures.
  Produce separately installable, side-by-side and uninstallable development
  MSIX packages for both hosts, with repeatable packaging scripts and a
  documented test-certificate installation flow. Do not commit signing private
  keys or include these test hosts in the QiQiIME product MSI.
  The three UWP/AppContainer hosts are implemented at
  [tests/hosts/uwp](../tests/hosts/uwp/README.md), with `zero`, `com`, and `reg`
  profiles sharing the same application sources, including
  synthetic Search Contract fixtures, privacy-safe TraceLogging/LocalState
  diagnostics, and a repeatable signed-MSIX/installer flow. The packaged
  full-trust host is implemented at
  [tests/hosts/fulltrust](../tests/hosts/fulltrust/README.md), with
  `Windows.FullTrustApplication`/medium-IL identity, default registry
  virtualization, a real Rich Edit input target, TSF search-provider probing,
  package-private shadow injection, desktop-state comparison, and installable
  MSIX packaging. The three separately signed UWP packages were temporarily
  installed and launched to verify their actual capability combinations. The
  user confirmed the real-host IME acceptance complete on 2026-12-07.

- [x] Extend the restricted-host matrix with a dedicated LPAC launcher and
  matching packaged-AppContainer upgrades. Keep the existing
  `zero` profile as the capability-free UWP/AppContainer baseline; the `com`
  and `reg` profiles are separate package identities. Add an opt-in launcher that creates an explicit
  AppContainer profile/package SID, configures
  `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`, and sets
  `PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY` to
  `PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT`. Add a launcher mode
  that verifies `TokenIsAppContainer=true`, attempts
  `TokenIsLessPrivilegedAppContainer`, and verifies absence of `S-1-15-2-1`.
  Some supported Windows builds return `ERROR_INVALID_PARAMETER` for
  `TokenIsLessPrivilegedAppContainer`; in that case the launcher must retain
  the explicit all-packages opt-out proof and the child must expose it as an
  inferred LPAC fact. Do not require `S-1-15-2-2` to appear in `TokenGroups`;
  it is an ACL/group concept and may be enforced without appearing in the
  enumerated group array. Upgrade the UWP fixture
  or a close LPAC-compatible Win32 fixture to report those token facts, plus
  its capability SIDs, without logging user/package-sensitive paths. Cover
  distinct broad-group, package-only, zero-capability, `registryRead`, and
  legacy `lpacCom` runs (never combine capabilities by default). The standalone fixture is
  implemented at [tests/hosts/grpperm](../tests/hosts/grpperm/README.md). Smoke
  coverage verifies access denial for the zero-capability profile, the registry
  read granted only to `registryRead`, and COM initialization (but not ordinary
  TSF thread-manager activation) for `lpacCom`. A real interactive `lpacCom`
  run accepted ordinary text while `CoCreateInstance(CLSID_TF_ThreadMgr)`
  returned `ERROR_ACCESS_DENIED`, confirming that `lpacCom` must not be treated
  as broad TSF/UI access. Signed QiQi DCOM-broker real-host acceptance was
  confirmed complete by the user on 2026-12-07. The launcher owns child lifetime and temporary
  profile cleanup; unsupported profiles and extra arguments are rejected with
  stable exit codes. The fixture is tested only by its standalone CTest tree
  and is not included in the normal QiQiIME CTest run or product MSI.

- [x] Scope the SAFEARRAYs for UIA runtime IDs and selection in
  [canduia.cpp](../src/ime/ui/canduia.cpp). The shared COM helper transfers
  ownership to the caller only on successful population. The failure regression
  checks the original HRESULT, null output, and release of an inserted provider.

- [x] Harden candidate owned-window handling for missing or stale host HWNDs.
  Production presentation now requires a valid root owner, hides any stale
  popup, retains the display request and composition, and automatically retries
  after a later layout update supplies a valid host. A window that becomes
  invalid between owner lookup and creation is deferred rather than recreated
  unowned. Diagnostics distinguish missing, invalid, and destroyed owners
  without recording input text. Focused x64/x86 tests cover successful-but-null
  and failed `GetWnd` with null Win32 `::GetFocus()`, invalid/stale HWNDs,
  owner-switch and owner destruction, plus automatic recovery after a valid
  owner returns. Keep Win32 `::GetFocus()` (HWND) distinct from
  `ITfThreadMgr::GetFocus` (document manager).

- [x] Implement candidate-window notifications for
  [light-dismiss surfaces](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements#ime-candidate-window-interaction-with-light-dismiss-surfaces).
  The native popup sends `EVENT_OBJECT_IME_SHOW`, `EVENT_OBJECT_IME_HIDE`, and
  `EVENT_OBJECT_IME_CHANGE` through `NotifyWinEvent` with its HWND,
  `OBJID_CLIENT`, and `CHILDID_SELF`. Notifications follow actual visibility and
  geometry, including layout/DPI changes and native destruction; unchanged
  state and hidden staging do not generate duplicates. Scoped native-event
  regressions cover ordering, identifiers and teardown. UILess/blocked or
  uncreated native UI does not announce a visible popup.

- [ ] Validate candidate light-dismiss integration with real transient surfaces.
  Recheck SearchHost while composing and moving the taskbar between bottom,
  top, left and right, including mixed-DPI displays and without refocusing.
  Record the IME WinEvents, TSF text rectangles and actual popup rectangles.
  Do not treat the automated notification contract as proof that stale host
  caret coordinates or taskbar-search placement are fixed.
  The first-key stale-extent path now requests one guarded asynchronous
  confirmation for a visible native popup without a Win32 caret. Captured
  confirmation callbacks still returned stale whole-composition coordinates.
  Position queries now use a clone collapsed to the composition start, following
  the reviewed Weasel approach without modifying the original range/selection.
  A later marked capture showed that collapsed-start and selection/display
  extents can all remain stale before and after the first edit. One matching
  first-key release now triggers an additional guarded read, following Weasel's
  release-stage update boundary without modifying key handling or adding timers.
  Automated moved-work-area and stale-task regressions do not replace this host
  check.

- [ ] Audit IME DPI scaling against the
  [desktop-application DPI requirements](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements#dpi-scaling-support-for-desktop-applications).
  Existing monitor-DPI queries and scaling helpers are a baseline, not a
  completed conformance check. Ensure the IME DLL inherits the host's DPI
  awareness: audit its embedded manifest, process-level awareness setters,
  and reachable shared code. Review and justify any temporary thread-DPI
  overrides, restoring the host context on every exit and reentrant path.
  Keep standalone tool EXEs' DPI policies separate from the in-process IME.
  Verify candidate/status/menu UI, fonts, icons, geometry, and hit testing
  across DPI-unaware, system-aware, and per-monitor-aware v1/v2 hosts.
  Check TSF caret extents and Win32 fallback coordinate virtualization,
  GetDpiForMonitor/GetDpiForWindow selection, error/fallback diagnostics,
  and avoidance of double scaling. Cover mixed-DPI monitor transitions,
  dynamic DPI changes, negative coordinates, and 100/125/150/175/200% scales
  with focused regressions and real-host validation on x64/x86.

- [x] Audit and complete
  [IME candidate-list accessibility for Narrator](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements#ime-accessibility).
  The native candidate popup now exposes an exact
  `UIA_AutomationIdPropertyId` value of `IME_Candidate_Window`, a fragment-root
  list with current-page item providers and `UIA_NamePropertyId` candidate text.
  Visual code annotations are intentionally omitted from `UIA_HelpTextPropertyId`
  so Narrator announces the selected character or phrase rather than its code.
  Selection items expose
  `UIA_SelectionItemIsSelectedPropertyId` and support selection through the
  existing candidate callback. The popup raises `UIA_MenuOpenedEventId`,
  `UIA_MenuClosedEventId`, and `UIA_SelectionItem_ElementSelectedEventId` only
  for actual native visibility; candidate/selection changes clear stale item
  state, and UILess presentation does not announce a nonexistent HWND.
  Events originate from the actual root/current item provider so clients can
  correlate them with the exposed tree, and are skipped when no UIA client is
  listening. Candidate-tree changes raise structure invalidation before the
  new selection event. Focused x64/x86
  regressions cover provider properties, sibling navigation, hit testing,
  runtime IDs, selection, `WM_GETOBJECT`, open/close and UILess gating.
  Real Narrator output remains a separate manual-host check because unit
  providers and event observers do not certify speech behavior.
  These UIA events do not replace the IME light-dismiss WinEvents above.
  Add property/event regressions using synthetic candidates and manual
  Narrator validation; do not capture real input or candidate text in logs.

- [x] Implement UI Automation support for candidate-window paging controls.
  Previous/next controls are stable UIA Button providers with localized names,
  stable Automation IDs/runtime IDs, enabled/offscreen state, hit testing,
  `IInvokeProvider`, and fragment sibling navigation alongside candidate items.
  The candidate list exposes current/total page status, and paging raises status/
  enabled property changes after structure invalidation. Hidden controls are not
  present on single-page lists; boundary controls remain visible but disabled.
  Focused x64/x86 regressions cover first, middle, last, and single-page states.
  Real control discovery and speech remain subject to separate Inspect/Narrator
  validation; automated providers and events do not certify the spoken output.

- [ ] Audit and complete UI Automation and Narrator support for the standalone
  tools: Settings, Dictionary Manager, and Log Monitor. Keep native
  `BUTTON`, `EDIT`, `COMBOBOX`, `ListView`, `TreeView`, tab, toolbar, and dialog
  providers intact; do not replace a usable Windows provider solely to add
  presentation metadata. Inventory owner-drawn/custom controls and list rows,
  including Fluent toggles, combo items, toolbars, inline dictionary editing,
  splitters, menus, status text, and changing Metrics/log views. Provide stable
  localized names, roles, values, enabled/checked/selected/offscreen states,
  item selection and keyboard focus behavior, and required property or structure
  events where the native provider cannot represent the displayed state.
  Preserve `WM_GETOBJECT` and subclass forwarding so custom handling does not
  break the host UIA provider. Add synthetic-data UIA regressions for x64/x86
  across language, theme/high contrast, DPI/text scaling, dynamic recreation,
  empty/error states, paging/filtering, and focus changes. Validate the resulting
  trees and announcements with Inspect/Accessibility Insights and real
  Narrator; do not log user dictionary entries, log messages, paths, clipboard
  content, or other private tool data. The candidate-window provider is not a
  substitute for this standalone-tool work.

- [x] Complete and validate TSF UILess-mode conformance.
  Candidate UI now publishes the active `ITfDocumentMgr`; the first update
  reports all candidate fields and subsequent updates report only changed
  document/count/string/selection/page flags. Empty lists return `S_FALSE` from
  `GetSelection`. The host's `pbShow` result controls native visibility: a false
  result remains hidden across updates and receives the required initial
  `UpdateUIElement`, while own-UI approval follows the ordinary popup path.
  Manager queries, `BeginUIElement` failures and invalid IDs cannot fall back
  to an unnegotiated popup. Begin/Update/End preserve actual HRESULTs, stale
  callback guards and reentrant document ownership; End clears the association
  only if no replacement presentation has begun. Failed retirement keeps its
  exact manager/ID and old snapshot as pending teardown, blocks replacement
  Begin, and is retried until End succeeds rather than abandoning the
  registration. Mock regressions cover manager/Begin/update/end failures,
  invalid IDs, host hide/reshow, exact update flags, manager replacement and
  stale/reentrant compensation. A native TSF test activates a real
  `ITfThreadMgr2` UILess thread and verifies `ITfUIElementMgr`/Sink IDs, all-first
  flags, subsequent flags, document identity, hidden visibility and lifecycle
  end on x64/x86. External full-screen hosts may still need separate rendering
  validation, but the Windows UILess contract is no longer backed only by mocks.
  Candidate registration ownership is now driven by a dedicated
  `Idle`/`Beginning`/`Active`/`Updating`/`Retiring`/`Ending` FSM rather than
  scattered service, UI, and presentation booleans; direct transition-table
  tests cover blocked nested Begin/Update/End and failed-retirement recovery.

- [ ] Implement and validate the Windows IME search-integration APIs.
  **Deferred.** API implementation and automated contract coverage are in place,
  but real Windows taskbar-search acceptance is still open. In a Win+S retest on
  Windows 11 build 26300.9911, the diagnostic DLL loaded in SearchHost and
  registered its function provider (`S_OK`). The only `GetFunction` request
  was for a different interface; no candidate query or integration-style call
  was observed. TSF allowed the ordinary popup and search still used the
  uncommitted raw code. The user reported the same Win+S behavior with a built-in
  Microsoft IME on that system. This suggests a possible host or system
  limitation, but the cause is unconfirmed. Keep this item open until real
  pre-commit results use the conversion candidates.
  `ITfFnSearchCandidateProvider` is exposed through
  `ITfFunctionProvider::GetFunction`. `GetSearchCandidates` performs a read-only
  Wubi lookup and returns immutable `ITfCandidateList` objects without changing
  live composition or emitting TSF/input events. Search application IDs and
  queries are not retained or logged; `SetResult` deliberately returns
  `E_NOTIMPL` so search selection never silently learns sensitive query history.
  Candidate UI implements both `ITfCandidateListUIElementBehavior` and
  `ITfIntegratableCandidateListUIElement`: Searchbox integration hides the TIP
  popup, advertises active selection and candidate numbers, accepts host
  selection, routes supported keydown operations through the ordinary service
  state machine, and supports selected/final-exact finalize plus abort.
  Integrated `GetString` exposes raw values without display-only code hints;
  ordinary UILess hosts retain their annotated display strings, and both modes
  preserve the global provider/UI index mapping. The independent
  `QiQiSearchIntegrationTest` covers COM discovery, candidate enumeration/clone,
  provider no-side-effect behavior, privacy feedback, all integration methods,
  cross-page selection, exact/raw finalization, and cancellation. The diagnostic
  regression checks provider identity after mock-manager activation and uses
  real private in-process ETW with synthetic canaries to verify log redaction.
  Native provider registration does not establish discovery of the search
  interface, and passing mocks does not replace host acceptance. Native UILess
  acceptance also verifies Behavior and Integratable QueryInterface support.
  Privacy-safe `SearchIntegration` diagnostics distinguish provider registration,
  function requests, candidate queries, style negotiation, and feedback;
  [capture instructions](log.md#search-integration) require activation/discovery
  coverage before drawing conclusions about missing calls.
  This remains Windows TSF contract conformance, not a claim that every external
  search host or Secure Desktop control has been manually exercised.

- [x] Add automated conformance tests for
  [Microsoft's IME icon requirements](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements#ime-icons).
  [icons.ps1](../tests/ime/icons.ps1) validates the registered
  [qiqiime.ico](../data/qiqiime.ico) as a source asset, including every supplied
  32-bit alpha frame, required 16/20/24/32/40/48px sizes, neutral black/white
  artwork, opaque white box, black glyph, exact 1px 50%-black outer stroke and
  unclipped standard square variant. QiQiIME uses the standard brand variant;
  no upper-left-rounded "new" asset is registered, so rounded-corner checks do
  not apply and the square corners are asserted intentionally.
  `QiQiImeRuntimeIconTest` loads the actual x64/x86 IME DLL group-icon directory
  and verifies all embedded frames rather than relying on Windows scaling a
  missing size. It also validates every runtime mode icon returned through
  `GUID_LBI_INPUTMODE`: fixed white glyph, exact 1px 50%-black outer stroke,
  neutral antialiasing, transparent unclipped margins, light/dark compositing
  contrast, and identical pixels across app/taskbar theme changes. Direct
  16px (indicator) and 20px (UAC) render paths are both covered. Standalone tool
  icons remain outside this IME-only contract.

- [x] Replace standalone Settings transfer and the custom Dictionary Manager
  backup format with one complete ZIP backup format.
  Settings exposes “Restore backup...” / “Create backup...” on the existing
  Dictionary page. A restore requires Merge or Replace, applies immediately
  after full validation, refreshes Settings, and does not roll back if the
  Settings window is later cancelled. Creation exports the saved consistent
  state, not unsaved draft edits. Bare `.json` and the former `.qbak` format are
  intentionally unsupported.
  Use UTF-8 JSON (`.json`) for configuration, with explicit `format` and `version`,
  native boolean/numeric values, and stable string enum names. Use ZIP (`.zip`)
  for complete backups containing configuration JSON, user dictionary, phrase
  ordering data, and any selected custom primary dictionary. Do not export
  machine-specific absolute paths; restore bundled files using portable references.
  Validate the
  entire input before applying changes, and explicitly report write failures
  or partial restoration rather than claiming success. Reuse shared configuration
  field definitions and file helpers, remove the superseded custom parser, and
  add focused round-trip, malformed-input, validation, and failure-path tests.
  Treat imports as untrusted input: strictly validate types, ranges, enum names,
  format/version, and reject unknown fields and duplicate keys with actionable
  field-specific errors. Missing settings retain their current values. Only explicitly supported settings may be
  imported, never arbitrary registry keys or machine-specific paths. Show a
  conflict-mode choice before restoring. Validation failure or cancellation must
  leave the current state unchanged; failed or partial writes retain the actual
  HRESULT and explicitly disclose that effects may already exist.
  The dictionary manager now uses miniz to write a Deflate-compressed,
  CRC-checked portable ZIP with
  `manifest.json`, `config.json`, user dictionary and phrase-order text files,
  plus `custom-primary.txt` or `custom-primary.qdict` when a custom primary
  dictionary is selected. `.qbak` input is intentionally rejected. Restore
  fully validates archive structure, manifest references, configuration JSON
  and every dictionary entry before applying changes; partial write/refresh
  failures retain the actual HRESULT. Common code owns the archive contract and
  UI/result helpers; engine code owns `WubiEngine` state and custom dictionary
  validation so `qiqi_common` never depends on `ime` or either tool. Settings and
  Dictionary Manager share that layer without referencing each other.

- [x] High priority: add an independent prefix-completion setting.
  Use "编码补全" / "Code completion" as the Chinese / English UI labels.
  Preserve the current enabled default. When disabled, show only exact code
  matches while retaining valid short-code candidates. Persist the setting,
  expose it in the settings UI, and add focused lookup/configuration tests.
  Prioritize this task over the short-code and single-character controls below.

- [x] <a id="wubi-w03"></a> **W03 / P1:** Add full-code practice, off by default.
  `FullCodePractice` (`full_code_practice` in backups) restricts input and
  four-code auto-commit to exact candidate pairs verified against the
  [Haifeng reference](../THIRD_PARTY_NOTICES.md#wubi-full-code-practice-reference)
  and existing phrase rules. Includes genuine three-key full codes and
  supplementary characters. Temporarily suppress completion and wildcards
  without changing saved preferences or dictionary data. Unknown aliases
  remain available in ordinary mode. The shared `data\full.idx` is opened
  read-only on enable under the existing AppContainer permissions. No FSM
  states, events or transitions are changed.

- [x] <a id="wubi-w02"></a> **W02 / P1:** Add single-character mode (off by default)
  to the Settings Candidates page. Exact, prefix and wildcard lookups filter
  multi-code-point words, including user and pinned phrases, before candidate
  limits, paging and unique four-code auto-commit. Unicode surrogate pairs
  representing one code point remain eligible. The filter does not modify
  dictionaries, phrase creation/learning data, punctuation keys or temporary English.
  Configuration refresh rebuilds active Wubi candidates without ending the
  composition. Persist as `SingleCharacterMode` (DWORD 0/1) and
  `single_character_mode` (backup Boolean).

- [x] <a id="wubi-w06"></a> **W06 / P2：可选 CapsLock 中英切换。**
  「输入习惯」的 `CapsLockToggleMode`（ZIP 字段 `caps_lock_toggle_mode`）
  默认关闭。启用时单按 CapsLock 切换，长按只切一次。若 Shift 已按住，
  CapsLock 不切换；若 CapsLock 已切换且仍按住，再按 Shift 不会再切一次。
  沿用既有模式切换、TSF 同步和未完成输入策略，
  不新增 FSM 状态。系统已开启大写锁定时五笔中文仍可用，英文按系统大小写。
  不模拟按键、不改系统锁定状态，真实键盘灯和宿主行为仍需实机验证。

- [x] <a id="wubi-w01"></a> **W01 / P1:** Persist three Space/Enter behaviors
  for Wubi composition on the Settings Input page:
  - "空格选字，回车输出编码" (default): Space commits the highlighted
    candidate; Enter commits the raw code.
  - "空格选字，回车清码": Space commits the highlighted candidate;
    Enter cancels the current composition.
  - "回车选字，空格清码": Enter commits the highlighted candidate;
    Space cancels the current composition.
  The selection key follows `clear_on_empty_4code` when no candidate exists:
  cancel if enabled, otherwise commit the raw code. The clear key uses the same
  cancellation as Esc. Keyboard prediction and execution share the Wubi-only
  mapping without changing FSM states or the transition table; shortcuts,
  temporary English, and host requests to finalize raw input remain unchanged.
  The registry DWORD `SpaceEnterMode` uses 0/1/2 in the order above; backups
  store stable string names under `space_enter_mode`.

- [x] <a id="input-path-allocation-metrics"></a> Measure input-path allocation pressure and deferred edit-session retention.
  Count allocations and allocated bytes per key/edit request, including result
  snapshot copies and stored callbacks; measure snapshot size and requeue counts.
  Track pending edit-session count and retained-byte peaks under normal and slow
  host delivery. Measure heap usage after sustained input and queue drainage to
  distinguish temporary retention, leaks, allocator caching, and fragmentation.
  Compare metrics-disabled and metrics-enabled runs to quantify measurement
  overhead. Use evidence before changing snapshot ownership, callback storage,
  or introducing object pools; do not record input text or candidate contents.
  `QiQiInputMemoryBenchmarkTest` compares unhooked/wrapper-only/counter-enabled
  processes with private Metrics on/off, normal/delayed delivery of 1,024 keys
  per full-profile case, actual snapshot/callback copies, and heap observations
  after drain/teardown. Exact counts and complete tracked-allocation release
  are checked; full x64/x86 Release profiles and calibration checks passed.
  The private-registry route is not production Broker-cache timing;
  native heap changes do not alone establish leaks, caching, or fragmentation.
  See the [baseline commands and scope](dev.md#tool-and-input-memory-performance-baselines).
  - [ ] <a id="benchmark-shared-session-rejection"></a> Investigate one unhandled
    synthetic key in the x64 instrumented Metrics-on/counter-disabled normal
    case observed during shared-session checks. The cause is not confirmed;
    52 later independent x64 instrumented check processes passed, including
    40 exact baseline-then-instrumented paired runs and 20 runs after detailed
    diagnostics were added. Every run verifies a clean benchmark-thread
    Shift/Ctrl/Alt/CapsLock state before timed key delivery. Failure-only evidence
    now retains synthetic phase/index, pending queue, mock-context facts/HRESULT,
    lifecycle/profile/password, Chinese/composition/transition state and current
    keyboard state. Related CapsLock, UILess, input-Metrics ETW, boundary and
    composition-lifecycle regressions passed on x64/x86. Keep this open because
    a later pass does not erase or explain the earlier failure. Never retry
    failed samples or count an unhandled key as accepted.

- [ ] <a id="wubi-w07"></a> **W07 / P2:** Add configurable hotkeys and selectable
  Haifeng/Jidian key presets.
  Verify the default bindings against documented versions before defining the
  presets, and confirm whether they cover shortcuts only or broader key behavior.
  Let users select a preset in settings and customize individual bindings.
  Validate conflicts, persist configuration, and safely replace registered TSF
  preserved keys when settings change. Preserve current defaults and restricted
  input behavior; add focused configuration, registration, and key-handling tests.
  Replace a binding with `ITfKeystrokeMgr::PreserveKey` for the new key first,
  then `UnpreserveKey` for the old key only after registration succeeds. Keep
  the previous binding and report a conflict when registration returns
  `TF_E_ALREADY_EXISTS`. Implement `ITfPreservedKeyNotifySink::OnUpdated` as an
  optional conflict-state observer for preserved keys becoming available or
  unavailable; it reports only `TF_PRESERVEDKEY`, so requery with
  `IsPreservedKey`. Do not use the notify sink to trigger commands or as the
  hotkey update mechanism; command dispatch remains in `OnPreservedKey`.
  Include optional comma/period paging, a code-hint toggle, an open-settings
  command and a Shift+Delete alias, with explicit punctuation/application-conflict
  handling. Add bindings for single-character mode, character sets, conversion,
  mixed input, readings and root hints only as those capabilities become available.
  Do not advertise one Rime/QQ/Sogou binding set as a cross-platform standard.

- [ ] Long-term, deferred (W13 / P3 extension): show candidate-specific Wubi root-code hints.
  Display the roots used to encode each candidate beside its label, including
  roots selected by phrase-coding rules rather than full decomposition of every
  character. This is not a keyboard root chart or stroke animation. Before
  implementation, verify redistribution licenses for decomposition data and
  root fonts, Wubi consistency with active dictionaries, and handling of
  short codes and identification codes. Add an optional display setting and
  validate rendering and hint accuracy when this task is scheduled; do not
  import data or implement the feature yet.
