# saeot (새옷) 다국어 언어팩 가이드 / Localization Guide

`saeot (새옷)`은 **한국어(`ko`)**, **영어(`en`)**, **일본어(`ja`)**, **중국어 간체(`zh-cn`)**, **중국어 번체(`zh-tw`)**를 기본 내장하고 있으며, 외부 UTF-8 `.lang` 파일을 추가하여 **재컴파일 없이** 원하는 언어를 자유롭게 추가하거나 기본 문구를 재정의할 수 있습니다.

## 새 언어 추가 방법 (How to Add a New Language)

1. `lang/en.lang`, `lang/ko.lang`, `lang/ja.lang`, `lang/zh-cn.lang`, `lang/zh-tw.lang` 중 하나를 복사해 `lang/<언어코드>.lang`으로 저장합니다.
   - 예: 독일어 `lang/de.lang`, 프랑스어 `lang/fr.lang`, 스페인어 `lang/es.lang`
2. 파일 상단의 메타데이터를 수정합니다:
   ```ini
   meta.code=de
   meta.name=Deutsch (German)
   ```
3. `key=value` 형식으로 문자열을 번역합니다.
   - 줄바꿈은 `\n`으로 표기합니다.
   - 번역되지 않은 키는 자동으로 영어(`en`)로 안전하게 폴백됩니다.
4. `saeot_tray.exe` 설정 창의 **언어 (Language)** 드롭다운 또는 CLI로 즉시 전환합니다:
   ```powershell
   .\saeot_cli.exe lang ja
   .\saeot_cli.exe lang zh-cn
   .\saeot_cli.exe lang zh-tw
   ```

## 언어팩 검색 경로 (Search Paths)
1. `<실행파일 폴더>\lang\*.lang`
2. `%LOCALAPPDATA%\saeot\lang\*.lang`
3. `%ProgramData%\saeot\lang\*.lang`
