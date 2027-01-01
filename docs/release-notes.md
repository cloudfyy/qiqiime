# QiQiIME 1.7.5 输入切换、词库和草稿恢复修复

数字版本：`1.7.5`；发行标签：`v1.7.5`。

- **输入切换**：停用输入法时，词库写入留在后台处理；宿主不再等待未完成的
  Broker 写入。按键和编辑会话以 HRESULT 报告异常，嵌套按键保留外层计时关联。
- **词库与设置**：排队的词库操作只写入提交时选中的词库；切换后拒绝旧操作。
  完整备份用同一份配置选择词库并生成归档，迟到的配置响应不再误报刷新失败。
- **标注**：原生工具与网页可另存恢复副本，保留兼容标注和字清单，不覆盖原草稿。
  网页每次最多并发获取四个字形。修正「帐」「幞」及同类字的拆分，编码不变；
  源码草稿的 2,121 条标注均通过离线字形导出。
- **构建与验证**：vcpkg 按锁定清单检查依赖；日志监视器不重绘没有变化的列表。
  程序与标注提交通过 [CI](https://github.com/cloudfyy/qiqiime/actions/runs/53140640083)
  和[网站检查](https://github.com/cloudfyy/qiqiime/actions/runs/53140640152)。
  后续修正云端诊断后，主分支 `3231e5cc` 的
  [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/53146059411)
  在 x64 和 x86 上均通过。发行附件由 `v1.7.5` 的 Release 工作流生成。

## English

Source version `1.7.5`; release tag `v1.7.5`.

- **Input switching:** Deactivation leaves queued dictionary writes on the
  worker instead of making the host wait for the Broker. Key and edit-session
  callbacks report HRESULTs, and nested keys keep the outer timing context.
- **Dictionaries and settings:** Queued edits are bound to the dictionary
  selected when they were made. Complete backups use one configuration to
  select files and write the archive. Late config replies no longer report
  spurious refresh failures.
- **Annotation:** The native tool and website can save a separate recovery
  copy with the compatible marks and original worklist. The website loads up
  to four outlines at a time. Corrected 帐, 幞, and related splits without
  changing their codes. All 2,121 draft entries passed offline glyph export.
- **Build and verification:** vcpkg checks installed dependencies against
  the pinned manifest. Log Monitor skips unchanged list updates.
  [CI](https://github.com/cloudfyy/qiqiime/actions/runs/53140640083) and the
  [website checks](https://github.com/cloudfyy/qiqiime/actions/runs/53140640152)
  passed for the program and annotation changes. After addressing the cloud
  diagnostics, commit `3231e5cc` on `main` passed
  [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/53146059411)
  on x64 and x86. The `v1.7.5` Release workflow produces the release assets.

# QiQiIME 1.7.4 字根标注与图形拆字改进

数字版本：`1.7.4`；发行标签：`v1.7.4`。

- **字根标注工具**：窗口标题改为「字根标注工具」／`glyph annotator`，
  「关于…」移入标题栏系统菜单（`Alt+Space`）。导入草稿时显示已校验条数，
  并在缺少本地笔画数据时提示正在下载。列表自动定位时会尽量让下一组也可见。
- **图形拆字**：候选窗在「末笔识别码」旁直接显示实际键，例如「末笔识别码：K」，
  右侧键框保留原有高亮，空间不足时回退到文字提示。原生工具和网页均为最多 11 组
  字根提供不同颜色。
- **拆字与标注数据**：补齐「噗」「夔」「孽」「寓」等字的分组，统一「塞」「鬲」
  和「禺」相关字的拆法，全码和简码不变。源码草稿的 1421 条记录均通过离线字形导出。
- **构建与验证**：构建边界检查覆盖 Debug/optimized 与 build-interface 的单目标依赖。
  代码提交 `9b83d468` 已通过双架构
  [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/53095716126) 和
  [CI](https://github.com/cloudfyy/qiqiime/actions/runs/53095708201)；随后仅更新数据，
  已核对 Excel、TSV 与草稿。发行附件由 `v1.7.4` 的 Release 工作流构建、测试并打包。

## English

Source version `1.7.4`; release tag `v1.7.4`.

- **Glyph annotator:** The window is titled `glyph annotator` in English.
  About is in the Windows system menu (`Alt+Space`). Draft import reports the
  number of validated entries and indicates when an outline must be downloaded.
  Automatic root navigation keeps the following row visible when possible.
- **Graphical Wubi breakdown:** The last-stroke identifier label now includes
  its key (for example, **Last-stroke identifier: K**). The boxed key retains
  its highlighting, and narrow windows fall back to the text hint. The native
  annotator and web preview use distinct colors for up to eleven roots.
- **Decomposition and annotation data:** Completed the root groups for 噗,
  夔, 孽, 寓, and other characters, and made related splits consistent for
  the 塞, 鬲, and 禺 families without changing their full or short codes.
  All 1,421 draft entries passed offline glyph export.
- **Build and verification:** Module boundary checks catch single-target
  Debug/optimized and build-interface dependencies. The code revision
  `9b83d468` passed [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/53095716126)
  and [CI](https://github.com/cloudfyy/qiqiime/actions/runs/53095708201).
  The subsequent changes were data-only and the workbook, TSV, and draft
  were validated together. The `v1.7.4` Release workflow builds, tests, and
  packages the release assets.

# QiQiIME 1.7.3 标注工作流与纵向表情面板

数字版本：`1.7.3`；发行标签：`v1.7.3`。

- **表情搜索**：候选布局设为纵向时，表情搜索使用单列，上下键逐个移动，
  左右键不改变选择；横向仍使用六列网格。
- **五笔笔画标注工具**：启动恢复默认草稿时优先定位到部分标注字，其次是未标注字。
  在画布上右键切换到下一字根，中键返回上一字根；十字光标和组号使用当前组的颜色，
  去掉黑边。清除当前字的标注后回到第一组，未成功导出的变更以标题栏 `*` 标记。
- **标注数据**：修正「兆」「兖」「养」「兼」「凳」等字的拆字描述，编码不变。
  源码草稿增至 561 条记录，原生工具将草稿字清单导出为单行，仍可导入旧草稿。
- **日志与依赖**：日志监视器可收集标注工具的独立 ETW 日志，不记录输入文本或草稿内容。
  配置请求和回执编解码器移入公共层，v3 协议不变；桌面 Broker 和 Low Broker 独立构建。
- **验证与发布**：版本升级前，提交 `89550316` 的
  [CI](https://github.com/cloudfyy/qiqiime/actions/runs/52890124151) 和双架构
  [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/52890146016) 均通过。
  正式附件由 `v1.7.3` 的 Release 工作流生成。

## English

Source version `1.7.3`; release tag `v1.7.3`.

- **Emoji search:** The vertical candidate layout uses one column. Up and Down
  move one item; Left and Right leave selection unchanged. The horizontal
  layout keeps the six-column grid.
- **Wubi Stroke Annotator:** On startup, the default draft opens at the first
  partially marked character, then falls back to the first unmarked character.
  On the canvas, right-click advances to the next root and middle-click goes
  back. The crosshair and group badge use the active group's color without a
  dark outline. Clearing marks returns to the first group; a title-bar `*`
  marks changes that have not been exported successfully.
- **Annotation data:** Corrected root descriptions for characters such as
  兆, 兖, 养, 兼, and 凳 without changing their codes. The source draft now
  contains 561 entries. The native tool exports the character list on one
  line and still imports older drafts.
- **Logging and dependencies:** Log Monitor captures the annotator's dedicated
  ETW provider without recording input text or draft content. The request and
  receipt codec moved into the shared layer without changing wire version 3;
  the desktop and Low Broker now build independently.
- **Release checks:** [CI](https://github.com/cloudfyy/qiqiime/actions/runs/52890124151)
  and both [Nightly Lint jobs](https://github.com/cloudfyy/qiqiime/actions/runs/52890146016)
  passed on `89550316` before the version bump. The `v1.7.3` Release workflow
  builds the published assets.

# QiQiIME 1.7.2 拆字与无障碍改进

数字版本：`1.7.2`；发行标签：`v1.7.2`。

- **离线图形拆字（开发中）**：可选显示候选单字的字根笔画和取码按键。已匹配笔画以
  描边区分，其余笔画不再淡化。图形未覆盖的字仍显示文字拆字；说明也可通过
  UI Automation `HelpText` 读取，不改变候选名称或上屏内容。
- **五笔笔画标注工具**：播放期间或结束后可按 `Esc` 或选择「返回标注」继续编辑
  同一个字和字根。标注时字根列表保留滚动位置；修正「假」「傺」等字的拆字描述，
  全码和简码不变。
- **表情与受限宿主**：切换表情或符号分类时，UI Automation 提供当前分类名称及
  变更事件，不移动输入焦点。只读宿主的界面语言菜单明确指向桌面设置，
  不影响中英文输入切换。
- **验证与发布**：版本升级前，[CI](https://github.com/cloudfyy/qiqiime/actions/runs/52753923321)
  和双架构 [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/52753953303)
  均通过。读屏自动播报仍需实机验证；正式附件由 `v1.7.2` 的 Release 工作流生成。

## English

Source version `1.7.2`; release tag `v1.7.2`.

- **Offline graphical Wubi hints (in development):** The optional preview
  shows a candidate's root strokes and coding keys. Matched strokes are
  outlined without dimming the rest. Text remains available for characters
  without graphics and through UI Automation `HelpText`. Candidate names
  and committed text are unchanged.
- **Wubi Stroke Annotator:** Press Escape or choose **Return to annotation**
  during or after playback to resume editing the same character and root.
  The root list keeps its scroll position while annotating. Corrections
  to splits such as 假 and 傺 leave their full and short codes unchanged.
- **Emoji and restricted hosts:** UI Automation exposes the active emoji or
  symbol category and notifies clients when it changes without moving
  input focus. The read-only interface-language menu points to desktop
  Settings; switching Chinese and English input is unaffected.
- **Release checks:** [CI](https://github.com/cloudfyy/qiqiime/actions/runs/52753923321)
  and both [Nightly Lint jobs](https://github.com/cloudfyy/qiqiime/actions/runs/52753953303)
  passed before the version bump. Automatic screen reader speech still needs
  real-machine verification. The `v1.7.2` Release workflow builds the published assets.

# QiQiIME 1.7.1 运行数据整合与候选回放修复

数字版本：`1.7.1`；发行标签：`v1.7.1`。

- **运行数据**：全码、拼音、繁简转换、字集、表情、符号和五笔拆字表合并到
  `data\qiqiime-data.dat`，原始表内容不变。x64/x86 共用一份只读数据包，
  三份词库仍独立，安装数据文件从十个减到四个。
- **数据校验**：读取前验证数据包目录和边界，各段沿用原有解析和校验。
  失败日志标明阶段并保留原始 HRESULT，不记录用户路径或数据内容。
- **候选回放**：回放测试不再因运行机器的耗时而截断候选，仍保留扫描和候选上限。
  不修改生产计时预算或候选基线。
- **验证与发布**：版本升级前，[CI](https://github.com/cloudfyy/qiqiime/actions/runs/52668323619)
  和双架构 [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/52668350050)
  均通过。正式附件由 `v1.7.1` 的 Release 工作流生成。

## English

Source version `1.7.1`; release tag `v1.7.1`.

- **Runtime data:** Full-code, pinyin, conversion, charset, emoji, symbol, and
  Wubi split tables retain their original bytes in one read-only
  `data\qiqiime-data.dat` shared by x64 and x86. The three dictionaries stay
  separate, reducing the installed data file count from ten to four.
- **Validation:** The loader checks the pack directory and bounds before using
  the existing section readers. Failures identify the stage and preserve the
  original HRESULT without logging user paths or table contents.
- **Candidate replay:** Replay keeps the scan and candidate limits but no
  longer truncates by elapsed time. Interactive query budgets and the
  approved candidate baseline are unchanged.
- **Release checks:** [CI](https://github.com/cloudfyy/qiqiime/actions/runs/52668323619)
  and both [Nightly Lint jobs](https://github.com/cloudfyy/qiqiime/actions/runs/52668350050)
  passed before the version bump. The `v1.7.1` Release workflow builds the
  published assets.

# QiQiIME 1.7.0 五笔笔画标注工具

数字版本：`1.7.0`；发行标签：`v1.7.0`。

- **原生标注工具**：MSI 和双架构运行组件 ZIP 新增五笔笔画标注工具，MSI 提供中英文
  开始菜单入口，配套 PDB 放在独立符号包。工具支持字根分组、笔顺和取码播放、每批追加
  最多 20 个未标注字，并用 `已标注/总数` 显示 GB2312 全表进度。
- **网页与草稿**：网页可标注字根和笔画，导入时定位到第一个未标注字。两种工具使用同一
  草稿格式；源码包含[标注草稿](../data/wubi-stroke-draft.json)，安装包不包含草稿或字形轮廓。
  按需获取的 Hanzi Writer Data 已列入第三方声明及 About 许可列表。
- **候选提示**：启用后，普通五笔输入也可显示高亮单字的拆字提示，无需先按 `z`。
  功能仍默认关闭，只支持 GB2312 汉字，不改变候选排序和上屏。
- **验证与发布**：版本升级前的 x64/x86 标注、引擎及安装包定向测试已通过。
  `v1.7.0` 的正式构建、测试及附件以 Release 工作流结果为准。

## English

Source version `1.7.0`; release tag `v1.7.0`.

- **Native stroke annotator:** The MSI and dual-architecture runtime ZIP include
  the Wubi Stroke Annotator. The MSI adds a localized Start menu shortcut, and
  matching PDBs are in the separate symbols ZIP. The tool supports color-coded
  root groups, playback, batches of up to 20 unmarked characters, and GB2312
  progress as `marked/total`.
- **Website and drafts:** The website supports stroke grouping and resumes at
  the first unmarked character on import. Both tools use the same draft format.
  The source includes an [annotation draft](../data/wubi-stroke-draft.json);
  installers contain neither drafts nor outlines. The third-party notices and
  About license list now credit the Hanzi Writer Data outlines loaded on demand.
- **Candidate hints:** With the option enabled, ordinary Wubi input shows
  decomposition for the highlighted single character without a `z` lookup.
  The option is off by default and limited to GB2312 Han characters. Candidate
  order and commits are unchanged.
- **Validation and release:** Focused annotator, engine, and installer checks
  passed on x64 and x86 before this version bump. The `v1.7.0` Release workflow
  is authoritative for the tagged build, tests, and published assets.

# QiQiIME 1.6.6 GB2312 五笔拆字提示

数字版本：`1.6.6`；发行标签：`v1.6.6`。

- **五笔拆字提示**：在 `z` 拼音反查中显示高亮单字的字根和全码，覆盖全部
  6,763 个 GB2312 汉字，默认关闭。「鼎」等仅记录取码字根的字会明确注明，
  不猜拆未取码部分。x64/x86 共用外部拆字表，不改变候选排序和上屏。
- **界面皮肤**：Emoji 滚动条和浮动工具条沿用当前皮肤；切换设置页后完整重绘底栏。
- **验证**：x64/x86 构建、导出、引擎、反查及候选窗定向测试均通过。
  版本升级前的双架构 [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/52315756132)
  已通过。发行附件由标签触发的 Release 工作流构建。

## English

Source version `1.6.6`; release tag `v1.6.6`.

- **Wubi decomposition hints:** Optional hints in `z` pinyin lookup show the
  highlighted character's roots and full code for all 6,763 GB2312 Han
  characters. Entries such as 鼎 show only the roots used for coding when a
  complete split is not recorded. Both architectures share an external split
  table. Candidate order and commits are unchanged.
- **Skins:** The emoji scrollbar and floating toolbar follow the selected skin,
  and switching Settings pages repaints the whole footer.
- **Validation:** Focused x64/x86 builds and export, engine, reverse-lookup, and
  candidate UI tests passed. Cloud
  [Nightly Lint](https://github.com/cloudfyy/qiqiime/actions/runs/52315756132)
  passed on both architectures before the version bump. The tag triggers the
  Release workflow to build the published assets.

# QiQiIME 1.6.5 MMC 双屏与 Emoji 光标修复

数字版本：`1.6.5`；发行标签：`v1.6.5`。

- **任务计划程序与 MMC**：原生右键菜单出现在当前可交互窗口所在的屏幕，并按该屏幕
  的 DPI 绘制。浮动工具条跟随控制台跨屏移动，在同一控制台内切换编辑焦点时保持可见；
  控制台关闭时仍先清理奇奇自己的工具条。
- **Emoji 连续上屏**：每次插入后，光标移到整个表情序列之后。记事本等宿主不自动移动
  光标时，后续表情也会按选择顺序插入；面板保持打开。
- **验证**：x64/x86 的 MMC、Emoji 和组合生命周期定向测试，以及双架构云端 Nightly
  Lint 均通过。真实任务计划程序和记事本的复测方法见[宿主测试指南](hosts.md)。

## English

Source version `1.6.5`; release tag `v1.6.5`.

- **Task Scheduler and MMC:** Native context menus open on the active dialog
  or console's display and use that display's DPI. The floating toolbar follows
  the console across displays and stays visible when focus moves between its
  controls. Console close still cleans up only QiQi's own toolbar.
- **Repeated emoji insertion:** Each insertion advances the caret past the
  complete emoji sequence. Subsequent selections appear in order even in hosts
  such as Notepad that do not advance the caret automatically. The picker stays open.
- **Validation:** Focused MMC, emoji, and composition lifecycle tests and cloud
  Nightly Lint passed on x64 and x86. See the [host testing guide](hosts.md)
  for the real Task Scheduler and Notepad checks.

# QiQiIME 1.6.4 Launcher 调度与运行时修复

数字版本：`1.6.4`；发行标签：`v1.6.4`。

- **Launcher 计划任务**：分离任务定义构建与操作流程，统一处理任务缺失和挂起顺序。
  保持每分钟恢复和非提升登录策略不变；任务失败时记录具体阶段和原始 HRESULT。
- **设置刷新与 MMC**：保留待处理的设置刷新请求，避免在重复请求中丢失更新。
  MMC 隐藏窗口不再被选为右键菜单宿主，控制台关闭时只清理奇奇自己的工具条。
- **验证**：x64/x86 Broker 定向回归、真实计划任务验收和 MMC 定向回归通过；
  双架构云端 Nightly Lint 通过。发行附件由标签触发的 Release 工作流构建。

## English

Source version `1.6.4`; release tag `v1.6.4`.

- **Launcher scheduled task:** Task definition building is separate from task
  operations, with consistent missing-task handling and suspension ordering.
  One-minute recovery and unelevated logon are unchanged. Failures report the
  stage and original HRESULT.
- **Settings refresh and MMC:** Pending Settings refreshes survive repeated
  requests. Hidden MMC windows are no longer picked to host context menus, and
  console close cleans up only QiQi's own toolbar.
- **Validation:** Focused Broker and MMC regressions, real Task Scheduler
  acceptance, and cloud Nightly Lint passed on x64 and x86. The tag triggers
  the Release workflow to build the published assets.

# QiQiIME 1.6.3 工具条兼容性与 Launcher 恢复

数字版本：`1.6.3`；发行标签：`v1.6.3`。

- **任务计划程序与 MMC**：系统中英指示器和奇奇浮动工具条均使用原生右键菜单。
  浮动工具条关联到控制台，退出前只清理奇奇的浮窗，不干预仍打开的 MMC 对话框。
- **浮动工具条**：仅有 TSF 输入焦点的线程可以显示工具条，避免后台应用刷新时
  弹出重复工具条，或在切换输入法后残留。
- **表情与符号**：初始窗口更大，无需搜索即可滚动浏览完整目录。灰色提示与查询文字
  区分。面板失焦或选中上屏后保持打开，可用 Esc 或 × 关闭；上屏只写入当前可写的
  TSF 输入目标，不写回已失焦的旧输入框。
- **Launcher 自动恢复**：计划任务保留登录触发，新增每分钟触发。已运行时不重复
  启动，结束后由下一次触发恢复。任务说明跟随 Windows 显示语言选择中文或英文；
  升级或卸载换文件时暂停任务。
- **验证**：x64/x86 MMC 专项和云端 Nightly Lint 通过。真实 MMC 须加载新版 DLL
  后再按[宿主测试步骤](hosts.md#mmc--task-scheduler)复测。

## English

Source version `1.6.3`; release tag `v1.6.3`.

- **Task Scheduler and MMC:** Both the taskbar mode indicator and the floating
  toolbar use native context menus. Console close cleans up only QiQi's
  console-owned popups; it does not interfere with open MMC dialogs.
- **Floating toolbar:** Only the thread with TSF input focus can show the
  toolbar. Background refreshes no longer bring back duplicate or stale bars.
- **Emoji and symbols:** The larger initial panel can scroll through the entire
  catalog without a search. A gray hint is distinct from typed text. The panel
  stays open after focus loss or insertion; use Esc or × to close it. Insertion
  targets the current writable TSF field, not a field that lost focus.
- **Launcher recovery:** The per-user task still starts at logon and now also
  triggers once a minute. It skips a running instance and recovers a stopped
  one on the next trigger. Its description follows the Windows display
  language (Chinese or English). Installer maintenance pauses the task.
- **Validation:** The focused MMC regression and cloud Nightly Lint passed on
  x64 and x86. Repeat the [host checks](hosts.md#mmc--task-scheduler) after loading
  the new DLL in MMC.

# QiQiIME 1.6.2 表情符号与 Broker 启动加固

数字版本：`1.6.2`；发行标签：`v1.6.2`。

- **浮动工具条与表情激活**：切换输入法时立即隐藏工具条，按钮区域不再把轻微
  鼠标移动误判为拖动；焦点查询暂时不可用时，Emoji 按钮可复用当前输入上下文。
  新配置默认启用表情与符号输入，独立热键保持可选。
- **表情和输入符号面板**：搜索框显示提示和实际查询，分类提供悬停提示，选中状态
  使用边框/下划线。窗口支持标题栏移动、关闭按钮、滚动全部结果及主题切换。
  新增独立「输入符号」分类，提供 191 个标点、货币、数学、箭头、几何、版权和
  希腊字母，支持英文关键词及无声调拼音检索。
- **备份恢复**：完整 ZIP 备份保存“表情与符号输入”和独立热键开关，恢复后刷新设置
  窗口；旧备份缺少字段时保留当前值，启用时验证表情和符号数据。
- **Broker 启动自愈**：设置冷启动先读取持久注册表快照，再异步与 Broker 对账；
  受限应用写入只在 Launcher wake 事件缺失时等待 10 秒，不重复提交已发送请求。
- **Launcher 计划任务**：Launcher 改由当前用户计划任务在登录时启动，异常退出后
  按一分钟间隔自动重试，使用非提升 Interactive Token 和单实例策略。关闭受限保存
  时禁用任务，卸载时删除任务，并迁移清理旧版 HKCU `Run` 启动项。
- **验证**：x64/x86 Broker、Settings、TSF Focus、Installer 和计划任务真实验收通过；
  云端双架构 CI 与 Nightly Lint 通过。安装包由 `v1.6.2` 对应 Release 工作流构建。

## English

Source version `1.6.2`; release tag `v1.6.2`.

- **Toolbar and emoji activation:** The floating toolbar hides immediately when
  switching input methods, button clicks are no longer confused with dragging,
  and emoji activation can reuse the current input context when a focus query
  temporarily fails. Emoji-and-symbol input is enabled for new configurations;
  its shortcut remains independently optional.
- **Emoji and input-symbol panel:** Search displays both its hint and query,
  categories have hover tooltips, selection uses outlines, and the movable window
  supports close, scrolling, skin-aware themes, and full result navigation. A
  separate input-symbol category adds 191 common symbols, searchable by English
  keyword or untoned pinyin.
- **Backup and restore:** Complete ZIP backups include both emoji-and-symbol
  settings. Older backups preserve current values for absent fields, and enabling
  the feature during restore validates its bundled catalog.
- **Broker startup recovery:** Settings cold-start from a durable registry
  snapshot and reconcile asynchronously. Restricted writes wait only for a
  missing Launcher wake event and never replay a submitted request.
- **Launcher scheduled task:** A per-user task starts the Launcher at logon and
  retries failed exits, using an unelevated interactive token and single-instance
  policy. Disabling restricted persistence disables the task; uninstall removes
  it and migrates away the legacy HKCU `Run` entry.
- **Validation:** Focused x64/x86 Broker, Settings, TSF, Installer, and real Task
  Scheduler acceptance tests passed, as did cloud CI and Nightly Lint.

# QiQiIME 1.6.1 拼音反查翻页修复

数字版本：`1.6.1`；发行标签：`v1.6.1`。

- **拼音反查翻页**：首码 `z` 进入拼音反查后，不按 `Shift` 的 `-`、`=`
  分别翻到上一页、下一页，不再把符号插入输入框。临时英文模式仍可输入这两个符号。
- **构建修正**：为设置和引擎测试中的同名源文件分配各自的 MSBuild 模块依赖
  报告，修复报告冲突引发的 `MSB8074`，不关闭依赖扫描。
- **回归测试**：覆盖无候选时的拼音翻页、Emoji 的延迟定位与提交，以及 TSF 选中表情后上屏。
  x64/x86 引擎、TSF 生命周期和搜索集成定向测试通过；安装包由标签对应的 Release 工作流构建和发布。

## English

Source version `1.6.1`; release tag `v1.6.1`.

- **Pinyin lookup paging:** After a leading `z` starts pinyin lookup,
  unshifted `-` and `=` go to the previous and next pages instead of
  inserting punctuation. They still type literal punctuation in temporary
  English mode.
- **Build fix:** Settings and engine test sources sharing a basename now
  write distinct MSBuild module dependency reports, resolving `MSB8074`
  without disabling dependency scanning.
- **Regression tests:** Cover pinyin page keys with no candidates, deferred
  emoji positioning and insertion, and committing a selected emoji through TSF.
  Focused x64/x86 engine, TSF lifecycle, and search integration tests passed.
  The tagged Release workflow builds and publishes the packages.

# QiQiIME 1.6.0 离线表情输入

数字版本：`1.6.0`；发行标签：`v1.6.0`。

- **离线表情输入**：1.6.0 发布时默认关闭；当前新配置默认启用，也可在「输入习惯」关闭。
  点击浮动工具条上标点和设置之间的笑脸；也可在「快捷键」单独启用
  `Ctrl+左 Alt+Shift+.`。
  支持英文关键词、无声调连写拼音、分类和键盘选取。不打断五笔组字，
  切换焦点时不提交搜索词；Windows 任务栏的「中/英」不变。
- **表情数据**：随包提供 Unicode Emoji 18.0 和 CLDR 49.1 的 3,963 个表情。
  肤色、旗帜及组合表情按完整序列上屏，不混入五笔词库，不需要联网。
  实际显示取决于 Windows 字体和接收输入的应用。
- **其他修正**：仅切换界面语言时不再重新加载词库或弹出无关的词库提示。
  产品名统一为「奇奇五笔」，现有编码方案保持不变。
- **验证**：功能基线的 x64/x86 定向回归、五笔候选回放及云端 lint 通过。
  安装包由标签对应的 Release 工作流构建、测试和发布。

## English

Source version `1.6.0`; release tag `v1.6.0`.

- **Offline emoji input:** Off by default in 1.6.0; enabled by default for new
  configurations now, and can be turned off in **Input**. Click
  the smile between punctuation and Settings on the floating toolbar. The
  optional `Ctrl+Left Alt+Shift+.` shortcut is in **Shortcuts**. Browse by
  category or search with English keywords or joined, untoned pinyin.
  It does not interrupt Wubi composition, submit the query on focus loss,
  or change the Windows taskbar mode indicator.
- **Emoji data:** The bundle includes 3,963 entries from Unicode Emoji 18.0 and
  CLDR 49.1. Skin tones, flags, and joined emoji are inserted as complete
  sequences, without changing Wubi dictionaries or using the network.
  Display depends on Windows fonts and the receiving app.
- **Other fixes:** Changing only the interface language no longer reloads
  dictionaries or raises unrelated dictionary notices. The product is named
  QiQi Wubi; the existing input scheme remains unchanged.
- **Validation:** The feature baseline passed targeted x64/x86 tests, Wubi
  candidate replay, and cloud lint. The tagged Release workflow builds, tests,
  and publishes the packages.

# QiQiIME 1.5.1 用户数据路径与卸载清理修复

数字版本：`1.5.1`；发行标签：`v1.5.1`。

- **用户数据路径**：Broker 和运行时通过当前用户的 Windows 已知文件夹解析默认
  用户词库、词频及共享目录；无法解析时返回真实错误，不再回退到临时目录或
  当前工作目录。受限宿主仍使用 Broker 发布的共享目录。
- **统一卸载清理**：选择删除当前用户词典数据时，MSI 和 ZIP 清理都会删除已知
  编译缓存、旧版词频及其同步目录，以及备份恢复生成的受管主词库。外部词库、
  导出、备份、诊断报告及未知文件仍保留；默认卸载继续保留个人数据。
- **Broker 诊断**：保留配置协议失败的真实诊断信息，补齐相关回归。
- **验证**：本地 x64 原生定向覆盖率中，文件工具为 `198/246` 行（80.49%），
  数据路径为 `68/71` 行（95.77%），设置卸载清理为 `41/53` 行（77.36%）；
  这是行覆盖率，不是全仓或分支覆盖率。云端 x64/x86 lint 已通过；发行包
  仍由标签对应的 Release 工作流重新构建、测试和打包。

## English

Source version `1.5.1`; release tag `v1.5.1`.

- **User-data paths:** Broker and runtime resolve default dictionaries, phrase
  ordering, and shared directories through the current user's Windows Known
  Folder. Resolution failures return the actual error instead of falling back
  to a temporary or working directory. Restricted hosts still use Broker-published
  shared directories.
- **Consistent uninstall cleanup:** When current-user dictionary data is explicitly
  selected for removal, MSI and ZIP cleanup remove known compiled caches, legacy
  phrase-order data and its sync directory, and managed primary dictionaries created
  by backup restoration. External dictionaries, exports, backups, diagnostics, and
  unknown files remain; default uninstall still retains personal data.
- **Broker diagnostics:** Preserve actual configuration-protocol failures and
  add regression coverage.
- **Validation:** Local focused x64 native line coverage was `198/246` (80.49%)
  for file utilities, `68/71` (95.77%) for data paths, and `41/53` (77.36%)
  for Settings cleanup. This is not repository-wide or branch coverage. Cloud
  x64/x86 lint passed; the tagged Release workflow rebuilds, tests, and packages
  the release artifacts.

# QiQiIME 1.5.0 受限应用保存与候选窗修复

数字版本：`1.5.0`；发行标签：`v1.5.0`。

- **受限应用保存（默认关闭）**：在桌面设置的「输入习惯」勾选「在受限应用中保存设置和词库」。
  具备 `lpacCom` 能力的宿主可保存快捷设置、置顶、删除、屏蔽和词频学习。
  Launcher 按用户启用，登录后以普通权限运行，按需启动写入 Broker。关闭后停止写入并撤销
  自启，不删除已保存的数据；`registryRead` 和无能力宿主的读取路径不变。
- **Broker 读写分离**：`QiQiIMEConfigBrokerLow.exe`（琥珀色锁形图标）读取配置并校验、转发
  受限写入请求；`QiQiIMEConfigBroker.exe`（蓝色节点图标）仍是唯一正式写入方。
  两者共用实现和双架构代理，COM 标识与生命周期独立；桌面保存或交接不停止 Low。
- **候选窗与共享词库**：当跨进程根窗口被拒绝作为候选窗的 owner 时，优先尝试 TSF 提供的
  本进程窗口。已打开的受限宿主会接上新发布的用户词库共享目录，在下一轮输入时切换，
  不打断正在进行的选词。
- **备份和安装**：完整 ZIP 保存开关状态，不保存启动命令或程序路径；旧备份缺少开关时按
  关闭恢复。MSI 拒绝另装同版本的不同语言包或重建包，保留原安装的修复和卸载；
  同架构新版可跨语言升级，默认保留用户数据。
- **验证范围**：Win10 x64 安装测试覆盖 COM 宿主候选窗、冷启动快捷设置写入、词库编辑与学习、
  关闭、备份恢复和卸载。双架构构建、测试和发行附件由 Release 工作流执行；
  不将这轮宿主结果外推到 Win11 或所有受限应用。

## English

Source version `1.5.0`; release tag `v1.5.0`.

- **Restricted-app persistence (off by default):** Enable **Save settings and
  dictionaries in restricted apps** on the desktop Settings Input page.
  Hosts with `lpacCom` can then save quick settings, pin and delete entries,
  block system words, and learn phrase ordering. The unelevated Launcher
  starts at sign-in for users who opt in and starts the writer on demand.
  Opting out removes startup and stops new writes without deleting saved
  data. The registry-only and built-in read routes are unchanged.
- **Separate Broker endpoints:** The Low reader (`QiQiIMEConfigBrokerLow.exe`,
  amber lock icon) reads settings and validates and relays limited writes.
  The desktop Broker (`QiQiIMEConfigBroker.exe`, blue hub icon) remains
  the only authoritative writer. They share server code and architecture-specific
  proxies but have separate COM identities and lifetimes.
- **Candidate windows and shared dictionaries:** If the external root is
  rejected as a popup owner, try the same-process window supplied by TSF.
  Running restricted hosts adopt newly published user dictionary directories at
  the next input boundary without changing an active composition.
- **Backup and MSI:** A full ZIP carries the preference, not a startup command
  or executable path. Restoring an older backup without the field leaves it off.
  MSI blocks a second install of the same version across languages and rebuilds,
  without blocking repair or uninstall. Same-architecture upgrades can change
  installer language and retain user data by default.
- **Validation scope:** The Windows 10 x64 installed COM host was tested for
  candidate visibility, cold quick-setting writes, dictionary edits and
  learning, opt-out, backup restoration, and uninstall. Release CI builds,
  tests, and packages both architectures. The host result does not certify
  Windows 11 or every restricted application.

# QiQiIME 1.4.8 受限功能通知与激活默认模式（2026-12-11）

数字版本：`1.4.8`；发行标签：`v1.4.8`。本次补齐受限环境及词库失败提示，
增加通知冷却设置，并让每次切入输入法时的默认中英文模式可配置。

## 主要变更

- **受限功能提示**：按实际配置读取路径区分只读环境与内置默认配置，
  不把所有 AppContainer 一概视为只读；词库写入、同步、主词库回退及辅助
  资源不可用分别提示，保留真实 HRESULT，不记录输入、词条或剪贴板正文。
- **原生通知与兼容回退**：桌面宿主优先使用 QiQi 自有身份的 Windows
  Toast，点击可打开设置；AppContainer 或原生 API 不可用时使用不抢焦点的
  进程内提示窗，不更改宿主身份或扩大权限。用户或系统明确抑制通知时不绕过。
- **可配置提示频率**：“反馈”页提供每次、5 分钟、1 小时和 24 小时间隔，
  默认 24 小时；被动提示共用进程内单调时钟冷却，退出进程后重置，不写入
  注册表时间戳。显式保存、打开设置及剪贴板加词失败不受此冷却限制。
- **激活默认模式**：“输入习惯”可配置切换到奇奇五笔时默认使用中文模式，
  默认开启；关闭后每次切入使用英文，不在正常输入期间持续覆盖手动切换。
- **支持代码与回归**：合并通用 Windows/IME 支持代码，并补齐通知冷却字段的
  配置投影与回归检查，保持缺失词库文件的兼容处理。

## 验证

- 功能基线提交 `c7901659` 的 x64/x86 CI 已通过；Nightly Lint run
  `48757574108` 已通过。
- 本次标签的最终双架构构建、完整测试和安装包发布由 Release 工作流执行，
  不以标签存在或旧版本构建产物作为发布成功依据。
- 真实 UWP/AppContainer 提示、权限刷新与安装升级仍需使用新版安装包验收；
  仅编译工作区不会更新系统已安装的输入法 DLL。

## English

Source version `1.4.8`; release tag `v1.4.8`.

- Report actual read-only/default-config routes, dictionary write/sync failures,
  primary-dictionary fallback, and unavailable auxiliary resources without
  recording input, dictionary entries, or clipboard text.
- Prefer native Windows Toasts under QiQi's own identity on desktop hosts;
  AppContainer or unsupported API paths retain non-activating in-process notices.
  Do not change host identity, grant permissions, or bypass explicit suppression.
- Configure passive-notice intervals as every time, five minutes, one hour, or
  twenty-four hours (default). The monotonic cooldown is shared per process,
  resets on exit, and does not throttle explicit user-action failures.
- Apply the configurable Chinese/English default on each IME activation,
  defaulting to Chinese without continuously overriding manual mode changes.
- Consolidate Windows/IME support code, cover cooldown configuration projection,
  and preserve missing-dictionary compatibility.
- Baseline `c7901659` passed dual-architecture CI and Nightly Lint `48757574108`.
  Release CI validates and packages this tag. Real UWP notices and installation
  acceptance still require the new installed binaries, not a workspace build.

# QiQiIME 1.4.7 词库恢复、组合稳定性与触摸键盘避让（2026-12-08）

数字版本：`1.4.7`；发行标签：`v1.4.7`。本次修复候选组合、词库恢复和
来源删除链路中的失败传播，并为原生候选窗增加 Windows 触摸键盘避让。

## 主要变更

- **触摸键盘避让**：候选窗订阅宿主根窗口对应的 `IFrameworkInputPane`，
  回调只发布消息到候选窗所属 STA 线程；布局从显示器工作区扣除键盘遮挡，
  优先放在光标下方，其次上方。完全遮挡时隐藏但保留显示意图，键盘收起后
  自动恢复；未改变 UILess、宿主位置或键盘开合策略。
- **组合写入失败可诊断**：保留真实 TSF HRESULT，写入预编辑文本失败后不再
  继续设置光标、属性或候选位置；只隐藏仍属于当前会话的候选，保留自有
  composition 供后续重试，并补齐宿主终止时空范围与回归日志。
- **按导入来源删除**：可预览并删除仅由一个来源引入、未共享、未编辑/固定/
  受保护的用户词条；预览修订绑定到执行阶段，其他进程变化时返回
  `ERROR_REVISION_MISMATCH`，不会应用旧预览。
- **旧 ZIP 恢复提速且可回退**：旧格式词库经 Broker 恢复时改为预编码批量写入。
  32 MiB 报文上限前预检，合法但超限的数据在任何写入前切换为逐词兼容路径；
  8 条合成记录的 P95 从 x64/x86 约 449.8/573.8 ms 降至约 136.1/146.0 ms。
- **测试与诊断隔离**：设置、服务和性能测试使用私有注册表、`LOCALAPPDATA`
  和本进程 TSF 通知替身；补齐分配、性能统计和键盘状态诊断，不记录用户输入、
  词条、路径或敏感数据。
- **界面文案**：设置中的“全部已加载字符”改为“当前词库”，避免误解统计范围。

## 验证

- x64/x86 候选布局专项、Composition Lifecycle、词库来源导入/删除及备份
  恢复专项均通过；触摸键盘覆盖、浮动、完全遮挡、负坐标、混合 DPI、宿主
  更换、零 cookie 和真实 HRESULT 路径已有 mock/COM 回归。
- Nightly Lint run `48056975240` 的 CppCoreCheck 与 PowerShell lint 在
  x64/x86 均通过。
- 对本次代码完成了 COM/HWND/注册表/文件/锁/临时目录的 RAII 与异常路径审计；
  Release workflow 仍负责标记提交的最终双架构构建、测试与打包。
- 真实触摸键盘停靠、UWP/AppContainer 宿主及多屏实机验收仍需独立执行；
  自动化候选布局测试不代替该项人工验收。

## English

Source version `1.4.7`; release tag `v1.4.7`.

- Add `IFrameworkInputPane` avoidance for the native candidate popup, including
  docked/floating occlusion, full-cover deferral, and restoration after hiding.
- Preserve TSF failure HRESULTs and stop caret, attributes, placement, and
  candidate publication after rejected preedit writes.
- Add revision-bound preview and deletion of exclusive, unprotected entries by
  import source without deleting shared or protected data.
- Batch legacy ZIP dictionary restores through Broker before writes, with a
  32 MiB preflight and pre-write per-entry compatibility fallback; the fixed
  eight-entry fixture improved x64/x86 P95 to about 136.1/146.0 ms.
- Isolate settings, service, and benchmark state and add explicit diagnostics
  without collecting input text or sensitive paths.
- x64/x86 focused tests and Nightly Lint `48056975240` passed. Real touch
  keyboard, UWP/AppContainer, and multi-monitor host acceptance remains pending.

# QiQiIME 1.4.6 单字拼音提示（2026-12-06）

数字版本：`1.4.6`；发行标签：`v1.4.6`。本次为五笔候选增加独立的
带声调拼音提示，保留首码 `z` 拼音反查及既有临时英文策略。

## 主要变更

- **独立拼音提示开关**：“候选窗口”可选择显示单字候选的带声调拼音，
  默认关闭；多音字按 Unihan 现代读音顺序显示全部读音，缺失记录不猜测。
- **复用 `pinyin.idx` v2**：原有无声调正向区保持 v1 字节兼容，并追加
  Unicode scalar 到 NFC UTF-8 带调读音的逆向区；新版可读取 v1，但提示需要 v2。
- **显示与提交严格分离**：注音只进入 `display_candidates`，提交、学习、
  搜索、CandidateIdentity、SearchHost 与 UILess 原文不含注解；UIA 可将读音
  提供给 Narrator，热切换保留当前页和选中项。
- **完整配置链路**：新选项接入注册表、JSON/ZIP 备份、Broker、Settings
  校验和 AppContainer 只读数据流程。繁简转换后再查询显示字符的读音；
  `~` 继续保留中文标点用途，不新增查音入口。

## 验证

- x64/x86 Engine、TSF UI、Settings Save、Common、跨架构 Config Broker 及
  安装器/脚本测试通过；环境型 ETW/LogMonitor 集成仍按既有条件跳过。
- 隔离 Visual Studio native coverage：候选查询改动 100%，候选 UI 展示
  改动 100%，`pinyin.cpp` 改动 x64/x86 分别为 94.44% / 96.36%；剩余为
  固定哈希后映射损坏、OOM 及无效 UIA 位置防护。
- Nightly Lint run `47663559416` 的 CppCoreCheck 与 PowerShell lint 在
  x64/x86 均通过。
- 安装包、运行组件和调试符号仍以标记 Release workflow 实际附件为准。

## English

Source version `1.4.6`; release tag `v1.4.6`.

- Add an optional, default-off tone-marked pinyin hint for single-character
  Wubi candidates, including all available modern Unihan readings.
- Extend `pinyin.idx` with a compatible v2 reverse section using NFC UTF-8,
  while retaining v1 forward lookup for leading-`z` pinyin search.
- Keep hints out of commits, learning, search, candidate identities, SearchHost
  and UILess raw strings; expose readings to UIA/Narrator and preserve page
  selection during hot updates.
- Wire the option through registry, JSON/ZIP backup, Config Broker, Settings
  validation, and AppContainer read-only tests. `~` remains Chinese punctuation.
- Native feature tests, dual-architecture Broker validation, focused coverage,
  and Nightly Lint `47663559416` passed.

# QiQiIME 1.4.5 发布回归修复（2026-12-05）

数字版本：`1.4.5`；发行标签：`v1.4.5`。本补丁承接 `1.4.4` 的候选
字集过滤与界面主题修复，并补齐发布测试遗漏。

## 主要变更

- **Settings 合并矩阵随配置字段同步**：字符集字段加入配置模型后，将
  可编辑字段回归计数由 35 更新为 36，确保脏草稿/外部更新矩阵覆盖新增字段。
- **保留既有标签**：`v1.4.4` 标签保持不变；其自动打包未因上述回归断言
  发布附件。`v1.4.5` 是包含同一功能并追加发布阻断修复的新补丁。
- **复用既有功能范围**：包含 GB2312/GBK 字符集过滤、Settings 页签
  重绘和 DictManager Action 列原生主题背景修复。

## 验证

- Nightly Lint run `47526813068` 的 CppCoreCheck 与 PowerShell lint 在
  x64/x86 均通过。
- 本机完整 Settings 测试会加载已安装旧版 QiQiIME DLL，因此不作为本次
  发布判据；标记后的 Release workflow 将在干净 runner 上执行完整双架构测试。
- 安装包、运行组件和调试符号仍以 Release 工作流实际发布的附件为准。

## English

Source version `1.4.5`; release tag `v1.4.5`.

- Update the Settings merge matrix from 35 to 36 editable fields after adding
  candidate character-set configuration.
- Preserve the immutable `v1.4.4` tag, whose packaging stopped at that
  regression assertion; `v1.4.5` includes the same feature work plus the
  release-blocking test fix.
- Keep all Unicode, GB2312, GBK filtering plus the Settings tab repaint and
  Dictionary Manager action-cell theme fixes.
- Nightly Lint `47526813068` passed for both x64 and x86.

# QiQiIME 1.4.4 候选字集过滤与界面主题修复（2026-12-05）

数字版本：`1.4.4`；发行标签：`v1.4.4`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **候选字符集过滤**：设置可选择保留全部 Unicode、GB2312 或 GBK
  字集；过滤在候选排序、截断、分页和自动上屏前统一执行。
- **独立字符集索引**：运行时使用 `charset.idx` 读取 GB2312/GBK
  成员关系，不修改现有五笔、拼音和繁简索引，也不在输入热路径调用
  Windows 编码转换 API。
- **完整配置与部署链路**：字符集选项已接入注册表、JSON/ZIP 备份、
  Config Broker、双架构跨进程协议、AppContainer 只读数据和安装清单。
- **设置页签重绘修复**：点击页签时立即重绘页签条，避免旧页签保持
  选中或多个页签同时显示选中态。
- **词库 Action 列主题一致性**：行操作列使用 Explorer ListView 的原生
  浅色/深色状态背景，并正确区分窗口聚焦、失焦和系统高对比度。

## 验证

- x64/x86 Common、Engine、ChangeSync、Config Broker、Settings、Installer、
  DictManager 和字符集热更新回归已通过。
- DictManager Action 列增加真实窗口像素比较，确保选中/未选中、聚焦/
  失焦及明暗主题下与相邻列背景一致。
- Nightly Lint run `47519599099` 的 CppCoreCheck 与 PowerShell lint 在
  x64/x86 均通过；完整 Release、标记版本 CI 与安装包结果仍以云端
  工作流为准。

## English

Source version `1.4.4`; release tag `v1.4.4`.

- Add All Unicode, GB2312, and GBK candidate filters, applied before paging,
  truncation, and automatic commit.
- Load character membership from the independent `charset.idx`; existing
  Wubi, pinyin, and conversion indexes remain unchanged.
- Wire the option through registry, backup ZIP, Broker, AppContainer, and
  x64/x86 packaging paths.
- Fix Settings tab selection repaint and make Dictionary Manager action-cell
  selection backgrounds match native light, dark, focused, unfocused, and
  high-contrast Explorer themes.
- Nightly Lint `47519599099` passed for both x64 and x86.

# QiQiIME 1.4.3 Shell 启动与 COM 稳定性紧急修复（2026-12-05）

数字版本：`1.4.3`；发行标签：`v1.4.3`。这是针对 `1.4.2` 的紧急补丁，
安装包、运行组件和调试符号以 Release 工作流实际发布的附件为准。

## 修复范围

- **消除启动期 Broker DCOM**：`QiQiTextService` 构造时先从只读注册表快照
  预热进程缓存；`ActivateEx` 不再为配置读取或主词典发布启动后台 COM 线程。
- **保持宿主已有 apartment**：缓存不在时的后续配置刷新通过隐藏窗口回到
  宿主 UI 线程执行，避免新工作线程调用 `CoInitializeEx` 触发 IMM32 初始化
  spy 的 `CoUninitialize` 重入。
- **收敛主词典发布**：只在主词典类型、额外词典、主词典路径或已映射主词典
  文件真正变化时发布；普通服务激活、焦点变化、非主词典配置修改不再发起
  `PrimaryDictionary::Publish`。
- **移除冗余进程级 COM 锁**：Broker 调用仍保留 QiQi 私有卸载计数和实际
  `HMODULE` pin，覆盖 `CoInitializeEx` 返回窗口；不再增加/释放
  `CoAddRefServerProcess`，避免改变宿主进程的全局 COM class-cache/server-lock 状态。

## 根因与现场验证

- `1.4.2` 日志显示每次 Explorer `ActivateEx` 都执行 1 次 Broker 主词典
  publication；首次配置缓存缺失时还额外执行异步配置读取与第 2 次 publication。
- 修复版本在本机启用 QiQi 后，通过 ShellExecuteExW 连续启动 Calculator、
  Control Panel 和 Event Viewer，Explorer 新建 tab；均未出现
  `REGDB_E_CLASSNOTREG` 或停止响应。
- 同次 ETW 会话中 Explorer、ApplicationFrameHost、MMC 和 conhost 的真实激活
  均为零 `ConfigClient read`、零 `DataClient apply`；后台仅处理明确的数据或
  配置变更请求。
- x64/x86 Release 的 Common、Engine、ChangeSync、COM lifetime 和 TSF UI
  定向回归已通过。完整 Release、CI 与 Nightly Lint 结果以云端为准。

## English

`1.4.3` is an emergency patch for `1.4.2`. Release assets are authoritative
after the tagged workflow completes.

- Warm the per-process configuration cache from the read-only registry before
  activation, avoiding worker-thread COM initialization and Broker calls during
  TSF startup.
- Marshal later Broker config refreshes through the host's existing UI message
  window instead of starting COM on a new thread-pool apartment.
- Publish the primary dictionary only when primary-dictionary configuration or
  source files actually change, not on each service activation.
- Replace the process-wide `CoAddRefServerProcess` lock with the private unload
  counter plus a physical module reference, preserving lifetime without changing
  the host's global COM server lock.
- Live ShellExecuteExW checks covered Calculator, Control Panel, Event Viewer,
  and Explorer tabs. Explorer, ApplicationFrameHost, MMC, and conhost activation
  produced zero ConfigClient reads and zero DataClient applies.

# QiQiIME 1.4.2 Broker 持久化与 COM 生命周期加固（2026-12-05）

数字版本：`1.4.2`；发行标签：`v1.4.2`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **输入热路径异步持久化**：用户词典、动态词频、置顶/删除状态通过
  Config Broker 统一写入；输入逻辑先更新内存并立即返回，磁盘与跨进程发布
  由线程池队列批处理，避免 DCOM 往返阻塞按键及提交链路。
- **权威数据写入与合并**：设置及词库工具对用户词典、词频和主词典写入
  保留真实 HRESULT、版本基线与 CAS 重试；AppContainer 无 Broker 路由时仍保持
  只读，不以本地临时文件伪造成功。
- **Broker 数据协议边界加固**：用户/词频/主词典请求统一校验 WordMap
  代码、词表和重复键，编码器与解码器使用同一套约束，截断、伪造魔数、
  CRC、非法标志、尾部多余数据及过大计数均拒绝且不覆盖调用方已有结果。
- **候选查询预算**：查询和输入链路按来源限制扫描量，保留确定性的首屏、
  分页和候选来源顺序；超预算时显式记录截断状态，不改变词库原始数据。
- **COM 模块寿命修复**：Broker COM 调用同时持有 QiQi 私有卸载计数、COM
  进程服务器锁和模块 `HMODULE` 引用，覆盖 `CoInitializeEx` 被 IMM32
  初始化回调重入、宿主触发 `CoUninitialize` 的窗口。
- **启动期主词典发布异步化**：`QiQiTextService` 构造和 `ActivateEx` 不再
  同步读取/发布主词典 DCOM；激活回调返回后，隐藏窗口消息将发布工作排到
  线程池，后台线程只使用配置快照和模块目录，不访问服务实时引擎。
- **配置注册表写入串行化**：完整配置、词典同步目录和皮肤目录的 KTM
  事务共享进程内 SRW 写锁，避免主线程保存设置与异步主词典发布同时提交
  同一注册表键；并发事务失败保留真实 HRESULT。
- **PuTTY 启动崩溃闭环**：现场 CDB 符号化确认了
  `qiqiime.dll_unloaded` 的执行冲突路径；修复版在 10 次独立 PuTTY 启动中
  未出现 QiQi 模块卸载、`c0000005` 或访问冲突。

## 工程与验证边界

- 1.4.2 的输入持久化依赖 Broker 桌面进程及其同步目录；AppContainer
  只提供读取与已批准的诊断能力，不扩展本地写权限。
- x64 与 x86 Release 已构建，Common、Engine、ChangeSync、模块回调、COM
  模块寿命、TSF UI 及数据协议边界回归已执行；隔离 native coverage 中
  `datawire.cpp` 完全未覆盖行从 13 行降至 1 行资源上限守卫，其余可执行行
  至少部分覆盖。完整 TSF 结果由标记提交的云端 CI/Release 最终确认。PuTTY
  验证针对 Win11 x64 本机启动路径，不外推所有
  IMM/TSF 宿主。
- Nightly Lint、标记版本后的 CI 与 Release 工作流以 GitHub 云端最终结果为准；
  标签存在不代表安装包已经成功生成。

## English

Source version `1.4.2`; release tag `v1.4.2`. Release assets are authoritative
after the tagged release workflow completes.

- Move authoritative dictionary and phrase-frequency persistence off the input
  hot path into Broker-backed, batched thread-pool work while preserving immediate
  in-memory input behavior.
- Add candidate query budgets with explicit truncation and deterministic source
  ordering, plus cross-process CAS validation for published data snapshots.
- Reject inconsistent WordMap requests and malformed request/result frames without
  mutating caller-owned output, and share checksum framing across config/data/sync
  protocols.
- Guard in-process Broker calls with the private unload counter, COM's process
  server lock, and a physical module reference across `CoInitializeEx` re-entry.
- Defer primary-dictionary Broker publication until after TSF activation yields,
  using captured configuration and a module-pinned worker.
- Serialize process-local KTM writes to the config, sync-directory, and skin
  registry state so background publication cannot conflict with foreground saves.
- Confirm the PuTTY startup use-after-unload path under CDB and verify ten clean
  launches with no QiQi unload or access violation.
- x64/x86 builds and focused Common, Engine, ChangeSync, COM-lifetime, module
  callback, TSF UI, and data-boundary tests were exercised. Isolated native
  coverage reduced fully uncovered `datawire.cpp` executable lines from 13 to
  one resource-limit guard; tagged CI/Release results remain the authoritative
  final gates.

# QiQiIME 1.4.1 输入链路观测与界面重绘稳定性（2026-12-04）

数字版本：`1.4.1`；发行标签：`v1.4.1`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **输入链路指标与关联**：Metrics v2 覆盖按键、候选查询与更新、edit
  session、实际文本提交和清理阶段；只在宿主严格确认写入成功后记录提交成功，
  不采集输入编码、候选正文或用户文本。
- **可复现性能基准**：新增查询和完整输入链路 benchmark，固定词库及转换数据、
  输入样本、预热与重复轮数，报告 P50/P95/P99、最大值、截断与失败状态；
  基准属于隔离测试数据，不进入输入法数据包。
- **候选回放基线**：为极点与海峰词库建立确定性的全部编码/前缀候选基线，
  记录原始、提交和显示候选及结果指纹，排序变化须通过严格比较审查。
- **设置滚动重绘修正**：页面滚动时只重绘内容视口，避免无变化时重复移动
  Tab 控件或重设项尺寸，输入习惯页的自绘 Tab 头不再被滚动遮挡。
- **悬浮状态栏稳定性**：把把手与按钮统一到自定义客户区拖拽路径，避免
  `HTCAPTION` 与 tooltip hover 反复切换；状态栏和 tooltip 不再先擦除背景，
  同一区域持续 hover 不会重复失效。
- **UI 回归覆盖**：设置测试检查滚动期间 Tab 的重绘压力；状态栏测试覆盖
  把手拖拽、按钮边缘点击、背景擦除抑制、连续 hover 及 tooltip 生命周期。

## 工程与验证边界

- 1.4.1 的 benchmark 和候选回放使用随包资源或合成输入，不代表真实宿主、
  AppContainer 跨进程或慢消费者下的性能保证。
- 版本升级前，最新功能提交已通过双架构 `CI`，以及 x64/x86 `Nightly Lint`；
  自动 UI 回归不替代实际安装、重启和真实宿主验收。

## English

Source version `1.4.1`; release tag `v1.4.1`. Release assets are authoritative
after the tagged release workflow completes.

- Add Metrics v2 coverage for key handling, candidate query/update, edit
  sessions, confirmed commits, and cleanup without recording entered text,
  codes, or candidate contents.
- Add reproducible query and end-to-end input-pipeline benchmarks with fixed
  data, warmup, sample counts, latency percentiles, and explicit incomplete or
  truncated states.
- Add deterministic candidate replay baselines for raw, committed, and visible
  candidate sequences, with fixed result fingerprints.
- Limit Settings redraws to the scrolled page viewport and avoid unchanged Tab
  moves/item-size updates, so tab headers remain visually stable.
- Keep floating status-bar drag handling in client space, suppress background
  erasure for the bar and tooltips, and cover repeated hover/drag repaint paths.
- Dual-architecture CI and Nightly Lint passed before the version-only bump;
  synthetic benchmarks and automated UI tests do not replace real-host validation.

# QiQiIME 1.4.0 配置启动一致性与皮肤热恢复（2026-12-03）

数字版本：`1.4.0`；发行标签：`v1.4.0`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **配置启动基线修正**：服务只把与构造时实际读入配置配对的 revision
  作为“已应用版本”，不再以随后到达的进程级缓存 revision 冒充服务状态。
  进程新建、缓存异步提交和服务构造重叠时，不会提前判定配置无需重载。
- **完整配置值校验**：热重载同时比较完整 `QiQiConfig`；revision 相同但
  配置内容不同仍会应用，revision 不同但配置值相同只同步基线并检查派生状态，
  避免丢失真实修改，也避免无必要的整套重载。
- **皮肤状态自动恢复**：当配置值与服务基线一致但候选窗的皮肤快照缺失时，
  focus/reload 会从当前皮肤目录重新生成快照并推送到现有候选 UI，不打断输入。
  皮肤生成失败保留先前有效快照并传播真实 HRESULT。
- **配置与候选诊断**：reload 记录 snapshot/applied revision 及值一致性结果；
  候选展示记录所选皮肤、snapshot 是否存在、主题和实际背景/选中颜色，不记录用户输入。
- **测试完整性与隔离**：覆盖全部配置 schema 字段和三个路径/字体字符串的相等性，
  以及“同 revision、配置变更”“同配置、快照缺失”路径；focus 诊断 fixture
  使用 PID 加时间后缀，避免本机重复运行时复用残留目录或注册表键。

## 工程与验证边界

- 1.4.0 修复的是进程级配置应用与候选皮肤派生状态之间的一致性，不改变
  皮肤注册表格式、配置持久化协议或用户选择的皮肤编号。
- x64/x86 构建以及 Common、Skin、CompositionLifecycle 定向回归已验证；
  自动测试不替代 Notepad 重启和 Windows 10 任务栏搜索框的真实宿主重测。

## English

Source version `1.4.0`; release tag `v1.4.0`. Release assets are authoritative
after the tagged release workflow completes.

- Pair the startup-applied revision with the configuration actually copied into
  each service. A later per-process cache update cannot mark an unapplied
  configuration as current during startup.
- Compare the complete `QiQiConfig` during reload. Apply same-revision value
  changes; for revision-only advances, reconcile the baseline and derived state
  without an unnecessary full reload.
- Rebuild and apply a missing candidate skin snapshot on focus/reload while
  preserving active input. Keep the last valid snapshot and propagate the real
  HRESULT when skin materialization fails.
- Add non-sensitive diagnostics for config revision/value reconciliation and
  candidate skin state, including the selected skin, snapshot availability,
  theme, and rendered colors.
- Cover complete config equality, same-revision value changes, missing-snapshot
  recovery, and unique focus-test registry/filesystem fixtures. Local automated
  validation does not replace real Notepad restart or Windows 10 Search retesting.

# QiQiIME 1.3.8 工具体验、游戏宿主与学习边界（2026-12-03）

数字版本：`1.3.8`；发行标签：`v1.3.8`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **设置后台操作**：主词库选择/保存校验、配置保存与设置页的完整 ZIP
  备份/恢复移出 UI 调用链。操作中禁止重复提交，过期完成结果不会应用到重开的窗口；
  保存仍使用窗口草稿的基线版本，冲突时保留编辑并在合并后再次确认。
- **词典列表与草稿保护**：筛选、保存、置顶、删除和刷新后按词条身份恢复
  选择、焦点及滚动上下文，保存后定位新词或修改后的词条；连续搜索输入合并后再筛选。
  未保存编辑切换到搜索/来源筛选时，可选择保存、保留草稿或放弃。
- **日志浏览与跟随分离**：向上浏览、选择事件或进入详情会暂停自动跟随，
  正在运行的采集继续；显示新增匹配事件数，并提供“回到最新”和 `Ctrl+End`。
  增量刷新保留仍在缓冲区中的选择和浏览位置，缓冲淘汰与 ETW 丢失仍分别报告。
- **统一操作结果**：设置、词库管理器和日志监控器区分进行中、成功、失败、
  部分完成，展示阶段、实际 HRESULT、写入影响及重试提示。
  配置已写入但 IME 通知或主词库快照发布失败时分别报告，不暗示回滚。
- **键盘与辅助功能**：词典列表补齐 `F2` / `Enter` 编辑、保存和 `Esc` 取消路径；
  日志列表与详情支持 `F6` 往返，详情分隔条支持方向键及 `Home` / `End`。
  原生控件补齐中英文 UIA 名称、帮助和快捷键信息；设置说明全码练习与相关选项的关系。
- **输入学习正确性**：动态词频只在宿主确认文本写入成功（严格 `S_OK`）后更新；
  写入失败、`S_FALSE`、过期上下文或取消路径不学习。caret、selection 或
  `EndComposition` 后续清理失败与已经完成的文本写入分别诊断。
- **Unity / Unreal UILess 游戏宿主**：新增共享 Windows x64 TSF bridge，以及可由
  Unity 和 Unreal 自绘候选的测试项目；引擎宿主通过真实 `ITfUIElementSink`
  检查候选、分页、选中和 Begin/Update/End 生命周期。生成的 DLL/LIB 不入库。
- **CI 稳定性**：扩大 ETW 子进程同步等待窗口，并在失败时可靠读取子进程阶段
  日志，避免云端 trace 初始化较慢时误报退出码 3。

## 工程与验证边界

- 拆分 common 的配置模型、传输、客户端、注册表、皮肤、同步和存储依赖；
  WubiEngine 内部分离词库状态/存储/运行时、候选查询与输入会话。
  这些职责整理不改变既有输入 FSM、候选顺序或默认选项。
- 后台化不表示全部工具命令均已异步化；
  [工具响应性测量基线](todo.md#tools-responsiveness-measurement)仍待完成，不声明大数据量延迟保证。
  自动回归也不替代真实讲述人、跨屏焦点及安装/升级/卸载验收。
- Unity/Unreal 宿主的桥接层已通过 C API 冒烟测试及脚本/ABI 检查，但
  窗口化、无边框全屏和独占全屏仍需在已安装对应引擎的机器上分别验收。
- 使用方式见[后台操作与辅助功能](accessibility.md)和
  [日志浏览与跟随](log.md#browsing-and-automatic-following)。

## English

Source version `1.3.8`; release tag `v1.3.8`. Release assets are authoritative
after the tagged release workflow completes.

- Validate primary dictionaries, save Settings, and create/restore Settings ZIP
  backups in the background. Prevent duplicate submission and reject stale window
  completions. Preserve draft-based revision checks and confirmation after conflicts.
- Preserve Dictionary Manager selection, focus, and scroll context by entry identity,
  reveal saved entries, and debounce search. Before leaving a dirty edit for filters,
  offer Save, Keep draft, or Discard.
- Separate Log Monitor capture from following. Reading older events or Details pauses
  following while capture continues; show new matching events and provide Back to
  latest / Ctrl+End. Preserve retained browsing context without hiding buffer eviction
  or ETW loss.
- Share running/success/failure/partial feedback across tools, including stages,
  actual HRESULTs, write effects, and retry guidance. A committed configuration and
  failed notification/snapshot publication are reported separately, not as a rollback.
- Add keyboard editing, log Details navigation, splitter controls, and localized
  native-control UIA names/help. Explain Full-code practice's option dependencies.
- Split common dependencies and the engine's dictionary state/storage/runtime,
  candidate queries, and input session without changing input FSM or defaults.
  Responsiveness measurements and real-world accessibility/installation acceptance
  remain separate work; background execution is not a latency guarantee.
- Apply dynamic phrase learning only after host text commit returns exactly
  `S_OK`. Failed, `S_FALSE`, cancelled, or stale writes do not learn. Caret,
  selection, and `EndComposition` cleanup failures remain separate diagnostics.
- Add shared native TSF UILess bridge plus Unity and Unreal host projects for
  engine-rendered candidates, paging, selection and UI-element lifecycle checks.
  Generated DLL/LIB files are build outputs, not repository artifacts.
- Stabilize cloud ETW integration by extending child synchronization time and
  retaining readable stage diagnostics on failure.

# QiQiIME 1.3.7 词典协同与受限宿主共享（2026-11-29）

数字版本：`1.3.7`；发行标签：`v1.3.7`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **用户词条导入来源**：独立记录原文件名、内容指纹、关联词条和导入次数，
  支持查看、改名及仅移除来源记录；普通文本导出和运行同步仍只包含词条。
- **词典管理**：列表支持复选、Ctrl/Shift 多选和批量删除；编辑、保存与单行删除
  集中在操作列，保留用户词删除、系统词屏蔽及置顶/词频原语义。
- **替换系统主词库共享**：桌面进程发布只读 `snapshot.qdict`，AppContainer/LPAC
  通过 Broker 或只读注册表取得同步目录，不直接读取外部原文件；原文件不会因卸载删除。
- **Broker 配置**：配置协议增加主词库同步目录，读取与首次初始化职责分离，
  低权限 Broker 不执行注册表写入；补齐损坏、截断、非法类型和尾随数据测试。
- **测试宿主**：新增 x64/x86 MinGW 输入测试应用及构建验证。

## 验证边界

- 相关 Engine、ChangeSync、Settings、DictManager、Broker、AppContainer、
  Installer 与跨架构 DCOM 定向回归已在 x64/x86 验证。
- 标签工作流负责重新构建、测试和发布安装包；本地不制作 MSI，
  自动测试不替代真实宿主的安装、升级和卸载验收。

## English

Source version `1.3.7`; release tag `v1.3.7`.

- Record user-entry import sources separately, with filename and content
  fingerprints, source display labels and linked entries. Forgetting a source
  never deletes words; text export and runtime synchronization remain entry-only.
- Add multi-selection, bulk deletion, and inline row actions to Dictionary
  Manager while preserving system-entry suppression and pin/frequency semantics.
- Publish a read-only replacement-primary snapshot for AppContainer/LPAC access
  through Broker or registry routing. The original external dictionary is
  never copied into LocalLow or removed by uninstall.
- Add the primary dictionary sync address to the configuration transport, keep
  Broker reads side-effect free, and cover malformed request decoding.
- Add MinGW x64/x86 input hosts. Focused cross-architecture runtime and tool
  regressions pass; the tag workflow remains authoritative for build, test, MSI,
  ZIP and symbol publication.

# QiQiIME 1.3.6 五笔繁简输出与离线反查（2026-11-28）

数字版本：`1.3.6`；发行标签：`v1.3.6`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **繁简输出**：「输入习惯 → 繁简输出」可选简体中文（默认）和繁体中文。
  使用 OpenCC 通用字词数据离线转换，候选与上屏一致；不改写词库，也不改变
  四码唯一上屏的判定。
- **五笔辅助输入**：可选全码练习和以词定字。可将首码 `z` 从临时英文
  改为离线拼音反查，候选会提示当前词库里的五笔码。
- **中英切换**：可选单按 CapsLock，默认关闭，与轻按 Shift 独立。
- **设置**：统一开关文字字号，避免点击「显示状态条」和反馈开关的标签误触发；
  缩短 Space/Enter 的英文选项。
- **AppContainer**：明确区分没有配置读取能力与真的同步失败，并验证有
  `registryRead` 的宿主能读取置顶顺序。不扩大应用包权限。

## 验证边界

- 繁简输出改动在 x64、x86 Release 各通过 8 项定向测试。标签工作流
  会重新构建、测试和打包；自动测试不替代实际安装、升级和卸载验收。

## English

Source version `1.3.6`; release tag `v1.3.6`.

- Choose Simplified Chinese (default) or Traditional Chinese under **Input →
  Chinese output**. OpenCC data converts Wubi candidates and commits offline
  without rewriting dictionaries or changing four-key auto-commit rules.
- Enable full-code practice or pick a character from a phrase. Leading `z` can
  optionally look up Wubi codes offline by pinyin instead of starting temporary
  English.
- Optionally use Caps Lock to switch Chinese/English independently of Shift.
  The option is off by default.
- Align Settings switch labels, prevent accidental toggles from status-bar and
  feedback labels, and keep the English Space/Enter choices on one line.
- Distinguish built-in AppContainer defaults from sync errors, and verify
  pinned order in a `registryRead` host without granting broader access.
- Eight focused Release tests passed per architecture for the output change.
  The tag workflow builds, tests, and packages again; installation, upgrades,
  and uninstall still need real-machine checks.

# QiQiIME 1.3.5 五笔输入与设置改进（2026-11-27）

数字版本：`1.3.5`；发行标签：`v1.3.5`。安装包、运行组件和调试符号
以 Release 工作流实际发布的附件为准。

## 主要变更

- **五笔输入**：空格／回车可选三种处理方式，可启用严格单字模式；
  现有默认行为不变。
- **设置和独立工具**：常用候选字体菜单只列已安装的字体，支持预览和
  原生字体选择。独立工具遵循已保存的界面语言；简中文自绘界面在可用时
  优先使用微软雅黑 UI。
- **设置保存**：按窗口草稿的基线版本保存；发现外部修改时保留本地编辑，
  按字段合并后由用户再次确认。外部草稿应用成功后才更新基线和版本。
- **稳定性**：修正 Win32 句柄、剪贴板边界、线程池请求和快捷菜单字体的
  生命周期问题，并改进 Windows Search 候选兼容及 MSI 卸载提示。

## 验证边界

- 发版前的代码提交 `be47693a` 已通过 x64/x86 [CI 测试][v135-ci]和
  [云端 Lint][v135-lint]。标签工作流会重新构建、测试和打包；
  自动检查不替代实际安装、升级和卸载验收。

[v135-ci]: https://github.com/cloudfyy/qiqiime/actions/runs/45962987056
[v135-lint]: https://github.com/cloudfyy/qiqiime/actions/runs/45962990920

## English

Source version `1.3.5`; release tag `v1.3.5`.

- Choose from three Space/Enter behaviors and optionally enable strict
  single-character candidates. Existing defaults are unchanged.
- Preview installed common candidate fonts or use the native font chooser.
  Standalone tools honor the saved UI language. Custom Simplified Chinese UI
  uses Microsoft YaHei UI when installed.
- Save against the Settings draft's own base revision. If another process
  modified the configuration, merge by field, retain local edits, and ask the
  user to confirm again. Advance the revision only after applying the refresh.
- Fix Win32 handle validation, clipboard bounds, thread-pool request ownership,
  and quick-menu font lifetime. Improve Windows Search candidate compatibility
  and MSI uninstall prompts.
- The pre-release code commit `be47693a` passed cloud CI and lint on x64 and
  x86. The tag workflow builds, tests, and packages the release again; automated
  checks do not replace install, upgrade, or uninstall acceptance.

# QiQiIME 1.3.4 AppContainer 配置路由补丁（2026-11-26，待发布）

数字版本：`1.3.4`；计划发行标签：`v1.3.4`。Release 工作流仍是双架构
测试、MSI/ZIP/PDB 打包及附件发布的权威结果。

## 主要变更

- **配置传输预选**：在任何配置 DCOM 激活前检查当前 token capability。
  桌面进程或带 `lpacCom` 的 AppContainer 使用 Broker；仅带 `registryRead`
  的 AppContainer 使用受限只读注册表；两者都没有的 AppContainer 使用内置
  `QiQiConfig`、内置皮肤目录与可读取的随包/编译词典。
- **不再先失败再回退**：SearchHost 等只读容器不再先执行一个必然返回
  `E_ACCESSDENIED` 的 Broker 激活；三个来源只填充同一个进程内配置缓存。
- **本地路由仍为只读**：注册表和内置路由的同步/异步保存、重置与目录发布
  返回真实 `E_ACCESSDENIED`，不会尝试 DCOM 或越权修改 HKCU。
- **共享能力判定**：Broker DCOM SID 注册和客户端 token 判定复用同一份
  capability-SID RAII；输入法 FSM 状态与转换代码未修改。
- **云端 Lint 清理**：清理 C++ Core Guidelines/GSL、Win32 字段有界读取、
  `noexcept` 契约与诊断 CLI 参数边界告警。

## 验证边界

- x64 Common、Broker Store、Search Integration、UILess、Diagnostics 与 Log
  Monitor 定向测试通过；x64/x86 受影响目标及 x86 全量构建通过。
- Nightly Lint 的 x64/x86 CppCoreCheck 与 PowerShell lint 均已通过。
- 本次未制作或安装 MSI，也不创建发布标签；真实 SearchHost/Feedback Hub
  的新版本安装验收仍需独立完成。

## English

Source version `1.3.4`; planned release tag `v1.3.4`.

- Select configuration transport from token capabilities before DCOM:
  desktop/`lpacCom` uses Broker, `registryRead` alone uses the read-only registry,
  and neither capability uses built-in configuration, skins, and readable
  bundled/core dictionaries.
- Avoid the expected-denial Broker activation that registry-only SearchHost
  previously attempted. All three sources populate the same local cache.
- Keep registry and built-in routes read-only; synchronous and asynchronous
  mutations return `E_ACCESSDENIED` without DCOM or HKCU writes.
- Reuse capability-SID RAII for Broker registration and client routing; IME FSM
  transitions remain unchanged.
- Cloud x64/x86 CppCoreCheck and PowerShell lint pass. Focused x64 tests and
  x64/x86 builds pass. No MSI or tag is created.

# QiQiIME 1.3.3 Shell 兼容补丁（2026-11-26，待发布）

数字版本：`1.3.3`；计划发行标签：`v1.3.3`。Release 工作流仍是双架构
测试、MSI/ZIP/PDB 打包及附件发布的权威结果。

## 主要变更

- **Searchbox 候选页兼容**：`ITfCandidateListUIElement` 在 Searchbox 集成时
  只公开当前候选页，宿主选择索引会映射回 QiQi 的全局候选索引；桌面和普通
  UILess 展示仍保留完整分页模型。
- **AppContainer 指示器菜单**：右键菜单直接在原 TSF 线程执行
  `TrackPopupMenuEx`，不依赖宿主是否泵送 IME 创建的隐藏窗口消息。
- **日志监视器状态栏**：100 ms 定时器继续排空停止后的队列，但普通日志、
  工具诊断和 Metrics 状态控件只在文字变化时更新，避免空闲闪烁。
- **状态计数说明**：状态栏明确区分本地有界缓冲淘汰、ETW 事件/缓冲丢失和
  内存分配错误；`Memory` 改为 `Alloc errors / 内存分配错误`。
- **诊断 CLI 与兼容回归**：保留只读、脱敏诊断 CLI，并覆盖 Searchbox
  `UINT_MAX` 索引边界、模式恢复、菜单重复调用与状态栏冗余刷新。

## 验证边界

- x64 Search Integration、UILess、Composition Lifecycle 与 Log Monitor 定向测试通过。
- x64/x86 Log Monitor 和受影响的 IME 目标构建通过；未制作或安装 MSI。
- 本次仅升级源码版本并推送分支，不创建标签，也不声明正式发布。

## English

Source version `1.3.3`; planned release tag `v1.3.3`.

- Expose only the active candidate page to Searchbox integration and map host
  selections back to global QiQi indices, while retaining full paging elsewhere.
- Show the AppContainer indicator menu synchronously on the TSF thread.
- Keep Log Monitor's 100 ms queue drain while avoiding unchanged status text
  writes and clarify local eviction, ETW loss, and allocation-failure counters.
- Cover the updated Searchbox index bounds, integration reset, repeated native
  menu requests, and status repaint regressions.

Focused x64 tests and x64/x86 builds pass. No MSI is built or installed, and this
branch update does not create a release tag.

# QiQiIME 1.3.2 AppContainer Broker 访问补丁（2026-11-25，待发布）

数字版本：`1.3.2`；计划发行标签：`v1.3.2`。Release 工作流是后续双架构
测试、MSI/ZIP/PDB 打包及附件发布的权威结果。

## 主要变更

- **Package-aware DCOM 访问**：注册时动态发现当前 Windows Search package，
  并为 package/capability SID 配置 DCOM Access/Launch 权限。
- **Proxy 文件访问**：Broker 注册为可执行文件、x64/x86 Proxy DLL 及最终目录
  授予只读执行权限；安装程序先设置安装树的包读取权限。
- **同用户 AppContainer 调用**：测试版本允许同一用户的 AppContainer 调用
  Read、Save、Reset 与 Publish，其他用户仍被拒绝；桌面跨 session 调用仍受
  同一 session 约束。
- **Low Broker 写入接管**：若 Broker 先由低完整性进程激活，它保留只读能力；
  Settings/IME 的桌面写入会返回一次性 handoff 状态，客户端停止旧 Broker、
  从当前模块目录启动 Medium Broker，等待可写状态后重试。事务和 HKCU ACL
  不降低、不移除。
- **独立 ACL 修复工具**：支持 List、Diagnose、Grant、Revoke、WhatIf，以及仅在
  开发目录需要时启用祖先目录 Traverse。
- **独立验证宿主**：拆分为 `uwp` MSIX 宿主与 `grpperm`
  权限矩阵，分别验证真实打包应用和 AppContainer token/COM 边界。

## 验证边界

- x64 Broker Store、CLI、DCOM 定向测试通过。
- AppContainer 的同用户策略已覆盖纯单元测试；真实 AppContainer 激活及
  Feedback Hub 皮肤刷新仍需在安装测试包后验收。
- 本次版本提升不生成 MSI、不打标签、不推送或声明正式发布。

## English

Source version `1.3.2`; planned release tag `v1.3.2`.

- Add package-aware DCOM ACLs and Broker/proxy read-execute file ACLs.
- During testing, allow same-user AppContainer Read, Save, Reset, and Publish
  calls while retaining the different-user denial boundary.
- Add package ACL repair tooling and separate uwp and grpperm
  host fixtures.
- Focused x64 Broker tests pass; installed AppContainer activation and Feedback
  Hub skin refresh remain acceptance items.

# QiQiIME 1.3.1 紧急补丁版（2026-11-24）

数字版本：`1.3.1`；发行标签：`v1.3.1`（2026-11-24）。该标签由 Release
工作流重新构建、测试并生成附件；标签存在不等于发布附件已经完成。

## 紧急修复

- **DCOM 权限修复**：1.3.0 生成的 AppID
  security descriptor 缺少有效 owner/group，使 Windows 拒绝 Broker 激活并返回
  `0x80040153`。1.3.1 生成有效 descriptor：`AccessPermission` 为本地执行
  `0x03`，`LaunchPermission` 为本地执行/激活 `0x0B`。
- **SearchHost Access 支持**：Broker 从当前 Windows `SystemApps` 发现
  `SearchHost.exe` / `SearchApp.exe` 对应的 package family，动态派生 package
  SID 并加入 AccessPermission，不跨版本写死 SID。
- **保留实际 HRESULT**：Settings、词库管理器、IME 异步刷新与同步目录发布
  现在传播 Broker、线程池、缓存和保存 API 的真实失败码，不再以 `bool`
  丢失错误或统一改写成 `E_UNEXPECTED`。
- **设置皮肤错误一致**：Broker snapshot 不可用时，皮肤选择、确定保存及
  后续刷新都显示同一实际 HRESULT；不会再把 `0x80040153` 显示成
  `0x8000FFFF`。
- **注册回归**：DCOM 脚本验证 Access `0x03`、Launch `0x0B`、
  security descriptor owner/group 及 Windows Search package SID，再执行
  真实 synchronous/native-async call、CAS、持久化与多 subscriber 回归。

## 验证边界

- 本地 x64 Common、Broker store、Settings、Dictionary Manager、TSF/UI 与
  sync/native-async DCOM 定向回归通过。
- `QiQiCompositionLifecycleTest` 的外部键盘干扰失败已单独复跑通过；
  运行测试时不应按住 Shift/Ctrl/Alt。
- 本机不制作或安装 MSI；标签 Release 工作流仍是双架构构建、测试、
  MSI/ZIP/PDB 打包及附件发布的最终判定。

## English

Version `1.3.1`; release tag `v1.3.1` (2026-11-24). Release CI rebuilds and
tests the tagged source before publishing assets.

### Emergency fix

- Generate valid Broker AppID security descriptors with owner/group set;
  AccessPermission remains local execute `0x03` and LaunchPermission grants
  local execute/activation `0x0B`.
- Discover the installed SearchHost/SearchApp package family under SystemApps
  and add its derived package SID to AccessPermission without hard-coding an
  OS-version-specific SID.
- Preserve real Broker, worker-pool, cache, and save HRESULTs through Settings,
  Dictionary Manager, IME refresh, and sync-directory publication.
- Skin selection/save errors now show the underlying `0x80040153` instead of
  replacing it with `0x8000FFFF`.
- DCOM regression verifies Access `0x03`, Launch `0x0B`, valid
  descriptor ownership, and Search package authorization before exercising
  synchronous/native-async calls, CAS, persisted lineage, and subscribers.

Tag CI remains authoritative for dual-architecture tests, installer packaging,
symbols, and publication.

# QiQiIME 1.3.0 功能版（2026-11-24）

数字版本：`1.3.0`；发行标签：`v1.3.0`（2026-11-24）。该标签由 Release
工作流重新构建、测试并生成附件；标签存在不等于发布附件已经完成。

## 主要更新

- **统一配置 Broker**：独立 `QiQiIMEConfigBroker.exe` 成为桌面用户配置、
  皮肤目录及同步目录的唯一运行期 HKCU 写入者。输入、布局、绘制和焦点
  热路径仅读取进程内缓存；Settings、IME、词库管理器及备份恢复通过有限
  DCOM 接口提交完整快照。
- **MSIX/AppContainer 一致性**：Broker 解决 Feedback Hub 等 package host
  各自读取虚拟化 `HKCU` 后皮肤或配置不刷新问题，并校验调用用户 SID、
  Windows session、包容器权限和单用户会话实例。
- **事务与并发**：Save/Reset/同步目录发布使用 KTM 事务和 expected revision
  CAS；陈旧写入不修改 sequence 或 commit metadata；提交成功后才通知 TSF。
  x86、x64 和原生异步 COM 调用共用同一服务端实现。
- **跨进程 Trace**：v2 COM ABI 为 Read/Save/Reset/PublishSyncDirectory 携带
  `trace_id`、调用方 activity 和 reserved flags；Broker 返回 own activity
  及最后一次提交的 trace/activity/revision。ETW 使用 Activity/Related
  Activity，日志监视器支持 Trace 筛选、关联缩进与导出。
- **持久提交血缘**：`ConfigCommitTraceId`、`ConfigCommitActivityId` 与
  `ConfigCommitRevision` 和配置写入同一 registry transaction；subscriber
  即使在另一进程重启，也能从 Read 结果关联到原始 Broker commit。

## 验证边界

- 本机已通过 x86/x64 Common、Broker store 与 LogMonitor 定向测试，x86 侧
  同步/原生异步 DCOM、CAS、重启持久化、多 subscriber 及诊断脱敏回归通过。
- x86 probe 已通过访问 x64 Broker 的真实跨架构 DCOM 回归；MIDL v2
  sync/async ABI、x86/x64 proxy 和提交 trace 结果均已覆盖。
- Settings、Dictionary Manager、TSF UI 与完整 x86 构建通过；权限依赖的
  ETW 集成在当前会话按既有策略跳过。
- 本机未制作或安装 MSI。标签 Release 工作流仍是双架构构建、测试、
  MSI/ZIP/PDB 打包及附件发布的最终判定。

## English

Version `1.3.0`; release tag `v1.3.0` (2026-11-24). Release CI rebuilds and
tests the tagged source before publishing assets.

### Main changes

- A dedicated configuration Broker is now the only runtime HKCU owner.
- CAS saves and sync-directory publication commit transactionally with durable
  sequence and commit-trace metadata.
- Package hosts no longer depend on their private virtualized HKCU view for the
  latest skin/configuration.
- The v2 sync/native-async DCOM ABI carries trace context across processes.
  Broker and client ETW Activity events, persisted commit lineage, and Log
  Monitor trace filtering/tree display make an IME save traceable through
  every subscriber refresh.

Local x86/x64 focused tests and the x86-client-to-x64-Broker DCOM test passed;
tagged CI remains authoritative for installer and publication validation.

# QiQiIME 1.2.1 紧急补丁版（2026-11-22）

数字版本：`1.2.1`；发行标签：`v1.2.1`（2026-11-22）。该标签由 Release
工作流重新构建、测试并生成附件；标签存在不等于发布附件已经完成。

## 紧急修复

- **工具启动缺失 Miniz**：1.2.0 的设置窗口和词库管理器 x64/x86 可执行文件
  动态依赖 `miniz.dll`，但 ZIP/MSI 未包含该 DLL，受影响环境会提示“miniz.dll
  was not found”并无法启动。输入法 DLL 和日志监视器不受此依赖问题影响。
- **固定静态依赖**：x64/x86 构建固定使用 `x64-windows-static` /
  `x86-windows-static`。CMake 拒绝动态 Miniz 目标；`build_all.ps1` 遇到旧的
  动态 triplet 缓存会重新配置，而不是继续生成缺 DLL 的可执行文件。
- **兼容范围不变**：不修改输入、配置、用户词库、备份格式或用户数据位置。
  1.2.1 只替换受影响的运行组件并收紧发布构建约束。

## 验证边界

标签 Release 工作流仍是双架构构建、测试、MSI/ZIP/PDB 打包及附件发布的
最终判定。本机不制作 MSI。版本升级后，x86 Release 全量构建成功；
`QiQiReleaseNotesTest`、`QiQiRuntimeArchitectureTest`、`QiQiSettingsTest` 与
`QiQiStandaloneToolsTest` 共 4 项通过，设置与词库管理器启动路径均覆盖。

## English

Version `1.2.1`; release tag `v1.2.1` (2026-11-22). Release CI rebuilds and tests
the tagged source before publishing assets.

### Emergency fix

- The 1.2.0 Settings and Dictionary Manager executables linked `miniz.dll`
  dynamically, while ZIP/MSI packages did not contain that DLL.
- x64/x86 builds now enforce the static vcpkg triplets. CMake rejects a dynamic
  Miniz target and `build_all.ps1` repairs stale dynamic-triplet caches.
- Input behavior, configuration, user dictionaries, backup formats, and data
  locations are unchanged.

Tagged CI remains authoritative for dual-architecture build, test, MSI/ZIP/PDB
packaging, and publication.

# QiQiIME 1.2.0 功能版（2026-11-22）

数字版本：`1.2.0`；发行标签：`v1.2.0`（2026-11-22）。标签源码由 Release
工作流重新构建、测试并生成附件；在该工作流完成发布前，现有 `v1.1.3`
附件与下载链接仍保持可用。

## 本次主要更新

- **完整 ZIP 备份统一**：设置窗口和词库管理器共享配置、用户词库、置顶/屏蔽、
  词组排序和可选自定义主词库的完整备份，支持合并/覆盖恢复、严格清单与 ZIP
  校验；裸配置 JSON 与旧 `.qbak` 不再读取。
- **候选外观可配置**：新增二十一套明暗配套皮肤、常用皮肤下拉与完整皮肤选择窗，
  修复首次打开、选中提示和滚轮滚动；候选字体可选择已安装的简体中文横排
  可缩放字体，支持字号、字重和斜体，字体仅影响候选窗与预览。
- **设置窗口重组**：Candidates 页将皮肤、字体及紧凑候选预览集中在页底；
  Settings 改为输入习惯、词库、候选窗口、显示、声音与反馈、快捷键、关于
  七个 Tab；About/Shortcuts 从固定底栏移入最右侧页面。
- **IME / Settings 解耦**：输入法不再链接或引用 Settings 工具 UI。IME 通过
  common 启动桥激活现有独立 Settings 进程，或启动相邻的
  `QiQiIMESettings.exe` / 注册协议；启动失败保留实际 HRESULT 并显示非阻塞提示。
- **共享层收敛**：ZIP 格式、词库文本解析、Wubi 码打包和诊断 UI 位于 common；
  `WubiEngine`、主词库校验及恢复执行位于 engine。工具之间不互相引用，
  `common` 不反向依赖 IME 或工具。

## 验证边界

- 发布前需重新通过 x64/x86 完整 CI 与 Nightly Lint。标签 Release 工作流是
  MSI、ZIP、符号包及最终附件是否可用的唯一发布判定。
- 当前桌面回归覆盖 Settings、Skin、组合生命周期、备份恢复及启动失败；
  真实安装、升级、卸载、各 Windows 宿主兼容性仍须由对应发布门禁或人工记录确认。
- `VERSION` 已切换至 `1.2.0`；从此提交构建的窗口、日志及安装包将使用该数字版本。

## English

Version `1.2.0`; release tag `v1.2.0` (2026-11-22). Release CI rebuilds and tests
the tagged source before publishing its assets. Existing `v1.1.3` downloads remain
available until that workflow finishes publication.

### Main changes

- **One complete ZIP backup flow:** Settings and Dictionary Manager now share
  configuration, user dictionary, pin/block rules, phrase ordering, and optional
  custom-primary backups with Merge/Replace restore and strict archive validation.
- **Candidate personalization:** paired Light/Dark skins, an accessible full skin
  picker, and candidate-only font selection with scalable Chinese per-user font
  support and system fallback.
- **Seven Settings pages:** Input, Dictionary, Candidates, Display, Feedback,
  Shortcuts, and About. Shortcuts/About now live at the far right of the tab
  strip instead of in the footer.
- **IME/Settings separation:** the production IME no longer links or includes the
  Settings tool. A neutral common bridge activates or launches the standalone
  process and retains explicit HRESULT/notification failures.
- **Layer cleanup:** common owns archive/text/UI contracts; engine owns Wubi state,
  dictionary validation, and restore execution; tools no longer reference one
  another.

### Validation boundary

Tagged CI remains authoritative for dual-architecture build, test, MSI/ZIP/PDB
packaging, and publication. Local targeted regressions do not replace installer,
host, or real accessibility validation.

# QiQiIME 1.1.3 补丁版

数字版本：`1.1.3`；发行标签：`v1.1.3`（2026-11-19）。发布工作流将从标签
源码重新构建、测试并生成附件；本地创建标签不表示云端打包或安装验收已经完成。

## 本次主要更新

- **候选窗口宿主所有权加固**：缺少或失效 HWND 时隐藏并保留显示意图，
  后续布局得到有效 root owner 后自动重试，不再创建 unowned popup；owner
  切换、销毁及查询／创建竞态加入针对性回归。
- **DPI 按宿主 awareness 生效**：IME 继承宿主进程的 DPI 模式；DPI-unaware
  与 system-aware 宿主避免用 monitor DPI 再缩放一次，per-monitor 宿主继续使用
  目标显示器 DPI，并扩展 100/125/150/175/200% 的候选及菜单测试。
- **候选列表 Narrator/UIA 支持**：原生候选窗公开
  `IME_Candidate_Window`、候选名称、SelectionItem 状态与选择操作；编码仅作视觉
  提示，不通过自动播报字段覆盖候选文字。上下页控件公开为可调用的 UIA Button，
  列表公开当前页/总页数，边界按钮按实际状态禁用。候选窗在
  实际显隐、选择变化及列表结构变化时发出对应 UI Automation 事件；UILess
  模式不宣布不存在的 HWND。
- **TSF UILess 合约完成**：关联活动 `ITfDocumentMgr`，首次更新发布全部候选
  字段，后续只报告增量；失败更新保留待发标志，空列表返回无选择，
  管理器／Begin 失败或无效 ID 不回退 popup。Begin、Update、End 按 manager
  串行化；End 失败时按 manager/ID 保留待退休注册和旧快照，禁止替代 Begin
  并持续重试，manager 切换、重入也保留准确所有权和错误码。
- **真实原生 UILess 回归**：新增 `QiQiUilessTest`，使用 Windows 原生
  `ITfThreadMgr2`、`ITfUIElementMgr` 和 `ITfUIElementSink` 验证 x64/x86 的
  初始/增量标志、文档关联、隐藏状态与 Begin/Update/End ID。
- **待办与发布审计**：补齐五笔功能矩阵、独立工具 UIA TODO 和图标合约缺口，
  区分已完成自动化与仍需真实宿主／视觉检查的边界。

## 验证边界

- Release 构建仍以 GitHub Actions 对标签进行双架构构建、测试和打包结果为准；
  本机不制作或安装 MSI。
- 原生 TSF UILess 测试和候选 UI、组合生命周期回归覆盖 Windows
  `ITfUIElementMgr` 合约；它们不替代每个全屏游戏、自绘宿主或 OEM UI 的人工验证。
- Narrator UIA 单元检查不等于所有真实读屏语音、语言和焦点顺序都已逐项验收。

## English

Numeric version: `1.1.3`; release tag: `v1.1.3` (2026-11-19). Release CI must
rebuild, test, and package the tagged source; creating the tag locally does not
certify packaging or installation.

### Changes

- **Candidate ownership:** defer and retry presentation when a valid host/root
  HWND is unavailable instead of creating an unowned popup.
- **Host DPI parity:** honor each host process's DPI awareness mode and avoid
  double scaling for unaware/system-aware hosts.
- **Narrator candidate UI:** expose the standard candidate AutomationId, item
  names, selection state, invokable paging buttons, page status, and UIA
  show/hide/selection/property/structure events. Display-only code annotations
  are not announced as help text.
- **TSF UILess conformance:** associate the active document, report complete
  initial and delta subsequent flags, retain failed updates, serialize Begin/
  Update/End, handle manager replacement/reentrancy, and never fall back to an
  unnegotiated popup. Failed retirement retains the manager/element pair and old
  snapshot, blocks replacement Begin, and is retried without abandoning
  ownership.
- **Native TSF coverage:** add a real `ITfThreadMgr2`/`ITfUIElementMgr` host test
  for x64 and x86.

### Validation boundary

The release workflow remains the source of truth for tagged build and package
success. Native TSF/UIA tests do not replace external game, OEM, or real
Narrator host validation. No MSI is produced or installed locally.

# QiQiIME 1.1.2 补丁版

数字版本：`1.1.2`；发行标签：`v1.1.2`（2026-11-18）。标签提交由 Release
工作流重新构建、测试和打包；下载以 Release 页面实际提供的附件为准。
已有 `v1.1.1` 标签及附件不变，创建新标签不表示构建、发布或安装验收已完成。

## 本次主要更新

- **改善候选窗重绘**：减少移动及内容刷新时不必要的窗口框架、显隐和滚动条更新；Direct2D 与 GDI 均先完成离屏整帧绘制，再复制到可见区域，避免背景擦除及分步绘制造成的中间画面。保留资源失败时的真实错误诊断，不以降低输入响应速度掩盖闪烁。
- **候选窗统一使用 App mode**：跟随系统时，候选窗及设置内的候选预览使用 Windows 的应用明暗偏好，不探测宿主是否属于 Windows 系统界面。自绘快捷菜单继续使用 Windows mode；手选主题和 Windows 高对比度优先级不变。系统界面识别及特例保留为 TODO，不包含皮肤运行时实现。
- **统一未完成输入的处理**：将选项改为“未完成输入的处理”，提供“原始编码上屏”和“清除未完成输入”。切换英文模式、离开输入框或窗口，以及通过 `Win+Space` 等入口切换输入法／键盘布局遵循同一配置；通过 TSF 通知、停用清理和宿主终止回调授予的写权限处理，不拦截系统快捷键。保留现有配置键、默认值与备份兼容性，只操作仍由输入法拥有的组合范围，不追删宿主已经结束组合的正文。
- **JSON 配置导入导出与草稿隔离**：新增 JSON 配置导入导出；导入、恢复默认值及主题／DPI 刷新共用不改写已接受配置的草稿渲染路径。未保存的语言选择不会提前写回调用方或注册表，取消保留原配置。
- **完善候选定位与诊断**：补充首个组合编辑后的候选位置复核，以及跨屏布局更新的分段诊断；保留目标、组合和 epoch 校验，不增加按键延迟。改进候选窗转换时的 Shell 通知和失败诊断，不将自动化定位结果外推为所有宿主已验收。
- **修复服务回归测试的配置隔离**：输入法切换和编码补全测试移入已有的私有注册表、临时数据目录 fixture，并在写配置前拒绝生产配置键。断言失败会直接终止进程，不能用真实配置的快照／RAII 恢复代替隔离。
- **修复共享 COM sink 的重入清理**：注销前先移出旧 source/cookie 的所有权，避免重复注销或误清除重入时建立的新连接，并补充嵌套清理与重新连接的回归。
- **隔离同名字典的回退缓存**：不能在源文件旁写缓存时，回退缓存名使用规范化源路径身份，避免不同目录中同名、同尺寸、同修改时间的字典串用缓存；复用已有哈希机制，旧的歧义缓存不再读取，不主动删除。
- **扩展焦点测试隔离**：焦点指标测试与基准的配置写入同时隔离测试 EXE 和加载的 DLL，补充私有配置哨兵及异常展开回归；不依赖恢复真实用户偏好。
- **重做 MSI 卸载向导**：配置、当前用户词典数据独立选择，默认均保留；提供卸载进度和完成结果。被映射的旧缓存安全隔离后登记重启删除，明确区分立即清理、待重启和未完成；安装前检查本产品上次卸载的待重启状态，重启后核验清理结果再放行。外部源词库、导出、备份及其他用户数据保留，三个随附默认词库仍随程序移除。该流程需新的 MSI，不会改变既有 `v1.1.1` 缓存包。
- **修正 MSI 打包校验数量**：文件数量断言补计 JSON 库许可证，x64 为 28 项、x86 为 24 项；数量不符时同时报告预期值和实际值。此修正不改变 MSI 内容。
- **修正卸载选择页的窗口归属**：关联同产品的可见 MSI 对话框，避免选择页被进度窗遮挡；使用正常模态关系，不设全局置顶。完成提示以十六进制显示 HRESULT。
- **补充清理失败操作诊断**：持久化并显示首个失败操作及原始 HRESULT，兼容缺少该字段的旧记录；增加真实 ACL 校验逻辑及配置子键拒删的隔离回归，细分配置打开、链接检查、枚举和删除操作。
- **修复卸载清理边界**：默认保留个人数据时允许 SYSTEM 发起静默卸载，选择任一删除选项时仍拒绝服务账户。待重启隔离文件按受保护记录中的原始卷身份核验，不依赖仍然存在且未迁移的用户配置文件；完成标志不能代替实际剩余文件检查。
- **修复词库管理器界面测试的配置污染**：显示测试的只读注册表键不再位于真实配置树下，改用独立的 GUID 测试键和受检清理。旧测试残留的只读子键未授予 DELETE 权限，会使卸载配置清理返回 `0x80070005`；本次修复防止新增残留，不自动接管或删除已有键，也不绕过卸载权限保护。
- **完善并发与剪贴板测试诊断**：ChangeSync 子进程记录完成数量、耗时、争用次数和实际 HRESULT，不放宽写入数量或超时。剪贴板测试准备阶段复用有界争用处理，故意持锁的拒绝访问断言仍直接调用原 API，不通过重试掩盖；准备失败记录占用方 PID／线程，不读取剪贴板内容。
- **隔离布局回退测试的系统光标状态**：DPI／定位回归使用线程局部 GUI 状态快照，避免把共享输入队列中其他窗口的 caret 当成测试失败。保留真实窗口坐标、候选位置及 TSF 优先级断言，不改变正常输入法的 Windows 状态查询。
- **新增离线 Shell 检查清单**：提供本地 HTML 测试页，支持草稿保存和 Markdown 报告导出，不上传测试结果；主题检查预期与候选窗及预览使用 App mode 的策略保持一致。检查清单不代表所有 Shell 宿主已经验收。
- **Lint 移至夜间云端**：北京时间每日 03:30 分别运行 x64／x86 分析，日志与报告保留 14 天；08:30 在固定 Issue 提及维护者检查当日报告。日常 push／PR 保留构建与测试，不再执行耗时 lint，本地也不运行 lint；缺失、未完成或失败的检查不会标为通过。

## 迁移与验证边界

- 本轮改动不自动重置个人配置。如果曾运行旧开发测试并出现常用字缺失，请在设置中检查主词库选项：“仅内置”是小型回退词库，不是完整的极点／海峰主词库。
- 版本升级前，相关安装器、设置与组合生命周期目标在 x64/x86 均构建成功；双架构安装器／设置测试及 x86 生命周期测试共 **5/6 通过**。x64 生命周期复测失败时记录到 Shift／Alt 按下状态，不计通过，失败日志保留。早期配置隔离排查中，偏好及用户词库内容未变，但配置序号增加的来源尚未确定。
- VS Code 聊天输入框与编辑器之间切换时，清除未完成输入后仍可能留下正文。SYSTEM 静默卸载、占用缓存隔离、真实重启／重装及配置文件迁移／删除仍需专用真机验收，详见[待办](todo.md)。皮肤方案与注册表模板仅完成设计，不包含皮肤运行时功能。
- Release 工作流必须针对 `v1.1.2` 重新构建、测试，成功后才发布中英文 x64/x86 MSI、双架构 ZIP 和匹配符号。标签存在不等于发布或安装验收完成，早先本地构建也不代表标签构建身份。
- 本机不制作或安装 MSI，不修改已安装输入法注册。自动化的窗口消息和像素检查不替代同屏拖动、快速输入、真实宿主、安装或升级验收。

## English

Numeric version: `1.1.2`; release tag: `v1.1.2` (2026-11-18). Release CI rebuilds,
tests, and packages the tagged source. Downloads use actually published assets.
The existing `v1.1.1` tag and assets remain unchanged; creating a new tag alone
does not certify its build, publication, or installation.

### Changes

- **Candidate repaint improvements:** avoid redundant frame, visibility, and
  scrollbar updates. Both Direct2D and GDI finish an offscreen frame before
  copying it to the visible client area, without throttling input. Resource
  failures retain their actual diagnostics.
- **App-mode candidates:** automatic candidate and Settings-preview colors use
  the Windows application preference in every host. No Windows system-surface
  detection is performed; detection and exceptions remain TODO work. IME custom
  menus retain Windows mode, and explicit themes/high-contrast precedence stay
  unchanged. Skin runtime support is not included.
- **Unified unfinished-input policy:** Commit raw code or Discard unfinished
  input applies to English-mode switches, leaving an input field or window,
  and IME/keyboard-layout switches. TSF notifications, deactivation cleanup,
  and the write authority supplied by host-termination callbacks implement the
  policy without intercepting Win+Space. Existing keys/defaults remain compatible,
  and host-finalized ordinary text is never deleted retroactively.
- **JSON configuration transfer and isolated drafts:** add JSON import/export
  and share non-committing draft rendering for import, Restore Defaults, and
  theme/DPI refresh. Unsaved language choices do not leak into the caller's
  configuration or registry; cancellation preserves accepted preferences.
- **Candidate positioning and diagnostics:** recheck position after the first
  composition edit and add staged cross-display layout diagnostics. Preserve
  target/composition/epoch checks without input delays. Improve Shell transition
  notifications and failure diagnostics; automated positioning tests do not
  certify every host.
- **Isolated service regressions:** configuration-writing switch/completion
  tests now use the existing private-registry/temporary-data fixture and reject
  the production configuration key. Aborting assertions bypass RAII cleanup,
  so saving/restoring real preferences is not isolation.
- **Reentrant COM sink teardown:** detach the old source/cookie ownership before
  unadvising, preventing duplicate teardown and preserving connections created
  by reentrant callbacks. Add nested-reset and reconnect regressions.
- **Source-specific fallback dictionary caches:** reuse canonical source identity
  and existing hashing to separate same-named, equal-metadata dictionaries in
  different directories. Ambiguous legacy fallback caches are ignored, not deleted.
- **Isolated focus tests:** focus metrics tests and benchmarks isolate configuration
  in both the test EXE and loaded DLL, with private sentinel and exception-unwinding
  regressions rather than restoration of real user preferences.
- **MSI uninstall wizard:** independent, default-retained settings and dictionary
  data choices, removal progress, and explicit cleanup results. Mapped old caches
  are isolated before reboot deletion; product-specific pending cleanup blocks
  installation until the required restart and verification. External source
  dictionaries, exports, backups and other users are preserved; bundled payload
  dictionaries are still removed normally. This requires a new MSI and does not
  update the cached uninstall logic of existing `v1.1.1` packages.
- **MSI payload validation:** count the JSON library license in the expected
  payload (28 files for x64, 24 for x86) and report expected/actual counts on
  mismatch. This correction does not change MSI contents.
- **Uninstall dialog ownership:** own the data-choice page with the matching
  visible MSI dialog so progress cannot cover it, without a globally topmost
  window. Completion diagnostics display hexadecimal HRESULTs.
- **Cleanup failure diagnostics:** retain the first failed operation with its
  original HRESULT, read legacy result records, and test the production ACL
  validator and denied configuration deletion in isolation. Distinguish key
  opening, link checks, enumeration and deletion.
- **Uninstall cleanup boundaries:** allow SYSTEM-initiated silent uninstall
  with personal-data retention, while rejecting service identities if either
  deletion option is selected. Verify pending quarantine files against the
  original protected volume identity even after profile relocation or removal;
  a completion flag does not replace checking for remaining files.
- **Isolated Dictionary Manager display tests:** use independent GUID registry
  keys and checked teardown instead of read-only keys under real preferences.
  An orphan from the old test lacks DELETE permission and caused uninstall
  cleanup to return `0x80070005`. This prevents new pollution; it does not
  silently take ownership of or remove existing keys or bypass cleanup security.
- **Concurrency and clipboard test diagnostics:** report writer progress,
  contention and actual HRESULTs without relaxing write counts or deadlines.
  Clipboard setup reuses bounded contention handling; expected-denial probes
  retain direct API calls. Failed setup reports holder PID/TID, never content.
- **Isolated layout fallback regression:** inject thread-local GUI snapshots
  rather than assuming a shared input queue has no external caret. Real window
  coordinates, candidate positions and TSF precedence remain asserted; normal
  IME layout queries still use Windows state.
- **Offline Shell checklist:** a local HTML page saves drafts and exports
  Markdown reports without uploading results. Theme expectations match candidate/
  preview App-mode behavior; the checklist does not certify every host.
- **Cloud-only nightly lint:** analyze x64/x86 daily at 03:30 UTC+8, retain
  reports for 14 days, and mention the maintainer in a fixed issue at 08:30.
  Push/PR builds and tests remain; expensive lint moves out of daytime CI and
  local work. Missing, unfinished or failed checks are never marked passed.

### Migration and validation boundaries

- These changes do not reset personal preferences. If common characters disappeared
  after running older development tests, check the selected primary dictionary:
  Builtin only is a small fallback, not the complete Jidian or Haifeng dictionary.
- Before the version bump, affected installer, Settings, and composition-lifecycle
  targets built on both architectures. Installer/Settings tests on both plus the
  x86 lifecycle test passed: **5/6** suites. The x64 lifecycle retests failed with
  Shift/Alt reported down and are not counted as passes; logs are retained.
  Earlier isolation investigations left preferences and user dictionaries
  unchanged, but the cause of an increased configuration sequence remains unconfirmed.
- Switching between VS Code chat and editor fields may still leave unfinished
  input as ordinary text despite Discard being selected. SYSTEM silent uninstall,
  mapped-cache quarantine, actual reboot/reinstall, and profile relocation/removal still need
  dedicated-machine checks; see the [TODO list](todo.md). Skin palettes and registry
  templates are design-only, not a skin runtime.
- CI must rebuild and test `v1.1.2` before publishing bilingual x64/x86 MSI
  installers, the dual-architecture ZIP, and matching symbols. A tag alone
  does not certify publication or installation; earlier local binaries do not
  identify the tag build.
- No local MSI packaging, installation, or installed IME registration changes.
  Message/pixel regressions do not replace real-host dragging, rapid typing,
  installation, or upgrade verification.

---

# QiQiIME 1.1.1 补丁版

数字版本：`1.1.1`；发行标签：`v1.1.1`。标签推送后由 Release 工作流构建、测试和打包；下载以 Release 页面实际提供的附件为准。

## 本次主要更新

- **区分两种系统主题来源**：跟随系统时，输入法自绘候选窗、自绘右键菜单及设置内候选样式预览使用 Windows mode；独立工具窗口及其菜单、浮动状态条本体和 Tooltip 使用 App mode。支持两种模式使用相反的明暗配色。
- **保持主题优先级与预览一致**：明亮、深色及手选高对比度的行为不变，Windows 系统高对比度仍优先；候选预览单独解析配色，不因 Windows mode 改变设置窗口的 App mode 配色。
- **完善语言栏质量约束**：显式禁止 COM 对象复制和移动，修正无异常声明，并保留真实 HRESULT 失败诊断、通知失败后的恢复及重入回调中的对象生命周期。SDK COM 调用及不可调用的已删除赋值声明沿用仓库的局部分析例外，不提高全局告警基线。

## 验证与发布边界

- 主题来源拆分后的 x64/x86 公共、TSF/UI、设置、词库管理器和日志监控器回归各 **5/5 通过**。告警修复后的双架构相关目标 CppCoreCheck 项目告警为 **0**（沿用已有排除规则），两种架构的 TSF/UI 回归均通过。
- 版本递增后，双架构相关目标重新构建成功，八个运行组件的数字文件/产品版本均为 `1.1.1.0`；网站单元测试 **16/16**、浏览器回归 **42/42** 通过。本地 x64 TSF/UI 两次回归读到 Shift 按下并失败，用户确认期间操作电脑；保留失败日志，不计通过，标签 CI 仍负责完整原生回归。
- 标签提交由 Release 工作流重新构建、测试，并生成中英文 x64/x86 MSI、双架构 ZIP 和匹配符号。推送标签不等于附件已发布；本地版本更新前的构建身份不代表标签构建。
- 本机不制作或安装 MSI，不修改已安装输入法注册。自动回归不替代真实宿主、安装或升级验收，也不承诺品牌图标自动反色或宿主绘制界面的配色。

## English

Numeric version: `1.1.1`; release tag: `v1.1.1`. The Release workflow builds,
tests, and packages the tagged source. Downloads use actually published assets.

### Changes

- **Independent theme sources:** when following the system, the IME's own
  candidate popup, custom quick menu, and candidate-style Settings preview use
  Windows mode. Standalone tools and their menus, the floating status bar, and
  its tooltips use App mode, including opposite light/dark combinations.
- **Preserved precedence and accurate previews:** explicit Light, Dark, and app
  High contrast keep their existing behavior, with Windows high contrast taking
  precedence. The preview's separate palette does not recolor the Settings window.
- **Language-bar quality contracts:** explicit noncopyable/nonmovable COM
  objects and corrected exception specifications preserve actual HRESULT
  diagnostics, notification recovery, and reentrant callback lifetimes.
  SDK COM calls and unusable deleted assignment declarations use the repository's
  narrowly scoped analysis exceptions without raising the global warning baseline.

### Validation and release boundaries

- Theme-source regressions passed all five common, TSF/UI, Settings, Dictionary
  Manager, and Log Monitor suites on each architecture. After the warning fixes,
  affected x64/x86 CppCoreCheck builds had zero project diagnostics under existing
  exclusions, and both TSF/UI suites passed.
- After the version bump, affected targets rebuilt on both architectures and all
  eight runtime components have numeric file/product version `1.1.1.0`. Website
  unit tests passed 16/16 and browser checks 42/42. Two local x64 TSF/UI runs failed
  with Shift reported down; desktop interaction during the runs was confirmed.
  Failure logs are retained, neither run counts as a pass, and tagged CI must
  complete the full native regressions.
- Release CI rebuilds and tests the tag before producing bilingual x64/x86 MSI
  installers, the dual-architecture ZIP, and matching symbols. A pushed tag does
  not mean assets have been published; earlier local binaries do not identify
  a tag build.
- No local MSI packaging, installation, or installed IME registration changes.
  Automated checks do not certify real hosts, installation, or upgrades, nor
  automatic branding-icon recoloring or host-rendered UI themes.

---

# QiQiIME 1.1.0

数字版本：`1.1.0`；预期发行标签：`v1.1.0`。本次更新源码版本、文档和网站，不创建标签或安装包；下载仍以 Release 页面实际提供的附件为准。

## 本次主要更新

- **统一显示偏好**：设置、输入法自绘候选窗、词库管理器和日志监控器主窗口及自绘菜单支持主题、100%～200% 字号与关怀模式。两个工具读取设置中已保存的偏好，Windows 系统高对比度优先；宿主或系统接管的界面仍由其控制。
- **改善设置与工具布局**：设置按 Tab 分组，支持大字号下的换行与滚动；修复菜单字体变化后的原生尺寸缓存，避免长菜单文字裁切。开关的键盘焦点提示局限于开关本体附近，不再围住整行。
- **修复配置读取副作用**：注册表只读查询不再被共享的 `READ_CONTROL` 权限位误判为写入，不创建缺失的键或修改现有 DACL。保存失败保留真实 HRESULT 诊断。
- **完善回归与项目入口**：补充真实弹出菜单尺寸、焦点绘制、只读配置副作用与可见页面 DPI 布局测试；桌面测试使用隔离配置。仓库 README 默认中文，保留英文入口，网站提供双语说明。

## 验证与发布边界

- 版本更新前，x64/x86 Release 完整回归各 **18 项通过、0 项失败、2 项 ETW 权限跳过**；跳过不计通过。
- 版本更新后，双架构输入法和三个工具均重新构建成功，八个运行组件的数字文件/产品版本均为 `1.1.0.0`。x64 发布说明、安装器与运行架构定向回归 **3/3 通过**，发行文档检查通过；网站单元测试 **13/13**、浏览器回归 **38/38** 通过。本地字符串版本的提交号来自版本提交之前，不是标签构建身份。
- 本次版本更新不安装软件、不制作 MSI、不修改已安装输入法注册。源码版本及本地回归不代表标签构建、真实宿主、安装或升级已验收。
- 独立配置 JSON 导出/导入、ZIP 完整备份和皮肤仍是后续规划，不属于本次已实现能力。

## English

Numeric version: `1.1.0`; planned release tag: `v1.1.0`. This update changes
the source version, documentation, and website without creating a tag or
installers. Downloads still use actually published Release assets.

### Changes

- **Shared display preferences:** themes, 100–200% text, and Comfort mode for
  Settings, the IME-drawn candidate popup, both desktop tool main windows, and
  custom menus. Tools use saved Settings preferences; Windows high contrast
  takes precedence. Host/system-rendered UI remains outside our control.
- **Settings and tool layout:** grouped tabs, large-text wrapping and scrolling,
  native menu-size cache refresh to prevent clipped labels, and localized toggle
  focus cues instead of a full-row outline.
- **Side-effect-free registry reads:** read access no longer triggers key
  creation or DACL changes through the shared `READ_CONTROL` permission bit.
  Save failures retain their actual HRESULT diagnostics.
- **Regression coverage and project entry points:** real popup measurements,
  focus rendering, read-only registry behavior, visible-page DPI layout, and
  isolated desktop configuration. Chinese is the default README, with an
  English alternative and bilingual website content.

### Validation and release boundaries

- Before this version update, full x64/x86 Release regression runs each had
  **18 passed, 0 failed, and 2 permission-skipped ETW tests**; skips are not passes.
- After the update, both architectures' IME and three tools rebuilt successfully;
  all eight binaries have numeric file/product version `1.1.0.0`. The x64
  release-notes, installer-source, and runtime-architecture checks passed 3/3;
  release documentation checks passed. Website unit tests passed 13/13 and
  browser tests passed 38/38. Local string-version hashes precede the version
  commit and do not identify a tag build.
- No local installation, MSI packaging, or installed IME registration changes.
  Source versions and local tests do not certify a tag build, real hosts,
  installation, or upgrades.
- Standalone configuration JSON transfer, complete ZIP backups, and skins
  remain planned rather than implemented features.

---

# QiQiIME 1.0.9 补丁版

数字版本：`1.0.9`；发行标签：`v1.0.9`。标签推送后由 Release 工作流构建、测试和打包；实际附件以对应 Release 页面为准。

## 本次主要更新

- **普通日志统一使用 ETW**：移除普通调试器日志输出及 `LogLevel` 配置，采集详细程度由 ETW 会话的级别和类别决定。旧注册表 `LogLevel` 和备份中的 `log_level` 不再生效，无需手工删除；不再导出该配置。
- **保持 Metrics 独立**：指标仍须单独订阅，协议和行为不变。日志及指标基础设施自身失败时，保留非递归的应急调试诊断。
- **明确组合生命周期契约**：补充章节目录，并解释组合创建、停用与异步清理、立即重新激活、宿主提前终止、候选 UI 注册撤销、布局定位及上下文切换的背景、顺序和重入边界。
- **完善诊断与测试隔离**：日志测试复用私有 ETW 采集，覆盖级别/类别过滤、延迟启用、模块生命周期、旧配置兼容及重入格式化。布局回退用例显式建立无插入符条件，并记录焦点及插入符状态，避免依赖进入测试前的 GUI 状态。

## 验证与发布边界

- 日志变更后的 x64 Release 完整构建及 x86 公共库构建无警告。x64 定向回归的 11 项可运行测试通过，最初因权限跳过的两项全局 ETW 集成随后由用户在具备权限的终端执行通过。
- 用户执行 x86 普通回归时，16 项通过，TSF/UI 用例因进入布局测试前已有原生插入符而失败。显式初始化插入符状态后，用户重跑该项通过；两项全局 ETW 集成也由用户执行通过，x86 的 19 项均已有通过记录，并非同一轮全量通过。
- 版本号升级后，x64/x86 输入法与三个工具重新构建无警告，八个运行组件的数字文件/产品版本均为 `1.0.9.0`；x64 公共、TSF/UI、安装器与架构脚本回归 **4/4 通过**，x86 公共、安装器与架构脚本回归 **3/3 通过**。这也补齐了插入符准备修复后的 x64 TSF/UI 验证；本地构建的提交号来自发布提交之前，不是标签构建身份。
- 上述定向和历史回归不替代标签提交的双架构完整构建、测试，也不代表真实宿主、安装或升级已验收。
- 本机不制作或安装 MSI，不修改已安装输入法注册。发布工作流会生成 MSI、ZIP 和匹配符号；其成功状态和实际附件以 [v1.0.9 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.9) 为准。推送标签不等于附件已经发布，二进制与 PDB 必须来自同一次构建。

## English

Numeric version: `1.0.9`; release tag: `v1.0.9`. The Release workflow builds,
tests, and packages the tagged source. The actual release assets are authoritative.

### Changes

- **ETW-only ordinary logging:** removed ordinary debugger log output and the
  `LogLevel` configuration. ETW sessions select capture levels and categories.
  Legacy registry `LogLevel` and backup `log_level` entries are ignored and no
  longer exported; manual deletion is unnecessary.
- **Independent Metrics:** metrics still require a separate subscription; their
  protocol and behavior are unchanged. Logging/metrics infrastructure failures
  retain nonrecursive emergency debugger diagnostics.
- **Composition lifecycle documentation:** added a contents list and clarified
  composition creation, deactivation and asynchronous cleanup, immediate
  reactivation, early host termination, candidate UI registration/withdrawal,
  positioning, context transitions, and their reentrancy boundaries.
- **Diagnostics and test isolation:** logging tests reuse private ETW capture
  for level/keyword filters, late enable, module lifetime, legacy configuration,
  and reentrant formatting. Layout fallback tests explicitly establish a
  no-caret condition and log focus/caret state instead of relying on prior GUI state.

### Validation and release boundaries

- The full x64 Release build and x86 common-library build completed without
  warnings. Eleven targeted x64 tests passed; the user subsequently ran the two
  initially permission-skipped global ETW integration tests successfully.
- The user's x86 ordinary run passed 16 tests and failed TSF/UI because a native
  caret already existed. After explicit caret initialization, that test passed
  on rerun; both global ETW integration tests also passed. All 19 x86 tests have
  passing records, not a single uninterrupted full-suite pass.
- After the version bump, both architectures' IME and three tools built without
  warnings; all eight binaries have numeric file/product version `1.0.9.0`.
  The x64 common, TSF/UI, installer-source, and architecture checks passed 4/4;
  x86 common, installer-source, and architecture checks passed 3/3. This also
  verified the caret-fixture fix on x64. Local build hashes precede the release
  commit and do not identify a tag build.
- These targeted and historical results do not replace full testing of the
  tagged commit or certify real-host, installation, or upgrade behavior.
- No local MSI packaging/installation or installed IME registration changes were
  performed. The workflow produces MSI, ZIP, and matching symbols; see the
  [v1.0.9 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.9) for
  actual workflow results and assets. A pushed tag alone does not prove asset
  publication. Binaries and PDBs must come from the same build.

---

# QiQiIME 1.0.8 补丁版

数字版本：`1.0.8`；预期发行标签：`v1.0.8`。本次仅更新源码与本地验证，不表示已创建标签或发布附件。

## 本次主要更新

- **复用组合编辑身份保护**：以固定 ticket 和捕获的原组合复用 guard，覆盖更新、布局、候选展示及提交/取消；不因重入重新捕获版本来授权旧操作。
- **修复 COM 引用释放重入**：当前组合终止时，释放局部引用后再次检查原 ticket 和空组合状态，避免旧回调清除新组合；新组合发布后，跨准备资源释放保留精确对象，避免旧输入被写入替换组合。
- 保留开始/结束组合、待发布目标准备、订阅撤回和独立旧组合清理的专用协议，不改变 TSF 调度、失败策略或按键消费行为。
- 补充替换组合、停用/重新激活、上下文 A→B→A、范围查询失败和引用释放边界回归；明确上下文准入的 const／GSL 非空契约。
- 完善组合生命周期示例、边界清单和实施记录。AST 检查器及相关 CI 仍明确延期；可配置热键和分配/保留指标仍是独立后续事项。

## 验证与发布边界

- 版本更新前，功能源码 `2e73191` 的 x64/x86 Release 完整 CTest 各 **17 通过、2 项 ETW 权限跳过**；跳过不计通过。双架构 CppCoreCheck 仓库警告为零，实际 PSScriptAnalyzer Error 级问题为零。
- 首次 x86 运行出现剪贴板访问失败和生命周期超时，记录未被当作通过；用户确认解锁后，全量重跑获得上述结果。超时的具体根因未据此认定。
- 使用本机 Visual Studio Enterprise 工具，在隔离 x64 Release `/PROFILE /INCREMENTAL:NO` 构建上串行采集含子进程的原生覆盖率。按生产路径和行号合并后为 **9,749 / 11,294 行（86.32%）**；全部生产 `.cpp` 有记录，17 个头文件没有行分母。99 项正常/隔离 EXE、DLL、PDB 哈希均恢复一致。
- 优化构建的 `finish.h` 释放后检查行没有直接命中映射，额外逐源码行断言因此失败；对应回归实际执行并通过，调用者 23/23 行有记录。保留该测量缺口，不宣称完整 helper 覆盖、分支覆盖或真实宿主/安装验收，详见[实施验证记录](reentrancy-plan.md#completed-local-quality-checks)。
- 所有事项及最终质量检查完成后才统一升级版本。x64/x86 输入法和三个工具重新构建成功，八个运行组件数字版本均为 `1.0.8.0`；版本更新后的公共、设置、独立工具启动、安装器与架构脚本回归各架构 **5/5 通过**。本地字符串版本为 `1.0.8+42dc4be`，该提交号为构建时的父提交，不是标签构建身份。
- 本次不安装软件、不制作或安装 MSI、不修改本机输入法注册、不自动推送或创建标签。已安装组件不会仅因源码更新而自动替换；二进制与 PDB 必须来自同一次构建。

---

# QiQiIME 1.0.7 补丁版

数字版本：`1.0.7`；发行标签：`v1.0.7`。本次更新包含 `v1.0.6` 之后的改动。

## 本次主要更新

- **卸载时可选清理个人数据**：MSI 卸载新增一个默认未勾选的选项，可同时清理当前用户配置、默认用户词库、词频及已知缓存、同步文件；不勾选则保留数据，升级也不清理。
- **ZIP 注销脚本支持数据清理**：新增 `-RemoveUserData`，仅在注销成功后执行相同范围的清理。默认保留数据；提权注销后返回发起账户清理，不会改为清理 UAC 授权管理员的数据。
- **简化安装指南**：合并原安装、部署文档，以 MSI 下载、安装、升级、卸载和常见问题为主，并补充 ZIP 手动部署方法。
- 修正高 DPI 下回退光标位置和尺寸的缩放，整理候选窗口与状态栏的布局常量。
- 补充隐私政策、代码签名政策、第三方许可和词库来源说明；明确采用 `GPL-3.0-or-later`，为原创代码添加 SPDX 标识。未据此宣称安装包已获得可信签名。
- 拆分大型测试文件，按功能组织 TSF 服务测试，共用窗口文本读取逻辑并补充边界回归。

## 升级与卸载提示

- 推荐普通用户下载 MSI：64 位 Windows 选择 x64 包，32 位 Windows 选择 x86 包。具体操作见[安装指南](install.md)。
- 升级前备份个人词库和设置，关闭使用输入法的应用；安装后重新打开应用，必要时注销或重启电脑。
- 清理数据需要明确选择，删除后不可恢复；自定义路径中的词库、导出、备份、其他账户及未知文件不会被清理。
- ZIP 的 `-RemoveUserData` 不会再次询问，也不会删除程序解压目录；`v1.0.6` 及以前的脚本不支持此参数。不要用 ZIP 脚本卸载 MSI 安装的版本。
- 占用或权限问题可能导致部分数据保留，失败会报告；关闭相关应用后再处理，数据清理不等同于安全擦除。

## 验证与发布边界

- 版本号更新后，x64/x86 输入法、三个工具及公共/设置测试构建成功，八个运行组件的数字文件版本均为 `1.0.7.0`；公共、设置、独立工具启动、安装器与架构脚本定向回归每个架构 **5/5 通过**。本地字符串版本为 `1.0.7+190e847`，提交号是构建时的父提交，不是标签构建身份。
- 数据清理此前已通过 x64/x86 设置和安装器相关回归；ZIP 脚本在 Windows PowerShell 5.1 与 PowerShell 7 中通过隔离测试，覆盖默认保留、显式清理、提权账户边界及失败路径。
- 上述脚本测试没有实际注销本机输入法或删除个人数据，不代表已完成真实 x86 系统及全部安装、升级、卸载场景的验收。
- 标签提交的双架构构建、测试与 MSI、ZIP、符号附件以 [v1.0.7 Release 工作流及发布页面](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.7)实际结果为准；推送标签不等于附件已生成或发布成功。本次不在本机制作或安装 MSI。

---

# QiQiIME 1.0.6 补丁版

项目政策：[Privacy policy / 隐私政策](https://github.com/cloudfyy/qiqiime/blob/main/PRIVACY.md) · [Code signing policy](https://github.com/cloudfyy/qiqiime/blob/main/CODE_SIGNING.md) · [第三方许可](https://github.com/cloudfyy/qiqiime/blob/main/THIRD_PARTY_NOTICES.md)。当前政策文档不改变历史标签或附件，也不证明附件已签名；实际状态须核对下载文件。

数字版本：`1.0.6`；发行标签：`v1.0.6`。以下改动于 2026-11-12 在 `v1.0.5` 标签之后合入，不包含在该标签或此前生成的本地 1.0.5 安装包中；历史标签与附件保持不变。

## 本次主要更新

- 修复竖排候选窗口过宽：按编码标题、翻页按钮及当前页最宽候选自适应，空候选时保留提示文字所需宽度；不再沿用横排的 360 逻辑像素最小宽度，横排行为不变。
- 日志监控器列表右键菜单新增 **清空 / Clear**，复用工具条和编辑菜单的现有命令：仅清空当前来源，不删除导出文件、不停止采集、不重置累计丢失计数；指标视图对应 **清空指标 / Clear metrics**。
- 输入法托盘与浮动状态栏共用的右键菜单移除极点词库、海峰词库、扩展词库开关及多余分隔线。词库选择与扩展词库开关仍可在设置窗口操作，不更改已有词库配置或加载行为。
- 补充 1.0.5 在 Win11 x64 与 Win10 x86 任务栏搜索框的正常反馈，保留其他宿主、排列与操作的验证边界。

## 升级注意事项

- 从 `1.0.5` 升级前仍建议导出 `.qbak` 并备份用户数据，关闭宿主，升级后重新打开应用并确认实际加载新版组件；仅更新源码不会替换已安装 DLL 或工具。
- 词库相关选项统一在属性设置中操作；菜单精简不重置主词库、扩展词库或其他用户配置，也不改变词库与调频迁移规则。
- 64 位 Windows 选择 x64 MSI（内含 WOW64 组件），32 位 Windows 选择 x86 MSI；二进制和 PDB 必须来自同一次构建。

## 本次验证与发布边界

- 菜单改动合入时，x64/x86 日志监控器构建与 `QiQiLogMonitorTest` 均通过；x64/x86 IME 构建与 `QiQiTsfUiTest` 均通过，覆盖菜单内容、中英文状态、命令交互与键盘导航。上述为版本号更新前的定向回归，不代表 1.0.6 全套测试或安装验收。
- 竖排宽度回归在修复前复现失败；修复后 x64/x86 IME、三个工具及相关测试构建成功，`QiQiTsfUiTest` 与 `QiQiSettingsTest` 共 **4/4 通过**，覆盖短候选收窄、长候选伸缩、单页/多页、空候选、横竖切换及 96/144 DPI。八个运行组件数字版本均为 `1.0.6.0`；本地字符串版本为 `1.0.6+abc8af9`，提交号为构建时的父提交，不是标签构建身份。
- 标签提交的双架构构建、测试、MSI/ZIP/PDB 打包与实际附件以 [v1.0.6 Release 工作流与发布页面](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.6)为准，不把标签存在或推送成功视为发布成功。
- 本次不在本地制作或安装新版 MSI，不修改本机输入法注册。1.0.5 的实机反馈保留为历史证据，不等同于 1.0.6 安装、升级及全部宿主已逐项验收。

---

# QiQiIME 1.0.5 补丁版

数字版本：`1.0.5`；发行标签：`v1.0.5`。下方保留标签创建前的本地构建验证记录；标签提交的构建、测试与附件以 Release 工作流实际结果为准。

## 本次主要更新

- 候选窗口新增横排/竖排配置，共用布局与定位逻辑；设置界面的标签对齐调整。
- 针对 Win10/Win11 任务栏搜索框候选不可见，补充候选 popup 与宿主窗口的关联，并增加 Win32 可见性、置顶样式及 DWM 隐藏诊断；保留宿主要求的 UILess 行为。
- 补充窗口所有权、宿主切换与销毁、定位查询重入和失败回退测试；隔离词库管理器的合成 DPI 测试与系统原生 DPI 通知。
- 安装指南补充 Edge 下载拦截和 SmartScreen 的逐步处理说明，不要求关闭安全防护或绕过组织策略。

## 验证边界与升级提示

- 任务栏搜索框日志排除了完全越界和宿主要求隐藏的情况，但尚未证明宿主关联是唯一根因。2026-11-12 用户确认本地 1.0.5 在 Win11 搜索框工作正常，截图与日志确认候选可见、有关联宿主且未被 DWM 隐藏；随后确认 Win10 x86 工作正常，截图显示搜索框上方横排候选可见。该反馈不替代其他排列、操作、宿主和 Win10 x64 的逐项验收。
- 版本更新前双架构构建、TSF/UI 与生命周期回归通过；x86 完整 TSF/UI 曾在 `service_reentrancy.cpp:97` 偶发失败，随后连续三次通过，原因尚未确定，不据此宣称稳定性问题已解决。
- 升级版本号后，x64/x86 Release 完整构建成功，八个运行组件数字文件版本均为 `1.0.5.0`；每个架构完整 CTest 为 **17 通过、2 项 ETW 集成因 `StartTraceW error=5` 跳过**，跳过项不计通过。四个 MSI 已通过安装数据库只读检查，核对平台、文件集合、升级身份、快捷方式和注册顺序。
- 本地包在提交前构建，包含本次工作区改动；八个运行组件的字符串版本均为 `1.0.5+7c3d01d`，其中提交号是构建时的父提交，不表示只包含该提交。配套符号 ZIP 来自同一次构建。
- 本地包不等于远端正式发行；本次不自动安装或修改本机输入法注册。升级前备份用户数据，安装后保存工作并注销、重新登录，确保搜索宿主加载新 DLL。
- 64 位 Windows 安装 x64 MSI（内含 WOW64 组件），32 位 Windows 安装 x86 MSI；二进制和 PDB 必须来自同一次构建。安装、升级、搜索框输入及卸载结果以实机测试为准。

---

# QiQiIME 1.0.4 补丁版

数字版本：`1.0.4`；Git 标签：`v1.0.4`。

## 本次主要更新

- 新增 Windows 10 22H2（x86 / x64）支持目标，明确 Windows 10 API 编译基线；原生 32 位系统只检查和注册 x86 组件，不再强制要求 x64 文件。
- 注册脚本根据操作系统与 PowerShell 进程位数选择正确的注册工具，显式使用对应注册表视图，并核对注册后的 DLL 路径。
- 同一 WiX 源码生成 x64/x86 各自的中英文 MSI。x64 MSI 改名为 `win-x64-*.msi`，仍包含 WOW64 组件；新增 `win-x86-*.msi` 仅用于 32 位系统。
- x64 安装器保留原升级标识与组件身份；x86 使用独立升级标识、32 位目录和工具快捷方式，阻止在 64 位系统上误装。显式打包自动检查四个 MSI 的实际安装数据库。

## 升级注意事项

- 64 位 Windows 10/11 选择 x64 MSI，不需要另外安装 x86 MSI；32 位 Windows 10 22H2 选择 x86 MSI。安装包按系统位数选择，不按某个应用的位数选择。
- 旧 `win-x64-x86-*.msi` 属于 x64 升级系列；新 x64 文件名不改变升级身份。运行组件 ZIP 与符号 ZIP 仍使用 `win-x64-x86` 名称。
- 从 `1.0.3` 或更早版本升级前仍建议导出 `.qbak`、备份用户数据并关闭宿主，升级后重新打开应用并确认实际加载新版组件。词库、配置和调频迁移规则不变。

## 本次验证与发布边界

- 版本号更新前，x86/x64 Release 全量构建成功；x86 完整 CTest 为 **17 通过、2 项 ETW 集成因权限不足跳过**，x64 公共模块、引擎、TSF、设置、独立工具及架构脚本 **6 项定向回归通过**。
- 架构脚本在 Windows PowerShell 5.1、PowerShell 7 与真实 32 位 PowerShell 下通过；两架构安装器相关 CTest 各 **2/2 通过**。
- 升级版本号后，x64/x86 八个运行组件及公共/设置测试构建成功，八个 PE 数字文件版本均为 `1.0.4.0`；版本、设置、独立工具启动及安装器相关定向 CTest 共 **10/10 通过**。本地产物仍带提交前的构建身份，不作为标签附件发布。
- 使用真实构建产物在临时目录生成四个 MSI，并在 PowerShell 5.1/7 下核对包平台、文件集合、组件位数、升级身份、快捷方式和注册顺序；临时验证包不作为正式发布附件。
- 上述本地验证来自 Windows 11 x64 开发机，不替代 Windows 10 22H2 x86/x64 的真实安装、升级、输入及卸载验收。未在共享开发环境执行安装或修改本机输入法注册。
- 标签提交的双架构完整构建、测试与六个附件以 [v1.0.4 发布流水线与 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.4)为准，不将推送标签视为已发布成功。

安装与架构选择见[安装指南](install.md)。二进制和 PDB 必须来自同一次构建。以下历史记录只对应各自版本。

---

## 1.0.3 补丁版历史记录

数字版本：`1.0.3`；Git 标签：`v1.0.3`。

## 本次主要更新

- 修复日志监控器在第二个屏幕启动采集、确认提权后，新窗口回到主屏的问题：提权请求显式传递原窗口所在屏幕的坐标，新窗口在该屏幕工作区居中并按目标 DPI 布局，不再依赖 UAC 后的鼠标位置。
- 原屏幕在重启期间断开时，使用距离原屏幕中心最近的可用屏幕；普通启动仍跟随鼠标所在屏幕。
- 补齐真实日志监控 EXE 的启动参数、落屏和正常退出回归，覆盖有符号坐标边界、非法参数提示、启动错误和 COM 模型冲突，并复用启动断言及 RAII 清理。

## 升级注意事项

- 从 `1.0.2` 升级时，需更新实际运行的日志监控 EXE；仅编译工作区产物不会更新开始菜单指向的已安装程序。安装前仍建议备份用户数据、关闭宿主，更新后重新打开应用并确认加载新版组件。
- 提权重启只保留目标屏幕，不迁移内存日志、筛选或视图；需要保留日志时请先导出，重启后仍需手动开始采集。
- 不改变已有词库、配置与调频迁移规则；更早版本升级时请同时阅读下方历史迁移说明。

## 本次验证与发布边界

- 版本号更新前，x64/x86 Release 的日志监控完整回归及新增启动定向回归均为 **2/2 通过**；x64 全仓 lint 及 x86 日志监控相关目标的定向 CppCoreCheck 通过，沿用 C26490 和外部依赖排除规则，仓库诊断为 **0**，PSScriptAnalyzer Error 为 **0**。
- 原生静态插桩包含真实工具子进程，按源码文件与行号合并后，提权启动、参数解析和主窗口启动三个关键函数为 **57/57 可执行行**；不是全仓或全分支覆盖率。详情及未覆盖边界见[历史定向核验记录](https://github.com/cloudfyy/qiqiime/blob/v1.0.7/docs/dev.md#2026-11-10-日志监控提权重启定向核验)。
- 上述结果不替代标签提交的双架构完整构建、测试及打包；实际 MSI/ZIP/PDB 附件以 [v1.0.3 发布流水线与 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.3)为准，不把标签存在视为发布成功。
- 未在本地制作或安装新版 MSI；真实双屏 UAC 交互和安装升级仍需独立验收，不将自动启动回归当作真实 UAC 验收通过。

安装见[安装指南](install.md)，日志监控行为见[应用日志监控指南](log.md)。二进制和 PDB 必须来自同一次构建。以下历史记录只对应各自版本，不是 `1.0.3` 附件的验证结果。

---

## 1.0.2 补丁版历史记录

数字版本：`1.0.2`；Git 标签：`v1.0.2`。

## 本次主要更新

- 明确识别原生 `EDIT` 密码样式或密码/PIN 输入作用域后，临时切换英文并同步引擎、TSF compartment 和界面；离开后恢复进入前的中英文状态，不写入用户配置。
- 支持编辑框运行中切换密码样式，以及焦点和 context 栈变化；进入密码状态会取消当前组合，离开后不恢复已取消的编码或候选。
- 密码观察独立于组合生命周期，通过修订号作废过期回调；复用作用域分类、窗口识别、订阅 RAII 和同步逻辑，并消除 context 入栈时的重复所属文档查询。

## 升级注意事项

- 从 `1.0.1` 升级前仍建议导出 `.qbak` 并备份用户数据，关闭宿主，安装后重新打开应用并确认加载新版组件；仅更新源码不会替换已安装 DLL。
- 普通数字、只读、禁用及 `IS_PRIVATE` 不因本次修正一概强制切英文。宿主未提供有效作用域或使用自绘密码控件时仍可能无法识别，密码/PIN 场景继续建议使用系统键盘布局或已验证的输入方式。
- 不改变已有词库与调频迁移规则；更早版本升级时请同时阅读下方历史迁移说明。

## 本次验证与发布边界

- 版本号更新前，x64/x86 Release 的 `QiQiTsfUiTest` 与 `QiQiCompositionLifecycleTest` 共 **4 项测试全部通过**；定向 CppCoreCheck 沿用 C26490 排除规则，其余仓库源码诊断为 **0**。
- 回归覆盖动态密码样式、五种密码/PIN 作用域、原中文/英文模式恢复、重复通知、查询失败、context 栈切换、原生消息中的失焦、过期异步查询及订阅重入停用；新增精确查询次数断言在重构前失败、修复后通过。
- 上述定向结果不是本版本全量测试或覆盖率结论；`1.0.1` 的覆盖率数字保留为历史证据。标签提交的双架构完整构建、测试、MSI/ZIP/PDB 打包与实际附件以 [v1.0.2 发布流水线与 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.2)为准，不把标签存在视为发布成功。
- 未在本地制作或安装新版 MSI，也未宣称已安装 IME 的真实宿主复测完成；全部浏览器、WPF、UWP、游戏控件、原生 ARM64、登录与安全桌面仍不在全面验证承诺内。

安装见[安装指南](install.md)，用户数据边界见[隐私政策](../PRIVACY.md)，密码识别机制见[专项说明](restricted.md)。二进制和 PDB 必须来自同一次构建。以下历史记录只对应各自版本，不是 `1.0.2` 附件的验证结果。

---

## 1.0.1 补丁版历史记录

数字版本：`1.0.1`；Git 标签：`v1.0.1`。

## 本次主要更新

- 增强按键音：延长点击声、提高能量，并补充模块加载、符号解析及播放失败诊断。
- 品牌图标移除白色底板，改为透明背景、白色字形和半透明黑色描边，兼顾深浅任务栏。
- 设置窗口新增“恢复默认值 / Restore defaults”：只暂存窗口可编辑选项及自定义主词库选择，点击确定才保存和通知，取消可放弃；不删除用户词库、调频数据或备份，也不重置用户词库路径及窗口未提供的高级配置。
- 标题栏用 `*` 标记未保存修改，覆盖语言预览、恢复默认值、外部配置同步和主题/DPI 重建；保存失败保留修改及标记。
- 复用配置字段变化判断与确定处理，保存前准备基线副本；补齐独立设置入口的取消、保存和 TSF 通知回归，修复图标测试的边界检查告警。

## 升级注意事项

- 从 `1.0.0` 升级仍建议先导出 `.qbak`，另行保留用户数据并关闭宿主；更新后重新打开应用，确认实际加载的是新版组件。
- 设置改动不是全部即时生效：语言可在窗口内预览，普通设置及恢复默认值需点击确定；通知失败不回滚已保存配置，重新激活输入法后加载。
- 从更早版本升级时，仍遵循下方历史迁移说明：旧 `phrase_freq.txt` 与 `UserDictQdict` 镜像不自动迁移；只读同步目录的访问边界不变。

## 本次验证与发布边界

- 发布前代码检查的 x64 Debug、x64/x86 Release 完整测试最终均为 **15 通过、2 跳过、0 失败**；两项全局 ETW 集成测试因权限限制跳过，不计作通过。
- 双架构全量 Lint 通过：沿用 C26490 排除规则，其余仓库源码诊断为 **0**，PSScriptAnalyzer Error 为 **0**。
- 去重原生源码行覆盖率为 **14,790 / 16,439（89.97%）**，全部 47 个生产 `.cpp` 均出现在报告中；不代表全分支覆盖率。首轮 x64 TSF 按键断言曾失败，日志记录 Alt 按下；未修改断言，定向及完整重跑通过，不据此宣称根因已确定。详见[历史开发记录](https://github.com/cloudfyy/qiqiime/blob/v1.0.7/docs/dev.md#设置配置复用与入口回归)。
- 上述结果来自版本号更新前的代码审计，不替代标签提交的构建和测试。实际双架构构建、测试、MSI/ZIP/PDB 打包及附件以 [v1.0.1 发布流水线与 Release](https://github.com/cloudfyy/qiqiime/releases/tag/v1.0.1)为准；本地没有执行新版安装、升级或卸载验收。
- 全部宿主与原生 ARM64、登录及安全桌面仍不在全面验证承诺内；密码/PIN 场景使用系统键盘布局或已验证的输入方式。此前独立试听确认声音可听，不等同于新版已安装 IME 在全部宿主上的音频验收。

安装见[安装指南](install.md)，用户数据边界见[隐私政策](../PRIVACY.md)。二进制和 PDB 必须来自同一次构建。以下历史记录及哈希只对应 `1.0.0`，不是 `1.0.1` 附件的验证结果。

---

## 1.0.0 正式版历史记录

数字版本：`1.0.0`；Git 标签：`1.0.0`（不带 `v`）。

## 主要更新

- 发布面向 Windows 11 x64 的五笔 TSF 输入法，包含 x64 和 x86（WOW64 应用）组件。
- 提供中英文 MSI、双架构运行组件 ZIP，以及同次构建的独立 PDB 符号 ZIP。
- 包含 R01–R06 重构、组合生命周期与激活重入处理、统一禁输入准入、独立设置/词典管理/日志监控工具及 Metrics 视图。
- 用户词库文件作为唯一权威来源：桌面端复用只读同步通道，注册表 `UserDictSyncDirectory` 只发布绝对目录地址；AppContainer 读取快照和增量，不再使用注册表词库镜像。
- 二进制词组排序文件改用 `.qfreq` 后缀；缺失或不可读的共享快照不再被当成空词库成功加载。
- 合并重复清理和初始化逻辑，补充共享读取失败与路径容量边界测试，修复 C++ Core Guidelines/GSL 静态检查发现的告警。

## 升级注意事项

1. 升级前使用旧版词典管理器导出 `.qbak`，并另外保留用户词库、调频文件与配置备份；关闭正在使用输入法的应用。
2. 默认排序文件由 `phrase_freq.txt` 改为 `phrase_freq.qfreq`，同步目录相应改为 `phrase_freq.qfreq.sync`。旧文件和目录不会自动读取、迁移或删除，因此旧排序不会自动恢复；可先用旧版导出备份，再在新版词典管理器恢复调频数据。
3. 注册表 `UserDictQdict` 旧值保留但不再读取或写入，不自动迁移仅存于镜像中的词条。升级前确认个人词条已经保存到用户词库文件或已导出备份。
4. AppContainer 的共享地址需要桌面 IME 或使用配置路径的词典管理器成功生成并发布。只有明确发布空地址才表示没有用户词库；配置、路径或快照不可读时记录实际失败，不回退到旧镜像。
5. 同步目录给应用包授予只读权限，而非仅给 IME 授权；其他符合访问条件的应用包也可能读到个人词条。父路径、ACL 和宿主令牌仍会影响访问结果。

## 验证与支持边界

- 发行前本地 x64/x86 的相关 10 项测试及混合架构真实 AppContainer 测试通过；两架构全量 CppCoreCheck 门禁告警为 0，PSScriptAnalyzer Error 为 0。
- 使用 Visual Studio 自带工具采集了实际行覆盖率；沙箱子进程的采集不完整，不把真实沙箱测试通过等同于分支覆盖率 100%。
- 正式发行附件由标签提交的 Release 工作流执行双架构完整构建、测试及打包后发布。流水线结果和实际附件以 [Release 页面](https://github.com/cloudfyy/qiqiime/releases/tag/1.0.0)为准；跳过测试不计作通过。
- 任务 36、47 与 R05 保留既有验证结论。全部 UWP、浏览器、WPF、游戏宿主、原生 ARM64、Windows 登录及安全桌面不在全面验证承诺内；密码/PIN 场景建议使用系统键盘布局或已验证的系统输入方式。
- Explorer 文件列表输入定位、历史偶发挂起/光标问题及更广泛 Metrics 性能预算保留在[已知限制](https://github.com/cloudfyy/qiqiime/blob/1.0.0/README.md#当前发布状态)与[宿主记录](https://github.com/cloudfyy/qiqiime/blob/1.0.0/docs/hosts.md)中。
- 真实发行包的全新安装、升级、卸载及用户数据保留需要独立环境验证；本次不在当前共享开发环境中自动执行这些操作，不将未执行的安装验收记为通过。

安装步骤见[安装指南](https://github.com/cloudfyy/qiqiime/blob/1.0.0/docs/install.md)，部署与故障排查见[部署指南](https://github.com/cloudfyy/qiqiime/blob/1.0.0/docs/deploy.md)。二进制与 PDB 必须来自同一次构建。

## 发布后核对（2026-11-09）

- 正式标签固定于提交 `429ab221be14c149cf30729bd32e7859863ed020`；Release 非草稿、非 Pre-release，已设为最新版。后续文档提交不移动标签，也不回写已发布附件。
- [正式发布流水线](https://github.com/cloudfyy/qiqiime/actions/runs/42575912339)成功：x64/x86 各 17/17 测试通过，无跳过，四个附件已发布。
- [同提交 CI 与 Lint](https://github.com/cloudfyy/qiqiime/actions/runs/42575912570)成功：双架构完整测试通过，CppCoreCheck 门禁告警为 0，PSScriptAnalyzer Error 为 0。
- 已下载并核对四个附件的 GitHub SHA-256；两个 MSI 的 ProductVersion 为 `1.0.0`，八个 PE 数字文件版本为 `1.0.0.0`、字符串版本为 `1.0.0+429ab22`，八组二进制/PDB 的 GUID 与 age 一致。运行组件 ZIP 和两个 MSI 均包含发布说明，MSI 仅作只读检查，没有实际安装。
- 本机共享开发环境的并行回归出现失败；x64 失败项串行复测通过，但 x86 的 `QiQiTsfUiTest` 和 `QiQiCompositionLifecycleTest` 串行复测仍失败，包含超时和按键处理断言。保留诊断日志/dump，不将这些本地结果记为通过；远端成功不证明所有本地或实际宿主条件均已解决。前述 10 项通过记录来自先前词典共享专项质量检查阶段。

### 正式附件 SHA-256

| 附件 | SHA-256 |
|---|---|
| `QiQiIME-v1.0.0-win-x64-x86-en-US.msi` | `1ab78aa8013a289d9b76f80a574cc958cda155b403f066a1d25115fe28dcc7f2` |
| `QiQiIME-v1.0.0-win-x64-x86-zh-CN.msi` | `8e1114cc99d0520fd997382ad038503c132558daedc422149d1bc67d2599240b` |
| `QiQiIME-v1.0.0-win-x64-x86.zip` | `6036c5425191b234250af09556350940b6ee66a0c6bfd04ba6a2db6326186f7b` |
| `QiQiIME-v1.0.0-win-x64-x86-symbols.zip` | `7b1605e3a5177fbd61af71866d733f3aba14978dbabe75451ba622186f176230` |
