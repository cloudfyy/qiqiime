# 显示、皮肤、关怀模式与讲述人 / Display, skins, Comfort mode, and Narrator

## 桌面端使用

打开开始菜单中的 **奇奇五笔设置**，在“显示与易读”中选择：

| 选项 | 行为 |
|---|---|
| 跟随系统 | 按界面分别跟随 Windows 模式或应用模式；桌面端默认值 |
| 明亮 | 固定明亮主题 |
| 深色 | 固定深色主题 |
| 高对比度 | 应用自己的黑底、白字、黄色强调配色 |
| 文字大小 | 100%、125%、150%、200%，默认 100% |
| 关怀模式 | 开启时将小于 150% 的字号提高到 150%，增大操作区域及间距 |

主题是**可选项**，无需修改 Windows 设置。Windows 已启用高对比度时，
其系统颜色始终优先；关闭系统高对比度后恢复应用所选主题。

Windows 11 和 Windows 10 1903 及后续版本均支持分开的 **Windows mode**
和 **App mode**，在“个性化 → 颜色 → 自定义”中可分别选择明亮或深色。
“跟随系统”按以下界面边界选择配色：

| 界面 | 主题来源 |
|---|---|
| 设置、词库管理器、Log Monitor 等独立工具及其菜单 | App mode（`AppsUseLightTheme`） |
| 输入法自绘候选窗、设置内的候选样式预览 | App mode（`AppsUseLightTheme`） |
| 输入法自绘右键菜单 | Windows mode（`SystemUsesLightTheme`） |
| 浮动状态条本体及其 Tooltip | App mode（`AppsUseLightTheme`） |

由输入法打开的设置等工具仍按工具规则处理；状态条打开的自绘右键菜单
则按输入法菜单规则处理。明亮、深色和手选高对比度不受这两项自动来源影响，
Windows 系统高对比度仍优先。任务栏“中/英”模式图标继续独立跟随 Windows mode，
不随手选界面主题改变；品牌图标和宿主接管的界面不属于此自动配色承诺。
两项注册表设置见[微软设置参考](https://learn.microsoft.com/windows/apps/develop/settings/settings-common#personalization---colors)。
候选窗当前不区分普通应用与 Windows 系统输入界面，均使用 App mode；
系统界面识别及 Windows mode 特例保留为后续 TODO，不按进程名推测宿主主题。

关怀模式开启时字号只能选择 150% 或 200%，100%/125% 灰显不可选。
关闭关怀模式后恢复所有字号选项，保留当前字号。
「关怀模式」「显示状态条」和「声音与反馈」页的四个开关，点击文字不会切换；
可点击开关本身，或聚焦后按空格切换。
关怀模式开关位于文字大小上方；禁用字号使用明显的灰色文字。
字号与显示器 DPI 分开计算，移动到不同缩放比例的屏幕时重新布局。

更改先在设置窗口及其候选样式示例中预览：

- **确定**：保存并经现有配置通知更新输入法自绘候选窗。
- **取消**或关闭：丢弃尚未保存的显示修改。
- **恢复默认设置**：统一恢复显示、词库、输入习惯等设置，包括关闭全码练习与单字模式、重置为“当前词库”、重新开启编码补全。仍须确定保存。
- 保存失败会明确提示并保留当前编辑，可重试。
- 若配置在别处更新，设置会刷新并保留本地已编辑的字段；有保存冲突时不会覆盖新版本，需再次确认。
- 如果刷新只更新了部分控件，设置会尝试恢复先前的草稿。恢复也失败时，先前完整的编辑仍保留，但暂时不能编辑或保存；点“确定”会重试刷新，不会保存。刷新成功后请核对，再点“确定”保存。

设置按“输入习惯、词库、候选窗口、显示与易读、声音与反馈、快捷键、关于”
七个 Tab 分类；快捷键与关于位于 Tab 栏最右侧。
Tab 栏的背景、文字、选中态、焦点及横向翻页箭头使用所选主题；
切换后仅当前页签高亮，即使焦点一直留在 Tab 栏也会清除旧高亮。
字号放大后空间不足时，使用箭头或 Ctrl+Tab / Ctrl+Shift+Tab 切换。
只有当前页显示并滚动；切换页保留未保存的修改和各页滚动位置。
页面中的标签和控件在空间不足时上下排列。
设置、词典管理器、Log Monitor 和输入法自绘界面使用同一界面字体策略：
简体中文优先使用已安装的微软雅黑 UI，英文或缺少该字体时沿用 Windows 系统界面字体。
设置的七个页面中，说明标签、开关、单选项、下拉选项和按钮共用正文字号；
普通按钮用常规字重，「确定」保留半粗体。工具栏提示气泡自窗口启动起跟随所属工具栏的字体。
此策略包括快捷菜单、浮动状态栏及提示、帮助和关于窗口；
候选窗口和候选预览保留候选字体，Windows 原生对话框、标题栏和终端字体由系统或宿主决定。
词典管理器、Log Monitor 默认跟随已保存的输入法界面语言，也可在各自的“语言”菜单中临时覆盖。
输入习惯页的“未完成输入”和“空格/回车”标签与开关文字左对齐；空间足够时，下拉框与标签同排。
候选窗口页的“皮肤”“编码下划线样式”标签和候选预览的左边框也与开关文字左对齐。
“全码练习”开关通过无障碍帮助说明其完整编码限制；开启时简码、编码补全和
`z` 拼音反查暂不参与查询，但已保存的选项保持不变，关闭全码练习后立即恢复。
“显示高亮单字的五笔拆字（仅限 GB2312 汉字）”默认关闭。启用后，普通五笔和 `z` 拼音
反查的自绘候选窗均可显示当前高亮且有复核记录的单字说明；说明随候选窗字号缩放、换行，
并可通过高亮项的 UI Automation
`HelpText` 属性读取，不修改候选项名称或宿主取得的候选字符串。
“五笔拆字提示同时显示图形和按键”默认关闭，且只在拆字提示开启时可设置。
有本地图形数据时，候选窗底部会显示字形和按键；没有图形时仍显示文字提示，
图形预览也不替代高亮项的 `HelpText`。已匹配的笔画以描边区分，未匹配的笔画
不会被淡化。
“候选字集”独立于主词库提供 GB2312、GBK 和“当前词库”（不限制字集）；只限制 CJK
表意字，ASCII、标点、数字和 Emoji 保留。候选过滤在数量截断、分页和唯一
四码上屏前执行，词组含一个范围外表意字就整体隐藏。
显示页的“文字大小”和“界面语言”标签也与开关文字左对齐。
快捷键页复用现有操作指南；关于页在左侧显示应用图标，右侧上下排列名称和版本，
开源许可和 GitHub 链接位于下方。设置页与独立关于窗口共用内容和绘制逻辑，
各自保留对应的应用图标和布局。
底栏仅保留恢复默认设置、确定/取消，所有 Tab 可用；
常规宽度并列，字号放大或窗口较窄时底栏分两行。
恢复备份和创建备份位于现有“词库”页，不额外挤占固定底栏。
下拉框采用固定基础宽度并右对齐；页大小与候选排列方式并排显示。
操作按钮紧凑排列，候选预览以横向布局节省空间，空间不足时换行。
Browse 和 Dictionary Manager 与“替换系统主词库”选项并排，空间不足时移到其下一行。
仅选中替换系统主词库时 Browse 可用，Dictionary Manager 不受该选项限制。
单击 Custom 仅选中该方案并启用 Browse，不自动打开文件对话框；
使用 Browse 选择文件后才能保存有效的自定义词库配置。
自定义词库的路径或未选择提示与 Custom 选项的文字左对齐。
Extra 缩进显示在 Jidian Core 下，并注明依赖关系：只有选中 Core 时可用。
切换其他词库会自动取消 Extra 勾选并禁用；切回 Core 后须手动重新勾选。
禁用时 Browse 文字、Extra 标签及开关使用与禁用字号一致的灰色，高对比度下遵循对应配色。
高对比度下不只依靠颜色：禁用按钮和开关增加“不可用 / Unavailable”状态文字，
移除其外框；禁用字号项追加同样的状态提示，保持系统配色及文字可读性。
可使用 Tab/Shift+Tab 移动焦点，空格操作开关，方向键选择下拉项；
焦点进入屏外控件时自动滚动。易读主要操作目标不小于 44×44 DIP。
开关的焦点提示仅围绕开关本体，不包围整行标签。

设置程序和它的快捷方式使用独立的蓝底青色齿轮图标，不改输入法品牌或安装产品图标。
在 [图标生成脚本](../scripts/generate_monitor_icon.ps1) 中使用 `-SettingsOnly` 可单独重建设置图标。

### 后台操作与结果提示

设置窗口的主词库选择/保存校验、配置保存，以及“词库”页的完整 ZIP
备份/恢复在后台执行。进行中显示操作状态并禁止重复提交；文件选择、
无效行确认和结果提示仍在窗口中完成。关闭窗口不是撤销操作：
已经写入的配置或词库不会因此回滚，旧操作的完成结果也不会应用到重开的窗口。

保存仍以当前窗口已应用的基线版本检查冲突，不从进程缓存另取新版本覆盖草稿。
外部修改与本地编辑合并后，需要核对并再次确认；保存失败保留草稿。
恢复备份直接修改已保存数据，不属于可由“取消”撤销的窗口预览。

设置、词典管理器和 Log Monitor 的操作反馈区分“进行中 / 成功 / 失败 /
部分完成”，并按实际结果显示阶段、HRESULT、已完成/失败操作、已有写入和
可重试信息。配置保存、IME 通知与主词库快照发布分别报告：
“部分完成”可能表示配置已生效但通知失败，不表示没有修改，也不保证自动回滚。
成功优先使用状态区，失败仍保留错误详情。

后台化范围不等于全部工具操作，真实大数据量的
[响应性测量](todo.md#tools-responsiveness-measurement)仍待完成。

### 完整 ZIP 备份与恢复

“词库”页的“创建备份 / Create backup”把已经保存的一致状态原子写入
Deflate 压缩的 `.zip`；未保存的窗口草稿不会被隐含写入备份。
“恢复备份 / Restore backup”只接受这种完整 ZIP，不兼容单独的配置 JSON。
恢复前先选择合并或覆盖：合并保留现有用户词库与词组排序并加入备份项；
覆盖先清理原用户词库、缓存、同步状态和词组排序，再应用备份。写入通过后
配置立即重新加载到当前设置窗口并通知运行中的输入法；之后取消设置窗口
不会回滚已经恢复的数据或配置。
恢复期间若另一处保存了新设置，会拒绝旧恢复计划，不覆盖新设置；若已有词库数据
写入，结果会明确显示为部分完成。

完整备份会保存「在受限应用中保存设置和词库」的开关状态，不保存登录启动项或可执行
文件路径。恢复设置时，会按恢复后的开关在本机登记或撤销当前用户的登录启动；
不含该开关的旧备份按关闭恢复。单独导入词条不会改变此开关。

覆盖只清理同步目录内由程序管理的文件，不递归删除目录，也不删除其他文件。
检测到同步目录被重定向时会停止清理并报告错误。建议把备份保存在同步目录之外：
同步目录是为 AppContainer 只读访问准备的，不适合存放私人文件。

ZIP 使用 miniz 读写，包含 `manifest.json`、`config.json`、
`user-dictionary.txt`、`phrase-order.txt`；有用户词库导入来源时还包含
`user-dictionary.qsrc`，与用户词库分开存放来源 ID、名称、文件名、规范化内容
SHA-256 和“编码＋词条”关联。`.txt` 本身保持纯码表，不嵌入来源注释。
当前替换系统主词库时还包含 `custom-primary.txt` 或 `custom-primary.qdict`。
清单使用固定的可移植文件名；
替换系统主词库恢复到本机用户数据目录，不恢复机器原始绝对路径。
Settings 与词库管理器复用同一套备份执行器和同一恢复语义。
用户词条阶段（包括不含 `.qsrc` 的旧版 ZIP）复用现有写锁批量写入及同步发布，
通常不逐条重写词库或发送 Broker 请求。旧版合并先做 Broker 编码预检；
超出既有批量报文或词条限制时，记录诊断并保留原逐条兼容通路及逐项失败统计，
不因批量化新增恢复限制，也不重试已经部分写入的请求。
旧版合并不猜测来源：恢复的重合词条视为明确保留，
屏蔽仍移除词条的来源关联，置顶与普通词条顺序保持原有规则，不新增虚构来源。
批量通路的成功／失败操作数按一次用户词库操作计，兼容通路仍逐项计数；
词条应用／失败数仍按备份中的词条及规则项计；
元数据或发布失败不能报告整批成功，仍保留真实 HRESULT、部分更改提示及实际数据刷新。

`config.json` 仍使用 `format: "qiqiime-config"`、整数 `version: 1` 和
`settings` 对象；开关使用 JSON 布尔值，`page_size` 使用 1–9 的整数。
枚举名称区分大小写：

| 字段 | 支持的名称 |
| --- | --- |
| `primary_dict` | `jidian`, `haifeng`, `builtin`, `custom` |
| `candidate_layout` | `horizontal`, `vertical` |
| `character_set_filter` | `all-unicode`, `gb2312`, `gbk` |
| `space_enter_mode` | `space-select-enter-code`, `space-select-enter-clear`, `enter-select-space-clear` |
| `output_conversion` | `traditional-to-simplified`（简体中文）, `simplified-to-traditional`（繁体中文） |
| `ui_language` | `auto`, `zh-CN`, `en-US` |
| `underline_style` | `dot`, `solid`, `dash`, `squiggle`, `none` |
| `ui_theme` | `system`, `light`, `dark`, `high_contrast` |
| `ime_skin_id` | `default` 或[皮肤目录](ime-skin-palettes.md)中的稳定 ID |
| `candidate_font_weight` | `auto`, `thin`, `extra-light`, `light`, `normal`, `medium`, `semi-bold`, `bold`, `extra-bold`, `black` |
| `ui_text_scale` | `100%`, `125%`, `150%`, `200%` |

候选字体的 `candidate_font_family` 是可携带的 UTF-8 字族字符串（空字符串表示自动），
`candidate_font_size` 是 0（自动）或 6–72 的整数磅值，`candidate_font_italic` 是 JSON 布尔值。
关怀模式 `easy_reading: true` 要求最终字号至少 `150%`；如当前字号较小，
备份配置仍须同时包含可满足约束的 `ui_text_scale`。替换系统主词库不携带原始路径；
恢复时使用随 ZIP 恢复的本机副本，并沿用词库有效性检查。
`full_code_practice` 是 JSON 布尔值；ZIP 只携带开关，不携带随程序安装的
[全码索引](../data/full.idx)。还原需要写入开启全码练习的配置时，先验证
本机索引；缺失、损坏或不可读时，在修改配置或词库前拒绝恢复。
`character_set_filter` 默认 `all-unicode`；ZIP 只保存选择，不携带
[字符集索引](../data/charset.idx)。恢复为 `gb2312` 或 `gbk` 时先验证本机
索引，失败保留现有配置和词库。
`phrase_char_selection` 是以词定字的 JSON 布尔开关（默认关闭）；旧备份没有此字段时，
恢复会保留本机当前值。设置的“恢复默认设置”会将草稿中的此开关关闭。
`enable_z_pinyin_lookup` 同样是默认关闭的 JSON 布尔开关。ZIP 不携带拼音数据；
恢复时需要写入启用状态则先验证本机索引，失败不会修改设置或词库。
`caps_lock_toggle_mode` 是独立于 Shift 的中英切换开关，默认为 `false`。
旧备份没有该字段时保留本机值；“恢复默认设置”令草稿中的开关关闭。
`output_conversion` 默认为简体中文。备份缺字段时保留本机模式；恢复默认将草稿设为简体中文。
ZIP 只保存模式，不保存随程序分发的繁简转换索引；保存或恢复需要切换输出时先校验本机索引。
只支持[共用配置字段表](../src/common/config/cfgschema.h)列出的标量和字符串字段，
包括窗口未单独展示的默认输入模式与临时英文开关；机器路径、配置序列号和
任意注册表项不进入备份。注册表序列号不会回滚到旧值，成功保存会在当前值上
递增一次，以通知运行中的输入法重新加载。`config.json` 不超过 64 KiB，允许 UTF-8 BOM；
拒绝非法 UTF-8/JSON、重复或未知字段、类型错误、越界值及未知版本，
显示具体字段和错误位置，不在日志中记录导入内容。
恢复前会完整校验整个 ZIP
结构、CRC、清单、JSON 类型／版本以及全部词库行；未知字段、重复键、未知 ZIP
条目、路径穿越、加密条目、不支持的压缩算法与损坏输入均被拒绝。
条目不超过 16 个，单条目解压后不超过 32 MiB，ZIP 文件及解压后总量均不超过
64 MiB；解压前先校验大小，避免压缩输入绕过限制。旧 `.qbak` 和裸 `.json`
均不再兼容。任何写入或刷新失败都会保留实际 HRESULT，
并明确告知可能已有部分更改。

### 候选窗与菜单

候选窗对长候选换行；横排空间不足时按候选项换行，不改变候选顺序、
编号、配置的横/竖排或引擎页大小。工作区过小时提供页内滚动，
选择移动时自动显示当前项；不通过偷偷缩小字号或丢弃候选适配屏幕。
表情搜索面板也遵循此布局设置：横排保留六列网格，纵排改为单列列表；
纵排时上下方向键逐项移动，横向键不改变选中项。
候选窗通过 `IFrameworkInputPane::AdviseWithHWND` 订阅当前宿主根窗口，
只读取系统触摸键盘在屏幕上的实际区域；不会请求弹出、隐藏或移动键盘，
也不移动宿主输入框。`Showing` / `Hiding` 回调只更新有限共享状态并向
候选窗 STA 消息队列投递刷新，避免 COM 回调跨线程操作 HWND。
布局从显示器工作区减去 Input Pane 交集，沿光标下方、上方和左右可用区
选择布局；可用高度不足时沿用已有纵向滚动，而非缩小字号或遮挡键盘。
Input Pane 覆盖全部工作区时隐藏现有候选窗口但保留显示请求，收起后自动恢复。
`CoCreateInstance`、订阅、`Location`、退订及消息投递的实际 HRESULT
单独保留；接口不可用或查询失败退回普通工作区，不宣称已经完成避让。
宿主 HWND 更换、候选窗口销毁或服务退出时释放订阅；UILess 模式不创建普通弹窗。
候选窗不激活，不抢走正在输入的应用焦点。选中项同时使用背景/边框提示。

输入法右键快捷菜单、词库管理器和 Log Monitor 的菜单栏、下拉菜单及右键菜单
使用已保存的主题、文字大小和关怀模式。关怀模式下菜单操作项至少高 44 DIP；
字号变化时重新测量已存在的原生菜单，避免使用旧尺寸裁切文字。
输入法菜单在小工作区保留大字号，通过滚轮、滚动条及方向键/Tab 滚动，
焦点项自动进入可见区。右键菜单不再显示快捷键提示，快捷键本身仍然有效。

词库管理器和 Log Monitor 的窗口正文、工具栏、筛选框、列表及详情区
也使用已保存的显示偏好；设置预览或取消不改变工具窗口。
窗口通过已有定时器检测保存后的变化，不重建业务控件，保留编辑草稿、
筛选、列表选择和用户调整的列宽比例。
关怀模式下工具栏显示操作文字，列表行、下拉选项及主要操作区至少高 44 DIP。
空间不足时筛选项换行，窗口提供纵向滚动与焦点自动显露，
不通过缩小字号适配小工作区。

### 词典列表与编辑草稿

词典管理器在筛选、保存、删除、置顶和刷新列表时按词条身份恢复选择、
焦点与滚动位置；目标已不在列表时使用邻近记录，保存后定位新词或修改后的词条。
连续搜索输入会先合并再筛选，不代表所有筛选已移到后台。
存在未保存编辑时进入搜索框或来源筛选，会提供“保存 / 保留草稿 / 放弃”；
“保留草稿”返回编辑器，“放弃”只移除尚未保存的编辑。

### 工具键盘与无障碍名称

词典管理器使用 `空格` 切换当前行选中，`F2` 或 `Enter` 编辑当前行，
`Delete` 执行删除、屏蔽或恢复，`Esc` 取消草稿；行内编辑中按 `Enter` 保存。
`Tab` / `Shift+Tab` 在编码、词条、保存按钮和列表之间维持可预测顺序。
动作单元保留“编辑”“保存”“取消”“删除 / 屏蔽 / 恢复”的文字和快捷键语义，
使 UIA 读取的名称与自绘图标含义一致。

Log Monitor 列表可用 `Enter` 或 `F6` 进入详情，详情中按 `Esc` 或 `F6` 返回列表。
`Ctrl+End` 等价于“回到最新”，且只恢复自动跟随，不重新启动已停止的采集。
详情分隔条支持上/下调整高度、`Home` / `End` 定位最小/最大高度。
列表、详情、分隔条及工具栏具有不同的中英文 UIA 名称和帮助文本；
进入详情仍暂停跟随，采集继续。

五笔笔画标注工具可用字根列表和编号按钮标注。播放期间或结束后，按 `Esc`
或选择「返回标注」即可继续编辑同一个字和字根，不需要点击画布。

上述窗口继续使用原生 ListView、Edit、Toolbar 等 UIA 提供者；
仅通过 Windows Accessible Property Services 补齐缺少的名称、帮助和快捷键。
自动回归读取真实 UIA 属性，并在 96/144/192 DPI、200% 文字、关怀模式、
高对比度以及跨页面/列表焦点切换下执行。自动化验证不等同于所有宿主、
语音和真实讲述人场景的人工认证。

### 候选皮肤

当前源码在设置的“候选窗口”页提供**默认、流萤、墨砚、碧潭、星渊、桃夭、
更多…**；当前选择不在常用名单时，也会保留在下拉框中。
皮肤选择与候选预览相邻并位于该页最下方；下拉框保留完整字段宽度，长名称不会因相邻字体按钮被挤压。
“更多…”窗口显示全部二十一套皮肤及默认项，每项有按当前主题显示的图例预览。
“字体 / Font”按钮展开本机已安装的常用字体（微软雅黑 UI、宋体、等线、仿宋、楷体、黑体），
菜单和选中按钮按界面语言显示常用字体名，不改变保存的字族。菜单里每个名称用对应字体显示，
“更多”项使用界面字体。
快捷选择只更改字族，保留字号、字重和斜体；“更多… / More...”打开系统字体对话框。
字体对话框相对设置窗口居中，位置限制在设置窗口所在显示器的工作区内。
菜单跟随设置页的当前主题和文字大小；主题或 DPI 变化时关闭已展开的菜单，重新展开即使用新外观。
该对话框默认筛选简体中文脚本的横排、可缩放屏幕字体，不列出位图、矢量、OEM
或 `@` 开头的竖排字体。筛选不区分系统字体与当前用户安装的字体；已注册且
声明该中文字符集的用户字体同样列出。空间不足时字体按钮换到下一行；可设置候选字族、
整数磅值、字重和斜体；字体只影响候选窗和候选预览，
不会应用到设置窗口、状态栏或菜单。字体不存在时保留配置并回退到系统 UI 字体。
方向键选择、Tab 移动焦点、Enter 确认、Escape 取消；确认只回填设置草稿，
主窗口确定才保存，取消不影响实际 IME。

主题决定明暗，皮肤决定色彩家族；系统及手选高对比度优先，选择皮肤不改变主题。
候选窗、自绘快捷菜单、设置候选预览、Emoji／符号面板及其滚动条和分类提示、浮动工具条
及其悬停提示接入皮肤。Emoji 滚动条保留原生操作及辅助功能；独立工具窗口换肤留待后续。
用 Tab 或鼠标切换 Emoji／符号分类时，面板的 UIA `ItemStatus` 提供当前分类名称，
并发送属性变化事件，不转移输入焦点。实际是否自动播报取决于读屏器。
实际颜色读取注册表的已验证快照，程序内置配色只用于初始化缺失目录；
一期不透明，固定二十一个稳定 ID，不支持仅靠新增注册表键添加新皮肤。
详见[皮肤设计与配置契约](ime-skins.md)。

### 讲述人（Narrator）候选朗读配置

以下是用于分开验证**中文候选朗读**与**输入编码回显**的参考配置，
不是输入法要求用户关闭所有键盘反馈。英文 Windows 同样可以朗读中文，
无需修改系统显示语言；安装中文输入法不等于已安装并选用中文语音。

#### 安装并选择中文语音

1. 按 **Win + Ctrl + N** 打开讲述人设置。
2. 在 **Narrator's voice → Choose a voice** 中选择已安装的中文语音。
   下图选用的是 **Microsoft Xiaoxiao (Natural HD) - Chinese (Simplified, China)**。
3. 如果没有中文语音，在 **Add voices** 行点击 **Add**。
   在打开的 **Add a voice** 对话框中，将 **Language** 设为 **Chinese**。
4. 从 **Natural voices** 中选择本机列出的简体中文语音，例如截图中的
   **Microsoft Xiaoxiao (Natural)** 或 **Microsoft Yunxi (Natural)**，
   点击 **Download and Install**。
   也可使用 **Other voices → Chinese (Simplified, Mainland China)**。
5. 下载完成后回到 **Choose a voice**，选择已安装的中文语音，
   再让讲述人朗读记事本中已输入完成的“你好”。如果中文正文也不读，
   应先检查语音配置，不能仅归因于输入法候选窗。

可用语音名称和界面会随 Windows 版本、已安装语音而不同，
应以本机实际列表为准，不要求某个固定语音名称。
较旧界面若显示 **Add legacy voices**，可通过它打开 Speech 设置，
在 **Manage voices → Add voices** 中添加 **Chinese (Simplified)**，
然后回到讲述人设置选择中文语音。

![Add a voice 对话框：Language 为 Chinese，可选择中文语音并下载安装](images/narrator-add-voice.png)

![讲述人已选用 Microsoft Xiaoxiao (Natural HD) 简体中文语音](images/narrator-voice-selection.png)

以上两张截图已裁掉账户区域，未修改语音名称或控件状态。

#### 展开选项并排除输入回显

点击 **Verbosity level 整行最右侧的展开箭头**，不是打开
`1–5` 级别下拉框；下面的 **Have Narrator announce when I type**
也需要点击整行最右侧箭头展开。

| 设置位置（英文界面名称） | 参考值 |
| --- | --- |
| Verbosity → Verbosity level | `3 - All control details` |
| Verbosity level 展开项 → Read phonetically when reading by character | 关闭 |
| Have Narrator announce when I type 展开项 → Letters, numbers, and punctuation | 关闭 |
| Have Narrator announce when I type 展开项 → Words | 诊断时可暂时关闭，正常使用按偏好选择 |
| Mouse and keyboard → Read and interact with the screen using the mouse | 开启 |

`Whisky` 是字母 `W` 的拼读词。输入五笔编码时，讲述人的字母／词回显、
拼读说明和候选播报可能混在一起；听到额外英文不等于候选文字混入了编码。
关闭上述回显后再单独测试候选，有助于区分来源。

![Windows 11 讲述人设置：详细选项已展开，拼读与字母回显关闭，Words 仍勾选](images/narrator-settings.png)

**截图是配置过程中的展开位置示意**：拼读说明和字母回显已经关闭，
但 **Words 仍勾选**；若要排除输入词回显的干扰，可暂时取消 Words，
并非中文候选朗读的必要条件。
截图仅裁掉账户区域，未修改控件状态。用户使用整组参考设置后，
已确认鼠标朗读中文候选正常，没有额外英文；
本次未单独对照 Words 开／关的差异，不能认定它就是额外英文的来源。

这些选项是**讲述人的全局设置**，关闭后其他应用也不会回读输入的字母／词。
诊断后可以按个人偏好恢复；三级详细程度只是参考值，不是中文语音安装条件。

#### 验证候选与翻页按钮

回到记事本重新打开候选，停止打字，把鼠标停在一个常用中文候选上，
确认它能正常朗读。候选窗不抢输入焦点，不能把普通 Tab 当成进入候选窗的方式。
检查翻页按钮时，在多页候选列表中把鼠标移到左右箭头上：
名称随输入法界面语言显示为“上一页／下一页”或 `Previous / Next`；
第一页的上一页、末页的下一页不可用。
候选预览与真实候选窗共用显示规则：普通模式显示 `‹ / ›`，
关怀模式显示上述完整文字；读屏器仍使用完整按钮名称。

本次人工对照确认了记事本中文正文及**鼠标朗读候选**；
未在这次对照中验证键盘切换候选的自动播报或翻页按钮语音，
也不代表所有宿主或完整读屏行为已通过验收。
设置参考见[微软讲述人自定义指南](https://support.microsoft.com/en-us/accessibility/windows/narrator/chapter-7-customizing-narrator)。

### 范围与限制

- 本批桌面显示偏好适用于**设置窗口、输入法自绘候选窗、词库管理器、
  Log Monitor 主窗口及上述应用菜单**。
  浮动状态条及其他对话框尚未全部接入，
  不能视为全软件的独立主题改造已完成。
- 设置中的候选预览是本地样式示例，不启动真实输入组合。
- 宿主接管 TSF 无界面模式候选展示时，外观由宿主决定。
- Windows/宿主绘制的 TSF 语言栏菜单及系统对话框，不由应用控制字号和行高。
- 高对比度自动检查针对应用配色的正文、次要及选中文字与背景，
  目标至少 7:1；系统高对比度按系统颜色绘制，不擅自替换用户配色。
- 保留现有键盘选词及快捷键；这不等于全面读屏认证或所有宿主的人工验收。
- 网站主题独立保存在浏览器，不修改桌面配置，也不会上传。

## English

Open **QiQi Settings** and use **Display & easy reading**. Theme is an explicit
choice: **Follow Windows**, **Light**, **Dark**, or **High contrast**. The desktop
default remains Follow Windows with 100% text and Comfort mode off.
Windows high contrast always takes precedence using the user's system colors.
No Windows setting is changed.

Windows 11 and Windows 10 version 1903 or later support independent Windows mode
and App mode. With Follow Windows selected, standalone tools and their menus use
App mode (`AppsUseLightTheme`), as do the floating status bar and its tooltips.
The IME's own candidate popup and candidate-style Settings preview also use
App mode. The custom quick menu retains Windows mode (`SystemUsesLightTheme`),
including when opened from the status bar. Candidates do not currently detect
Windows system surfaces; host detection and Windows-mode exceptions are deferred.
Explicit Light, Dark, and app High contrast choices retain their existing behavior,
and Windows high contrast overrides both sources. Taskbar mode icons independently
follow Windows mode; this does not promise automatic branding-icon recoloring or
control over host-rendered UI.

Text sizes are 100%, 125%, 150%, and 200%. Enabling Comfort mode raises smaller
text to 150%, enlarges targets and spacing, and uses a single column. While enabled,
100%/125% are greyed out and unavailable. Disabling it restores those options
without reverting the current size. Click the switch, not its label, to toggle;
keyboard operation remains available. Shortcuts and About are the rightmost
tabs; the footer only retains Restore defaults, OK, and Cancel.
Candidates offers an independent GB2312, GBK, or all-loaded character-set
choice. The filter constrains CJK ideographs only and leaves ASCII, punctuation,
digits, and emoji unchanged; mixed phrases are rejected as a whole. Filtering
precedes candidate limits, paging, and unique four-code auto-commit.
Display scaling and monitor DPI are applied separately.

Changes preview only in Settings and its local candidate-style sample until
**OK** succeeds. **Cancel** discards display edits. **Restore defaults** resets
display, dictionary, input, and other settings together and still requires OK.
Save failures retain edits and show a message. If settings changed elsewhere, the window
refreshes and keeps locally edited fields. A conflicting save does not overwrite the
newer settings; click OK again after the refresh.
If only some controls update, Settings tries to restore the previous draft. If
that also fails, editing and saving pause while the intact draft is retained.
Clicking OK retries the refresh without saving; review the values after it
succeeds, then click OK again.

### Background operations and result feedback

Settings runs primary-dictionary selection/save validation, configuration saving,
and its Dictionary page's complete ZIP backup/restore work in the background.
Running operations show status and prevent duplicate submission; file dialogs,
invalid-line confirmation, and result prompts remain in the window. Closing the
window does not undo writes or turn the operation into a rollback. A completed
operation from an earlier window is not applied to a reopened one.

Saving still uses the window's applied base revision, not a newer process-cache
revision. Conflicts preserve local edits and require review and confirmation after
merging. Failed saves retain the draft; restoring a backup changes saved data
immediately and is not an unsaved preview that Cancel can undo.

Settings, Dictionary Manager, and Log Monitor distinguish running, succeeded,
failed, and partial outcomes, showing applicable stages, actual HRESULTs,
completed/failed work, write effects, and retry guidance. Configuration persistence,
IME notification, and primary-snapshot publication are separate results. Partial
completion can mean that configuration was saved but notification failed; it does
not mean that nothing changed or promise automatic rollback. Success favors the
status area; failures retain error details. Not every tool command is asynchronous,
and the [responsiveness baseline](todo.md#tools-responsiveness-measurement) is pending.

### Settings layout and tool navigation

Settings has seven themed tabs: Input, Dictionary, Candidates, Display,
Feedback, Shortcuts, and About. The tab strip, selection, focus, and overflow arrows follow the selected
theme, with Windows high contrast taking precedence. Switching highlights only the active
tab and clears the old highlight even when focus stays on the tab strip. Use the arrows or
Ctrl+Tab / Ctrl+Shift+Tab when enlarged labels do not fit. Only the active page
scrolls; switching preserves unsaved edits and each page's scroll position.
About places the app icon to the left of the name and version, with licenses and
the GitHub link below.
Keyboard focus scrolls into view while OK/Cancel remain visible.
Toggle focus indicators surround the switch itself, not the entire label row.
For Comfort mode, Show status bar, and the four Feedback switches, click the switch
itself or press Space while it has focus; clicking the label does not toggle it.
Easy-reading primary targets are at least 44×44 DIP. Candidate text wraps and
overflow can scroll within a page, without changing candidate order, numbering,
engine page size, or the user's horizontal/vertical preference. The popup does
not activate or steal the host's input focus. Selection is not indicated by
text color alone.

The IME's right-click quick menu and Dictionary Manager/Log Monitor menu bars,
drop-down menus, and context menus use saved theme, text size, and Comfort mode.
Existing native menus are remeasured when their font changes, avoiding stale-size text clipping.
Comfort-mode action rows are at least 44 DIP high. The IME menu preserves enlarged
text on short work areas and supports a scrollbar, wheel, arrows, and Tab, with
focused actions scrolled into view. Context-menu shortcut hints are removed;
the shortcuts themselves are unchanged.

Dictionary Manager and Log Monitor also apply saved preferences to their main
window content, toolbars, filters, lists, and details. Unsaved Settings previews
do not change these tools. Their existing timers detect saved changes without
recreating business controls, preserving drafts, filters, selection, and custom
column-width proportions. Comfort mode adds toolbar labels and a minimum 44 DIP
height for rows, combo items, and primary targets. Filters wrap and short windows
scroll vertically, revealing focused controls without reducing text size.

The Candidates page explains the Full-code practice dependency: it matches
complete Wubi codes only. While active, abbreviated codes, code completion,
and `z` pinyin lookup do not participate in candidate queries, but their
saved options are retained and resume when Full-code practice is turned off.

Dictionary Manager restores selection, focus, and scroll context by entry identity
after filtering, saving, deletion, pinning, and refresh. Missing targets fall back
to nearby records; saved entries are revealed. Search changes are debounced, not
a promise of background filtering. Entering search/source filters with a dirty edit
offers Save, Keep draft, or Discard. Keep draft returns to the editor; Discard
removes only the unsaved edit.

Dictionary Manager supports Space to toggle row selection, F2 or Enter to edit,
Delete to delete/block/restore, Enter to save, and Escape to cancel.
Tab/Shift+Tab follow a predictable path through the code field, entry field,
Save control, and list. The action cell exposes Edit/Save/Cancel and
Delete/Block/Restore text with keyboard semantics to UI Automation even though
the visible controls are owner-drawn icons.

In Log Monitor, Enter or F6 moves from the list to Details; Escape or F6
returns to the list. Ctrl+End is equivalent to **Back to latest** and resumes
following without restarting stopped capture. The details splitter supports
Up/Down resizing plus Home/End limits. Lists, Details, splitter, and toolbar
have distinct localized UIA names and help text. Focusing Details still pauses
following while capture continues.

These windows retain their native ListView, Edit, Toolbar, and other UIA
providers. Windows Accessible Property Services supplies only missing names,
help, and keyboard-shortcut metadata. Automated tests read real UIA properties
across 96/144/192 DPI, 200% text, Comfort mode, high contrast, and page/list
focus transitions. This is not a claim of full Narrator, voice, or host
certification.

The Wubi Stroke Annotator provides a root list and numbered stroke buttons.
During or after playback, press Escape or choose **Return to annotation** to
resume editing the same character and root without clicking the canvas.
In the IME's own candidate window, graphical Wubi hints retain text in the
highlighted candidate's UIA `HelpText`. Matched strokes are outlined without
dimming the others. The emoji and symbol picker exposes the active category
through UIA `ItemStatus` and raises a property change when it switches, without
moving input focus. Automatic speech depends on the screen reader.

App-owned desktop UI, including the IME quick menu, floating status bar, tooltips,
and Help/About, prefers Microsoft YaHei UI when displaying Simplified Chinese
and the font is installed. English and missing-font cases retain the Windows UI
font. All Settings tabs use the same body size for labels, toggles, radio
buttons, combo text, and button text. Secondary buttons use regular weight;
the primary OK button stays semibold. Toolbar tooltips inherit the toolbar
font at startup as well as after display changes. The candidate popup and preview
keep their candidate font. Dictionary Manager and Log Monitor follow the saved
IME language by default, with per-window overrides in their Language menus.

These preferences do not cover all desktop windows. The floating status bar
and its tooltips honor the theme and skin, but not candidate fonts or text scaling.
Host-rendered TSF candidate interfaces and
language-bar menus, as well as system dialogs, remain host-controlled.
App high-contrast text targets
7:1 contrast; Windows high contrast uses system colors. This is not a claim of
complete screen-reader certification or real-host acceptance.

Website preferences remain browser-local and separate from desktop preferences.

### Candidate skins

The native source provides Default plus five common skins and **More** in the
Display settings page. A non-common current selection remains visible.
More opens an owned, scrollable all-skin list with current-theme candidate
sample cards. Arrows select, Tab changes focus, Enter accepts, and Escape cancels.
The child only updates the Settings draft; the main OK persists it.

Candidate popups, the IME quick menu, and candidate previews use the skin;
tool-window skins are deferred. Theme and skin stay independent, with system/app
high contrast taking precedence. Runtime colors come from validated registry
snapshots; compiled palettes only initialize missing catalogs.
The first phase is opaque and limited to 21 known skin IDs.
See [skin usage and the registry contract](ime-skins.md).

### Narrator candidate-reading setup

This reference setup separates candidate speech from typing echo; it does not
require users to disable all keyboard feedback. English Windows can read Chinese
without changing its display language. Installing a Chinese keyboard alone does
not install and select a Chinese Narrator voice.

1. Press **Win + Ctrl + N**.
2. Select an installed Chinese voice under **Narrator's voice → Choose a voice**.
   The screenshot uses **Microsoft Xiaoxiao (Natural HD) - Chinese (Simplified, China)**.
3. If no Chinese voice is installed, click **Add** in the **Add voices** row.
   In the **Add a voice** dialog, set **Language** to **Chinese**.
4. Select an available Simplified Chinese voice under **Natural voices**, such as
   **Microsoft Xiaoxiao (Natural)** or **Microsoft Yunxi (Natural)** shown below,
   then click **Download and Install**.
   **Other voices → Chinese (Simplified, Mainland China)** is another option.
5. Return to **Choose a voice**, select the installed Chinese voice, and check that
   Narrator can read the committed text “你好” in Notepad.
   If Chinese document text is also silent, check the voice setup first.

Available voice names and UI vary by Windows version and installed voices;
use the actual list on your PC rather than requiring a particular voice name.
If an older UI exposes **Add legacy voices**, use it to open Speech settings,
then **Manage voices → Add voices → Chinese (Simplified)**, and return to Narrator
to select the installed Chinese voice.

![Install a Chinese voice using the Add a voice dialog](images/narrator-add-voice.png)

![Select an installed Simplified Chinese voice in Narrator settings](images/narrator-voice-selection.png)

Account information has been cropped out of both screenshots; voice names and
control states were not edited.

Expand the **Verbosity level row using its far-right arrow**, not the `1–5`
level dropdown. Also expand **Have Narrator announce when I type**.

| Setting | Reference value |
| --- | --- |
| Verbosity level | `3 - All control details` |
| Read phonetically when reading by character | Off |
| Have Narrator announce when I type → Letters, numbers, and punctuation | Off |
| Have Narrator announce when I type → Words | Optionally off during diagnosis; personal preference in normal use |
| Mouse and keyboard → Read and interact with the screen using the mouse | On |

`Whisky` is the phonetic spelling word for `W`. Typing echo, phonetic feedback,
and candidate speech can overlap while entering Wubi codes; extra English speech
does not by itself indicate code annotations in the accessible candidate name.

![Expanded Narrator options: phonetic feedback and letter echo are off, but Words remains checked](images/narrator-settings.png)

**The screenshot shows an intermediate setup:** **Words** remains checked.
Temporarily uncheck it if you want to exclude word typing echo during diagnosis;
this is not a prerequisite for Chinese candidate speech.
Only the account area was cropped; control states were not edited.
With the combined reference setup, the user confirmed correct mouse reading of
Chinese candidates without extra English. The effect of toggling Words alone
was not tested, so it cannot be identified as the source of that extra speech.
These are global Narrator settings, so they
also suppress typing echo in other apps; restore them according to your
preferences after diagnosis. Verbosity level 3 is a reference, not a prerequisite
for installing Chinese speech.

Reopen candidates in Notepad, stop typing, and hover over a common Chinese
candidate. The popup does not steal input focus; ordinary Tab is not a way to
enter it. To check paging controls, hover over the arrows on a multipage list.
Their names follow the IME UI language (`Previous / Next` in English); the
previous control on the first page and next control on the last page are disabled.
This manual comparison verified Chinese document text and mouse candidate
reading, **not keyboard-driven candidate announcements, paging-control speech,
all hosts, or complete screen-reader acceptance**.
See [Microsoft's Narrator customization guide](https://support.microsoft.com/en-us/accessibility/windows/narrator/chapter-7-customizing-narrator).
