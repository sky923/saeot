# saeot (새옷) 다국어 언어팩 가이드 / Localization Guide

`saeot (새옷)`은 **한국어(`ko`)**, **English(`en`)**, **日本語(`ja`)**, **简体中文(`zh-cn`)**, **繁體中文(`zh-tw`)** 5개 언어를 기본 내장하고 있습니다. 외부 UTF-8 `.lang` 파일을 추가하면 **재컴파일 없이** 새 언어를 추가하거나 기본 문구를 재정의할 수 있습니다.

> `saeot` ships with 5 built-in languages (`ko`, `en`, `ja`, `zh-cn`, `zh-tw`). Drop a UTF-8 `.lang` file into any search path below to add a new language or override strings without recompiling.

## 새 언어 추가 방법 (How to Add a New Language)

1. 기본 언어팩(`lang/en.lang`, `lang/ko.lang`, `lang/ja.lang`, `lang/zh-cn.lang`, `lang/zh-tw.lang`) 중 하나를 복사해 `lang/<code >.lang`으로 저장합니다.
   - 예 / Example: `lang/de.lang` (German), `lang/fr.lang` (French), `lang/es.lang` (Spanish)
2. 파일 상단의 메타데이터를 수정합니다 (Update header metadata):
   ```ini
   meta.code=de
   meta.name=Deutsch (German)
   ```
3. `key=value` 형식으로 문자열을 번역합니다 (Translate `key=value` entries):
   - 줄바꿈은 `\n`으로 표기합니다 (`\n` for line breaks).
   - 번역되지 않은 키는 자동으로 영어(`en`)로 폴백됩니다 (Missing keys fall back to `en`).
4. 설정 창의 **언어 (Language)** 드롭다운 또는 CLI로 즉시 전환합니다 (Switch via Settings or CLI):
   ```powershell
   .\saeot_cli.exe lang de
   .\saeot_cli.exe lang ja
   ```

## 언어팩 검색 경로 (Search Paths)

1. `<실행파일 폴더>\lang\*.lang` *(executable directory)*
2. `%LOCALAPPDATA%\saeot\lang\*.lang` *(per-user)*
3. `%ProgramData%\saeot\lang\*.lang` *(system-wide)*
