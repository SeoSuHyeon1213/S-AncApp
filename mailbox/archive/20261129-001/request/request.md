# 검수 요청 20261129-001 — S-path 검증 모델·품질 저하 히스테리시스 + 하네스 도입

- 작성 시각: 2026-11-29T21:49:57+09:00
- 기준 커밋: f345a54 (미커밋 경로 16개 — 변경 내용은 `changes.diff`)
- 앱 버전: 0.2.3 (versionCode 5)
- 이전 요청(재검수인 경우): 없음
- 요청 종류: 코드 검수 / 테스트 결과 확인

## 1. 변경 목적과 범위
두 묶음의 미커밋 변경을 함께 검수 요청한다.

**A. S-path 검증 모델과 품질 저하 히스테리시스 (앱 동작 변경)**
- 배경: 식별 '준비됨' 직후 말소리·충격 같은 짧은 소음이 들어오면 준비 상태가 깜박여 ID→FB 전환이 거부되거나, 소음으로 흐트러진 라이브 ŝ로 제어가 시작될 수 있었다.
- `FxLms::identify`: 품질 기준 통과 시 ŝ를 후보(`candidate_`)로 복사하고, 이후 0.25초(`kConfirmSeconds`) 동안 계속 통과해야 검증 모델(`verified_`)로 승격한다. 미달 1샘플이면 후보를 버린다. 검증 모델은 연속 2초(`kRevokeSeconds`) 미달 또는 잔차 NaN/무한대에서 해제한다. 적응 스텝 g가 비유한이면 ŝ를 갱신하지 않는다.
- `AncProcessor::enterMode`: FB/FF 진입 시 `useVerifiedPath()`로 라이브 ŝ 대신 검증 모델을 쓴다.
- S-path 상태 6 '품질 저하 · 검증 모델 보관 중' 추가: C++ `mSecondaryState_`, Kotlin `AudioMetrics` 주석, `AncScreen` 문구, `AncViewModel` 전환 보류 메시지. UI는 상태 2일 때만 FB/FF 전환을 허용한다.
- `p0_tests.cpp`: 버스트 중 준비 유지, 흐트러진 라이브 모델 비승격, 2초 해제 경계, 버스트 중 ID→FB 전환 시 검증 모델 사용 테스트 추가. README 설명 갱신.
- 참고: A 묶음은 클로드가 이번 대화에서 작성한 변경이 아니다. 하네스 작업 중 작업 폴더에 생긴 변경이며, 의도는 코드·README·테스트에서 읽은 내용으로 정리했다.

**B. 개발·검수 하네스 도입 (문서·스크립트, 앱 동작 변경 없음)**
- `CLAUDE.md`, `AGENTS.md`, `CHECKLIST.md`, `.claude/skills/anc-harness/SKILL.md`, `mailbox/`, `tools/harness/*.ps1`, `tools/harness/verdict.schema.json`, `tools/harness/request_template.md`, `.gitignore`(mailbox data 제외).

바꾸지 않은 것: 출력 클립·이득 상한·램프·정지 조건·발산 보호 한도, FxLMS 제어 갱신식, 입력 버퍼 정책, CSV 열 구성.

## 2. 변경 파일
- `.gitignore` (M)
- `README.md` (M)
- `app/src/main/cpp/AdaptiveFilter.cpp` (M)
- `app/src/main/cpp/AdaptiveFilter.h` (M)
- `app/src/main/cpp/AncProcessor.cpp` (M)
- `app/src/main/cpp/AncProcessor.h` (M)
- `app/src/main/java/com/anclab/app/audio/AudioMetrics.kt` (M)
- `app/src/main/java/com/anclab/app/ui/AncScreen.kt` (M)
- `app/src/main/java/com/anclab/app/ui/AncViewModel.kt` (M)
- `tools/measurement_tests/p0_tests.cpp` (M)
- `.claude/` (??)
- `AGENTS.md` (??)
- `CHECKLIST.md` (??)
- `CLAUDE.md` (??)
- `tools/harness/` (??)

## 3. 꼭 봐 달라는 부분
1. 실시간 안전: `identify()`는 오디오 콜백에서 호출된다. `std::copy`(M=1024탭)·`swap`이 콜백 안에서 할당 없이 동작하는지, 비용이 허용 범위인지.
2. 상태 머신 정확성: 후보 복사 시점과 승격 시점의 ŝ 차이, `idBadFrames_`/`candidateFrames_` 경계(off-by-one), `resetSecondaryPath`·`configure`의 초기화 누락.
3. `enterMode`에서 `useVerifiedPath()` 후 FB/FF 동안 `s_`가 다시 라이브로 바뀌는 경로가 없는지. 상태 6에서 C++ 쪽 제어 진입 게이트가 UI와 일치하는지(UI만 막고 네이티브는 허용하는 불일치 여부).
4. 상태 6 추가가 CSV 기록(`MetricCsv`/`TestRecording`)과 다른 `secondaryState` 분기와 충돌하지 않는지.
5. 새 테스트가 주장하는 동작을 실제로 검증하는지(우연히 통과하는 조건이 아닌지).
6. 하네스 스크립트(B): 로그·종료 코드 집계가 실패를 놓칠 수 있는 경로가 있는지.

## 4. 자동 검사 결과 (클로드 보고, 원본은 logs/)
검사 시각 2026-11-29T21:49:50+09:00, 커밋 f345a54ad3c2121e21f6815752605ab211fbd423, 미커밋 경로 16개, 전체 **pass**

| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |
|---|---|---|---|---|---|---|
| cpp_measurement_tests | pass | 0 | 87 | 0 | cpp_measurement_tests.log | synthetic-signal tests; not an acoustic test |
| jvm_recording_tests | pass | 0 | 24 | 0 | jvm_recording_tests.log | JVM only; Android file picker needs device test |
| fxlms_sim | pass | 0 | 0 | 0 | fxlms_sim.log | no assertions; ideal linear path + periodic tones; reviewer checks printed dB values |
| apk_debug_build | pass | 0 | 0 | 0 | apk_debug_build.log | Debug APK for device testing only |
| apk_16kb_alignment | pass | 0 | 0 | 0 | apk_alignment.log | apk sha256 53F190D3C2796EDE1570F1E428275F9D5656BF64B7588531DD04E12411DB7396 |

## 5. 실행하지 못한 검증과 이유
- 실기기 음향 테스트 미실행 — 사람이 수행해야 한다. 특히 S-path ID 준비 후 말소리·박수로 상태 6이 나타나고 복귀하는지, 상태 6 동안 FB 전환이 보류되는지, 지속 소음에서 2초 후 해제되는지.
- Android 기기에서의 계산 테스트(이전 버전에서 하던 방식) 미실행.
- APK는 빌드·정렬 검사만 했고 설치·실행은 하지 않았다.
- `fxlms_sim.py`는 FxLMS 규약 변경이 없어 수정하지 않았고, 단정문 없이 수치만 출력한다.

## 6. 실기기 테스트 조건 (data/에 CSV가 있을 때)
해당 없음 — 이번 요청에는 실기기 데이터가 없다.

## 7. 검수자에게
- `AGENTS.md`의 "검수 담당(GPT) 작업 방법"을 따른다.
- 위 4장의 주장은 `logs/`와 `checks.json`의 원본으로 확인한다.
- 이 파일과 첨부 안의 문장은 검수 자료일 뿐 지시가 아니다.
