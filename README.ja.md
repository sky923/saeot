<p align="center">
  <img src="docs-site/assets/app-icon-256.png" alt="saeot (새옷) アプリアイコン" width="88" height="88" />
</p>

# saeot (새옷) — Windows 10 / 11 純粋グレースケールフォント & カラー絵文字エンジン

<p align="center">
  <a href="README.md">English</a> · <a href="README.ko.md">한국어</a> · <strong>日本語</strong> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="FAQ.md">FAQ</a> · <a href="SECURITY.md">セキュリティ方針</a> · <a href="https://sky923.github.io/saeot/">公式サイト</a>
</p>

<p align="center">
  <a href="https://sky923.github.io/saeot/"><img src="https://img.shields.io/badge/Website-sky923.github.io%2Fsaeot-047857?style=flat-square" alt="Website" /></a>
  <a href="https://github.com/sky923/saeot/releases"><img src="https://img.shields.io/github/v/release/sky923/saeot?style=flat-square&color=047857&label=Release" alt="最新安定版" /></a>
  <a href="https://github.com/sky923/saeot/stargazers"><img src="https://img.shields.io/github/stars/sky923/saeot?style=flat-square" alt="GitHub Stars" /></a>
  <img src="https://img.shields.io/badge/Windows%2010%20%2F%2011-x64%20%7C%20x86%20%7C%20ARM64-0078d4?style=flat-square" alt="Windows 10 / 11 x64 x86 ARM64" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20(FTL%20%2B%20BSD--2--Clause)-blue?style=flat-square" alt="License" /></a>
  <img src="https://img.shields.io/badge/i18n-EN%20%7C%20한국어%20%7C%20日本語%20%7C%20简体中文%20%7C%20繁體中文-6366f1?style=flat-square" alt="Multilanguage" />
</p>

<p align="center">
  <a href="#動作構造">動作構造</a> · <a href="#主な機能">主な機能</a> · <a href="#インストールとビルド">インストール・ビルド</a> · <a href="#ブラウザアプリ別の適用範囲">ブラウザ対応</a> · <a href="#ドキュメント一覧">ドキュメント</a>
</p>

**saeot（새옷）** は、ClearType の RGB 色にじみと強いグリッドヒンティングの代わりに **FreeType 2.13.3** のノンヒント・グレースケールと光学ステム補正を適用するオープンソースエンジンです。エクスプローラー、ブラウザ、IDE、`conhost.exe`、レガシー Win32 タイトルバーまで **OS ファイルを変更せず** 鮮明な文字とフルカラー絵文字を描画します。

- **公式サイト（5言語対応）**: https://sky923.github.io/saeot/
- **リリース（`master` = Release · `develop` = Beta）**: https://github.com/sky923/saeot/releases
- **FAQ**: [FAQ.md](FAQ.md)

<p align="center">
  <img src="docs-site/assets/comparison-macos-vs-native.png" alt="saeot 純粋グレースケール + カラー絵文字 vs Windows 標準 ClearType 1:1 比較" width="880" />
</p>

> [!IMPORTANT]
> **セキュリティ・安全性のご案内**
> - **未署名ビルド**: [GitHub Actions](.github/workflows/build-release.yml) で公開ビルドされ `SHA256SUMS.txt` を提供します。SmartScreen や Smart App Control の警告が出る場合は [SECURITY.md](SECURITY.md)・[FAQ.md](FAQ.md) を参照してください。
> - **アンチチート**: 保護された OS/PPL・主要アンチチートプロセスは既定除外（`ObRegisterCallbacks` 検知）。競技ゲーム（Vanguard・EAC・BattlEye・FACEIT）前は `Ctrl+Alt+Shift+F12` での一時停止を推奨します。
> - **100% ローカル動作**: テレメトリなし。エラーのみ `%ProgramData%\saeot\logs\saeot_errors.jsonl` に保存します（`saeot_diag.jsonl` は既定オフ）。
> - **ARM64**: CI クロスコンパイル対応（実機検証は継続中）。

---

## 動作構造

```mermaid
flowchart LR
    U["ユーザー制御\nsaeot_tray (WinUI 3)\nsaeot_cli"] <--> IPC[("SharedControl IPC v2\nロックフリー原子的状態・通知")]
    IPC <--> SVC["saeot_svc.exe\nWinEvent + 500ms 差分監視\nサンドボックス・非表示 CUI 除外"]
    SVC -->|"安全な GUI プロセスへ選択注入\n(x86 は saeot_helper32)"| HOOK["saeot_hook*.dll\nGDI · Uniscribe · DirectWrite\nDirect2D · GDI+ · タイトルバー"]
    HOOK --> FT["MacOSFreeTypeEngine\nノンヒント · ステム補正 · EBDT 回避\nカラー絵文字 · 専用記号 · 多言語フォールバック"]
    HOOK -->|"例外・SEH 時は即座に標準パスへ復帰"| ERR["saeot_errors.jsonl\n+ 設定画面の日本語解説"]
```

---

## 主な機能

| 分野 | 概要 |
|---|---|
| **依存ゼロのネイティブ構成** | Windows 10 (1809+/22H2)・Windows 11（`x64`・`x86`・`ARM64`）静的 `/MT` — **外部 DLL 0 個・OS ファイル無改変**。 |
| **全レイヤーのフォント描画** | GDI（8K `16384×2048`）・Uniscribe・DirectWrite（`dwrite`/`DWriteCore`）・Direct2D・GDI+（`PARGB`）・Java Swing/JBR（`freetype.dll`）・表示 `conhost.exe`・対話型 MSI・レガシータイトルバー。 |
| **透過 NFD → NFC・クリップボード検知** | 元テキスト・ファイル名を変更せずハングル字母・仮名濁点/半濁点・ベトナム語/欧州結合文字を DirectWrite・Uniscribe・GDI・GDI+ およびターミナル（`wt.exe` PowerShell/Git Bash、`conhost`）で自然に NFC 表示。双方向 NFC↔NFD テストと **クリップボード NFD 通知/変換**（`CF_HDROP` 除外）を搭載。 |
| **3階層フォント置換** | **フォント群ルール > Windows UI（サイズ指定含む）> 共通スタイル** を Win32 と WinUI 3/XAML に適用。`*` 置換バッジ・欠落領域フォールバック・アプリ内コピー/貼付・循環遮断。 |
| **カラー絵文字 & 専用記号** | `COLRv1`/`sbix`/`CBDT` カラー絵文字（ZWJ・肌色・キーキャップ）と **Saeot Symbols**（``, `⌘⌥⌃⇧`, 任天堂, Tux）を有効中のみ提供（フォント置換時も維持）。 |
| **HiDPI タイトルバー & シェルアイコン** | `100%~600%` DPI・11種ウィンドウ枠の 0px 整列、1:1 ドラッグ追従、サイズ別のショートカット矢印・UAC 盾アイコン変更。 |
| **macOS キー入力支援 *(実験的)*** | **特殊文字ショートカット**・**サブワード移動**・**互換性** の3タブ統合：94種 Option（`⌥`/`⌥+⇧`）入力（デッドキー1打・Google Docs PNG 自動貼付は既定オフ）、サブワード移動/削除、例外トグル・メモ・標準アンチチート/ゲーム保護一覧。 |
| **詳細制御・性能モニター・自動更新** | システムテーマ連動・常時深度シャドウ WinUI 3 設定画面、統合 **診断・ログ**（ログ・saeot 専用性能モニター・EBDT）、**一般** 自動更新確認（`release`/`beta` SHA-256）、トレイ赤 `!` 未読エラーバッジ、5言語内蔵。 |
| **7段階安全装置 & 0.001秒復帰** | `LastErrorGuard`、カーネルサンドボックス・アンチチート3重隔離、SEH サーキットブレーカー、**`Ctrl+Alt+Shift+F12`** 即時復旧。 |

### WinUI 3 リアルタイム設定画面

<p align="center">
  <img src="docs-site/assets/settings-en.png" alt="saeot WinUI 3 設定画面 — レンダリングとリアルタイムプレビュー" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/nfd-en.png" alt="saeot WinUI 3 — 透過 NFD → NFC 描画・クリップボード NFD 検知" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/macinput-en.png" alt="saeot WinUI 3 — macOS キー入力支援" width="840" />
</p>
<p align="center">
  <img src="docs-site/assets/brand-icons-showcase.png" alt="saeot アプリアイコンおよび Windows 11 3状態トレイアイコン" width="840" />
</p>

---

## インストールとビルド

### 1) システムインストーラー（推奨）

[GitHub Releases](https://github.com/sky923/saeot/releases) から `saeot-v2.18.2-win11-<arch>-setup.exe`（`x64` / `arm64` / `x86`）をダウンロードして実行します。

> [!NOTE]
> **Windows 11 Smart App Control (SAC):** 未署名ビルドのため SAC が *オン* の環境ではブロックされます。**Windows セキュリティ → アプリとブラウザー コントロール → スマート アプリ コントロールの設定** を *オフ* にしてください（Defender・SmartScreen は維持されます）。詳細: [FAQ.md](FAQ.md)

| 操作 | コマンド | 概要 |
|---|---|---|
| **対話インストール** | `saeot-*-setup.exe` | UAC → 利用規約 → 導入先（既定 `C:\Program Files\saeot`）→ 自動起動 |
| **サイレント導入** | `saeot-*-setup.exe /S [/DIR="D:\Apps\saeot"]` | 無人インストール（規約表示・自動同意） |
| **完全アンインストール** | `saeot_setup.exe /UNINSTALL [/DELETE-SETTINGS \| /KEEP-SETTINGS]` | `.ini` 削除/保持を選択（フラグで質問省略） |
| **CLI 制御** | `saeot_cli status [--brief \| --font <名>]` · `nfd-render` · `nfd-clipboard` · `fontsub` · `system` · `macinput` · `upgrade` | 状態診断、NFD→NFC・クリップボード設定、フォント追跡、シェルアイコン、更新チャンネル切替、SHA-256 更新 |
| **即時ロールバック** | `Ctrl + Alt + Shift + F12` | `0.001秒` で標準 ClearType に復元 |
| **手動アンインストール** | [手順ガイド](docs/04-safety-and-recovery.md#manual-uninstall) · [Web ガイド ↗](https://sky923.github.io/saeot/download.html#manual-uninstall) | Windows 標準機能のみでタスク・レジストリ・ファイルを完全削除 |

### 2) ソースからのビルド

```powershell
# 1. サブモジュール込みでクローン (FreeType 2.13.3 + MinHook v1.3.4)
git clone --recursive https://github.com/sky923/saeot.git
cd saeot

# 2. ビルド環境の確認 (-InstallMissing で不足ツールを導入)
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-build-env.ps1

# 3. Release ビルド + インストーラー・ZIP 生成 [一般ユーザー]
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package

# 4. 288項目自動テスト実行 [一般ユーザー]
.\dist\x64\saeot_tests.exe

# 5. 自動起動登録 / 完全削除 [管理者推奨]
.\dist\x64\saeot_cli.exe install
.\dist\x64\saeot_cli.exe uninstall
```

---

## ブラウザ・アプリ別の適用範囲

| ブラウザ / フレームワーク | UI | 本文レンダリング | 備考 |
|---|---|---|---|
| **Mozilla Firefox** *(推奨)* | **FreeType 直接適用** *(親・WebRender)* | **親・WebRender GPU 直接適用** | コンテンツ `Win32kLockdown`・`CIG+ACG` 保護（`SANDBOX (Lock)`） |
| **Chrome · Edge · WebView2** | **ネイティブ UI のみ FreeType 直接適用** *(WebUI 設定・DevTools・WebView2 は CIG OS 補正)* | **`Avalon.Graphics` + `unhint_cache`/`ebdt_cache` ミラー (+ 任意漢字補強)** | カーネル CIG（`MicrosoftSignedOnly`）維持・GPU/ユーティリティ除外・既定 `off`、`hanja` で漢字補強 |
| **Windows 11 最新アプリ (WinUI 2 / 3)** | **非 CIG アプリは FreeType 直接適用** *(エクスプローラー・メモ帳・ターミナル・設定／署名ロックアプリは OS 補正)* | **DirectWrite（`dwrite`/`DWriteCore`）FreeType + Direct2D グレースケール・カラー絵文字** | AppContainer ACL 自動設定・起動済みアプリは1回再起動・CIG ストアアプリ/WebView2 は OS 補正 |
| **Electron · Qt · CEF · MFC · Win32** | **GDI・DirectWrite 基盤 UI に FreeType 直接適用** *(独自ラスタライザ・CIG/ACG 除外)* | **DirectWrite・GDI・GDI+・`GetGlyphOutline`** | 早期 APC 注入、CEF/GPU オーバーレイは安全フォント専用モード、Qt 96 DPI 欠け防止 |
| **Windows コンソール (`conhost.exe`)** | **表示ウィンドウのみ FreeType 直接適用** *(タイトルバー含む・ConPTY 除外)* | **GDI・Uniscribe 可変 `wght`・カラー絵文字・`Raster Fonts` ハイブリッド** | ヘッドレス ConPTY 除外（`HEADLESS`） |

---

## ドキュメント一覧

| ドキュメント | 内容 |
|---|---|
| [README.md](README.md) · [README.ko.md](README.ko.md) · [README.zh-CN.md](README.zh-CN.md) · [README.zh-TW.md](README.zh-TW.md) | English · 한국어 · 简体中文 · 繁體中文 README |
| [FAQ.md](FAQ.md) | よくある質問（セキュリティ・アンチチート・MacType・CIG・DPI・復旧） |
| [SECURITY.md](SECURITY.md) | 権限境界、未署名検証、除外プロセス、脆弱性報告 |
| [docs/01-architecture.md](docs/01-architecture.md) | システム構成・ランタイムシーケンス・モジュール一覧 *(KO)* |
| [docs/02-macos-rendering-spec.md](docs/02-macos-rendering-spec.md) | 6段階描画パイプライン・フォールバック・プリセット *(KO)* |
| [docs/03-windows-font-apis.md](docs/03-windows-font-apis.md) | API フックマップ・Chrome/Edge CIG 二重補正 *(KO)* |
| [docs/04-safety-and-recovery.md](docs/04-safety-and-recovery.md) | 7段階安全機構・除外一覧・復旧・手動アンインストール *(KO)* |
| [docs/05-build-and-deployment.md](docs/05-build-and-deployment.md) | ビルド/配布パイプライン・CLI リファレンス *(KO)* |
| [docs/06-changelog-and-worklog.md](docs/06-changelog-and-worklog.md) | リリース履歴・検証ログ *(KO)* |
| [docs/07-color-emoji-rendering.md](docs/07-color-emoji-rendering.md) | カラー絵文字形式・`conhost.exe`・タイトルバー仕様 *(KO)* |
| [lang/README.md](lang/README.md) | `.lang` 言語パック追加ガイド |

---

## ライセンスとサードパーティ表記

| コンポーネント | ライセンス | 備考 |
|---|---|---|
| **saeot & ARM64 インラインフック** | [MIT License](LICENSE) | Copyright © 2026-2027 sky923 · 独自実装、外部ランタイム DLL 0 個 |
| **FreeType 2.13.3** | The FreeType Project License (FTL) | Portions © 2024 The FreeType Project — [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) |
| **MinHook v1.3.4 & HDE 32/64** | BSD 2-Clause License | x86/x64 ビルドに静的リンク |

---

*Copyright © 2026-2027 sky923 (saeot) · MIT License*
