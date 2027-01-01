<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) 应用图标" width="88" height="88" />
</p>

# saeot (새옷) — Windows 10 / 11 纯灰度字体与全彩 Emoji 渲染引擎

<p align="center">
  <a href="README.md">English</a> · <a href="README.ko.md">한국어</a> · <a href="README.ja.md">日本語</a> · <strong>简体中文</strong> · <a href="README.zh-TW.md">繁體中文</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">安全与信任</a> · <a href="https://sky923.github.io/saeot/">官方网站</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-047857?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=047857&label=Release" alt="最新稳定版" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 10 / 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-EN%20%7C%20한국어%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

<p align="center">
  <a href="#工作流程">工作流程</a> · <a href="#核心特性">核心特性</a> · <a href="#安装与源码构建">安装与构建</a> · <a href="#浏览器与应用覆盖范围">浏览器覆盖</a> · <a href="#文档目录">文档</a>
</p>

**saeot（새옷）** 使用 **FreeType 2.13.3** 无微调（Unhinted）纯灰度与光学笔画增强管线，替代 Windows ClearType 的 RGB 彩边与强网格对齐。**无需修改任何系统文件**，即可在资源管理器、浏览器、IDE、`conhost.exe` 及传统 Win32 标题栏呈现清晰字体与全彩 Emoji。

- **官方网站（5 种语言）**: https://sky923.github.io/saeot/
- **版本下载（`master` = Release · `develop` = Beta）**: https://github.com/sky923/saeot/releases
- **常见问题**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot 纯灰度 + 全彩 Emoji 与 Windows ClearType 1:1 像素对比" width="880" />
</p>

> [!IMPORTANT]
> **安全与信任提示**
> - **未签名构建**: 通过 [GitHub Actions](.github/workflows/build-release.yml) 公开编译并提供 `SHA256SUMS.txt`。如遇 SmartScreen 或智能应用控制（SAC）提示，请查看 [SECURITY.md](SECURITY.md) 与 [FAQ.md](FAQ.md)。
> - **反作弊保护**: 默认排除受保护 OS/PPL 及主流反作弊进程（自动检测 `ObRegisterCallbacks`）。游玩竞技游戏（Vanguard、EAC、BattlEye、FACEIT）前建议按 `Ctrl+Alt+Shift+F12` 暂停。
> - **纯本地运行**: 零遥测。仅将错误记录至 `%ProgramData%\saeot\logs\saeot_errors.jsonl`（`saeot_diag.jsonl` 默认关闭）。
> - **ARM64**: 已在 CI 交叉编译，实体 ARM64 硬件验证仍在推进中。

---

## 工作流程

```mermaid
flowchart LR
    U["用户控制\nsaeot_tray (WinUI 3)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\n无锁原子状态与告警")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 增量扫描\n沙箱与无头 CUI 过滤"]
    SVC -->|"选择性注入安全 GUI 进程\n(x86 由 saeot_helper32 负责)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · 标题栏覆盖层"]
    HOOK --> FT["MacOSFreeTypeEngine\n无微调 · 笔画加黑 · EBDT 绕过\nCOLRv1/sbix Emoji · 多语种回退"]
    HOOK -->|"异常 / SEH 即刻回退原生渲染"| ERR["saeot_errors.jsonl\n+ 设置窗口直白错误解析"]
```

---

## 核心特性

| 领域 | 亮点 |
|---|---|
| **零依赖原生构建** | 支持 Windows 10 (1809+/22H2) 与 Windows 11（`x64` / `x86` / `ARM64`），静态 `/MT` CRT — **0 外部 DLL、0 系统文件修改**。 |
| **全栈字体渲染** | 覆盖 GDI（支持 8K `16384×2048`）、Uniscribe、DirectWrite（`dwrite`/`DWriteCore`）、Direct2D、GDI+（`PARGB`）、Java Swing/JBR（`freetype.dll`）、可见 `conhost.exe`、交互式 MSI 与传统 Win32 标题栏。 |
| **透明 NFD → NFC 与剪贴板检测** | 不修改原文本与文件名，透明将韩文字母、日文浊音/半浊音及越南/欧洲组合字符在 DirectWrite/Uniscribe/GDI/GDI+ 及终端（`wt.exe` PowerShell/Git Bash、`conhost`）中自然按 NFC 渲染，并提供实时 NFC↔NFD 双向测试与 **剪贴板 NFD 通知/转换**（跳过 `CF_HDROP` 文件复制）。 |
| **三级全局字体替换** | 按 **自定义字体规则 > Windows UI（含字号）> 通用样式** 优先级作用于 Win32 与 WinUI 3/XAML，支持 `*` 替换角标、缺失字符区补全、应用内复制/粘贴与循环拦截。 |
| **全彩 Emoji 与专属符号** | 支持 `COLRv1`/`sbix`/`CBDT` 全彩 Emoji（ZWJ、肤色、键帽）及运行期生效的 **Saeot Symbols**（``、`⌘⌥⌃⇧`、Nintendo、Tux），字体替换下完整保留。 |
| **HiDPI 标题栏与 Shell 图标** | `100%–600%` DPI 与 11 种边框 0px 对齐、1:1 拖拽跟随，支持按图标尺寸自定义快捷方式箭头与 UAC 盾牌图标。 |
| **macOS 键盘输入 *(实验性)*** | **特殊字符快捷键** · **子词光标移动** · **兼容性** 三标签集成：94 种 Option（`⌥`/`⌥+⇧`）快捷键（死键一击直出，Google Docs PNG 自动粘贴默认关闭）、子词移动/删除、例外开关/备注与只读内置反作弊/游戏保护清单。 |
| **精细控制、性能监视与自动更新** | 跟随系统主题色与常驻景深阴影的 WinUI 3 设置窗口，整合 **诊断与日志**（日志·saeot 专用性能监视·EBDT）、**常规** 自动更新检查（`release`/`beta` SHA-256）、托盘红色 `!` 未读错误角标与 5 种内置语言。 |
| **7 层安全防护与 0.001s 还原** | `LastErrorGuard`、内核沙箱与三层反作弊隔离、SEH 熔断器、直白错误面板，按 **`Ctrl+Alt+Shift+F12`** 即刻复原。 |

### WinUI 3 实时设置窗口

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot WinUI 3 设置窗口 — 渲染与实时 FreeType 预览" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/nfd-en.png" alt="saeot WinUI 3 — 透明 NFD → NFC 渲染与剪贴板 NFD 检测" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot WinUI 3 — macOS 键盘输入" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot 应用图标与 Windows 11 三态托盘图标" width="840" />
</p>

---

## 安装与源码构建

### 1) 系统安装包（推荐）

前往 [GitHub Releases](https://github.com/sky923/saeot/releases) 下载 `saeot-v2.18.0-win11-<arch>-setup.exe`（`x64` / `arm64` / `x86`）运行安装。

> [!NOTE]
> **Windows 11 智能应用控制 (SAC):** 开启 SAC 时会拦截未签名程序（无“仍要运行”按钮）。请在 **Windows 安全中心 → 应用和浏览器控制 → 智能应用控制设置** 中设为 *关闭*（Defender 与 SmartScreen 保持启用）。详情见 [FAQ.md](FAQ.md)。

| 操作 | 命令 | 说明 |
|---|---|---|
| **交互安装** | `saeot-*-setup.exe` | UAC → 用户条款 → 目标路径（默认 `C:\Program Files\saeot`）→ 自动启动 |
| **静默安装** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | 无人值守安装（展示并自动同意条款） |
| **彻底卸载** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | 询问是否删除 `.ini` 设置，传入参数可跳过提示 |
| **CLI 控制** | `saeot_cli status [--brief \| --font <名>]` · `nfd-render` · `nfd-clipboard` · `fontsub` · `system` · `macinput` · `upgrade` | 诊断报告、NFD→NFC 与剪贴板设置、字体追踪、Shell 图标、通道切换（`release`/`beta`）与 SHA-256 升级 |
| **即时恢复** | `Ctrl + Alt + Shift + F12` | `0.001 秒` 恢复 Windows 原生 ClearType |
| **手动卸载** | [分步指南](docs/04-safety-and-recovery.md#manual-uninstall) · [网页指南 ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | 仅用系统自带工具清理计划任务、注册表与文件 |

### 2) 从源码构建

```powershell
# 1. 克隆仓库及子模块 (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. 检查编译环境（加 -InstallMissing 自动补装工具）
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. 编译 Release + 生成安装包与 ZIP [普通用户]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 运行 288 项自动化测试 [普通用户]
.\dist\x64\saeot_tests.exe

# 5. 注册自启动 / 完全卸载 [建议管理员]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## 浏览器与应用覆盖范围

| 浏览器 / 框架 | 界面 UI | 正文渲染 | 备注 |
|---|---|---|---|
| **Mozilla Firefox** *(推荐)* | **FreeType 直接渲染** *(主进程 + WebRender)* | **主进程与 WebRender GPU 直接渲染** | 尊重内容进程 `Win32kLockdown` 与 `CIG+ACG` 沙箱（`SANDBOX (Lock)`） |
| **Chrome · Edge · WebView2** | **仅原生浏览器 UI 直接渲染** *(WebUI 设置/DevTools 与 WebView2 走 CIG 系统校准)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` 镜像（+ 可选汉字增强）** | 尊重内核 CIG（`MicrosoftSignedOnly`）；跳过 GPU/工具子进程；默认 `off`，选 `hanja` 增强汉字 |
| **Windows 11 现代应用 (WinUI 2 / 3)** | **非 CIG 应用直接渲染** *(资源管理器、记事本、终端、设置；签名锁定应用走系统校准)* | **DirectWrite（`dwrite`/`DWriteCore`）FreeType + Direct2D 灰度与全彩 Emoji** | 安装时配置 AppContainer ACL；已打开的 WinUI 应用重启一次即可生效 |
| **Electron · Qt · CEF · MFC · Win32** | **GDI / DirectWrite 界面直接渲染** *(不含自研光栅化器及 CIG/ACG 应用)* | **DirectWrite、GDI、GDI+ 与 `GetGlyphOutline`** | 早期 `QueueUserAPC` 注入、CEF/GPU 叠加安全纯字体模式、Qt 96 DPI 零裁剪 |
| **Windows 控制台 (`conhost.exe`)** | **仅可见窗口直接渲染** *(含标题栏；跳过 ConPTY)* | **GDI/Uniscribe 可变 `wght`、全彩 Emoji 与混合 `Raster Fonts`** | 跳过无头 ConPTY（`HEADLESS`） |

---

## 文档目录

| 文档 | 说明 |
|---|---|
| [README.md](README.md) · [README.ko.md](README.ko.md) · [README.ja.md](README.ja.md) · [README.zh-TW.md](README.zh-TW.md) | English · 한국어 · 日本語 · 繁體中文 README |
| [FAQ.md](FAQ.md) | 常见问题（安全、反作弊、MacType、CIG、DPI、恢复） |
| [SECURITY.md](SECURITY.md) | 权限边界、未签名校验、排除进程与漏洞反馈 |
| [docs/01-architecture.md](docs/01-architecture.md) | 系统架构、运行时序与模块说明 *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 六阶段渲染管线、回退链与预设 *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | API Hook 映射与 Chrome/Edge CIG 双重校准 *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 七层安全保护、排除列表、恢复与手动卸载 *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | 构建打包流水线与 CLI 参考 *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | 版本更新日志与验证记录 *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | 彩色 Emoji 格式、`conhost.exe` 与 Win32 标题栏覆盖层 *(KO)* |
| [lang/README.md](lang/README.md) | `.lang` 多语言包扩展示例 |

---

## 许可证与第三方声明

| 组件 | 许可证 | 备注 |
|---|---|---|
| **saeot 与 ARM64 内联 Hook** | [MIT License](LICENSE) | Copyright © 2026-2027 sky923 · 原创实现，0 外部运行库 DLL |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 构建静态链接 |

---

*Copyright © 2026-2027 sky923 (saeot) · MIT License*
