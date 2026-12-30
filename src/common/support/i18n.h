// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <gsl/gsl>
#include <array>
#include <cwchar>
#include "common/config/cfgtypes.h"

namespace qiqi {

struct UiStrings {
    // Candidate popup
    const wchar_t* candidate_header_prefix;
    const wchar_t* candidate_empty;
    const wchar_t* candidate_previous_page;
    const wchar_t* candidate_next_page;

    // Taskbar LangBar tray button & context menu
    const wchar_t* langbar_desc;
    const wchar_t* langbar_tooltip;
    const wchar_t* menu_toggle_chinese;
    const wchar_t* menu_toggle_full_width;
    const wchar_t* menu_toggle_punct;
    const wchar_t* menu_dict_jidian;
    const wchar_t* menu_dict_haifeng;
    const wchar_t* menu_toggle_extra_dict;
    const wchar_t* menu_toggle_status_bar;
    const wchar_t* menu_toggle_ui_lang;
    const wchar_t* menu_open_settings;
    const wchar_t* menu_open_help;
    const wchar_t* menu_open_about;

    // Floating desktop status bar
    const wchar_t* status_logo;
    const wchar_t* status_mode_cn;
    const wchar_t* status_mode_en;
    const wchar_t* status_width_full;
    const wchar_t* status_width_half;
    const wchar_t* status_settings;
    const wchar_t* tip_grip;
    const wchar_t* tip_mode;
    const wchar_t* tip_width;
    const wchar_t* tip_punct;
    const wchar_t* tip_settings;

    // Settings dialog & ITfFnConfigure
    const wchar_t* configure_display_name;
    const wchar_t* dlg_title;
    const wchar_t* dlg_grp_jidian;
    const wchar_t* dlg_radio_jidian;
    const wchar_t* dlg_radio_haifeng;
    const wchar_t* dlg_radio_builtin;
    const wchar_t* dlg_radio_custom;
    const wchar_t* dlg_btn_browse_dict;
    const wchar_t* dlg_lbl_custom_dict_none;
    const wchar_t* dlg_open_primary_dict_title;
    const wchar_t* dlg_open_primary_dict_filter;
    const wchar_t* dlg_invalid_primary_dict;
    const wchar_t* dlg_chk_extra;
    const wchar_t* dlg_chk_auto_commit4;
    const wchar_t* dlg_chk_push_commit5;
    const wchar_t* dlg_chk_quick_select;
    const wchar_t* dlg_chk_phrase_char_selection;
    const wchar_t* dlg_chk_z_pinyin_lookup;
    const wchar_t* dlg_chk_code_hint;
    const wchar_t* dlg_chk_pinyin_hint;
    const wchar_t* dlg_chk_wubi_decomposition;
    const wchar_t* dlg_chk_wubi_graphic;
    const wchar_t* dlg_chk_code_completion;
    const wchar_t* dlg_chk_single_character;
    const wchar_t* dlg_chk_full_code_practice;
    const wchar_t* dlg_chk_dynamic_freq;
    const wchar_t* dlg_chk_restricted_app_persistence;
    const wchar_t* dlg_chk_default_chinese_mode;
    const wchar_t* dlg_chk_shift_toggle;
    const wchar_t* dlg_chk_caps_lock_toggle;
    const wchar_t* dlg_lbl_english_switch;
    const wchar_t* dlg_english_switch_commit;
    const wchar_t* dlg_english_switch_clear;
    const wchar_t* dlg_lbl_space_enter;
    std::array<const wchar_t*, 3> dlg_space_enter_modes;
    const wchar_t* dlg_lbl_output_conversion;
    std::array<const wchar_t*, 2> dlg_output_conversion_modes;
    const wchar_t* dlg_chk_up_down_page_turn;
    const wchar_t* dlg_chk_status_bar;
    const wchar_t* dlg_chk_beep_empty4;
    const wchar_t* dlg_chk_beep_dup4;
    const wchar_t* dlg_chk_clear_empty4;
    const wchar_t* dlg_chk_key_sound;
    const wchar_t* dlg_lbl_toast_notice_cooldown;
    std::array<const wchar_t*, 4> dlg_toast_notice_cooldowns;
    const wchar_t* dlg_lbl_page_size;
    const wchar_t* dlg_lbl_character_set;
    std::array<const wchar_t*, 3> dlg_character_sets;
    const wchar_t* dlg_candidate_horizontal;
    const wchar_t* dlg_candidate_vertical;
    const wchar_t* dlg_lbl_ui_lang;
    const wchar_t* dlg_lang_auto;
    const wchar_t* dlg_lang_zh;
    const wchar_t* dlg_lang_en;
    const wchar_t* tool_lang_follow_ime;
    const wchar_t* dlg_lbl_underline_style;
    const wchar_t* dlg_underline_dot;
    const wchar_t* dlg_underline_solid;
    const wchar_t* dlg_underline_dash;
    const wchar_t* dlg_underline_squiggle;
    const wchar_t* dlg_underline_none;
    const wchar_t* dlg_chk_bold_underline;
    const wchar_t* dlg_btn_dict_mgr;
    const wchar_t* dlg_btn_restore_defaults;
    const wchar_t* dlg_btn_ok;
    const wchar_t* dlg_btn_cancel;
    const wchar_t* dlg_save_failed;
    const wchar_t* dlg_save_conflict;
    const wchar_t* dlg_draft_unavailable;
    const wchar_t* dlg_full_code_unavailable;
    const wchar_t* dlg_pinyin_unavailable;
    const wchar_t* dlg_conversion_unavailable;
    const wchar_t* dlg_character_set_unavailable;
    const wchar_t* dlg_notify_failed;
    const wchar_t* dlg_primary_dict_publish_failed;
    const wchar_t* dlg_dict_manager_launch_failed;
    const wchar_t* quick_settings_save_failed;
    const wchar_t* quick_settings_notify_failed;
    const wchar_t* quick_settings_open_failed;
    const wchar_t* ime_readonly_environment;
    const wchar_t* ime_builtin_environment;
    const wchar_t* ime_dictionary_write_failed;
    const wchar_t* ime_user_dictionary_unavailable;
    const wchar_t* ime_dictionary_sync_failed;
    const wchar_t* ime_primary_dictionary_retained;
    const wchar_t* ime_primary_dictionary_fallback;
    const wchar_t* ime_primary_dictionary_unavailable;
    const wchar_t* ime_extra_dictionary_unavailable;
    const wchar_t* ime_primary_dictionary_publish_failed;
    const wchar_t* ime_config_refresh_failed;
    const wchar_t* ime_add_user_word_failed;
    const wchar_t* ime_dictionary_edit_failed;
    const wchar_t* dlg_btn_yes;
    const wchar_t* dlg_btn_no;

    // Desktop tool names
    const wchar_t* dict_manager_name;
    const wchar_t* log_monitor_name;

    // About & Help dialogs
    const wchar_t* about_title;
    const wchar_t* about_app_name;
    const wchar_t* about_version_prefix;
    const wchar_t* about_license_info;
    const wchar_t* about_btn_github;
    const wchar_t* help_title;
    const wchar_t* help_header_title;
    const wchar_t* help_header_subtitle;
    const wchar_t* help_shortcuts_info;
    const wchar_t* dlg_btn_restore_backup;
    const wchar_t* dlg_btn_create_backup;
    const wchar_t* dlg_chk_emoji;
    const wchar_t* dlg_chk_emoji_hotkey;
    const wchar_t* tip_emoji;
    const wchar_t* tip_emoji_hotkey;
};

inline constexpr UiStrings kZhCnStrings = {
    L"五笔 [",
    L"(无候选)",
    L"上一页",
    L"下一页",

    L"QiQi 五笔状态与菜单",
    L"QiQi 五笔 (左键切换中英，右键打开菜单)",
    L"中文输入模式",
    L"全角字符模式",
    L"中文标点符号",
    L"词库：极点五笔 86",
    L"词库：海峰五笔 86 (超大字符集)",
    L"启用极点现代扩展词库",
    L"显示桌面浮动状态条",
    L"Switch to English UI (英文界面)",
    L"输入法属性设置...",
    L"快捷键与帮助...",
    L"关于 QiQi...",

    L"五笔",
    L"中",
    L"英",
    L"全",
    L"半",
    L"设",
    L"按住拖动状态栏，右键打开菜单",
    L"切换中/英文模式 (Shift / Ctrl+Space)",
    L"切换全/半角模式 (Shift+Space)",
    L"切换中/英文标点 (Ctrl+.)",
    L"打开输入法属性设置",

    L"奇奇五笔设置",
    L"奇奇五笔设置",
    L"极点五笔 86 词库",
    L"极点五笔 86 核心词库",
    L"海峰五笔 86 超大字符集词库 (含生僻字)",
    L"仅使用内置精简保底词库",
    L"使用自己的词库",
    L"浏览...",
    L"词库未选定",
    L"选择五笔 86 主词库文件 (UTF-8 / .qdict)",
    L"五笔词库文件 (*.txt;*.yaml;*.yml;*.qdict)\0*.txt;*.yaml;*.yml;*.qdict\0所有文件 (*.*)\0*.*\0",
    L"所选主词库不存在、无法读取、不是有效 UTF-8 文本、二进制结构损坏或没有有效词条。请选择 UTF-8 码表（.txt / .yaml）或有效的 .qdict 文件。格式校验不保证码表属于五笔 86。当前已保留原有词库配置。",
    L"启用极点现代扩展词库 (需先选择上方核心词库)",
    L"四码唯一自动上屏",
    L"第五码自动顶字上屏",
    L"分号(;)与单引号(')选二、三重码",
    L"以词定字（[ 取首字，] 取末字）",
    L"首码 z 用于拼音查五笔（默认临时英文）",
    L"显示后续编码提示 (~code)",
    L"显示单字拼音提示（带声调）",
    L"显示高亮单字的五笔拆字（仅限 GB2312 汉字）",
    L"五笔拆字提示同时显示图形和按键",
    L"编码补全",
    L"单字模式（仅显示单字候选）",
    L"全码练习（不使用简码、补全或通配）",
    L"启用词组动态调频 (单字不调频)",
    L"在受限应用中保存设置和词库",
    L"切换到奇奇五笔时默认使用中文模式",
    L"允许单按 Shift 键切换中英文",
    L"单按 CapsLock 切换中英文",
    L"未完成输入的处理:",
    L"原始编码上屏",
    L"清除未完成输入",
    L"五笔输入时的空格/回车:",
    {L"空格选字，回车输出编码", L"空格选字，回车清码", L"回车选字，空格清码"},
    L"繁简输出:",
    {L"简体中文", L"繁体中文"},
    L"使用 ↑ / ↓ 方向键翻页",
    L"显示状态条",
    L"四码空码时发出提示音",
    L"四码重码时发出提示音",
    L"空码时自动清空输入",
    L"启用打字按键音效",
    L"功能限制提醒间隔:",
    {L"提醒间隔", L"5 分钟", L"1 小时", L"24 小时"},
    L"每页候选 / 排列:",
    L"候选字集:",
    {L"GB2312 常用汉字", L"GBK 汉字", L"当前词库"},
    L"横排",
    L"竖排",
    L"界面语言 (Language):",
    L"跟随系统 (Auto)",
    L"简体中文 (zh-CN)",
    L"English (en-US)",
    L"跟随输入法设置",
    L"编码下划线样式:",
    L"点状虚线",
    L"实线",
    L"短横虚线",
    L"波浪线",
    L"无下划线",
    L"加粗编码下划线",
    L"词典管理器...",
    L"恢复默认值",
    L"确定",
    L"取消",
    L"保存设置失败，请重试。",
    L"设置版本已变化或尚未同步。你的修改仍保留，请在设置刷新后再次点“确定”。",
    L"设置未能完整刷新，本次未保存。已保留之前的编辑。请等待刷新，确认各项设置后再点“确定”。",
    L"无法读取或验证全码索引。全码练习未启用，请修复安装或检查读取权限。",
    L"无法读取或验证拼音索引。拼音反查或拼音提示未启用，请修复安装或检查读取权限。",
    L"无法读取或验证繁简转换数据。输出模式未更改，请修复安装或检查读取权限。",
    L"无法读取或验证字符集索引。候选字集未更改，请修复安装或检查读取权限。",
    L"设置已写入，但正在运行的输入法未收到通知。草稿仍保留在窗口中；点“确定”可重试，取消仅关闭窗口，不撤销已写入设置。",
    L"设置已写入，但主词库快照未能发布。运行中的输入法可能仍使用旧词库；草稿仍保留在窗口中。",
    L"无法启动词库管理器。请确认 QiQiIMEDictManager.exe 已安装，且当前用户有权运行该程序。具体错误码已记录到日志。",
    L"保存设置失败，请重试。",
    L"设置已保存，但未能通知正在运行的输入法。",
    L"无法打开设置。请从开始菜单打开奇奇五笔设置，或检查安装和应用权限。",
    L"当前应用权限不足，无法修改设置，请在其它应用或者使用设置程序修改配置。",
    L"当前应用受权限限制，只能使用默认设置和内置词库，无法同步个人词库或保存更改。",
    L"个人词库或词频更改尚未保存，你的更改仅在本次运行中有效。请检查权限或稍后重试。",
    L"无法读取个人词库或共享快照，部分个人词条暂不可用。请检查读取权限。",
    L"未能获取最新词库或词频，当前应用可能仍使用旧数据。请检查共享文件的读取权限。",
    L"无法加载所选主词库，依然使用旧词库。请检查文件和读取权限。",
    L"所选主词库不可用，已暂用内置极点词库。请检查文件和读取权限。",
    L"无法加载所选主词库，主词库已使用为程序内置的精简词库。请检查安装文件和读取权限。",
    L"扩展词库未能加载，扩展词条暂不可用。请检查安装文件和读取权限。",
    L"主词库共享快照未能发布，其他应用可能仍使用旧词库。请检查日志并稍后重试。",
    L"无法更新输入法设置，当前继续使用上次有效设置或默认设置。请检查日志并稍后重试。",
    L"无法从剪贴板造词。请复制可编码的词组，并确认当前应用有权保存个人词库。",
    L"词库操作未能保存。请在桌面应用中重试，或检查词库写入权限。",
    L"是",
    L"否",

    L"词典管理器",
    L"奇奇五笔日志监视器",

    L"关于 QiQi",
    L"QiQi",
    L"版本: v",
    L"开源许可协议 (Licenses):\n"
    L"• QiQi 主程序 (cloudfyy): GPL-3.0-or-later\n"
    L"• 极点五笔 86 固定词库快照 (KyleBing): Apache License 2.0\n"
    L"• rime-wubi86-jidian 上游许可副本 (KyleBing): MIT License\n"
    L"• 海峰五笔 86 词库、全码及字集数据 (孙海峰): BSD 3-Clause License\n"
    L"• Unihan 单字拼音索引 (Unicode, Inc.): Unicode License V3\n"
    L"• OpenCC 繁简转换词表 (BYVoid 及贡献者): Apache License 2.0\n"
    L"• Hanzi Writer Data 笔画字形 (按需获取，文鼎科技): Arphic Public License\n"
    L"• Microsoft GSL (Microsoft): MIT License\n"
    L"• nlohmann/json (Niels Lohmann): MIT License\n"
    L"• miniz (Rich Geldreich / RAD Game Tools): MIT License\n"
    L"• FTXUI (Arthur Sonzogni): MIT License",
    L"访问 GitHub",
    L"快捷键与使用帮助",
    L"奇奇五笔 快捷键与操作指南",
    L"常用输入、选词、调序与快捷造词热键一览",
    L"【模式切换】\n"
    L"• 单按 Shift / Ctrl + Space：切换中 / 英文输入模式\n"
    L"• 单按 CapsLock：可选中英切换（在「输入习惯」开启，默认关闭）\n"
    L"• Shift + Space：切换全角 / 半角字符模式\n"
    L"• Ctrl + .（句号）：切换中文 / 英文标点符号\n\n"
    L"【选词与翻页】\n"
    L"• 空格 / 回车：默认上屏高亮候选 / 原始编码（可在「输入习惯」更改）\n"
    L"• 数字 1–9（含小键盘）：按序号选词\n"
    L"• ;（分号）/ '（单引号）：选第 2 / 第 3 候选词（可在设置中开关）\n"
    L"• [ / ]：取高亮词组的首字 / 末字（在「输入习惯」开启，默认关闭）\n"
    L"• - = / PageUp PageDown / ↑ ↓：候选词上翻页 / 下翻页\n\n"
    L"【特色输入】\n"
    L"• 首码 z：默认临时英文；在「输入习惯」可改为拼音反查，空格或数字选字\n"
    L"• 第 2–4 码输入 z：万能键通配查询并提示编码\n"
    L"• 默认行为：五笔编码中按 CapsLock，原码上屏，按键交给 Windows 锁定大写\n\n"
    L"【词库与调序】\n"
    L"• Ctrl + =（等号）：剪贴板快捷造词（复制 2–16 字词组后按键入库）\n"
    L"• Ctrl + 数字 1–9：组合态下将对应候选词置顶 / 取消置顶\n"
    L"• Ctrl + Shift + 数字 1–9（或 Ctrl + Delete）：删除用户词 / 屏蔽系统词",
    L"恢复备份...",
    L"创建备份...",
    L"启用表情与符号输入",
    L"启用表情与符号热键 Ctrl + Alt + Shift + .",
    L"表情与符号",
    L"表情与符号 (Ctrl + Alt + Shift + .)"
};

inline constexpr UiStrings kEnUsStrings = {
    L"Wubi [",
    L"(No candidates)",
    L"Previous",
    L"Next",

    L"QiQi Wubi Status & Menu",
    L"QiQi Wubi (Left-click: CN/EN, Right-click: Menu)",
    L"Chinese Input Mode",
    L"Full-Width Character Mode",
    L"Chinese Punctuation",
    L"Dictionary: Jidian Wubi 86",
    L"Dictionary: Haifeng Wubi 86 (Extended CJK)",
    L"Enable Jidian Extra Dictionary",
    L"Show Floating Status Bar",
    L"切换中文界面 (Chinese UI)",
    L"Settings...",
    L"Shortcuts & Help...",
    L"About QiQi...",

    L"Wubi",
    L"CN",
    L"EN",
    L"FW",
    L"HW",
    L"Cfg",
    L"Drag to move status bar, right-click for menu",
    L"Toggle Chinese/English Mode (Shift / Ctrl+Space)",
    L"Toggle Full/Half Width (Shift+Space)",
    L"Toggle Chinese/English Punctuation (Ctrl+.)",
    L"Open QiQi Settings",

    L"QiQi Settings",
    L"QiQi Settings",
    L"Jidian Wubi 86 Dictionary",
    L"Jidian Wubi 86 Core Dictionary",
    L"Haifeng Wubi 86 Extended CJK Dictionary",
    L"Built-in Minimal Fallback Dictionary Only",
    L"Replace System Primary Wubi 86 Dictionary",
    L"Browse...",
    L"No replacement system dictionary selected",
    L"Select Wubi 86 Primary Dictionary File (UTF-8 / .qdict)",
    L"Wubi Dictionary (*.txt;*.yaml;*.yml;*.qdict)\0*.txt;*.yaml;*.yml;*.qdict\0All Files (*.*)\0*.*\0",
    L"The primary dictionary is missing, unreadable, not valid UTF-8, a damaged binary file, or contains no valid entries. Select a UTF-8 table (.txt / .yaml) or valid .qdict file. Format validation does not verify Wubi 86 semantics. The previous dictionary configuration has been retained.",
    L"Enable Jidian Extra Dictionary (requires Jidian Core)",
    L"Auto-commit unique 4-code word",
    L"Push-commit on 5th code key",
    L"Select 2nd/3rd candidate with ; and '",
    L"Select first / last character with [ / ]",
    L"Use leading z to look up Wubi codes by pinyin",
    L"Show progressive code hints (~code)",
    L"Show tone-marked pinyin for single-character candidates",
    L"Show Wubi splits (GB2312 characters only)",
    L"Include graphics and keys in Wubi split hints",
    L"Code completion",
    L"Single-character mode (hide multi-character candidates)",
    L"Full-code practice (no shortcuts, completion or wildcards)",
    L"Dynamic phrase frequency (single chars fixed)",
    L"Save settings and dictionaries in restricted apps",
    L"Default to Chinese mode when QiQi becomes active",
    L"Toggle CN/EN mode with Shift key",
    L"Toggle Chinese / English with Caps Lock",
    L"Unfinished input:",
    L"Commit raw code",
    L"Discard unfinished input",
    L"Space/Enter in Wubi:",
    {L"Space: Select / Enter: Code", L"Space: Select / Enter: Clear", L"Enter: Select / Space: Clear"},
    L"Chinese output:",
    {L"Simplified Chinese", L"Traditional Chinese"},
    L"Turn candidate pages with Up/Down keys",
    L"Show status bar",
    L"Beep on empty 4-letter code",
    L"Chime on duplicate 4-letter code",
    L"Auto-clear input when no code matches",
    L"Enable typing key sound effects",
    L"Restriction reminder interval:",
    {L"Restriction reminder interval", L"5 minutes", L"1 hour", L"24 hours"},
    L"Page size / layout:",
    L"Candidate character set:",
    {L"GB2312 Han characters", L"GBK Han characters", L"Current dictionary"},
    L"Horizontal",
    L"Vertical",
    L"UI Language:",
    L"System Default (Auto)",
    L"Simplified Chinese (zh-CN)",
    L"English (en-US)",
    L"Follow IME setting",
    L"Underline style:",
    L"Dotted",
    L"Solid",
    L"Dashed",
    L"Squiggle",
    L"None",
    L"Bold composition underline",
    L"Dictionary Manager...",
    L"Restore defaults",
    L"OK",
    L"Cancel",
    L"Settings could not be saved. Your edits remain in this window. Please retry.",
    L"The settings version changed or has not loaded yet. Your edits are kept. Wait for Settings to refresh, then click OK again.",
    L"Settings could not finish refreshing. Nothing was saved. Your previous edits are kept. Wait for the refresh, review the values, then click OK again.",
    L"The full-code index could not be read or verified. Full-code practice was not enabled. Repair the installation or check read permissions.",
    L"The pinyin index could not be read or verified. Pinyin lookup or candidate hints were not enabled. Repair the installation or check read permissions.",
    L"The Chinese conversion data could not be read or verified. The output mode is unchanged. Repair the installation or check read permissions.",
    L"The character-set index could not be read or verified. The candidate character set is unchanged. Repair the installation or check read permissions.",
    L"Settings were written, but the running IME could not be notified. The draft remains in this window; click OK to retry, or Cancel to close without undoing the saved settings.",
    L"Settings were written, but the primary dictionary snapshot could not be published. The running IME may still use the old dictionary; the draft remains in this window.",
    L"Cannot start Dictionary Manager. Check that QiQiIMEDictManager.exe is installed and the current user can run it. The error code was recorded in the log.",
    L"Could not save setting. The previous setting is unchanged.",
    L"Setting saved, but the running IME could not be notified.",
    L"Could not open Settings. Use QiQiIME Settings in Start, or check installation and app permissions.",
    L"This app lacks permission to change settings. Use another app or QiQi Settings.",
    L"Permission restrictions limit this app to default settings and built-in dictionaries. User dictionary sync and saving changes are unavailable.",
    L"User dictionary or phrase frequency changes have not been saved. Your changes apply only to this run. Check permissions or retry later.",
    L"The user dictionary or shared snapshot could not be read. Some personal entries are temporarily unavailable. Check read permissions.",
    L"The latest dictionary or phrase frequency data could not be read. This app may still use older data. Check read permissions for the shared files.",
    L"The selected primary dictionary could not be loaded. The old dictionary is still in use. Check the file and read permissions.",
    L"The selected primary dictionary is unavailable. The built-in Jidian dictionary is in use for now. Check the file and read permissions.",
    L"The selected primary dictionary could not be loaded. The compact built-in dictionary is now in use. Check installation files and read permissions.",
    L"The extra dictionary could not be loaded. Its entries are temporarily unavailable. Check installation files and read permissions.",
    L"The shared primary dictionary snapshot could not be published. Other apps may still use the old dictionary. Check the log and retry later.",
    L"IME settings could not be refreshed. The last valid settings or defaults remain active. Check the log and retry later.",
    L"A word could not be added from the clipboard. Copy a phrase with valid Wubi codes and check this app has permission to save the user dictionary.",
    L"The dictionary change could not be saved. Retry in a desktop app or check write permissions.",
    L"Yes",
    L"No",

    L"Dictionary Manager",
    L"QiQi Log Monitor",

    L"About QiQi",
    L"QiQi",
    L"Version: v",
    L"Open Source Licenses:\n"
    L"• QiQi Core (cloudfyy): GPL-3.0-or-later\n"
    L"• Jidian Wubi 86 fixed dictionary snapshot (KyleBing): Apache License 2.0\n"
    L"• rime-wubi86-jidian upstream license copy (KyleBing): MIT License\n"
    L"• Haifeng Wubi 86 dictionary, full-code and charset data (SUN Haifeng): BSD 3-Clause License\n"
    L"• Unihan single-character pinyin index (Unicode, Inc.): Unicode License V3\n"
    L"• OpenCC Chinese conversion tables (BYVoid and contributors): Apache License 2.0\n"
    L"• Hanzi Writer Data (on demand; Arphic Technology): Arphic Public License\n"
    L"• Microsoft GSL (Microsoft): MIT License\n"
    L"• nlohmann/json (Niels Lohmann): MIT License\n"
    L"• miniz (Rich Geldreich / RAD Game Tools): MIT License\n"
    L"• FTXUI (Arthur Sonzogni): MIT License",
    L"Visit GitHub",
    L"Keyboard Shortcuts & Help",
    L"QiQi Wubi Shortcuts & Guide",
    L"Quick reference for mode switching, selection, and dictionary hotkeys",
    L"[Mode Switching]\n"
    L"• Tap Shift / Ctrl + Space: Toggle Chinese / English mode\n"
    L"• Tap Caps Lock: Optional Chinese / English toggle (off by default in Input)\n"
    L"• Shift + Space: Toggle Full-Width / Half-Width characters\n"
    L"• Ctrl + . (Period): Toggle Chinese / English punctuation\n\n"
    L"[Candidate Selection & Paging]\n"
    L"• Space / Enter: Commit highlighted candidate / raw code by default (configurable in Input)\n"
    L"• Digits 1–9 (incl. Numpad): Select a candidate by number\n"
    L"• ; (Semicolon) / ' (Apostrophe): Select 2nd / 3rd candidate (optional)\n"
    L"• [ / ]: Commit first / last character of the highlighted phrase (opt-in in Input)\n"
    L"• - = / PageUp PageDown / Up Down: Previous / Next candidate page\n\n"
    L"[Special Input]\n"
    L"• Leading z: Temporary English by default; enable pinyin lookup in Input (Space/digits select)\n"
    L"• 'z' in 2nd–4th code position: Wildcard code query with code hints\n"
    L"• By default, Caps Lock during Wubi composition commits raw code and passes through to Windows\n\n"
    L"[Dictionary & Ordering]\n"
    L"• Ctrl + = (Equals): Add copied clipboard phrase (2–16 chars) to user dict\n"
    L"• Ctrl + Digit 1–9: Pin / Unpin candidate at that index\n"
    L"• Ctrl + Shift + Digit 1–9 (or Ctrl + Delete): Delete / Block candidate",
    L"Restore backup...",
    L"Create backup...",
    L"Enable emoji and symbol input",
    L"Enable emoji and symbol shortcut Ctrl + Alt + Shift + .",
    L"Emoji & symbols",
    L"Emoji & symbols (Ctrl + Alt + Shift + .)"
};

inline UiLanguage DetectSystemPreferredUiLanguage() noexcept {
    ULONG num_langs = 0;
    ULONG cch_buf = 0;
    std::array<wchar_t, 128> buf{};
    cch_buf = gsl::narrow_cast<ULONG>(buf.size());
    if (::GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_langs, buf.data(), &cch_buf) &&
        num_langs > 0 && gsl::at(buf, 0) != L'\0') {
        if (_wcsnicmp(buf.data(), L"zh", 2) == 0) {
            return UiLanguage::ZhCn;
        }
        return UiLanguage::EnUs;
    }
    const LANGID lang_id = ::GetUserDefaultUILanguage();
    return (PRIMARYLANGID(lang_id) == LANG_CHINESE) ? UiLanguage::ZhCn : UiLanguage::EnUs;
}

inline UiLanguage ResolveUiLanguage(UiLanguage configured) noexcept {
    if (configured == UiLanguage::ZhCn || configured == UiLanguage::EnUs) {
        return configured;
    }
    return DetectSystemPreferredUiLanguage();
}

inline const wchar_t* LocalizedUiText(
    UiLanguage language, const wchar_t* zh, const wchar_t* en) noexcept {
    return ResolveUiLanguage(language) == UiLanguage::EnUs ? en : zh;
}

inline const UiStrings& GetUiStrings(UiLanguage configured) noexcept {
    return (ResolveUiLanguage(configured) == UiLanguage::EnUs) ? kEnUsStrings : kZhCnStrings;
}

} // namespace qiqi
