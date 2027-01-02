#include "saeot_shared.h"

#include <string>
#include <unordered_map>

namespace saeot::i18n {

void PopulateBuiltInChinese(std::unordered_map<std::string, std::wstring>& m) {
    m["app.name"]               = L"saeot (새옷)";
    m["app.title"]              = L"Saeot — macOS 字体渲染引擎";
    m["app.title.active"]       = L"Saeot [已启用 · %s]";
    m["app.title.inactive"]     = L"Saeot [已暂停 · Windows 默认]";
    m["app.title.stopped"]      = L"Saeot [引擎已停止]";
    m["lang.auto"]              = L"自动（跟随系统语言）";
    m["theme.auto"]             = L"跟随系统设置";
    m["theme.light"]            = L"浅色（Light）";
    m["theme.dark"]             = L"深色（Dark）";
    m["theme.short.light"]      = L"浅色";
    m["theme.short.dark"]       = L"深色";

    // Presets
    m["preset.classic_grayscale"] = L"macOS Classic Grayscale（默认 · 推荐）";
    m["preset.sequoia"]           = L"macOS Sequoia（均衡）";
    m["preset.light"]             = L"macOS Light（4K/HiDPI · 锐利）";
    m["preset.strong"]            = L"macOS Strong（1080p · 加粗）";
    m["preset.classic"]           = L"macOS Classic（Light LCD）";
    m["preset.custom"]            = L"自定义（Custom）";

    // Pixel modes
    m["pixel.grayscale"]        = L"灰度平滑（Grayscale · 推荐 · 无彩边）";
    m["pixel.rgb"]              = L"次像素 LCD（RGB）";
    m["pixel.bgr"]              = L"次像素 LCD（BGR）";
    m["pixel.aliased"]          = L"锐利点阵（Aliased 1-bit）";
    m["pixel.native"]           = L"Windows 原生（跳过渲染）";

    // Hinting
    m["hinting.none"]           = L"无（macOS 无微调 · 推荐）";
    m["hinting.light"]          = L"轻度（Light · 垂直网格对齐）";
    m["hinting.normal"]         = L"标准（Normal · 完整像素对齐）";

    // Subpixel positioning
    m["subpixel.1"]             = L"1px（整数像素对齐）";
    m["subpixel.2"]             = L"1/2px（2 档相位）";
    m["subpixel.4"]             = L"1/4px（macOS 默认推荐）";
    m["subpixel.8"]             = L"1/8px（超精细）";

    // LCD filter
    m["lcdfilter.light"]        = L"轻度（Light · 推荐 · 柔和）";
    m["lcdfilter.default"]      = L"标准（Default · 均衡 5 阶）";
    m["lcdfilter.none"]         = L"无（None · 原始次像素）";

    // Chromium CIG boost scope
    m["chromium_boost.off"]     = L"关闭（默认均衡）";
    m["chromium_boost.hanja"]   = L"仅汉字清晰增强";
    m["chromium_boost.all"]     = L"全部字符加粗（全局伽马）";

    // Update channels
    m["channel.release"]        = L"正式版（Release · 稳定）";
    m["channel.beta"]           = L"测试版（Beta · 预发布）";
    m["channel.short.release"]  = L"Release";
    m["channel.short.beta"]     = L"Beta";
    m["channel.kind.release"]   = L"正式版";
    m["channel.kind.beta"]      = L"测试版";

    // Tray tips & balloons
    m["tray.tip.active"]        = L"saeot ● 已启用（%s）| %s";
    m["tray.tip.inactive"]      = L"saeot ○ 已暂停 — Windows 默认字体";
    m["tray.tip.stopped"]       = L"saeot ⚠ 已停止 — 右键单击或双击打开设置";
    m["tray.priv.admin"]        = L"管理员";
    m["tray.priv.user"]         = L"标准用户";
    m["tray.priv.admin_full"]   = L"管理员（完整 UI）";
    m["tray.priv.user_short"]   = L"标准用户";

    m["app.toast.brand"]        = L"Saeot";
    m["balloon.active.title"]   = L"已启用";
    m["balloon.active.admin"]   = L"已以管理员权限在所有 Windows 11 界面中启用 macOS 字体渲染。";
    m["balloon.active.user"]    = L"当前以标准用户权限运行。如需覆盖 WinUI/UWP 及管理员权限应用，建议以管理员身份运行安装程序。";
    m["balloon.svc_fail.title"] = L"无法启动后台引擎";
    m["balloon.svc_fail.msg"]   = L"未能启动 saeot_svc.exe。请检查安装目录及权限设置。";
    m["balloon.off.title"]      = L"已暂停（Windows 默认）";
    m["balloon.off.msg"]        = L"已切换为 Windows 默认字体。可随时在设置窗口中重新开启。";
    m["balloon.kill.title"]     = L"紧急恢复完成";
    m["balloon.kill.msg"]       = L"已立即恢复为 Windows 默认字体。可随时在设置窗口中重新开启。";
    m["balloon.stop_all.title"] = L"已完全退出";
    m["balloon.stop_all.msg"]   = L"已停止后台引擎并关闭托盘图标，同时恢复为 Windows 默认字体。如需继续使用，请重新启动 saeot。";
    m["balloon.exit_tray.title"]= L"托盘图标已关闭";
    m["balloon.exit_tray.msg"]  = L"仅关闭了托盘图标，后台字体引擎仍在运行。重新启动 saeot 即可再次打开设置。";
    m["balloon.reset.title"]    = L"已恢复默认设置";
    m["balloon.reset.msg"]      = L"所有字体与像素渲染选项均已恢复为出厂默认值（macOS Classic Grayscale）。";
    m["balloon.saved.title"]    = L"设置已保存并应用";
    m["balloon.saved.msg"]      = L"渲染风格设置已保存并生效。建议重启已运行的应用或重启系统以使更改完全生效。";
    m["balloon.fontsub_saved.title"]   = L"字体替换设置已保存并应用";
    m["balloon.fontsub_saved.msg_on"]  = L"字体替换设置已应用（通用样式：%s，规则：%zu 条）。建议重启运行中的应用或重启系统以完全生效。";
    m["balloon.fontsub_saved.msg_on_v2"] = L"字体替换设置已应用（Windows UI：%s，通用样式：%s，字体组规则：%zu 条）。建议重启运行中的应用或重启系统以完全生效。";
    m["balloon.fontsub_saved.msg_on_v3"] = L"字体替换设置已应用（字体组规则：%s %zu 条，Windows UI：%s，通用样式：%s）。建议重启运行中的应用或重启系统以完全生效。";
    m["balloon.fontsub_saved.msg_off"] = L"字体替换已关闭。建议重启已运行的应用或重启系统，以完全恢复为默认字体。";
    m["balloon.fontsub_reboot.title"]  = L"建议重启系统";
    m["balloon.fontsub_reboot.msg"]    = L"旧版 Windows UI 系统字体设置（%s）已保存。由于 Windows 仅在开机时加载该配置，建议重启系统以完全生效。";
    m["balloon.fontsub_reboot.msg_restore"] = L"旧版 Windows UI 系统字体设置（%s）已恢复为默认值。建议重启系统以完全恢复原生字体。";
    m["balloon.ebdt_refreshed.title"] = L"EBDT 镜像缓存已刷新";
    m["balloon.ebdt_refreshed.msg"]   = L"已重新构建并验证 %zu/%zu 个已安装系统的 EBDT 字体镜像。";
    m["balloon.diag.title"]           = L"检测到兼容性问题";
    m["balloon.diag.msg"]             = L"“%s”记录了一次渲染/钩子失败（%s）。请在设置窗口的 [诊断与日志] 页面查看详情。";

    // Tray Menu (kept intentionally compact so popup menu stays narrow and sleek)
    m["menu.status.active"]     = L"● 已启用：%s";
    m["menu.status.inactive"]   = L"○ 已暂停（Windows 默认）";
    m["menu.status.stopped"]    = L"⚠ 引擎已停止";
    m["menu.toggle.off"]        = L"暂停 saeot";
    m["menu.toggle.on"]         = L"启用 saeot（macOS）";
    m["menu.open_settings"]     = L"设置";
    m["menu.update"]            = L"检查更新...";
    m["menu.update_avail"]      = L"升级（v%s）...";
    m["menu.install_release"]   = L"安装正式版（v%s）...";
    m["menu.diag"]              = L"诊断日志...";
    m["menu.diag_alert"]        = L"▲ 诊断问题（%zu 条）...";
    m["menu.terms"]             = L"用户条款...";
    m["menu.style"]             = L"渲染风格";
    m["menu.pixel"]             = L"像素模式";
    m["menu.reset"]             = L"恢复默认设置";
    m["menu.emergency"]         = L"紧急恢复（Ctrl+Alt+Shift+F12）";
    m["menu.stop_all"]          = L"完全退出 saeot";
    m["menu.exit_tray"]         = L"仅关闭托盘（保持引擎运行）";

    // GUI Control Panel
    m["gui.banner.active"]      = L"saeot macOS 字体渲染已启用";
    m["gui.banner.version"]     = L"v%s · Release";
    m["gui.banner.version_beta"]= L"v%s · Beta";
    m["gui.banner.inactive"]    = L"已暂停 — 当前使用 Windows 默认字体";
    m["gui.banner.stopped"]     = L"后台引擎未运行 — 请点击顶部的 [启动引擎并启用 saeot] 开始使用";
    m["gui.sub.active"]         = L"像素：%s   |   权限：%s   |   已生效应用：%ld 个";
    m["gui.sub.inactive"]       = L"引擎待命中（%s）   |   随时可 0.001 秒即时切换";
    m["gui.sub.stopped"]        = L"建议使用官方系统安装包或以管理员身份运行 'saeot_cli install'，以覆盖全部 Windows 11 界面（任务栏、WinUI、管理员应用）。";
    m["gui.install.verified"]   = L"安装来源：✓ 正在从正式安装路径运行（%s）";
    m["gui.install.svc_mismatch"] = L"安装来源：⚠ 后台引擎正在非安装路径运行（%s）— 正式安装路径：%s";
    m["gui.install.mismatch"]   = L"安装来源：⚠ 正在非安装路径运行（%s）— 正式安装路径：%s";
    m["gui.install.portable"]   = L"安装来源：○ 便携/未安装路径（%s）— 建议使用官方安装包安装";
    m["gui.preview.title"]      = L"saeot 实时预览（浅色 / 深色 + 像素选项）";
    m["gui.lbl.style"]          = L"渲染风格：";
    m["gui.lbl.pixel"]          = L"像素模式：";
    m["gui.lbl.hinting"]        = L"微调（像素对齐）：";
    m["gui.lbl.subpixel"]       = L"次像素定位：";
    m["gui.lbl.lcdfilter"]      = L"LCD 滤镜：";
    m["gui.lbl.language"]       = L"语言（Language）：";
    m["gui.lbl.theme"]          = L"界面主题：";
    m["gui.lbl.chromium_boost"] = L"Chromium 增强：";
    m["gui.lbl.update_channel"] = L"更新通道";
    m["gui.upd.channel_desc"]   = L"正式版（Release）通道仅安装最新稳定版（支持从测试版切回最新正式版）；测试版（Beta）通道将更新至正式版与测试版中的最高版本。";
    m["gui.chk.color_emoji"]    = L"启用彩色 Emoji";
    m["gui.chk.titlebar_emoji"] = L"旧版标题栏彩色 Emoji";
    m["gui.chk.ignore_ebdt"]    = L"忽略 EBDT 内嵌点阵（使用矢量轮廓）";
    m["gui.chk.auto_gdi_scaling"]      = L"清晰化 DPI 未感知旧版应用与安装程序（自动 GDI 缩放）";
    m["gui.chk.auto_gdi_scaling.desc"] = L"在启动不支持 DPI 感知的旧版 Win32 应用和安装程序（如 Inno Setup）时，自动将其提升为 Windows GDI Scaling 模式，以原生分辨率清晰渲染字体。若个别旧版应用出现排版错位，可关闭此项；更改仅对新启动的应用生效。";
    m["gui.chk.apply_to_tray"]  = L"同时应用于 saeot 设置窗口与托盘界面";
    m["gui.chk.trace_log"]      = L"记录完整追踪日志";
    m["gui.ebdt.btn_refresh"]   = L"刷新镜像";
    m["gui.ebdt.btn_status"]    = L"按字体查看镜像...";
    m["gui.ebdt.ind_valid_active"] = L"EBDT 镜像有效 · 已启用（%zu/%zu 已验证）— 按字体镜像选择生效中";
    m["gui.ebdt.ind_valid_hits"]   = L"EBDT 镜像有效 · 已启用（%zu/%zu 已验证 | Edge/Chrome 镜像命中 %lld 次）";
    m["gui.ebdt.ind_warn"]         = L"EBDT 镜像需要检查（%zu/%zu 有效）— 点击右侧按钮全部缓存";
    m["gui.ebdt.ind_standby"]      = L"EBDT 镜像待命中（%zu/%zu 已缓存）— 开启忽略 EBDT 后将自动按字体选用镜像";
    m["gui.ebdt.ind_empty"]        = L"未检测到已安装的 EBDT 内嵌点阵字体（0 个）";
    m["gui.ebdt.dlg_title"]        = L"saeot — 按字体 EBDT 镜像状态";
    m["gui.ebdt.dlg_hdr_active"]   = L"EBDT 镜像有效 · 已启用（正在使用各字体矢量轮廓镜像）";
    m["gui.ebdt.dlg_hdr_standby"]  = L"EBDT 镜像待命中（已关闭忽略 EBDT — 当前使用原始字体）";
    m["gui.ebdt.dlg_hdr_warn"]     = L"EBDT 镜像需要检查（部分镜像缺失或损坏）";
    m["gui.ebdt.dlg_hdr_empty"]    = L"系统中未检测到已安装的 EBDT 内嵌点阵字体";
    m["gui.ebdt.detail_fmt"]       = L"原始字体：%s\nEBDT 镜像：%s";
    m["gui.ebdt.dlg_meta"]         = L"已安装 EBDT 字体：%zu 个   |   已验证镜像：%zu/%zu 个   |   Edge/Chrome 镜像命中：%lld 次";
    m["gui.ebdt.dlg_subnote"]      = L"绝不修改 C:\\Windows\\Fonts 中的原始字体文件；已移除内嵌点阵的镜像缓存单独存放在专用目录中。";
    m["gui.ebdt.col_status"]       = L"状态";
    m["gui.ebdt.col_font"]         = L"原始字体";
    m["gui.ebdt.col_faces"]        = L"字面数";
    m["gui.ebdt.col_tables"]       = L"点阵表";
    m["gui.ebdt.col_mirror"]       = L"镜像缓存文件";
    m["gui.ebdt.col_verify"]       = L"验证状态";
    m["gui.ebdt.st_active"]        = L"● 已启用";
    m["gui.ebdt.st_standby"]       = L"○ 待命";
    m["gui.ebdt.st_invalid"]       = L"✗ 异常";
    m["gui.ebdt.ver_ok"]           = L"轮廓镜像正常";
    m["gui.ebdt.ver_fail"]         = L"缺失 / 需要重建";
    m["gui.ebdt.detail_hdr"]       = L"所选字体路径详情";
    m["gui.ebdt.detail_empty"]     = L"在上方列表中选择字体，即可查看其原始文件路径及移除 EBDT 后的镜像文件路径。";
    m["gui.ebdt.btn_open_dir"]     = L"打开镜像文件夹";
    m["gui.ebdt.btn_close"]        = L"关闭";
    m["gui.ebdt.row_active"]       = L"● [镜像有效 · 启用中]";
    m["gui.ebdt.row_standby"]      = L"○ [镜像已缓存 · 待命]";
    m["gui.ebdt.row_invalid"]      = L"✗ [镜像缺失/异常]";
    m["gui.diag.ind_ok"]           = kAppIsBetaBuild
        ? L"测试版（Beta）· 未检测到渲染失败 — 使用即视为同意测试版用户条款"
        : L"正式版（Release）· 未检测到渲染失败 — 使用即视为同意正式版用户条款";
    m["gui.diag.ind_alert"]        = L"检测到兼容性问题（%zu 条）· 最新：%s [%s] — 点击右侧查看诊断日志";
    m["gui.diag.btn_log"]          = L"诊断日志...";
    m["gui.diag.btn_terms"]        = L"用户条款...";
    m["gui.terms.badge_release"]   = L"正式版（Release）· v%s";
    m["gui.terms.badge_beta"]      = L"测试版（Beta）· v%s";
    m["gui.terms.sub_release"]     = L"适用于通过正式通道发布的稳定版本用户条款。";
    m["gui.terms.sub_beta"]        = L"适用于提前体验新功能与兼容性改进的预发布（develop）测试版用户条款。";
    m["gui.terms.btn_copy"]        = L"复制条款";
    m["gui.terms.btn_copied"]      = L"已复制 ✓";
    m["gui.terms.btn_ok"]          = L"确定";
    m["gui.upd.btn_check"]         = L"检查更新...";
    m["gui.upd.btn_avail"]         = L"升级（v%s）";
    m["gui.upd.btn_switch_short"]  = L"安装正式版（v%s）";
    m["gui.upd.ind_avail"]         = L"★ [%s 通道] 发现新版本：%s（%s）· 当前 v%s";
    m["gui.upd.ind_switch"]        = L"★ [%s 通道] 可切换至正式版 %s（%s）· 当前 v%s";
    m["gui.upd.ind_uptodate"]      = L"[%s 通道] 已是最新版本（v%s · 最新 %s）";
    m["gui.upd.ind_none"]          = L"[%s 通道] 暂无更新版本（当前 v%s）";
    m["gui.upd.ind_checking"]      = L"[%s 通道] 正在检查更新...（当前 v%s）";
    m["gui.upd.ind_err"]           = L"[%s 通道] 检查更新失败 — 重试";
    m["gui.upd.dlg_title"]         = L"saeot — 检查更新与升级";
    m["gui.upd.checking"]          = L"正在从 GitHub Releases 检查最新版本...";
    m["gui.upd.uptodate_hdr"]      = L"当前已是最新版本（%s 通道）";
    m["gui.upd.uptodate_sub"]      = L"已安装版本：v%s  |  最新发布：%s（%s）";
    m["gui.upd.uptodate_none_sub"] = L"已安装版本：v%s  |  所选通道暂无更高版本发布";
    m["gui.upd.avail_hdr"]         = L"发现新版本（%s 通道）：%s";
    m["gui.upd.avail_sub"]         = L"当前版本：v%s  →  新版本：%s（%s）  |  安装包：%.2f MB";
    m["gui.upd.switch_hdr"]        = L"可切换至最新稳定正式版（%s 通道）：%s";
    m["gui.upd.switch_sub"]        = L"当前测试版：v%s  →  最新正式版：%s（%s）  |  安装包：%.2f MB";
    m["gui.upd.err_hdr"]           = L"检查更新失败";
    m["gui.upd.downloading"]       = L"正在下载安装包...（%d%%）";
    m["gui.upd.verifying"]         = L"正在校验 SHA-256 完整性并启动升级...";
    m["gui.upd.launching"]         = L"已启动管理员安装程序。安装完成后将自动重启新版本。";
    m["gui.upd.already_running"]   = L"已有另一个 saeot 安装或升级任务正在进行，请等待完成后重试。";
    m["gui.upd.cooldown"]          = L"刚刚检查过更新，请稍后再试。";
    m["gui.upd.btn_upgrade"]       = L"立即升级";
    m["gui.upd.btn_install_release"] = L"安装正式版";
    m["gui.upd.btn_recheck"]       = L"重新检查";
    m["gui.upd.btn_release"]       = L"打开发布页面";
    m["gui.upd.btn_close"]         = L"关闭";
    m["gui.rst.dlg_title"]         = L"saeot — 升级完成 · 需要重启的进程";
    m["gui.rst.hdr_need"]          = L"已升级至 v%s — %zu 个进程需要重启";
    m["gui.rst.sub_need"]          = L"下方正在运行的应用仍加载着旧版钩子 DLL。重启这些应用即可生效新版本。";
    m["gui.rst.hdr_none"]          = L"已升级至 v%s — 无需重启任何进程";
    m["gui.rst.sub_none"]          = L"所有 saeot 组件均已运行在最新版本，之后新启动的应用也会立即使用新版本。";
    m["gui.rst.col_proc"]          = L"进程";
    m["gui.rst.col_pid"]           = L"PID";
    m["gui.rst.col_arch"]          = L"架构";
    m["gui.rst.col_title"]         = L"窗口标题";
    m["gui.rst.btn_copy"]          = L"复制列表";
    m["gui.rst.btn_refresh"]       = L"刷新";
    m["gui.rst.btn_close"]         = L"关闭";
    m["balloon.upd_avail.title"]   = L"发现 saeot 新版本";
    m["balloon.upd_avail.msg"]     = L"新版本 %s 已发布。可从托盘菜单或设置窗口直接升级。";
    m["balloon.upd_done.title"]    = L"saeot 升级完成";
    m["balloon.upd_done.msg"]      = L"已升级至 v%s。（需重启进程：%zu 个）";
    m["balloon.upd_done.msg_none"]    = L"已升级至 v%s。当前运行的应用均无需重启。";
    m["balloon.upd_done.msg_restart"] = L"已升级至 v%s。（%zu 个运行中的进程需要重启）";
    m["gui.diag.dlg_title"]        = L"saeot — 兼容性诊断与错误日志";
    m["gui.diag.dlg_banner_ok"]    = L"未检测到渲染或兼容性问题";
    m["gui.diag.dlg_banner_alert"] = L"检测到 %zu 条渲染/兼容性问题（显示最近 %zu 条）";
    m["gui.diag.dlg_sub_ok"]       = L"错误日志：%s   （发生问题时会自动写入此专用文件）";
    m["gui.diag.dlg_sub_alert"]    = L"错误日志：%s   |   点击下方任意记录即可查看通俗原因解释、错误码说明及建议措施。";
    m["gui.diag.col_time"]         = L"时间";
    m["gui.diag.col_level"]        = L"级别";
    m["gui.diag.col_proc"]         = L"进程";
    m["gui.diag.col_event"]        = L"阶段 / 事件";
    m["gui.diag.col_code"]         = L"错误码";
    m["gui.diag.col_summary"]      = L"简要说明";
    m["gui.diag.detail_hdr"]       = L"所选错误详细解读与建议措施";
    m["gui.diag.detail_empty"]     = L"当前未记录任何兼容性错误或渲染失败。";
    m["gui.diag.btn_expand"]       = L"展开详情";
    m["gui.diag.btn_restore"]      = L"恢复分栏";
    m["gui.diag.btn_layout_side"]  = L"左右分栏";
    m["gui.diag.btn_layout_stack"] = L"上下分栏";
    m["gui.diag.tip_splitter"]     = L"拖动可调整详情区域大小（双击恢复默认比例）";
    m["gui.diag.tip_expand"]       = L"展开说明区域以全视图浏览";
    m["gui.diag.tip_restore"]      = L"恢复日志列表与说明的分栏视图";
    m["gui.diag.tip_layout_side"]  = L"将日志列表与说明左右并排显示";
    m["gui.diag.tip_layout_stack"] = L"将日志列表与说明上下排列显示";
    m["gui.diag.btn_open_err"]     = L"打开错误日志";
    m["gui.diag.btn_open_dir"]     = L"打开日志目录";
    m["gui.diag.btn_copy"]         = L"复制所选项";
    m["gui.diag.btn_copied"]       = L"已复制 ✓";
    m["gui.diag.btn_clear"]        = L"清空日志";
    m["gui.diag.btn_refresh"]      = L"刷新";
    m["gui.diag.btn_close"]        = L"关闭";
    m["gui.diag.sec_cause"]        = L"[通俗原因说明]";
    m["gui.diag.sec_code"]         = L"[错误码解读]";
    m["gui.diag.sec_action"]       = L"[建议操作]";
    m["gui.diag.sec_tech"]         = L"[技术详情（供开发者 / AI 分析）]";
    m["gui.diag.dlg_empty"]        = L"当前未记录任何渲染或兼容性失败事件。";
    m["gui.diag.dlg_hdr"]          = L"共检测到 %zu 条渲染/兼容性失败记录（显示最近 %zu 条）。\n错误日志文件：%s\n\n";
    m["gui.diag.dlg_actions"]      = L"";
    m["terms.release.title"]       = L"saeot 正式版 — 用户条款";
    m["terms.release.body"]        =
        L"[saeot 正式版 — 用户条款]\n\n"
        L"1. 正式版说明与工作原理\n"
        L"   saeot 正式版（Release）是经过稳定性验证的 Windows 11 发行版本，旨在提供基于 FreeType 的 macOS 风格字体渲染与全彩 Emoji。\n"
        L"   本软件绝不修改系统字体文件（C:\\Windows\\Fonts），而是通过运行时 API 钩子及无损 EBDT 镜像缓存（%ProgramData%\\saeot\\ebdt_cache）工作。\n\n"
        L"2. 兼容性范围与注意事项\n"
        L"   saeot 自动排除内核、安全软件、反作弊程序及受保护的系统进程，致力于在常规 Windows 11 应用程序中稳定运行。\n"
        L"   但受操作系统更新、显卡驱动变更、第三方安全软件或特殊自定义渲染器影响，部分应用偶尔可能出现渲染异常或兼容问题；您可随时在设置中将特定应用加入排除列表。\n\n"
        L"3. 本地诊断日志（默认仅记录错误）\n"
        L"   为协助排查兼容性问题，发生钩子或渲染错误时，程序会在本地 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl（权限受限时为 %LOCALAPPDATA%\\saeot\\logs\\）记录进程名称、可执行文件路径、架构及错误码等技术诊断信息。\n"
        L"   完整追踪日志（saeot_diag.jsonl）默认关闭，需在设置中手动启用。所有日志 100% 仅保存在本地电脑中，绝不会自动上传至外部服务器，您可随时查看或清空（'saeot_cli logs clear'）。\n\n"
        L"4. 即时恢复与免责声明\n"
        L"   如遇异常，可通过快捷键 Ctrl+Alt+Shift+F12、执行 'saeot_cli stop' 或 'saeot_cli uninstall'，或进入 Windows 安全模式，立即恢复 Windows 11 原生字体渲染。\n"
        L"   本开源软件（MIT License）按“现状（AS-IS）”提供，不附带任何明示或暗示担保；因使用本软件引发的程序故障或数据丢失，开发者不承担法律责任。\n\n"
        L"5. 更新通道与默示同意\n"
        L"   正式版默认仅追踪稳定版通道（release）更新，您可随时在设置或 CLI 中切换至测试版通道（beta）。\n"
        L"   安装、运行或使用本软件即视为您已阅读并同意上述全部条款（工作原理、兼容性说明、本地错误日志及免责声明）。如不同意，请停止使用并卸载（'saeot_cli uninstall'）。";
    m["terms.beta.title"]          = L"saeot 测试版 — 用户条款";
    m["terms.beta.body"]           =
        L"[saeot 测试版 — 用户条款]\n\n"
        L"1. 测试版（预发布）说明\n"
        L"   saeot 测试版（Beta / develop 通道）是用于提前验证下一正式版新功能与兼容性改进的预发布测试构建。\n"
        L"   与正式版不同，其功能、默认设置及行为可能随时调整，且可能包含尚未完善或未经充分验证的改动。\n\n"
        L"2. 更高的兼容性与稳定性风险提示\n"
        L"   相比正式版，测试版更有可能出现应用启动失败、崩溃闪退、标题栏或界面错位、字体渲染回归等问题。\n"
        L"   对于关键生产环境或对稳定性要求严格的系统，建议继续使用稳定正式版（release 通道）。\n\n"
        L"3. 本地诊断日志与问题反馈\n"
        L"   为帮助在测试期间快速定位和修复问题，发生钩子或渲染失败时，技术元数据（进程名、路径、架构、错误码等）将写入本地 %ProgramData%\\saeot\\logs\\saeot_errors.jsonl（权限受限时为 %LOCALAPPDATA%\\saeot\\logs\\）。\n"
        L"   所有日志 100% 仅保存在本地，绝不会自动发送至任何外部服务器。您可随时查看、复制或清空日志（'saeot_cli logs clear'），并在反馈问题时自行选择附加。\n\n"
        L"4. 即时恢复与免责声明\n"
        L"   如遇异常，可通过快捷键 Ctrl+Alt+Shift+F12、执行 'saeot_cli stop'、重新安装稳定正式版或进入 Windows 安全模式，立即恢复 Windows 原生字体渲染。\n"
        L"   本测试版按“现状（AS-IS）”提供，不附带任何担保；测试期间因程序异常、系统不稳定或数据丢失造成的后果，开发者不承担法律责任。\n\n"
        L"5. 默示同意\n"
        L"   安装、运行、使用本测试版，或将更新通道切换至 beta 进行升级，即视为您已同意上述全部条款（预发布性质、较高兼容风险、本地诊断日志及免责声明）。\n"
        L"   如不同意，请立即停止使用测试版并切换回正式版或卸载（'saeot_cli uninstall'）。";
    m["terms.title"]               = kAppIsBetaBuild ? m["terms.beta.title"] : m["terms.release.title"];
    m["terms.body"]                = kAppIsBetaBuild ? m["terms.beta.body"]  : m["terms.release.body"];
    m["gui.sld.stem"]           = L"笔画加粗（Stem）：%.2f";
    m["gui.sld.gamma"]          = L"伽马（Gamma）：%.2f";
    m["gui.sld.contrast"]       = L"浅色对比度：%.2f";
    m["gui.sld.dark_contrast"]  = L"深色对比度：%.2f";
    m["gui.nav.rendering"]      = L"字体渲染";
    m["gui.nav.fontsub"]        = L"字体替换";
    m["gui.nav.macinput"]       = L"macOS 键盘输入";
    m["gui.nav.macinput.exp_short"] = L"实验";
    m["gui.nav.macinput.tip"]   = L"macOS 键盘输入支持";
    m["gui.nav.ebdt"]           = L"EBDT 镜像缓存";
    m["gui.nav.diag"]           = L"诊断与日志";
    m["gui.nav.updates"]        = L"更新";
    m["gui.nav.updates_tip_avail"] = L"发现新版本 %s — 点击查看并升级";
    m["gui.nav.general"]        = L"常规";
    m["gui.sec.preview"]        = L"实时预览";
    m["gui.sec.rendering"]      = L"渲染配置";
    m["gui.sec.tuning"]         = L"微调";
    m["gui.page.rendering.desc"]= L"配置 macOS 风格 FreeType 字体渲染、实时预览、彩色表情及 NFD 显示选项。";
    m["gui.page.fontsub.desc"]  = L"按优先级在字体组规则、Windows UI 系统字体与通用样式代表字体之间进行替换。";
    m["gui.page.diag.desc"]     = L"查看 saeot 运行状态、渲染与注入错误日志、实时性能及字体与图标缓存。";
    m["gui.page.general.desc"]  = L"管理显示语言、界面主题、更新检查、开发者信息及用户条款。";
    m["gui.preview.font_default"]= L"默认字体 (Malgun Gothic)";
    m["gui.preview.font_lbl"]   = L"字体";
    m["gui.preview.size_lbl"]   = L"字号";
    m["gui.preview.bold_tip"]   = L"粗体 (Bold)";
    m["gui.preview.italic_tip"] = L"斜体 (Italic)";
    m["gui.preview.underline_tip"] = L"下划线 (Underline)";
    m["gui.preview.strike_tip"] = L"删除线 (Strikethrough)";
    m["gui.preview.reset_text"] = L"恢复默认文本";
    m["gui.preview.edit_ph"]    = L"直接输入或编辑预览文本...";
    m["gui.card.toggle_tip"]    = L"折叠 / 展开此区域";
    m["gui.diag.tab.unhint"]    = L"无微调缓存";
    m["gui.diag.tab.symbols"]   = L"符号字体缓存";
    m["gui.diag.tab.other_cache"] = L"其他缓存";
    m["gui.cache.banner.unhint_title"]  = L"无微调 (Unhinted) 镜像字体缓存";
    m["gui.cache.banner.unhint_desc"]   = L"为 DirectWrite 无微调渲染生成的只读 GASP 规范化镜像字体缓存。";
    m["gui.cache.banner.symbols_title"] = L"符号增强 (SaeotSymbols) 字体缓存";
    m["gui.cache.banner.symbols_desc"]  = L"内置 macOS 特殊符号 (·⌘·⌥) 与单格等宽字形的用户级镜像字体缓存。";
    m["gui.cache.banner.other_title"]   = L"图标 · 运行时字体 · 更新缓存";
    m["gui.cache.banner.other_desc"]    = L"生成的 Windows Shell 图标叠加 (.ico)、运行时字体及更新元数据缓存。";
    m["gui.cache.summary_fmt"]  = L"%zu 个文件 · 总计 %s · 路径：%s";
    m["gui.cache.btn.refresh"]  = L"刷新";
    m["gui.cache.btn.open_dir"] = L"打开缓存目录";
    m["gui.cache.btn.clear"]    = L"清理未使用缓存";
    m["gui.cache.col.category"] = L"类型";
    m["gui.cache.col.name"]     = L"文件名";
    m["gui.cache.col.size"]     = L"大小";
    m["gui.cache.col.modified"] = L"修改时间";
    m["gui.cache.col.path"]     = L"完整路径";
    m["gui.cache.empty"]        = L"当前没有缓存文件。";
    m["gui.cache.cleared_fmt"]  = L"已清理 %zu 个缓存文件（正在使用的文件已安全跳过）。";

    // Per-app independent Subpixel/Grayscale antialiasing manager
    m["gui.sec.app_aa"]              = L"应用内置抗锯齿设置（切换为灰度）";
    m["gui.app_aa.desc"]             = L"自动检测已安装的内置 Subpixel/Grayscale 抗锯齿选项的应用（JetBrains IDE、Android Studio、Windows Terminal、Sublime Text、Firefox、Thunderbird、PuTTY），查看当前模式并一键切换为灰度（Grayscale）。";
    m["gui.app_aa.summary_fmt"]      = L"已检测: %zu 个应用 · 灰度 %zu/%zu";
    m["gui.app_aa.btn_all_gray"]     = L"全部切换为 Grayscale";
    m["gui.app_aa.btn_all_revert"]   = L"全部恢复默认";
    m["gui.app_aa.btn_refresh"]      = L"重新扫描";
    m["gui.app_aa.btn_to_gray"]      = L"切换为 Grayscale";
    m["gui.app_aa.btn_revert"]       = L"恢复默认";
    m["gui.app_aa.mode_gray"]        = L"Grayscale（灰度）";
    m["gui.app_aa.mode_subpixel"]    = L"Subpixel（次像素）";
    m["gui.app_aa.mode_subpixel_def"]= L"Subpixel（默认）";
    m["gui.app_aa.mode_aliased"]     = L"关闭抗锯齿";
    m["gui.app_aa.mode_mixed"]       = L"混合（部分次像素）";
    m["gui.app_aa.empty"]            = L"未检测到具有独立抗锯齿设置的受支持应用。（支持：JetBrains IDE · Android Studio · Windows Terminal · Sublime Text · Firefox · Thunderbird · PuTTY）";
    m["gui.app_aa.hint_instant"]     = L"即时生效";
    m["gui.app_aa.hint_restart"]     = L"重启应用后生效";
    m["gui.app_aa.fb_switched_one"]  = L"✓ 已将 %s 的抗锯齿设置切换为 Grayscale。";
    m["gui.app_aa.fb_reverted_one"]  = L"✓ 已将 %s 的抗锯齿设置恢复为默认。";
    m["gui.app_aa.fb_switched_all"]  = L"✓ 已将 %d 个应用切换为 Grayscale（%s）。";
    m["gui.app_aa.fb_reverted_all"]  = L"✓ 已将 %d 个应用恢复为默认（%s）。";
    m["gui.app_aa.fb_none_needed"]   = L"所有已检测应用均已处于该状态。";
    m["gui.app_aa.fb_err"]           = L"⚠ 更新设置失败: %s";
    m["gui.app_aa.footnote"]         = L"※ Windows Terminal 和 Sublime Text 即时生效；JetBrains IDE、Firefox 等需重启应用后生效。（建议关闭正在运行的 JetBrains IDE 后再应用，以免退出时覆盖 ui.lnf.xml。）";
    m["gui.sec.features"]       = L"Emoji · 点阵字体 · 旧版 DPI 选项";
    m["gui.sec.appearance"]     = L"语言与主题";
    m["gui.status.active_short"]  = L"运行中";
    m["gui.status.paused_short"]  = L"已暂停";
    m["gui.status.stopped_short"] = L"已停止";
    m["gui.status.switching_short"] = L"切换中...";
    m["gui.priv.admin_badge"]     = L"管理员";
    m["gui.priv.user_badge"]      = L"标准权限";
    m["gui.priv.admin_tip"]       = L"当前正以管理员权限运行。";
    m["gui.priv.user_tip"]        = L"当前以标准用户权限运行，部分系统功能与更新可能受限。";
    m["gui.toggle.on"]            = L"开启";
    m["gui.toggle.off"]           = L"关闭";
    m["gui.tuning.subtitle"]            = L"解锁编辑模式并调整滑块后，请点击底部的 [保存并应用] 使更改生效。大多数用户建议直接使用上方的“渲染风格”预设。";
    m["gui.tuning.btn_edit"]            = L"编辑";
    m["gui.tuning.btn_lock"]            = L"锁定";
    m["gui.tuning.lock_notice_locked"]  = L"为防止误操作调出不合适的参数，光学微调默认处于锁定状态。如需手动调整，请点击上方的 [编辑] 按钮（关闭设置窗口后会自动重新锁定）。";
    m["gui.tuning.lock_notice_unlocked"]= L"光学微调编辑已解锁。拖动滑块会立即反映在上方实时预览中；为避免意外修改，关闭设置窗口后会自动重新锁定。";
    m["gui.tuning.stem.title"]          = L"笔画加粗补偿（字形粗细）";
    m["gui.tuning.stem.desc"]           = L"对小字号的细笔画进行光学微幅加粗，呈现类似 macOS 的扎实观感与清晰度。数值越高字形越饱满厚重；设为 0 则保留原始轮廓粗细。（推荐：0.30 ~ 0.60）";
    m["gui.tuning.gamma.title"]         = L"伽马曲线（边缘平滑度）";
    m["gui.tuning.gamma.desc"]          = L"控制字形边缘像素的亮度混合（Alpha 混合）曲线。数值越高，笔画越柔和饱满，更具 macOS 质感；数值越低则边缘更轻盈锐利。（macOS 标准：1.80）";
    m["gui.tuning.contrast.title"]      = L"浅色模式文字对比度（亮背景）";
    m["gui.tuning.contrast.desc"]       = L"增强浅色或白色背景上深色文字的墨色浓度与边缘清晰度。若浅色模式下文字显得偏淡发虚，可适当提高此值。（推荐：1.25 ~ 1.55）";
    m["gui.tuning.dark_contrast.title"] = L"深色模式文字对比度（暗背景）";
    m["gui.tuning.dark_contrast.desc"]  = L"平衡深色或黑色背景上浅色文字的亮度并抑制发光溢色。若深色模式下文字显得过粗或刺眼，可适当调低此值。（推荐：1.00 ~ 1.20）";
    m["gui.btn.turn_off"]       = L"暂停 saeot（Windows 默认）";
    m["gui.btn.turn_on"]        = L"启用 saeot（macOS 字体）";
    m["gui.btn.start_on"]       = L"启动引擎并启用 saeot";
    m["gui.btn.turn_off_short"] = L"暂停";
    m["gui.btn.turn_on_short"]  = L"启用";
    m["gui.btn.start_on_short"] = L"启动";
    m["gui.toggle.switch_active_tip"]  = L"saeot 运行中 — 点击暂停（Windows 默认）";
    m["gui.toggle.switch_paused_tip"]  = L"saeot 已暂停 — 点击启用（macOS 字体）";
    m["gui.toggle.switch_stopped_tip"] = L"引擎已停止 — 点击启动引擎并启用 saeot";
    m["gui.toggle.switch_busy_tip"]    = L"正在切换 saeot 状态...";
    m["gui.reboot.title_badge"]        = L"建议重启系统";
    m["gui.reboot.nav_pill"]           = L"建议重启";
    m["gui.reboot.badge_tip"]          = L"建议重启系统以完整应用旧版 Windows UI 字体更改。点击前往“字体替换”标签页。";
    m["gui.upd.homepage_hdr"]          = L"官方网站";
    m["gui.upd.homepage_desc"]         = L"在 saeot 官方网站浏览功能介绍、下载指南、常见问题与故障排除说明。";
    m["gui.upd.btn_homepage"]          = L"打开官方网站";
    m["gui.btn.turning_off"]    = L"正在暂停...";
    m["gui.btn.turning_on"]     = L"正在启用...";
    m["gui.btn.apply"]          = L"保存并应用";
    m["gui.btn.reset"]          = L"恢复默认设置";
    m["gui.btn.revert"]         = L"紧急恢复";
    m["gui.footer"]             = L"紧急恢复：Ctrl+Alt+Shift+F12  |  托盘（옷）：超清晰单色（启用）· ClearType 彩边（暂停）· 琥珀色 !（已停止）  |  设置自动保存";
    m["gui.rendering.restart_notice"]    = L"更改渲染风格后，建议重启已运行的应用或重启系统以使效果完全生效。";

    // Font Substitution Page
    m["gui.fontsub.restart_notice"]      = L"应用字体替换后，建议重启已运行的应用或重启系统以使效果完全生效。";
    m["gui.fontsub.tab.rules"]           = L"字体组替换规则";
    m["gui.fontsub.tab.winui"]           = L"Windows UI 系统字体";
    m["gui.fontsub.tab.common"]          = L"通用样式代表字体";
    m["gui.fontsub.priority.title"]      = L"字体替换应用优先级";
    m["gui.fontsub.priority.tier1"]      = L"第 1 优先级（最高）：字体组替换规则";
    m["gui.fontsub.priority.tier2"]      = L"第 2 优先级：Windows UI 系统字体";
    m["gui.fontsub.priority.tier3"]      = L"第 3 优先级：通用样式代表字体";
    m["gui.fontsub.priority.desc"]       = L"下方标签页按替换优先级由高到低排列。字体组替换规则始终具有最高优先级，其次是 Windows UI 系统字体，最后是通用样式代表字体。当低优先级项与高优先级规则冲突或被重定向时，将以高优先级为准，并在对应项下方显示调整原因。";
    m["gui.fontsub.winui.preview.title"] = L"Windows UI 组件实时预览";
    m["gui.fontsub.winui.preview.desc"]  = L"在下方为各 Microsoft Windows UI 组件指定字体后，可即时预览标题栏、工具窗口、菜单、对话框、状态栏、提示框及桌面图标按优先级解析后的最终字体效果。";
    m["gui.fontsub.winui.preview.click_hint"]       = L"点击预览中的任意 UI 区域，即可直接跳转并聚焦到下方对应的字体设置卡片。";
    m["gui.fontsub.winui.preview.click_region_tip"] = L"点击跳转到 [%s] 设置";
    m["gui.fontsub.winui.preview.caption"]     = L"saeot — 文档.txt";
    m["gui.fontsub.winui.preview.menu_bar"]    = L"文件(F)    编辑(E)    查看(V)    帮助(H)";
    m["gui.fontsub.winui.preview.menu_item1"]  = L"新建文件      Ctrl+N";
    m["gui.fontsub.winui.preview.menu_item2"]  = L"保存(S)       Ctrl+S";
    m["gui.fontsub.winui.preview.menu_item3"]  = L"退出(X)";
    m["gui.fontsub.winui.preview.sysui_hdr"]   = L"Windows 系统默认界面 · 现代应用";
    m["gui.fontsub.winui.preview.sysui_body"]  = L"用于文件资源管理器、设置及 WinUI 应用正文与按钮的默认界面字体。";
    m["gui.fontsub.winui.preview.sysui_btn"]   = L"应用设置";
    m["gui.fontsub.winui.preview.smcap"]       = L"工具窗口 · 属性";
    m["gui.fontsub.winui.preview.smcap_body"]  = L"浮动工具调板面板";
    m["gui.fontsub.winui.preview.msg_title"]   = L"消息框 · 对话框";
    m["gui.fontsub.winui.preview.msg_body"]    = L"是否保存您所做的更改？";
    m["gui.fontsub.winui.preview.msg_ok"]      = L"确定";
    m["gui.fontsub.winui.preview.msg_cancel"]  = L"取消";
    m["gui.fontsub.winui.preview.status"]      = L"就绪 · 第 12 行，第 8 列 · UTF-8";
    m["gui.fontsub.winui.preview.tooltip"]     = L"工具提示：悬停帮助文本预览";
    m["gui.fontsub.winui.preview.desktop_hdr"] = L"桌面与资源管理器图标";
    m["gui.fontsub.winui.preview.icon1"]       = L"我的文档";
    m["gui.fontsub.winui.preview.icon2"]       = L"报告.pdf";
    m["gui.fontsub.winui.preview.icon3"]       = L"saeot";
    m["gui.fontsub.winui.preview.badge_default"]      = L"系统默认";
    m["gui.fontsub.winui.preview.badge_uninstalled"]  = L"未注册（默认）";
    m["gui.fontsub.winui.preview.badge_adjusted"]     = L"已调整 → %s";
    m["gui.fontsub.winui.preview.badge_common"]       = L"通用：%s";
    m["gui.fontsub.winui.title"]         = L"Windows UI 系统字体设置（第 2 优先级）";
    m["gui.fontsub.winui.desc"]          = L"按照 Microsoft Windows UI 设计规范为各组件指定字体。留空或指定系统未注册的字体时，将回退为 Windows 系统默认字体。";
    m["gui.fontsub.winui.csd.title"]     = L"自绘客户端区域 (CSD) 应用说明";
    m["gui.fontsub.winui.csd.body"]      = L"Chrome、Edge、Firefox 等标签栏集成浏览器，VS Code、Discord、Notion 等 Electron/WebView2 应用，Visual Studio、JetBrains IDE、Office/Adobe 以及部分 WinUI 应用使用自绘客户端区域 (CSD) 渲染标题栏与界面，而非 Windows 原生窗口框架。由于这些程序遵循各自的字体、字号与布局策略，此处的设置可能仅部分生效，或与预期显示效果不同。";
    m["gui.fontsub.winui.enable"]        = L"启用 Windows UI 系统字体替换";
    m["gui.fontsub.winui.comp.system"]       = L"系统默认界面 · 现代应用（System UI）";
    m["gui.fontsub.winui.comp.system.sub"]   = L"Segoe UI · Segoe UI Variable — WinUI、资源管理器、设置及常规界面";
    m["gui.fontsub.winui.comp.caption"]      = L"窗口标题栏（Window Caption）";
    m["gui.fontsub.winui.comp.caption.sub"]  = L"NONCLIENTMETRICS.lfCaptionFont · TMT_CAPTIONFONT · 旧版窗口标题";
    m["gui.fontsub.winui.comp.smcaption"]    = L"小标题栏 · 工具窗口（Small Caption）";
    m["gui.fontsub.winui.comp.smcaption.sub"]= L"NONCLIENTMETRICS.lfSmCaptionFont · TMT_SMALLCAPTIONFONT · 浮动工具窗";
    m["gui.fontsub.winui.comp.menu"]         = L"菜单栏与右键菜单（Menu）";
    m["gui.fontsub.winui.comp.menu.sub"]     = L"NONCLIENTMETRICS.lfMenuFont · TMT_MENUFONT · 菜单栏及上下文菜单";
    m["gui.fontsub.winui.comp.message"]      = L"消息框与对话框正文（Message Box）";
    m["gui.fontsub.winui.comp.message.sub"]  = L"NONCLIENTMETRICS.lfMessageFont · TMT_MSGBOXFONT · MS Shell Dlg";
    m["gui.fontsub.winui.comp.status"]       = L"状态栏与工具提示（Status & Tooltip）";
    m["gui.fontsub.winui.comp.status.sub"]   = L"NONCLIENTMETRICS.lfStatusFont · TMT_STATUSFONT · Segoe UI Variable Small";
    m["gui.fontsub.winui.comp.icon"]         = L"桌面与资源管理器图标（Icon Title）";
    m["gui.fontsub.winui.comp.icon.sub"]     = L"SPI_GETICONTITLELOGFONT · TMT_ICONTITLEFONT · 图标名称";
    m["gui.fontsub.winui.size.label"]           = L"字体大小";
    m["gui.fontsub.winui.size.default_opt"]     = L"系统默认 (%d pt)";
    m["gui.fontsub.winui.size.reset_btn"]       = L"默认大小";
    m["gui.fontsub.winui.size.badge_default"]   = L"默认 %d pt";
    m["gui.fontsub.winui.size.badge_custom"]    = L"字号 %d pt";
    m["gui.fontsub.winui.size.current_default"] = L"当前字号: %d pt（系统默认）";
    m["gui.fontsub.winui.size.current_custom"]  = L"已指定字号: %d pt（默认 %d pt）";
    m["gui.fontsub.adj.target_redirected"]      = L"优先级调整：所选的“%s”命中第 1 优先级 [字体组替换规则 #%zu]（→“%s”），最终将应用“%s”。";
    m["gui.fontsub.adj.target_cleared"]         = L"优先级调整：所选的“%s”命中第 1 优先级 [字体组替换规则 #%zu]（目标未指定/未注册），因此保持系统默认字体。";
    m["gui.fontsub.adj.target_blocked_cycle"]   = L"已拦截无限循环：所选的“%s”命中存在循环冲突的第 1 优先级 [字体组替换规则 #%zu]（%s），为防止渲染死循环已忽略此项并保持系统默认字体。";
    m["gui.fontsub.adj.sys_source_override"]    = L"优先级调整：此组件的原生系统字体“%s”直接命中第 1 优先级 [字体组替换规则 #%zu]（“%s”），将优先于您指定的“%s”生效。";
    m["gui.fontsub.adj.style_partial_custom"]   = L"优先级调整：该样式下的“%s”将优先遵循第 1 优先级 [字体组替换规则 #%zu]（“%s”）；同样式中的其余字体继续使用此处指定的代表字体。";
    m["gui.fontsub.adj.style_overridden_winui"] = L"优先级调整：在 Windows UI 区域（%s）中，第 2 优先级 [Windows UI 系统字体] 将优先于此第 3 优先级 [通用样式代表字体] 生效。";
    m["gui.fontsub.cycle.banner_title"]         = L"检测到 %zu 处字体替换循环冲突 — 渲染时将自动忽略冲突目标";
    m["gui.fontsub.cycle.banner_desc"]          = L"检测到某些替换目标字体又出现在其他规则的源字体组中，从而构成循环引用。为防止渲染时发生无限循环，相关替换目标将自动被忽略并保持系统默认字体。";
    m["gui.fontsub.cycle.target_blocked_hint"]  = L"检测到循环替换 — 渲染时将忽略此目标字体（保持原始/系统默认字体）。";
    m["gui.fontsub.cycle.self_warn"]            = L"已拦截自引用循环：目标字体“%s”与本规则中的源字体相同（%s）。除非至少为一个主要字符区域指定了其他字体，否则渲染时将自动拦截该项并保持系统默认字体。";
    m["gui.fontsub.cycle.rule_warn"]            = L"已拦截循环冲突（%s）：目标字体“%s”链接至另一条规则的源字体组并形成闭环（%s）。为防止无限循环，渲染时将忽略该目标字体。";
    m["gui.fontsub.cycle.leads_warn"]           = L"已拦截（指向循环链 · %s）：目标字体“%s”会进入存在循环冲突的规则链（%s）。为防止无限循环，渲染时将忽略该目标字体。";
    m["gui.fontsub.cycle.chain_notice"]         = L"链式替换提示（%s）：目标字体“%s”同时也是另一条规则的源字体（%s）。当前可正常终止于最终字体，但若回指到先前的字体将触发循环拦截。";
    m["gui.fontsub.cycle.region_self_warn"]     = L"已拦截循环回退：补充字体“%s”与本规则的目标字体相同（%s），渲染时将忽略该补充值。";
    m["gui.fontsub.cycle.region_source_warn"]   = L"已拦截循环回退：指定的主要字符区域字体“%s”已在本规则的源字体组中（%s），渲染时将忽略该设置。";
    m["gui.fontsub.cycle.region_cycle_warn"]    = L"已拦截循环回退（%s）：补充字体“%s”与其他替换规则形成循环（%s），渲染时将忽略该补充值。";
    m["gui.fontsub.cycle.region_cycle_cross_warn"] = L"已拦截循环回退：补充字体“%s”与其他替换设置形成循环（%s），渲染时将忽略该补充值。";
    m["gui.fontsub.cycle.cross_tier_warn"]      = L"已拦截循环冲突：指定的“%s”与其他替换设置构成循环（%s）。为防止无限循环，渲染时将忽略该设置并回退到系统默认字体。";
    m["gui.fontsub.cycle.source_blocked_hint"]  = L"循环替换起点字体 — 渲染时不执行替换，直接使用系统默认字体渲染。";
    m["gui.fontsub.cycle.slot_blocked_hint"]    = L"检测到循环替换 — 渲染时将忽略此目标字体并回退到系统默认字体。";
    m["gui.fontsub.gasp.missing_warn"]          = L"缺少 GDI 平滑（gasp）表：此字体未包含 gasp 表。已注入 saeot 的应用可正常平滑渲染，但在排除列表、沙盒等未注入钩子的 GDI 窗口中，文字可能会显示为锯齿状（1 位单色）。";
    m["gui.fontsub.gasp.no_ui_gray_warn"]       = L"UI 字号未启用 GDI 灰度平滑（gasp）：此字体在常规 UI 字号（9–17px）下禁用了 GDI 灰度抗锯齿。已注入 saeot 的应用可正常平滑渲染，但在排除列表、沙盒等未注入钩子的 GDI 窗口中，文字可能会显示为锯齿状（1 位单色）。";
    m["gui.fontsub.common.title"]        = L"通用样式代表字体（第 3 优先级）";
    m["gui.fontsub.common.desc"]         = L"类似网页浏览器设置，可为 Sans-serif（无衬线）、Serif（衬线）与 Fixed-width（等宽）指定系统级代表字体。留空或未注册的字体将遵循系统默认设置。";
    m["gui.fontsub.common.enable"]       = L"启用通用样式字体替换";
    m["gui.fontsub.common.sans"]         = L"Sans-serif（黑体 / 无衬线）";
    m["gui.fontsub.common.serif"]        = L"Serif（宋体 / 衬线）";
    m["gui.fontsub.common.mono"]         = L"Fixed-width（等宽 / 代码）";
    m["gui.fontsub.rules.title"]         = L"字体组替换规则（第 1 优先级 · 最高）";
    m["gui.fontsub.rules.desc"]          = L"将一个或多个源字体映射为单一目标替换字体。此项在所有替换方式中优先级最高；若目标字体为空或未注册，则对应源字体保持系统默认设置。";
    m["gui.fontsub.rules.enable"]        = L"启用字体组替换规则";
    m["gui.fontsub.rules.add_row"]       = L"+ 添加规则";
    m["gui.fontsub.rules.empty"]         = L"尚未添加自定义字体替换规则。请点击右上角的 [+ 添加规则] 按钮创建新规则。";
    m["gui.fontsub.row.sources"]         = L"源字体组";
    m["gui.fontsub.row.target"]          = L"目标替换字体";
    m["gui.fontsub.row.sources_empty"]   = L"点击 + 添加需要替换的源字体。";
    m["gui.fontsub.row.target_empty"]    = L"点击 + 选择目标替换字体。";
    m["gui.fontsub.row.delete_tip"]      = L"删除此规则行";
    m["gui.fontsub.chip.add_tip"]        = L"添加字体";
    m["gui.fontsub.chip.edit_tip"]       = L"单击或按 Enter 编辑 · 点击 × 或按 Delete 移除";
    m["gui.fontsub.chip.remove_tip"]     = L"移除（Delete）";
    m["gui.fontsub.input_placeholder"]   = L"输入或选择字体名称...";
    m["gui.fontsub.btn.cancel_edit"]     = L"取消";
    m["gui.fontsub.btn.cancel_edit_tip"] = L"收起字体列表并保留原先已应用的字体（Esc）";
    m["gui.fontsub.btn.no_replacement"]  = L"不指定替换字体";
    m["gui.fontsub.btn.no_replacement_tip"] = L"收起字体列表并清空替换字体，改用系统默认值";
    m["gui.fontsub.btn.copy_font_tip"]      = L"在应用内部复制此替换字体名称（不使用系统剪贴板）";
    m["gui.fontsub.btn.copied_font_tip"]    = L"已在应用内复制：%ls（未改动系统剪贴板）";
    m["gui.fontsub.btn.paste_font_tip"]     = L"粘贴已复制的替换字体：%ls（应用内缓存）";
    m["gui.fontsub.btn.paste_font_empty_tip"] = L"暂无可粘贴的替换字体（请先点击复制图标）";
    m["gui.fontsub.system_default"]      = L"未指定 — 跟随系统默认字体";
    m["gui.fontsub.preview_sample"]      = L"落霞与孤鹜齐飞，秋水共长天一色 · The quick brown fox 0123456789 ✨";
    m["gui.fontsub.preview_sample_mono"] = L"const saeot = \"等宽字体 0O1lI {}[]\"; // 0123456789";
    m["gui.fontsub.preview_missing"]     = L"当前系统未注册此字体。（无法预览 · 应用时将使用系统默认值）";
    m["gui.fontsub.source_missing"]      = L"当前系统未注册此字体。（无法预览 · 应用请求该字体时仍可正常替换）";
    m["gui.fontsub.target_empty_hint"]   = L"目标字体为空 — 这些源字体将使用系统默认字体。";
    m["gui.fontsub.target_missing_hint"] = L"当前系统未注册此字体。（无法预览 · 源字体将使用系统默认字体）";
    m["gui.fontsub.rule.fallback_sys_default"]     = L"源字体组未覆盖的字符区域使用系统默认字体渲染";
    m["gui.fontsub.rule.fallback_sys_default_tip"] = L"开启后，源字体组未包含的区域或下方未指定的缺失区域将回退至 Windows 系统默认字体。关闭后可直接管理全局主要字符区域，未指定的缺失区域可能出现缺字方框（□）。";
    m["gui.fontsub.rule.missing_regions_hdr"]      = L"目标字体缺失的源字符区域（%zu 项）";
    m["gui.fontsub.rule.missing_regions_desc"]     = L"源字体组支持但目标字体缺失的字符区域。自动补全仅列出已安装且覆盖对应区域的字体。";
    m["gui.fontsub.rule.missing_regions_none"]     = L"✓ 目标字体已覆盖源字体组的全部主要字符区域。";
    m["gui.fontsub.rule.global_regions_hdr"]       = L"全局主要字符区域支持（%zu 项）";
    m["gui.fontsub.rule.global_regions_desc"]      = L"默认列出源字体组支持的主要字符区域。点击下方按钮可添加源字体组未包含的其他全球主要字符区域并指定单独替换字体。";
    m["gui.fontsub.rule.add_region_btn"]           = L"+ 添加字符区域支持";
    m["gui.fontsub.rule.add_region_tip"]           = L"添加源字体组未包含的其他主要字符区域并指定替换字体。";
    m["gui.fontsub.rule.remove_region_tip"]        = L"移除已添加的字符区域";
    m["gui.fontsub.rule.region_fallback_sys_hint"] = L"留空 — 使用系统默认字体渲染";
    m["gui.fontsub.rule.region_fallback_allow_missing"] = L"留空 — 允许出现缺字（□）";
    m["gui.fontsub.rule.region_fallback_keep_target_hint"] = L"留空 — 保持目标字体";
    m["gui.fontsub.rule.region_fallback_add_tip"]  = L"指定覆盖此区域的补充字体";
    m["gui.fontsub.rule.region_fallback_placeholder"] = L"输入或选择支持此区域的字体...";
    m["gui.fontsub.rule.region_not_covered_warn"]  = L"此字体未能完整覆盖该字符区域";
    m["gui.fontsub.rule.region_no_installed_fonts"]= L"系统中没有已安装的字体覆盖此区域";
    m["gui.fontsub.slot.fallback_sys_default"]     = L"未指定或不支持的字符区域使用系统 UI 默认字体渲染";
    m["gui.fontsub.slot.fallback_sys_default_tip"] = L"开启后，下方未指定补充字体的缺失区域或不支持的字符将平滑回退至 Windows 系统 UI 默认字体。关闭后，未指定区域可能出现缺字方框（□）。";
    m["gui.fontsub.slot.missing_regions_hdr"]      = L"此字体无法渲染的主要字符区域（%zu 项）";
    m["gui.fontsub.slot.missing_regions_desc"]     = L"全球主要文字及中/日/韩（C/J/K）区域中该字体所缺失的部分。自动补全仅列出覆盖对应区域的已安装字体。";
    m["gui.fontsub.slot.missing_regions_none"]     = L"✓ 此字体已覆盖全球主要文字及中/日/韩全部主要字符区域。";
    m["gui.fontsub.slot.region_fallback_sys_hint"] = L"留空 — 使用系统 UI 默认字体渲染";
    m["gui.fontsub.region.latin_basic"]            = L"基本拉丁字母（英文 · 数字）";
    m["gui.fontsub.region.latin_ext"]              = L"扩展拉丁字母（欧洲重音字符）";
    m["gui.fontsub.region.vietnamese"]             = L"越南语";
    m["gui.fontsub.region.greek"]                  = L"希腊语";
    m["gui.fontsub.region.cyrillic"]               = L"西里尔字母（俄语等）";
    m["gui.fontsub.region.hebrew"]                 = L"希伯来语";
    m["gui.fontsub.region.arabic"]                 = L"阿拉伯语";
    m["gui.fontsub.region.thai"]                   = L"泰语";
    m["gui.fontsub.region.devanagari"]             = L"天城文（印地语等）";
    m["gui.fontsub.region.hangul"]                 = L"谚文（韩语）";
    m["gui.fontsub.region.jp_kana"]                = L"日语假名（平假名 · 片假名）";
    m["gui.fontsub.region.cjk_jp"]                 = L"日语汉字（新字体 · 国字）";
    m["gui.fontsub.region.cjk_sc"]                 = L"简体中文汉字";
    m["gui.fontsub.region.cjk_tc"]                 = L"繁体中文 · 韩国汉字";
    m["gui.fontsub.region.symbols"]                = L"常用符号 · 标点 · 货币";
    m["gui.fontsub.master_enable"]       = L"启用字体替换功能";
    m["gui.fontsub.btn_save_apply"]      = L"保存并应用";
    m["gui.fontsub.dirty_hint"]          = L"有未保存的更改 — 请点击 [保存并应用] 使之生效。";
    m["gui.fontsub.saved_active"]        = L"已启用 · 通用样式 %s · %zu 条规则";
    m["gui.fontsub.saved_active_v2"]     = L"已启用 · Windows UI %s · 通用样式 %s · %zu 条字体组规则";
    m["gui.fontsub.saved_active_v3"]     = L"已启用 · 字体组规则 %s（%zu 条）· Windows UI %s · 通用样式 %s";
    m["gui.fontsub.saved_off"]           = L"已关闭 — 勾选任意标签页标题旁的启用框并点击 [保存并应用] 即可生效。";
    m["gui.fontsub.saved_reboot_needed"] = L"⚠ 已保存 · 建议重启系统以使旧版 Windows UI 更改完全生效";
    m["gui.fontsub.reboot.dlg_title"]    = L"建议重启系统";
    m["gui.fontsub.reboot.dlg_hdr_apply"]   = L"建议重启系统以使旧版 Windows UI 字体替换完全生效。";
    m["gui.fontsub.reboot.dlg_hdr_restore"] = L"建议重启系统以将旧版 Windows UI 字体完全恢复为系统默认值。";
    m["gui.fontsub.reboot.dlg_body"]     = L"Windows 仅在系统启动时将旧版对话框、菜单、标题栏及资源管理器图标所使用的系统字体映射（FontSubstitutes / WindowMetrics）加载至内核。\n\n您的更改已安全保存，重启系统后即可全面应用于旧版 Windows 界面。（关闭或卸载 saeot 时会自动恢复为原生 Windows 字体。）";
    m["gui.fontsub.reboot.dlg_areas_lbl"]= L"建议重启的系统更改区域：%s";
    m["gui.fontsub.reboot.dlg_admin_note"]= L"注意：由于当前未运行管理员权限的后台引擎，已跳过 HKLM 系统字体映射（MS Shell Dlg / Segoe UI）。如需覆盖全部旧版系统对话框，请运行安装程序或以管理员权限执行 'saeot_cli install'。";
    m["gui.fontsub.reboot.dlg_close"]    = L"确定（稍后重启）";
    m["gui.fontsub.reboot.banner_title"] = L"建议重启系统 — 旧版 Windows UI 字体更改等待生效";
    m["gui.fontsub.reboot.banner_desc"]  = L"开机时加载的旧版 Windows UI 字体设置（%s）已更改。建议重启系统以在经典对话框、菜单、标题栏与资源管理器中完全生效。";
    m["gui.fontsub.reboot.banner_desc_restore"] = L"旧版 Windows UI 字体设置（%s）已恢复为默认值。建议重启系统以完成向原生 Windows 字体的还原。";

    // CLI
    m["cli.banner"]             = L"  saeot (새옷) v%s [%s] — Windows 10/11 macOS 字体渲染与彩色 Emoji 控制器";
    m["cli.priv.admin"]         = L"[管理员权限] — 可覆盖全部 Windows UI 并注册提权开机自启";
    m["cli.priv.user"]          = L"[标准用户权限] — 可控制普通桌面应用（完整 UI 与开机自启建议使用管理员权限）";
    m["cli.priv.line"]          = L"  当前终端权限：%s\n";
    m["cli.usage.cmds"]         =
        L"\n[常用命令]\n"
        L"  saeot_cli on                启用 saeot（自动启动后台引擎）         [标准用户 / 建议管理员]\n"
        L"  saeot_cli off               暂停并立即切回 Windows 默认字体        [标准用户]\n"
        L"  saeot_cli status [--brief|--font <字体>]  渲染/替换/循环/缓存/诊断综合报告 [标准用户]\n"
        L"  saeot_cli style <名称>      预设：classic-grayscale|sequoia|light|strong|classic\n"
        L"  saeot_cli pixel <模式>      像素模式：grayscale|rgb|bgr|aliased      [标准用户]\n"
        L"  saeot_cli hinting <模式>    微调模式：none|light|normal              [标准用户]\n"
        L"  saeot_cli subpixel <档位>   次像素定位：1|2|4|8                      [标准用户]\n"
        L"  saeot_cli lcdfilter <模式>  LCD 滤镜：light|default|none             [标准用户]\n"
        L"  saeot_cli ebdt <选项>       忽略 EBDT：on|off|list|cache|refresh     [标准用户]\n"
        L"  saeot_cli fontsub [命令]    查看与编辑字体替换规则                   [标准用户]\n"
        L"  saeot_cli macinput [命令]   macOS 键盘输入（特殊字符/子词）          [标准用户]\n"
        L"  saeot_cli chromium-boost <m> Chromium 增强：off|hanja|all            [标准用户]\n"
        L"  saeot_cli channel <通道>    更新通道：release|beta                   [标准用户]\n"
        L"  saeot_cli diagnose [筛选]   诊断运行中应用的子系统、引擎与钩子状态   [标准用户]\n"
        L"  saeot_cli logs [clear]      查看或清空兼容性诊断日志（JSONL）        [标准用户]\n"
        L"  saeot_cli update            从 GitHub Releases 检查最新版本          [标准用户]\n"
        L"  saeot_cli upgrade [-y]      下载、升级并列出需重启进程               [★ 管理员 UAC]\n"
        L"  saeot_cli terms [release|beta] 查看完整用户条款（正式版 / 测试版）   [标准用户]\n"
        L"  saeot_cli lang <代码>       切换语言：auto|ko|en|ja|zh-cn|(lang/*.lang) [标准用户]\n"
        L"  saeot_cli theme <模式>      界面主题：auto(system)|light|dark        [标准用户]\n"
        L"  saeot_cli reset             将全部字体设置恢复为出厂默认值           [标准用户]\n"
        L"  saeot_cli gui               打开设置与实时预览窗口                   [标准用户]\n"
        L"  saeot_cli stop              完全停止 saeot 并恢复 Windows 原生渲染   [标准 / 管理员进程需提权]\n"
        L"\n[安装 / 卸载（开机自启）]\n"
        L"  saeot_cli install           注册开机自启任务并立即启动               [★ 建议管理员权限]\n"
        L"  saeot_cli uninstall [--delete-settings|--keep-settings]\n"
        L"                              移除开机自启、停止服务并还原原生字体     [★ 建议管理员权限]\n"
        L"\n[用户条款与紧急恢复]\n"
        L"  • 安装、运行或使用 saeot 即视为同意当前通道（正式版/测试版）的用户条款\n"
        L"    （可执行 'saeot_cli terms' 查看全文）。\n"
        L"  • 所有设置均会自动保存并在重启后持久生效。\n"
        L"  • 紧急恢复快捷键：Ctrl + Alt + Shift + F12\n\n";
    m["cli.status.hdr"]         = L"\n[saeot 状态]\n";
    m["cli.status.stopped"]     = L"  运行状态：      ○ 已停止（Windows 原生字体渲染）\n";
    m["cli.status.cfg"]         = L"  配置文件：      %s\n";
    m["cli.status.install_verified"] = L"  安装路径：      ✓ 正在从正式安装路径运行（%s）\n";
    m["cli.status.install_mismatch"] = L"  安装路径：      ⚠ 正在非安装路径运行（%s | 正式安装：%s）\n";
    m["cli.status.install_portable"] = L"  安装路径：      ○ 便携 / 未安装路径（%s）\n";
    m["cli.status.lang"]        = L"  界面语言：      %s（当前生效：%s）\n";
    m["cli.status.theme"]       = L"  界面主题：      %s（当前生效：%s）\n";
    m["cli.status.hint_on"]     = L"  提示：          执行 'saeot_cli on' 即可立即启用。\n\n";
    m["cli.status.active_val"]  = L"● 已启用（macOS FreeType 渲染中）";
    m["cli.status.inactive_val"]= L"○ 已暂停（Windows 原生待命）";
    m["cli.status.state"]       = L"  运行状态：      %s\n";
    m["cli.status.priv"]        = L"  引擎权限：      %s（IPC：%s）\n";
    m["cli.status.priv_admin"]  = L"管理员权限（完整 UI + WinUI/UWP/管理员应用）";
    m["cli.status.priv_user"]   = L"标准用户权限（部分 UWP/管理员应用受限 — 建议管理员权限）";
    m["cli.status.style"]       = L"  渲染风格：      %s\n";
    m["cli.status.pixel"]       = L"  像素选项：      %s | 微调：%s | 次像素：1/%upx | LCD 滤镜：%s\n";
    m["cli.status.titlebar"]    = L"  标题栏 Emoji：  %s\n";
    m["cli.status.tb_on"]       = L"已开启（支持旧版 Win32 标题栏彩色 Emoji）";
    m["cli.status.tb_off"]      = L"已关闭";
    m["cli.status.ebdt"]        = L"  忽略 EBDT：     %s\n";
    m["cli.status.chromium_boost"] = L"  Chromium 增强： %s（%s）\n";
    m["cli.status.channel"]     = L"  更新通道：      %s（%s）\n";
    m["cli.status.fontsub_on"]  = L"  字体替换：      ● 已启用（通用样式：%s | 规则：%zu 条）\n";
    m["cli.status.fontsub_off"] = L"  字体替换：      ○ 已关闭（已配置 %zu 条规则）\n";
    m["cli.status.ebdt_on"]     = L"已开启（忽略内嵌点阵 · 平滑矢量轮廓渲染）";
    m["cli.status.ebdt_off"]    = L"已关闭（匹配字号时使用字体内嵌点阵）";
    m["cli.status.ebdt_mirror_valid"]   = L"  EBDT 镜像：     ● 有效 · 按字体镜像已启用（%zu/%zu 已缓存并验证 | Edge/Chrome 命中 %lld 次）\n";
    m["cli.status.ebdt_mirror_warn"]    = L"  EBDT 镜像：     ▲ 需检查（%zu/%zu 有效 — 请运行 'saeot_cli ebdt cache'）\n";
    m["cli.status.ebdt_mirror_standby"] = L"  EBDT 镜像：     ○ 待命（%zu/%zu 已缓存 — 忽略 EBDT 已关闭，使用原始字体）\n";
    m["cli.status.ebdt_mirror_empty"]   = L"  EBDT 镜像：     — 未检测到已安装的 EBDT 字体（0 个）\n";
    m["cli.status.procs"]       = L"  已挂钩应用：    %ld 个（服务 PID %ld / 托盘 PID %ld）\n";
    m["cli.status.cig"]         = L"  Chromium CIG：  %ld 个受保护渲染进程（已自动同步 Avalon.Graphics macOS 伽马与对比度）\n";
    m["cli.status.stats"]       = L"  渲染统计：      字形 %lld 次（GDI %lld / DirectWrite %lld / 安全回退 %lld）\n";
    m["cli.status.tuning"]      = L"  光学参数：      笔画加粗 %.2f | 伽马 %.2f | 浅色对比度 %.2f | 深色对比度 %.2f\n";
    m["cli.status.diag_ok"]     = L"  诊断日志：      ● 正常（未检测到渲染/兼容性失败 | %s）\n\n";
    m["cli.status.diag_alert"]  = L"  诊断日志：      ▲ 检测到 %zu 条兼容性失败（最新：%s / %s — 运行 'saeot_cli logs' 查看）\n\n";
    m["cli.logs.hdr"]           = L"\n[saeot 兼容性诊断日志（JSONL）]\n  日志文件：  %s\n  失败总数：  共 %zu 条（显示最近 %zu 条）\n";
    m["cli.logs.empty"]         = L"  尚未记录任何渲染或兼容性失败事件。\n\n";
    m["cli.logs.cleared"]       = L"[saeot] ✓ 已清空诊断日志并解除兼容性提示。\n";
    m["cli.msg.terms_hint"]     = kAppIsBetaBuild
        ? L"  [测试版条款] 使用预发布测试版即视为同意测试版用户条款（含较高兼容性风险与本地错误日志）。（运行 'saeot_cli terms' 查看全文）\n"
        : L"  [正式版条款] 使用 saeot 即视为同意正式版用户条款（含工作原理、兼容性说明与本地错误日志）。（运行 'saeot_cli terms' 查看全文）\n";
    m["cli.msg.on"]             = L"[saeot] ● macOS 字体渲染已启用。\n";
    m["cli.msg.on_user_warn"]   = L"  [提示] 当前以标准用户权限运行。如需覆盖 WinUI/UWP 及提权应用，请在管理员 PowerShell 中运行 'saeot_cli install'。\n";
    m["cli.msg.off"]            = L"[saeot] ○ 已暂停 — 已立即切换回 Windows 默认字体。\n";
    m["cli.msg.stop"]           = L"[saeot] ■ 已完全停止 — 已恢复 Windows 11 原生字体渲染。\n";
    m["cli.msg.reset"]          = L"[saeot] ↺ 所有字体与像素设置均已恢复为出厂默认值（macOS Classic Grayscale）并保存。\n";
    m["cli.msg.style_ok"]       = L"[saeot] 渲染风格已保存并应用：%s\n";
    m["cli.msg.style_err"]      = L"[错误] 未知的渲染风格 '%s'（可用值：classic-grayscale | sequoia | light | strong | classic）\n";
    m["cli.msg.pixel_ok"]       = L"[saeot] 像素模式已保存并应用：%s\n";
    m["cli.msg.pixel_err"]      = L"[错误] 未知的像素模式 '%s'（可用值：grayscale | rgb | bgr | aliased）\n";
    m["cli.msg.hint_ok"]        = L"[saeot] 微调模式已保存并应用：%s\n";
    m["cli.msg.hint_err"]       = L"[错误] 未知的微调模式 '%s'（可用值：none | light | normal）\n";
    m["cli.msg.sub_ok"]         = L"[saeot] 次像素定位精度已保存并应用：1/%upx\n";
    m["cli.msg.sub_err"]        = L"[错误] 未知的次像素档位 '%s'（可用值：1 | 2 | 4 | 8）\n";
    m["cli.msg.lcd_ok"]         = L"[saeot] LCD 滤镜已保存并应用：%s\n";
    m["cli.msg.lcd_err"]        = L"[错误] 未知的 LCD 滤镜 '%s'（可用值：light | default | none）\n";
    m["cli.msg.ebdt_ok_on"]     = L"[saeot] 已开启忽略 EBDT 内嵌点阵 — 将以平滑的 macOS 矢量轮廓渲染所有 EBDT 字体。\n";
    m["cli.msg.ebdt_ok_off"]    = L"[saeot] 已关闭忽略 EBDT 内嵌点阵 — 在匹配字号下将使用字体内嵌点阵。\n";
    m["cli.msg.ebdt_err"]       = L"[错误] 未知的 EBDT 选项 '%s'（可用值：on | off | list | cache | refresh）\n";
    m["cli.msg.ebdt_cache_ok"]  = L"[saeot] ● 已缓存并验证所有已安装系统的 EBDT 字体：%zu/%zu 个镜像有效\n";
    m["cli.msg.ebdt_list_hdr"]  = L"\n[已安装的系统/用户 EBDT/EBLC 字体：%zu 个 | 镜像缓存：%zu/%zu 有效]\n";
    m["cli.msg.ebdt_list_empty"]= L"  （未找到包含 EBDT 内嵌点阵表的已安装字体。）\n\n";
    m["cli.msg.lang_ok"]        = L"[saeot] 语言设置已保存：%s（当前生效：%s）\n";
    m["cli.msg.theme_ok"]       = L"[saeot] 界面主题已保存并应用：%s（当前生效：%s）\n";
    m["cli.msg.theme_err"]      = L"[错误] 未知的界面主题 '%s'（可用值：auto | system | light | dark）\n";
    m["cli.msg.chromium_boost_ok"]  = L"[saeot] Chromium 浏览器增强模式已保存并应用：%s（%s）\n";
    m["cli.msg.chromium_boost_err"] = L"[错误] 未知的 Chromium 增强模式 '%s'（可用值：off | hanja | all）\n";
    m["cli.msg.channel_ok"]         = L"[saeot] 更新通道已保存：%s（%s）\n";
    m["cli.msg.channel_err"]        = L"[错误] 未知的更新通道 '%s'（可用值：release | beta）\n";
    m["cli.msg.update_banner"]      = L"  ★ [更新 · %s 通道] 发现新版本 %s（%s）（当前 v%s）— 运行 'saeot_cli upgrade' 即可升级\n";
    m["cli.msg.install_user"]   = L"\n[权限提示] 当前正以标准用户权限安装。如需覆盖全部 Windows 11 界面，建议在管理员 PowerShell 中运行。\n\n";
    m["cli.msg.install_admin"]  = L"[saeot] ★ 已注册提权开机自启任务（Task Scheduler /RL HIGHEST：%d/%d）。\n";
    m["cli.msg.install_hkcu"]   = L"[saeot] 已注册标准用户开机自启项（HKCU\\Run）。\n";
    m["cli.msg.install_done"]   = L"[saeot] ● 安装并启动完成！托盘图标呈绿色即表示已生效。（紧急恢复：Ctrl+Alt+Shift+F12）\n";
    m["cli.msg.uninstall_user"] = L"[权限提示] 当前以标准用户权限卸载。如需移除管理员级别的计划任务，请以管理员身份运行。\n";
    m["cli.msg.uninstall_done"] = L"[saeot] ✓ 已完全卸载并恢复 Windows 原生字体。\n";
    m["cli.msg.busy"]           = L"[繁忙] 另一项 saeot 操作正在进行，等待超时。请稍后再试。\n";
    m["cli.msg.upgrade_busy"]   = L"[繁忙] 已有另一个 saeot 升级或安装任务正在进行，请等待完成后重试。\n";
    m["cli.msg.unknown_cmd"]    = L"[错误] 未知命令 '%s'。请运行 'saeot_cli help' 查看用法。\n";

    // CLI Font Substitution
    m["cli.fontsub.hdr"]            = L"\n[saeot 字体替换设置]\n";
    m["cli.fontsub.config_path"]    = L"  配置文件：        %s\n";
    m["cli.fontsub.priority_line"]  = L"  应用优先级：      第 1 字体组替换规则  >  第 2 Windows UI 系统字体  >  第 3 通用样式\n";
    m["cli.fontsub.master_state"]   = L"  字体替换总开关：  %s\n";
    m["cli.fontsub.winui_state"]    = L"  Windows UI 替换： %s\n";
    m["cli.fontsub.common_state"]   = L"  通用样式替换：    %s\n";
    m["cli.fontsub.winui_toggled"]  = L"[saeot] Windows UI 系统字体替换已保存并应用：%s\n";
    m["cli.fontsub.winui_set"]      = L"[saeot] Windows UI [%s] 字体已保存并应用：%s\n";
    m["cli.fontsub.winui_size_set"]     = L"[saeot] Windows UI [%s] 字体大小已保存并应用：%d pt\n";
    m["cli.fontsub.winui_size_cleared"] = L"[saeot] Windows UI [%s] 字体大小已恢复为系统默认（%d pt）。\n";
    m["cli.fontsub.err_size"]           = L"[saeot] 错误：字体大小必须为 %d~%d 之间的整数（pt），或输入 default/clear。\n";
    m["cli.fontsub.on_label"]       = L"● 已开启";
    m["cli.fontsub.off_label"]      = L"○ 已关闭";
    m["cli.fontsub.sys_default"]    = L"（未指定 — 系统默认）";
    m["cli.fontsub.not_installed"]  = L" [未安装 — 回退至系统默认]";
    m["cli.fontsub.not_inst_src"]   = L" [未安装]";
    m["cli.fontsub.rules_hdr"]      = L"\n  [第 1 优先级 · 字体组替换规则：%s（%zu 条）]\n";
    m["cli.fontsub.rules_toggled"]  = L"[saeot] 字体组替换规则已保存并应用：%s\n";
    m["cli.fontsub.rules_empty"]    = L"    （尚未配置规则。可运行 'saeot_cli fontsub add \"源字体1,源字体2\" \"目标字体\"' 添加。）\n";
    m["cli.fontsub.saved_on"]       = L"[saeot] ● 字体替换功能已开启、保存并应用。\n";
    m["cli.fontsub.saved_off"]      = L"[saeot] ○ 字体替换功能已关闭、保存并应用。\n";
    m["cli.fontsub.common_toggled"] = L"[saeot] 通用样式字体替换已保存并应用：%s\n";
    m["cli.fontsub.common_set"]     = L"[saeot] 通用样式 [%s] 代表字体已保存并应用：%s\n";
    m["cli.fontsub.common_warn_missing"] = L"  [提示] “%s”当前未安装在本系统中，应用时将使用系统默认值。\n";
    m["cli.fontsub.rule_added"]     = L"[saeot] 已添加并应用规则 #%zu。\n";
    m["cli.fontsub.rule_updated"]   = L"[saeot] 已更新并应用规则 #%zu。\n";
    m["cli.fontsub.rule_removed"]   = L"[saeot] 已删除并应用规则 #%zu。\n";
    m["cli.fontsub.rules_cleared"]  = L"[saeot] 已清空全部 %zu 条自定义字体替换规则并应用。\n";
    m["cli.fontsub.err_index"]      = L"[错误] 无效的规则编号 '%s'（有效范围：0 ~ %zu）\n";
    m["cli.fontsub.err_src_index"]  = L"[错误] 未能找到源字体 '%s'（规则 #%zu）。\n";
    m["cli.fontsub.err_args"]       = L"[错误] 参数缺失或无效。请运行 'saeot_cli fontsub help' 查看用法。\n";
    m["cli.fontsub.installed_hdr"]  = L"\n[系统已安装字体：%zu 个]\n";
    m["cli.fontsub.fallback_toggled"]     = L"[saeot] 已保存并应用规则 #%zu 的系统默认字体回退：%s\n";
    m["cli.fontsub.region_set"]           = L"[saeot] 已保存并应用规则 #%zu [%s] 的补充字体：%s\n";
    m["cli.fontsub.region_cleared"]       = L"[saeot] 已清除并应用规则 #%zu [%s] 的补充字体。\n";
    m["cli.fontsub.region_warn_uncovered"]= L"  [警告] 字体“%s”未能完整覆盖 [%s] 字符区域。\n";
    m["cli.fontsub.err_region"]           = L"[错误] 未知的字符区域 '%s'。请运行 'saeot_cli fontsub regions' 查看可用区域列表。\n";
    m["cli.fontsub.regions_hdr"]          = L"\n[支持的字符区域键列表（%zu 项）]\n";
    m["cli.fontsub.rule_fallback_line"]   = L"      未覆盖区域使用系统默认字体回退：%s\n";
    m["cli.fontsub.rule_missing_line"]    = L"      目标字体缺失的源字符区域：      %s\n";
    m["cli.fontsub.rule_region_fb_line"]  = L"      各区域补充字体：                %s\n";
    m["cli.fontsub.winui_fallback_toggled"]  = L"[saeot] 已保存并应用 Windows UI [%s] 未指定区域的系统 UI 默认回退：%s\n";
    m["cli.fontsub.winui_region_set"]        = L"[saeot] 已保存并应用 Windows UI [%s] [%s] 的补充字体：%s\n";
    m["cli.fontsub.winui_region_cleared"]    = L"[saeot] 已清除并应用 Windows UI [%s] [%s] 的补充字体。\n";
    m["cli.fontsub.common_fallback_toggled"] = L"[saeot] 已保存并应用通用样式 [%s] 未指定区域的系统 UI 默认回退：%s\n";
    m["cli.fontsub.common_region_set"]       = L"[saeot] 已保存并应用通用样式 [%s] [%s] 的补充字体：%s\n";
    m["cli.fontsub.common_region_cleared"]   = L"[saeot] 已清除并应用通用样式 [%s] [%s] 的补充字体。\n";
    m["cli.fontsub.slot_fallback_line"]      = L"      未指定区域系统 UI 默认字体回退：%s\n";
    m["cli.fontsub.slot_missing_line"]       = L"      无法渲染的主要字符区域：        %s\n";
    m["cli.fontsub.slot_region_fb_line"]     = L"      各区域补充字体：                %s\n";
    m["cli.fontsub.cycle_blocked_tag"]    = L" [已拦截：循环引用 — 渲染时不使用]";
    m["cli.fontsub.cycle_ok"]             = L"  循环引用检查：    ✓ 未检测到循环替换冲突\n";
    m["cli.fontsub.cycle_found"]          = L"  循环引用检查：    ⚠ 检测到 %zu 处循环冲突（渲染时将自动忽略冲突目标）\n";
    m["cli.fontsub.reboot_required"]= L"\n[!] 建议重启系统\n  以下旧版 Windows UI 系统字体区域已更改：%s\n  Windows 仅在启动时加载这些映射表，建议重启系统以完全生效。\n";
    m["cli.fontsub.reboot_restore"] = L"\n[!] 建议重启系统\n  以下旧版 Windows UI 系统字体区域已恢复默认：%s\n  建议重启系统以完成向原生 Windows 字体的还原。\n";
    m["cli.fontsub.reboot_admin_note"] = L"  [提示] 当前未运行管理员权限的后台引擎，HKLM FontSubstitutes（MS Shell Dlg / Segoe UI）尚未同步。\n         请在管理员终端中执行，或运行 'saeot_cli install' 注册后台服务。\n";
    m["cli.fontsub.usage"]          =
        L"\n[saeot_cli fontsub 用法]\n"
        L"  优先级：第 1 自定义字体组规则  >  第 2 Windows UI 系统字体  >  第 3 通用样式\n\n"
        L"  saeot_cli fontsub [status|list]                            查看字体替换设置与优先级调整\n"
        L"  saeot_cli fontsub on | off                                 开启或关闭字体替换总开关\n"
        L"  saeot_cli fontsub rules on | off                           开启或关闭字体组替换规则\n"
        L"  saeot_cli fontsub winui on | off                           开启或关闭 Windows UI 系统字体替换\n"
        L"  saeot_cli fontsub winui <组件> <字体|clear>                设置指定 Windows UI 组件字体\n"
        L"  saeot_cli fontsub winui fallback <组件> on|off             开关 Windows UI 系统默认回退\n"
        L"  saeot_cli fontsub winui region <组件> <区域> <字体|clear>  设置或清除 Windows UI 区域补充字体\n"
        L"      组件：system | caption | smcaption | menu | message | status | icon\n"
        L"  saeot_cli fontsub common on | off                          开启或关闭通用样式字体替换\n"
        L"  saeot_cli fontsub common sans|serif|mono <字体|clear>      设置代表字体（clear 恢复默认）\n"
        L"  saeot_cli fontsub common fallback sans|serif|mono on|off   开关通用样式系统默认回退\n"
        L"  saeot_cli fontsub common region <样式> <区域> <字体|clear> 设置或清除通用样式区域补充字体\n"
        L"  saeot_cli fontsub add <源1,源2,...> <目标字体>             添加第 1 优先级字体组替换规则\n"
        L"  saeot_cli fontsub edit <行号> <源1,...> <目标字体>         修改已有规则（行号从 0 开始）\n"
        L"  saeot_cli fontsub add-source <行号> <源字体>               向规则追加源字体\n"
        L"  saeot_cli fontsub remove-source <行号> <索引|名称>         从规则移除指定源字体\n"
        L"  saeot_cli fontsub set-target <行号> <目标|clear>           更改或清空规则的目标字体\n"
        L"  saeot_cli fontsub fallback <行号> on|off                   开关未覆盖区域的系统默认回退\n"
        L"  saeot_cli fontsub region <行号> <区域> <字体|clear>        设置或清除缺失区域的补充字体\n"
        L"  saeot_cli fontsub regions [行号|区域]                      列出字符区域键或支持该区域的字体\n"
        L"  saeot_cli fontsub remove <行号>                            删除指定规则行\n"
        L"  saeot_cli fontsub clear                                    清空全部自定义字体替换规则\n"
        L"  saeot_cli fontsub installed [关键词]                       列出或搜索系统已注册字体\n\n";

    // macOS Keyboard Input (Special Characters + Subword Navigation)
    m["menu.macinput.chars"]            = L"macOS 特殊字符快捷键";
    m["menu.macinput.subword"]          = L"macOS 风格子词光标移动";
    m["balloon.macinput_saved.title"]   = L"macOS 键盘输入设置已应用";
    m["balloon.macinput_saved.msg"]     = L"特殊字符快捷键：%s · 子词移动：%s";
    m["gui.macinput.page_title"]        = L"macOS 键盘输入支持";
    m["gui.macinput.exp_badge"]         = L"实验性";
    m["gui.macinput.exp_desc"]          = L"在 Windows 上提供 macOS ⌥ 特殊字符快捷键，以及按驼峰（CamelCase）与符号边界的子词光标移动与删除。";
    m["macinput.trigger.capslock"]      = L"CapsLock";
    m["macinput.trigger.auto_kr106"]    = L"自动（检测到韩语 103/106 键 → 左 Alt）";
    m["macinput.trigger.auto_std"]      = L"自动（检测到标准键盘 → 两侧 Alt）";
    m["macinput.trigger.lalt"]          = L"左 Alt（Left Alt）";
    m["macinput.trigger.ralt"]          = L"右 Alt（Right Alt / AltGr）";
    m["macinput.trigger.bothalt"]       = L"两侧 Alt（Left / Right Alt）";
    m["macinput.trigger.rctrl"]         = L"右 Ctrl（Right Ctrl）";
    m["macinput.trigger.ctrlalt"]       = L"Ctrl + Alt 组合键";
    m["macinput.trigger_sym.capslock"]  = L"⇪";
    m["macinput.trigger_sym.lalt"]      = L"左 ⌥";
    m["macinput.trigger_sym.ralt"]      = L"右 ⌥";
    m["macinput.trigger_sym.bothalt"]   = L"两侧 ⌥";
    m["macinput.trigger_sym.rctrl"]     = L"右 ⌃";
    m["macinput.trigger_sym.ctrlalt"]   = L"⌃ + ⌥";
    m["macinput.deadkey.none"]          = L"不组合";
    m["macinput.deadkey.combine"]       = L"启用组合重音输入";
    m["gui.macinput.capslock_advantage"]= L"将 CapsLock 设为触发键时，左手无需离开基准键位即可轻松按下，且与 Windows、浏览器或 IDE 原有的 Alt/Ctrl 快捷键完全不冲突；不组合其他按键时，单击或长按 CapsLock 仍保留原生大小写切换行为。";
    m["gui.macinput.chars.capslock_note"]= L"将 ⇪ 设为触发键时，左手无需离开基准键位即可轻松按下，且与现有的 ⌥/⌃ 快捷键不冲突；单独单击或长按时仍保留原本的 ⇪ 行为。";
    m["macinput.fallback.ctrl"]         = L"回退为 Windows 单词移动/删除（Ctrl+←/→/BS/Del）";
    m["macinput.fallback.passthrough"]  = L"保留原始输入（触发键 + ←/→/BS/Del 原样透传）";
    m["gui.macinput.safety_title"]      = L"反作弊与游戏自动保护及钩子即时卸载";
    m["gui.macinput.safety_desc"]       = L"两项功能均默认关闭。当两项功能均未启用，或检测到反作弊程序及受保护游戏运行时，键盘钩子（WH_KEYBOARD_LL）会从系统中完全卸载。";
    m["gui.macinput.tab.chars"]         = L"macOS 特殊字符快捷键";
    m["gui.macinput.tab.subword"]       = L"macOS 风格子词光标移动";
    m["gui.macinput.chars.title"]       = L"macOS ⌥ 特殊字符快捷键（94 种 · 按物理键位）";
    m["gui.macinput.chars.desc"]        = L"不受当前输入法（IME）状态影响，按物理键位直接输入 macOS 特殊字符。5 个死键（` · E · U · I · N）可在“不组合”与“启用组合重音输入”之间切换；取消勾选的项目将原样透传。";
    m["gui.macinput.chars.trigger_lbl"] = L"默认触发键";
    m["gui.macinput.chars.deadkey_lbl"] = L"组合重音输入方式";
    m["gui.macinput.kb_badge_kr106"]    = L"已检测键盘：韩语 103/106 键 — 自动模式使用左 Alt（保留右侧韩/英切换键）";
    m["gui.macinput.kb_badge_std"]      = L"已检测键盘：标准键盘 — 自动模式使用两侧 Alt";
    m["gui.macinput.chars.kb_badge_kr106"] = L"已检测键盘：韩语 103/106 键（右侧 ⌥ 位置为韩/英切换键）";
    m["gui.macinput.chars.kb_badge_std"]   = L"已检测键盘：标准键盘（两侧 ⌥ 均可用）";
    m["gui.macinput.deadkey_note"]      = L"不组合：5 个死键（%s+`、%s+E、%s+U、%s+I、%s+N）无需组合等待，直接输出对应符号。";
    m["gui.macinput.deadkey_note_combine"] = L"组合已启用：按下 %s+`、%s+E、%s+U、%s+I、%s+N 后再按元音或 N 即可组合输入（例：%s+E → e = é，⇧+E = É · 空格 = 单独符号 · ⌫/⎋ = 取消）。";
    m["gui.macinput.excl.title"]        = L"排除程序（保留原始输入）";
    m["gui.macinput.excl.desc"]         = L"当下方列表中的可执行文件处于活动窗口时，将不拦截按键，直接透传原始输入。";
    m["gui.macinput.excl.placeholder"]  = L"输入进程名（例如：code.exe, idea64.exe, windowsterminal.exe）";
    m["gui.macinput.excl.add_btn"]      = L"+ 添加";
    m["gui.macinput.excl.empty"]        = L"尚未配置排除程序。请在上方输入框中添加可执行文件名（.exe）。";
    m["gui.macinput.list.title"]        = L"macOS 特殊字符快捷键列表（可逐项启用 / 禁用）";
    m["gui.macinput.list.count"]        = L"已启用：%zu / %zu 项（未勾选项将按原始“触发键 + 按键”透传）";
    m["gui.macinput.list.search_placeholder"] = L"按按键、符号或名称搜索（例如：苹果、欧元、k、2、∞）...";
    m["gui.macinput.list.enable_all"]   = L"全选";
    m["gui.macinput.list.disable_all"]  = L"全不选";
    m["gui.macinput.list.layer1"]       = L"⌥ + 按键（47 项）";
    m["gui.macinput.list.layer2"]       = L"⌥ + ⇧ + 按键（47 项）";
    m["gui.macinput.list.layer1_fmt"]   = L"%s + 按键（47 项）";
    m["gui.macinput.list.layer2_fmt"]   = L"%s + ⇧ + 按键（47 项）";
    m["gui.macinput.list.deadkey_badge"]= L"不组合";
    m["gui.macinput.list.deadkey_combine_badge"] = L"组合符";
    m["gui.macinput.list.no_match"]     = L"没有符合搜索条件的快捷键。";
    m["gui.macinput.subword.title"]     = L"macOS 风格子词（CamelCase + 符号）光标移动";
    m["gui.macinput.subword.desc"]      = L"按下“触发键 + ← / →”（同时按住 Shift 可框选范围）时，将按驼峰大小写（CamelCase）、缩写词（XMLHttp）、数字、空白及特殊符号边界逐段移动光标；按下“触发键 + Backspace / Delete”可向前或向后删除一个子词。默认关闭，且运行反作弊/游戏时自动暂停。";
    m["gui.macinput.subword.trigger_lbl"]   = L"子词移动触发键";
    m["gui.macinput.subword.fallback_lbl"]  = L"无法通过 UIA 读取文本时的处理方式";
    m["gui.macinput.subword.fallback_desc"] = L"当焦点位于不支持 UI Automation 文本查询的控件（自定义画布、终端、密码框等）时，选择回退至 Windows 默认单词移动/删除（Ctrl+←/→/Backspace/Delete），还是原样透传原始按键。（浏览器非编辑区域的前进/后退始终保留原始行为。）";
    m["gui.macinput.subword.example_title"] = L"子词边界示例与交互测试输入框";
    m["gui.macinput.subword.example_stops"] = L"示例边界：get|User|ID|_|v|2|.|cpp   ·   XML|Http|Request   ·   中文|Test|123";
    m["gui.macinput.subword.test_default"]  = L"getUserID_v2.cpp XMLHttpRequest 中文Test123 foo->bar";
    m["gui.macinput.btn_save_apply"]    = L"保存并应用";
    m["gui.macinput.dirty_hint"]        = L"有未保存的更改 — 请点击 [保存并应用] 使之生效。";
    m["gui.macinput.status_summary"]    = L"特殊字符快捷键：%s（%zu/94）   ·   子词移动：%s";
    m["gui.macinput.key_legend"]        = L"※ 按键符号对照：⇪ CapsLock · ⌥ Alt · ⌃ Ctrl · ⇧ Shift · ⌘ Win · ▤ Menu · ⌫ Backspace · ⎋ Esc";

    // Google Docs PNG fallback & VS Code / JetBrains IDE subword bridge localization
    m["gui.macinput.chars.gdocs_title"]    = L"Google Docs 拒收字符高分辨率透明 PNG 自动粘贴";
    m["gui.macinput.chars.gdocs_exp_badge"]= L"实验性";
    m["gui.macinput.chars.gdocs_chk"]      = L"在 Google Docs 中输入被拒收的特殊字符时自动粘贴透明 PNG";
    m["gui.macinput.chars.gdocs_size_lbl"] = L"PNG 输出分辨率（2ⁿ px）：";
    m["gui.macinput.chars.gdocs_desc"]     = L"针对 Google Docs 会拦截或丢弃的字符（ 内置 BuildAppleLogoGlyph() 矢量图形及 ◊ · ﬁ · ﬂ · ˇ ˘ ˙ ˚ ˛ ˝），自动匹配当前文字颜色并以高分辨率 2ⁿ（默认 2048px，即使放大至整页 A4 宽度依旧锐利）栅格化为透明 PNG，附带 Windows 11 剪贴板历史排除标记执行 ⌃+V 粘贴，同时保持原始高分辨率并自动缩放至当前字号，最后还原您的原剪贴板内容。";
    m["gui.macinput.subword.ide_sync_note"]= L"更改触发键并点击 [保存并应用] 后，已注册的 VS Code 系列编辑器与 JetBrains IDE 按键绑定也会自动同步更新为新的触发键。";

    m["macinput.vscode.auto"]           = L"自动混合模式：已联动 VS Code 使用原生多光标桥接，未联动及 Electron/Monaco 应用自动使用 TSF 读取（推荐）";
    m["macinput.vscode.keybindings"]    = L"Opt-in keybindings.json 原生 6 命令桥接";
    m["macinput.vscode.tsf"]            = L"saeot_hook64.dll 进程内 TSF（EditContext）读取";
    m["macinput.vscode.none"]           = L"不干预";
    m["gui.macinput.subword.vscode_title"]      = L"VS Code（Cursor · Windsurf · VSCodium 等）与 Electron/Monaco 支持方式";
    m["gui.macinput.subword.vscode_desc_auto"]  = L"已注册 keybindings.json 6 命令桥接的 VS Code 系列编辑器交由原生多光标命令处理；未注册的 VS Code 及其他 Electron/Monaco 应用则自动通过 saeot_hook64.dll 进程内 TSF（EditContext）读取提供支持。";
    m["gui.macinput.subword.vscode_desc_kb"]    = L"仅在已注册的 VS Code 系列编辑器中使用 keybindings.json 的 6 个原生命令（cursorWordPart*/deleteWordPart*），100% 保持原生多光标移动与删除体验。";
    m["gui.macinput.subword.vscode_desc_tsf"]   = L"不修改 keybindings.json，而是通过 saeot_hook64.dll 进程内 TSF（EditContext）读取当前行文本与光标位置以实现子词移动与删除。";
    m["gui.macinput.subword.vscode_desc_none"]  = L"在 VS Code 系列编辑器中完全不干预子词移动与删除，直接透传原始按键输入。";
    m["gui.macinput.subword.vscode_status_hdr"] = L"keybindings.json 原生 6 命令注册状态";
    m["gui.macinput.subword.vscode_btn_install"]= L"注册 6 个原生命令";
    m["gui.macinput.subword.vscode_btn_remove"] = L"取消注册";
    m["gui.macinput.subword.btn_refresh"]       = L"刷新状态";
    m["gui.macinput.subword.vscode_none_found"] = L"未在 %APPDATA%\\(Code|Cursor|Windsurf|VSCodium)\\User 下检测到已安装的 VS Code 系列编辑器配置目录。";

    m["macinput.jetbrains.keymap"]      = L"Opt-in InDifferentHumpsMode 按键映射（Keymap）桥接";
    m["macinput.jetbrains.none"]        = L"不干预";
    m["gui.macinput.subword.jb_title"]          = L"JetBrains IDE（Rider · IntelliJ IDEA · PyCharm · WebStorm · CLion · Android Studio 等）支持方式";
    m["gui.macinput.subword.jb_desc_keymap"]    = L"无损创建继承当前活动按键映射的子映射（'saeot macOS Subword'），并注册全部 6 个 InDifferentHumpsMode 操作。注册后重启 IDE 即可原生支持多光标操作。";
    m["gui.macinput.subword.jb_desc_none"]      = L"在 JetBrains IDE 中完全不干预子词移动与删除，直接透传原始按键输入。";
    m["gui.macinput.subword.jb_status_hdr"]     = L"JetBrains InDifferentHumpsMode 按键映射状态";
    m["gui.macinput.subword.jb_btn_install"]    = L"注册 InDifferentHumpsMode 按键映射";
    m["gui.macinput.subword.jb_btn_remove"]     = L"取消注册（恢复原按键映射）";
    m["gui.macinput.subword.jb_none_found"]     = L"未在 %APPDATA%\\JetBrains 或 %APPDATA%\\Google 下检测到已安装的 JetBrains IDE 或 Android Studio 配置目录。";

    // Developer & Development Info Card (General & Terms page)
    m["gui.gen.dev.title"]        = L"开发者与开发信息";
    m["gui.gen.dev.subtitle"]     = L"saeot (새옷) 项目的开发者、开源仓库及核心技术栈信息。";
    m["gui.gen.dev.lbl_author"]    = L"开发者";
    m["gui.gen.dev.lbl_copyright"] = L"版权";
    m["gui.gen.dev.lbl_license"]   = L"开源协议";
    m["gui.gen.dev.lbl_repo"]     = L"GitHub 仓库";
    m["gui.gen.dev.lbl_website"]  = L"官方网站";
    m["gui.gen.dev.lbl_build"]    = L"构建信息";
    m["gui.gen.dev.lbl_ui_stack"] = L"UI 与语言";
    m["gui.gen.dev.lbl_engine"]   = L"核心引擎";
    m["gui.gen.dev.lbl_pipeline"] = L"渲染管线";
    m["gui.gen.dev.val_license"]  = L"MIT License（免费开源）";
    m["gui.gen.dev.btn_github"]   = L"打开 GitHub 仓库";
    m["gui.gen.dev.btn_website"]  = L"打开官方网站";
    m["gui.gen.dev.btn_issues"]   = L"提交问题与反馈";
    m["gui.gen.dev.btn_copy"]     = L"复制开发信息";

    // Explicit Option Footnotes
    m["gui.footnote.chromium_boost"]   = L"※ 重启基于 Chromium 的浏览器（Chrome、Edge 等）后生效。";
    m["gui.footnote.auto_gdi_scaling"] = L"※ 对新启动的旧版应用与对话框立即生效（已打开的应用需重启）。";
    m["gui.footnote.fontsub.rules"]    = L"※ 已挂钩应用会立即或在重启应用后生效；仅当旧版系统 FontSubstitutes 发生变更时建议重启系统。";
    m["gui.footnote.fontsub.winui"]    = L"※ 字号修改立即生效（部分 Shell 界面建议重启资源管理器或重新登录；支持 Firefox 标签栏/标题栏缩放，Chrome 标签栏为 Chromium 固定 12px 策略）。旧版系统对话框字体替换（FontSubstitutes）建议在重启系统后完全生效。";
    m["gui.footnote.fontsub.common"]   = L"※ 运行中的应用会立即或重启后生效；若系统默认无衬线字体映射到旧版 FontSubstitutes，建议重启系统以覆盖未挂钩系统对话框。";
    m["gui.footnote.mac.ide_restart"]  = L"※ 注册或更新快捷键映射后，需要重启对应 IDE 方可生效。";
    m["gui.footnote.apply_to_tray"]    = L"※ 更改后立即应用于 saeot 设置窗口（无需重启或注销）。";
    m["gui.fontsub.saved_metrics_instant"] = L"✓ 已保存并立即生效（WindowMetrics 已更新 · 部分 Shell 界面在重启资源管理器或重新登录后更新）";
    m["gui.fontsub.replaced_badge_tip"]         = L"已应用字体替换的项目（建议重启应用或系统以完全生效）";
    m["gui.fontsub.footnote.dirty"]             = L"有未保存更改 · 请点击 [保存并应用]";
    m["gui.fontsub.footnote.reboot_rec"]        = L"标记项建议重启系统以完全生效（已替换 %zu 项）";
    m["gui.fontsub.footnote.reboot_rec_restore"] = L"已恢复默认 · 建议重启系统以完全生效";
    m["gui.fontsub.footnote.active"]            = L"标记项已启用替换（%zu 项 · 部分应用需重启生效）";
    m["gui.fontsub.footnote.saved_instant"]     = L"标记项已保存并生效（%zu 项 · 部分 Shell 需重新登录更新）";
    m["gui.fontsub.footnote.none"]              = L"当前无生效的字体替换";

    // Transparent NFD -> NFC Non-English Rendering & Clipboard Detection
    m["nfd.render.off"]              = L"关闭（按原始 NFD 显示）";
    m["nfd.render.nfc_only"]         = L"开启 · 显示为 NFC（默认）";
    m["nfd.clip.off"]                = L"关闭";
    m["nfd.clip.notify"]             = L"检测到时通知 · 点击转为 NFC（默认）";
    m["nfd.clip.auto"]               = L"自动将剪贴板 NFD 转为 NFC";
    m["gui.sec.nfd"]                 = L"NFD";
    m["gui.nfd.desc"]                = L"将韩文字母分解、日文组合浊音/半浊音、越南语及欧洲语言组合变音符号等 NFD 字符串以 NFC 形态自然显示，不修改原始文件名或文本数据。";
    m["gui.lbl.nfd_render"]          = L"NFD → NFC 显示方式";
    m["gui.footnote.nfd_render"]     = L"※ 即时生效。仅在渲染层合成显示，不改动实际文件名与文本内容。";
    m["gui.lbl.nfd_clip"]            = L"剪贴板 NFD 检测与转换";
    m["gui.footnote.nfd_clip"]       = L"※ 仅对文本复制生效，安全忽略资源管理器文件复制（CF_HDROP）。";
    m["gui.nfd.test.header"]         = L"实时 NFC ↔ NFD 双向编辑测试";
    m["gui.nfd.test.desc"]           = L"编辑 NFC 或 NFD 任意一侧时，另一侧会实时同步。";
    m["gui.nfd.test.nfc_label"]      = L"NFC（组合形式）";
    m["gui.nfd.test.nfd_label"]      = L"NFD（分解形式）";
    m["gui.nfd.test.nfc_ph"]         = L"输入或粘贴 NFC 文本...";
    m["gui.nfd.test.nfd_ph"]         = L"输入或粘贴 NFD 文本...";
    m["gui.nfd.test.sample_ko"]      = L"韩语";
    m["gui.nfd.test.sample_ja"]      = L"日语";
    m["gui.nfd.test.sample_eu"]      = L"越南/欧洲";
    m["gui.nfd.test.sample_mix"]     = L"混合";
    m["gui.nfd.test.meta_nfc"]       = L"UTF-16: %zu 单元";
    m["gui.nfd.test.meta_nfd"]       = L"UTF-16: %zu 单元 · NFD %zu 处";
    m["menu.nfd_clip_normalize"]     = L"转换剪贴板 NFD → NFC（%zu 处 · \"%s\"）";
    m["balloon.nfd_clip.title"]      = L"剪贴板检测到 NFD 字符串";
    m["balloon.nfd_clip.msg"]        = L"检测到 %zu 处 NFD 分解字符（\"%s\"）。点击此通知或通过托盘菜单即可一键转为 NFC。";
    m["balloon.nfd_clip_auto.title"] = L"剪贴板 NFD → NFC 已自动转换";
    m["balloon.nfd_clip_auto.msg"]   = L"已自动将 %zu 处 NFD 分解字符转换为标准 NFC（\"%s\"）。";
    m["balloon.nfd_clip_done.title"] = L"剪贴板已转换为 NFC";
    m["balloon.nfd_clip_done.msg"]   = L"已将 %zu 处 NFD 分解字符转为标准 NFC 并写入剪贴板（\"%s\"）。";

    // System Settings Tab
    m["gui.nav.system"]                  = L"系统设计设置";
    m["gui.sys.banner.title"]            = L"Windows 外壳图标角标设置";
    m["gui.sys.banner.desc"]             = L"按主要图标尺寸隐藏快捷方式箭头与管理员盾牌角标，或替换为不遮挡图标美感的极简设计。";
    m["gui.sys.shortcut.title"]          = L"快捷方式箭头角标（左下角 · Shell Icons\\29）";
    m["gui.sys.shortcut.desc"]           = L"按主要图标尺寸隐藏 .lnk 快捷方式左下角的大箭头方块，或替换为精致极简角标。";
    m["gui.sys.shield.title"]            = L"管理员权限盾牌角标（右下角 · Shell Icons\\77）";
    m["gui.sys.shield.desc"]             = L"按主要图标尺寸隐藏管理员权限程序/快捷方式右下角的大型 UAC 盾牌，或替换为轻巧角标。";
    m["gui.sys.quick_all"]               = L"一键应用到全部尺寸：";
    m["gui.sys.preview.title"]           = L"各主要尺寸实时预览（与实际生成的多分辨率 .ico 一致）";
    m["gui.sys.size.16"]                 = L"小图标 (16–24 px)";
    m["gui.sys.size.32"]                 = L"中等图标 (32–40 px)";
    m["gui.sys.size.48"]                 = L"大图标 (48–64 px)";
    m["gui.sys.size.96"]                 = L"超大图标 (96–256 px)";
    m["gui.sys.size.16_short"]           = L"16 px";
    m["gui.sys.size.32_short"]           = L"32 px";
    m["gui.sys.size.48_short"]           = L"48 px";
    m["gui.sys.size.96_short"]           = L"96 px+";
    m["gui.sys.style.default"]           = L"Windows 默认";
    m["gui.sys.style.hidden"]            = L"隐藏（不显示）";
    m["gui.sys.style.shortcut.minimal"]  = L"极简角落箭头";
    m["gui.sys.style.shortcut.badge"]    = L"极简磨砂圆标";
    m["gui.sys.style.shortcut.dot"]      = L"超极简角落圆点";
    m["gui.sys.style.shield.minimal"]    = L"迷你单色盾牌";
    m["gui.sys.style.shield.badge"]      = L"迷你玻璃彩色盾牌";
    m["gui.sys.style.shield.dot"]        = L"超极简权限圆点";
    m["gui.sys.style.custom"]            = L"自定义 .ico 文件";
    m["gui.sys.custom_ico.lbl"]          = L"自定义 .ico 路径：";
    m["gui.sys.custom_ico.placeholder"]  = L"例如：C:\\Icons\\my_overlay.ico（留空则使用 Windows 默认）";
    m["gui.sys.custom_ico.browse"]       = L"浏览...";
    m["gui.sys.footnote"]                = L"※ 点击 [应用并重启资源管理器] 无需重启电脑，约 2 秒即可立即生效。若不重启资源管理器，将在重新登录或重启电脑后生效。将所有尺寸恢复为“Windows 默认”即可干净还原原注册表。";
    m["gui.sys.btn.save_apply"]          = L"保存并应用";
    m["gui.sys.btn.apply_restart_exp"]   = L"应用并重启资源管理器（立即生效）";
    m["gui.sys.btn.reset_default"]       = L"恢复 Windows 默认";
    m["gui.sys.status.clean"]            = L"与已保存设置一致。";
    m["gui.sys.status.dirty"]            = L"有未保存的更改 — 请点击下方按钮应用。";
    m["gui.sys.status.applied"]          = L"✓ 已应用 — 重启资源管理器或重新登录后图标将刷新。";
    m["gui.sys.status.applied_restarted"]= L"✓ 已应用并刷新资源管理器图标缓存（无需重启电脑，已立即生效）";
    m["gui.sys.status.reset"]            = L"✓ 已恢复 Windows 原生图标角标。";
    m["gui.sys.status.need_admin"]       = L"⚠ 修改 HKLM Shell Icons 需要管理员权限。";
    m["gui.sys.status.failed"]           = L"✗ 生成或应用图标文件失败。";
    m["gui.sys.status.restarting"]       = L"正在清理图标缓存并重启资源管理器...";
    m["balloon.sysicons_saved.title"]    = L"saeot — 系统图标";
    m["balloon.sysicons_saved.msg"]      = L"已应用快捷方式箭头与管理员盾牌角标设置。";
    m["balloon.sysicons_saved.msg_restarted"] = L"已清理图标缓存并重启资源管理器，更改已立即生效。";

    // Rendering & Compatibility Sub-Tabs (Exclusion List)
    m["gui.rend.tab.rendering"]          = L"渲染";
    m["gui.rend.tab.compat"]             = L"兼容性";
    m["gui.compat.title"]                = L"渲染例外列表";
    m["gui.compat.desc"]                 = L"列表中已启用的程序将跳过 saeot 字体渲染。关闭左侧开关可在保留条目的同时暂时恢复渲染。";
    m["gui.compat.add_placeholder"]      = L"输入可执行文件名或路径（例如：app.exe）";
    m["gui.compat.comment_placeholder"]  = L"简短备注（可选 · 例如：界面排版异常、内部工具）";
    m["gui.compat.btn.browse"]           = L"浏览...";
    m["gui.compat.btn.add"]              = L"添加";
    m["gui.compat.btn.remove"]           = L"移除";
    m["gui.compat.search_placeholder"]   = L"搜索例外列表（例如：exe 名称、备注、分类）...";
    m["gui.compat.summary_fmt"]          = L"用户例外 %zu 项（已启用 %zu 项）· 默认例外 %zu 项";
    m["gui.compat.sec.user"]             = L"用户自定义例外程序";
    m["gui.compat.user_empty"]           = L"尚未添加用户例外。请在上方输入可执行文件名 (.exe) 或浏览添加。";
    m["gui.compat.sec.builtin"]          = L"默认兼容性例外程序";
    m["gui.compat.builtin_badge"]        = L"默认例外 · 不可编辑";
    m["gui.compat.builtin_note"]         = L"为保障系统稳定、安全软件及反作弊兼容性，以下程序默认排除在 saeot 渲染之外。";
    m["gui.compat.no_match"]             = L"没有符合搜索条件的例外程序。";
    m["gui.compat.toggle_tip"]           = L"在列表中保留该条目并切换例外启用/停用状态。";
    m["gui.compat.state.active"]         = L"例外生效中";
    m["gui.compat.state.inactive"]       = L"已停用";
    m["gui.compat.locked_label"]         = L"不可编辑";
    m["gui.compat.locked_tip"]           = L"为保障兼容性与系统安全，此默认条目始终排除且不可编辑。";
    m["gui.compat.cat.system"]           = L"系统核心";
    m["gui.compat.cat.security"]         = L"安全 · 反作弊";
    m["gui.compat.cat.gpu"]              = L"GPU 守护进程";
    m["gui.compat.cat.cli"]              = L"CLI · 后台进程";
    m["gui.compat.cat.saeot"]            = L"saeot 内部";
    m["gui.compat.msg.invalid"]          = L"请输入有效的可执行文件名（例如：app.exe）。";
    m["gui.compat.msg.already_builtin"]  = L"“%s”已包含在默认兼容性例外列表中。";
    m["gui.compat.msg.duplicate"]        = L"“%s”已在用户例外列表中处于启用状态。";
    m["gui.compat.msg.added"]            = L"已将“%s”添加到渲染例外列表并应用。";
    m["gui.compat.msg.removed"]          = L"已将“%s”从渲染例外列表中移除。";
    m["gui.compat.msg.enabled"]          = L"已启用“%s”的渲染例外。";
    m["gui.compat.msg.disabled"]         = L"已停用“%s”的渲染例外（保留在列表中）。";
    m["gui.compat.msg.comment_updated"]  = L"已更新“%s”的备注。";

    // macOS Keyboard Input Top Tabs & Compatibility Exclusion List
    m["gui.macinput.top.main"]                     = L"macOS 风格键盘输入";
    m["gui.macinput.top.compat"]                   = L"兼容性";
    m["gui.macinput.compat.title"]                 = L"macOS 键盘输入例外列表";
    m["gui.macinput.compat.desc"]                  = L"当列表中已启用的程序处于活动窗口时，将跳过 macOS 特殊字符快捷键或子词光标移动并直接传递原始按键。关闭左侧开关可在保留条目的同时暂时恢复支持。";
    m["gui.macinput.compat.comment_placeholder"]   = L"简短备注（可选 · 例如：快捷键冲突、远程桌面）";
    m["gui.macinput.compat.target_lbl"]            = L"应用范围";
    m["gui.macinput.compat.target.both"]           = L"全部（特殊字符 + 子词）";
    m["gui.macinput.compat.target.chars"]          = L"仅 macOS 特殊字符快捷键";
    m["gui.macinput.compat.target.subword"]        = L"仅 macOS 风格子词光标移动";
    m["gui.macinput.compat.summary_fmt"]           = L"特殊字符 %zu 项（已启用 %zu 项）· 子词 %zu 项（已启用 %zu 项）· 默认例外 %zu 项";
    m["gui.macinput.compat.sec.chars"]             = L"macOS 特殊字符快捷键例外程序";
    m["gui.macinput.compat.chars_empty"]           = L"尚未添加特殊字符快捷键例外。请在上方输入可执行文件名 (.exe) 或浏览添加。";
    m["gui.macinput.compat.sec.subword"]           = L"macOS 风格子词光标移动例外程序";
    m["gui.macinput.compat.subword_empty"]         = L"尚未添加子词光标移动例外。请在上方输入可执行文件名 (.exe) 或浏览添加。";
    m["gui.macinput.compat.builtin_note"]          = L"为防止反作弊误报并保障游戏兼容性，以下程序与规则默认自动排除在 macOS 键盘输入钩子之外。";
    m["gui.macinput.compat.cat.active_ac"]         = L"反作弊 · 即时卸载";
    m["gui.macinput.compat.cat.idle_ac"]           = L"反作弊常驻服务";
    m["gui.macinput.compat.cat.game_auto"]         = L"游戏自动识别";
    m["gui.macinput.compat.msg.added"]             = L"已将“%s”添加到 macOS 键盘输入例外列表并应用。";
    m["gui.macinput.compat.msg.removed"]           = L"已将“%s”从 macOS 键盘输入例外列表中移除。";
    m["gui.macinput.compat.msg.enabled"]           = L"已启用“%s”的 macOS 键盘输入例外。";
    m["gui.macinput.compat.msg.disabled"]          = L"已停用“%s”的 macOS 键盘输入例外（保留在列表中）。";
    m["gui.macinput.compat.msg.duplicate"]         = L"“%s”已在所选例外列表中处于启用状态。";
    m["gui.macinput.compat.msg.already_builtin"]   = L"“%s”已包含在默认兼容性例外（反作弊与游戏保护）中。";
    m["gui.macinput.compat.msg.comment_updated"]   = L"已更新“%s”的备注。";

    // Install / Update Completion Restart Recommendation Dialog
    m["gui.rst.setup_title_install"] = L"saeot 安装完成";
    m["gui.rst.setup_title_upgrade"] = L"saeot 更新完成";
    m["gui.rst.setup_hdr_install"]   = L"v%s 安装已完成 — 建议重启系统";
    m["gui.rst.setup_hdr_upgrade"]   = L"已更新至 v%s — 建议重启系统";
    m["gui.rst.setup_hooked_hdr"]    = L"仍在使用旧版本的运行中进程（%zu 个）：";
    m["gui.rst.recommend_title"]     = L"建议重启系统";
    m["gui.rst.recommend_msg"]       = L"为确保所有正在运行的应用、系统界面、Shell 图标覆盖及字体缓存完整生效，建议重启 Windows。";
    m["gui.rst.explorer_hint"]       = L"如果暂时不方便重启电脑，可选择“重启 Explorer”立即刷新任务栏与桌面，或选择“稍后”在方便时重启。";
    m["gui.rst.btn_restart_sys"]     = L"重启系统";
    m["gui.rst.btn_restart_exp"]     = L"重启 Explorer";
    m["gui.rst.btn_later"]           = L"稍后";
    m["gui.rst.err_restart_sys"]     = L"无法启动系统重启，请通过开始菜单手动重启。";
    m["gui.rst.msg_restarting_exp"]  = L"正在安全重启 Windows 资源管理器 (Explorer)...";
    m["gui.rst.msg_restarted_exp"]   = L"已重启 Windows 资源管理器并刷新 Shell 与图标缓存。";
    m["gui.rst.err_restart_exp"]     = L"重启 Explorer 失败，请在方便时重启 Windows。";

    // Diagnostics Connected Sub-Tabs (Logs | Performance Monitor)
    m["gui.diag.tab.logs"]                 = L"日志";
    m["gui.diag.tab.perf"]                 = L"性能";
    m["gui.perf.banner.title"]             = L"saeot 资源与性能实时监控";
    m["gui.perf.banner.sub"]               = L"仅隔离统计 saeot 核心进程（服务/托盘）与挂钩应用内 saeot 渲染逻辑占用的资源，而非整机总用量。";
    m["gui.perf.state.live"]               = L"实时采集中 · 1秒";
    m["gui.perf.state.paused"]             = L"已暂停";
    m["gui.perf.btn.pause"]                = L"暂停";
    m["gui.perf.btn.resume"]               = L"继续";
    m["gui.perf.btn.refresh"]              = L"立即刷新";
    m["gui.perf.specs.title"]              = L"系统配置与 saeot 引擎规格";
    m["gui.perf.specs.cpu"]                = L"处理器 (CPU)";
    m["gui.perf.specs.gpu"]                = L"显卡 (GPU)";
    m["gui.perf.specs.ram"]                = L"系统内存 (RAM)";
    m["gui.perf.specs.ram_avail"]          = L"可用";
    m["gui.perf.specs.os"]                 = L"操作系统";
    m["gui.perf.specs.disp"]               = L"显示器配置";
    m["gui.perf.specs.disp_count"]         = L"已连接 %zu 台";
    m["gui.perf.specs.disp_primary"]       = L", 主屏";
    m["gui.perf.specs.saeot"]              = L"saeot 引擎规格";
    m["gui.perf.specs.cache_cap"]          = L"单进程字形缓存上限 %zu 项";
    m["gui.perf.chart.mem_title"]          = L"saeot 内存占用率与变化率";
    m["gui.perf.chart.mem_leg_share"]      = L"saeot 内存占比 (%)";
    m["gui.perf.chart.mem_leg_delta"]      = L"内存变化率 (Δ KB/s)";
    m["gui.perf.chart.io_title"]           = L"saeot I/O 速率与变化率";
    m["gui.perf.chart.io_leg_rate"]        = L"saeot I/O 吞吐量 (KB/s)";
    m["gui.perf.chart.io_leg_delta"]       = L"I/O 变化率 (Δ KB/s)";
    m["gui.perf.chart.cpugpu_title"]       = L"saeot CPU 与 GPU 使用率";
    m["gui.perf.chart.cpu_leg"]            = L"saeot CPU 使用率 (%)";
    m["gui.perf.chart.gpu_leg"]            = L"saeot GPU 使用率 (%)";
    m["gui.perf.chart.window_60s"]         = L"最近 60 秒";
    m["gui.perf.mem_sub"]                  = L"核心进程 %.1f MB · 钩子字形缓存 %.1f MB";
    m["gui.perf.io_sub"]                   = L"核心读写 %.1f KB/s · 钩子字体/镜像 I/O %.1f KB/s";
    m["gui.perf.cpugpu_sub"]               = L"CPU（核心 %.2f%% + 钩子逻辑 %.2f%%）· GPU（核心 %.2f%% + 钩子管线 %.2f%% · 显存 %.1f MB）· 缓存命中 %.1f%% · 渲染 %.0f/s";
    m["gui.perf.procs.title"]              = L"saeot 进程";
    m["gui.perf.procs.sub"]                = L"当前正在运行的 saeot 相关进程的实时 CPU、GPU、内存与 I/O 使用情况。";
    m["gui.perf.procs.summary"]            = L"运行中 %zu 个";
    m["gui.perf.procs.summary_short"]      = L"核心 %zu · 挂钩 %zu 个";
    m["gui.perf.procs.search_placeholder"] = L"按进程名、PID、角色或窗口标题筛选...";
    m["gui.perf.procs.col_proc"]           = L"进程";
    m["gui.perf.procs.col_pid"]            = L"PID";
    m["gui.perf.procs.col_arch"]           = L"架构";
    m["gui.perf.procs.col_mode"]           = L"角色";
    m["gui.perf.procs.col_cpu"]            = L"saeot CPU";
    m["gui.perf.procs.col_gpu"]            = L"saeot GPU";
    m["gui.perf.procs.col_mem"]            = L"saeot 内存";
    m["gui.perf.procs.col_io"]             = L"saeot I/O";
    m["gui.perf.procs.col_title"]          = L"窗口标题";
    m["gui.perf.procs.empty"]              = L"暂未检测到 saeot 相关进程。";
    m["gui.perf.procs.no_match"]           = L"没有符合筛选条件的进程。";
    m["gui.perf.procs.tip_host_ram"]       = L"宿主进程总工作集";
    m["gui.perf.procs.tip_hit_rate"]       = L"字形缓存命中率";
    m["gui.perf.role.svc"]                 = L"后台服务";
    m["gui.perf.role.tray"]                = L"托盘 · 设置界面";
    m["gui.perf.role.helper32"]            = L"32 位 WoW64 辅助";
    m["gui.perf.role.cli"]                 = L"CLI 工具";
    m["gui.perf.role.setup"]               = L"安装 · 更新程序";
    m["gui.perf.mode.core"]                = L"saeot 核心";
    m["gui.perf.mode.full"]                = L"完整挂钩";
    m["gui.perf.mode.shell_xaml"]          = L"Shell XAML 安全";
    m["gui.perf.mode.safe_font"]           = L"安全仅字体";
    m["gui.perf.mode.office_c2r"]          = L"Office C2R";
    m["gui.perf.mode.console"]             = L"控制台兼容";
    m["gui.perf.mode.ext_ft"]              = L"外部 FreeType";
    m["gui.perf.mode.self_tray"]           = L"设置界面本身";
    m["gui.perf.mode.hooked"]              = L"已挂钩";

    // Error Notification Dedup, Silent Mode, Red Tray Alert Badge & Diag Quick-Exclude
    m["tray.tip.error_suffix"]             = L"⚠ %zu 条错误";
    m["menu.diag_errors"]                  = L"⚠ 查看错误日志 (%zu)...";
    m["gui.chk.error_notifications"]       = L"发生错误时显示 Windows 系统通知";
    m["gui.footnote.error_notifications"]  = L"※ 同类型错误按进程种类最多通知一次。关闭后将不再弹出系统通知，仅在托盘图标上以红色感叹号(!)徽标提示。";
    m["gui.diag.col_action"]               = L"快捷操作";
    m["gui.diag.btn_quick_exclude"]        = L"加入排除列表";
    m["gui.diag.btn_excluded_done"]        = L"已加入排除";
    m["gui.diag.action_taken"]             = L"已采取措施";
    m["gui.diag.tip_quick_exclude"]        = L"立即将“%s”同时添加到 saeot 渲染排除列表与 macOS 快捷键排除列表。";
    m["gui.diag.tip_excluded_done"]        = L"“%s”已存在于 saeot 渲染与 macOS 快捷键排除列表中。";
    m["gui.diag.exclude_comment_fmt"]      = L"从错误日志添加 (%s)";
    m["gui.diag.exclude_comment_default"]  = L"从错误日志添加";
    m["gui.diag.msg_excluded_both"]        = L"已将“%s”同时添加到 saeot 渲染与 macOS 快捷键排除列表并立即生效。";
    m["gui.diag.msg_already_excluded"]     = L"“%s”已同时存在于两个排除列表中。";
    m["gui.diag.msg_exclude_failed"]       = L"保存排除列表失败，请稍后重试。";

    // Snake Mini-Game
    m["gui.nav.snake"]                     = L"贪吃蛇";
    m["gui.snake.highscores.title"]        = L"贪吃蛇最高记录";
    m["gui.snake.btn.challenge"]           = L"挑战";
    m["gui.snake.col.score"]               = L"获得分数";
    m["gui.snake.col.stage"]               = L"到达关卡";
    m["gui.snake.col.date"]                = L"记录日期";
    m["gui.snake.highscores.empty"]        = L"暂无记录。点击 [挑战] 按钮开始 1,000 关贪吃蛇挑战。";
    m["gui.snake.page.title"]              = L"贪吃蛇";
    m["gui.snake.page.desc"]               = L"仅凭 1 条生命挑战不间断的 1,000 个激进递进关卡。网格规模随难度动态扩展，画面从子像素风格逐渐演变为柔和的 Saeot 渲染风格。";
    m["gui.snake.hud.stage"]               = L"关卡 %d / %d";
    m["gui.snake.hud.score"]               = L"分数 %d";
    m["gui.snake.hud.food"]                = L"目标 %d / %d";
    m["gui.snake.hud.grid"]                = L"网格 %d×%d";
    m["gui.snake.hud.lives"]               = L"生命 %d";
    m["gui.snake.hud.style"]               = L"子像素 → Saeot %d%%";
    m["gui.snake.banner.grid_up"]          = L"网格扩展 %d×%d";
    m["gui.snake.btn.start"]               = L"开始";
    m["gui.snake.btn.pause"]               = L"暂停";
    m["gui.snake.btn.resume"]              = L"继续";
    m["gui.snake.btn.restart"]             = L"重新开始";
    m["gui.snake.btn.quit"]                = L"结束游戏";
    m["gui.snake.overlay.ready_title"]     = L"准备就绪";
    m["gui.snake.overlay.ready_sub"]       = L"按方向键(↑↓←→) 或 WASD 开始 · Space / P 暂停 · 仅 1 条生命。";
    m["gui.snake.overlay.paused_title"]    = L"已暂停";
    m["gui.snake.overlay.paused_sub"]      = L"按 Space 或点击 [继续] 恢复游戏。";
    m["gui.snake.overlay.clear_title"]     = L"第 %d 关通关！";
    m["gui.snake.overlay.clear_sub"]       = L"正在进入下一关...";
    m["gui.snake.overlay.gameover_title"]  = L"游戏结束";
    m["gui.snake.overlay.gameover_sub"]    = L"最终分数 %d · 到达关卡 %d / 1000";
    m["gui.snake.overlay.victory_title"]   = L"全部 1,000 关完美通关！";
    m["gui.snake.overlay.victory_sub"]     = L"最终分数 %d · Saeot 渲染达成！";
    m["gui.snake.overlay.new_record"]      = L"★ 已载入贪吃蛇最高记录 Top 10！";
    m["gui.snake.controls_hint"]           = L"操作: ↑ ↓ ← → 或 W A S D · 暂停: Space / P · 为保证公平，采用固定 4:3 比例 (20×15 → 48×36 动态网格) 显示。";
}

} // namespace saeot::i18n
