# saeot (새옷) 다국어 언어팩 가이드 / Localization Guide

`saeot`은 **한국어(`ko`)**, **English(`en`)**, **日本語(`ja`)**, **简体中文(`zh-cn`)**, **繁體中文(`zh-tw`)** 5개 언어를 내장합니다. UTF-8 `.lang` 파일을 추가하면 재컴파일 없이 새 언어를 적용하거나 문구를 재정의할 수 있습니다.

> `saeot` includes 5 built-in languages (`ko`, `en`, `ja`, `zh-cn`, `zh-tw`). Drop a UTF-8 `.lang` file into any path below to add or override translations without rebuilding.

## 새 언어 추가 (Add a Language)

1. `lang/en.lang` 등 기본 파일을 복사해 `lang/<code>.lang`으로 저장합니다 (예: `lang/de.lang`).
2. 파일 상단 메타데이터를 수정합니다:
   ```ini
   meta.code=de
   meta.name=Deutsch (German)
   ```
3. `key=value` 형식으로 번역합니다 (`\n` = 줄바꿈, 누락 키는 `en` 폴백).
4. 설정 창 **언어** 드롭다운 또는 CLI로 전환합니다:
   ```powershell
   .\saeot_cli.exe lang de
   .\saeot_cli.exe lang ja
   ```

## 검색 경로 (Search Paths)

1. `<실행파일 폴더>\lang\*.lang` *(executable directory)*
2. `%LOCALAPPDATA%\saeot\lang\*.lang` *(per-user)*
3. `%ProgramData%\saeot\lang\*.lang` *(system-wide)*

---

*Copyright © 2026-2027 sky923 (새옷 · saeot) · MIT License*
