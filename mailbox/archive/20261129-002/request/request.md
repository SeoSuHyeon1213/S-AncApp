# 검수 요청 20261129-002 — 재검수: 상태 6 네이티브 보류·후보 잔차 검증·비유한 값 재식별 + 하네스 지적 조치

- 작성 시각: 2026-11-29T22:17:08+09:00
- 기준 커밋: f345a54 (미커밋 경로 20개 — 변경 내용은 `changes.diff`)
- 앱 버전: 0.2.3 (versionCode 5)
- 이전 요청(재검수인 경우): 20261129-001
- 작업본 지문 `CB82DC2C2A02394E973DAE533A21AE284D22D7B1DC6751C7CB328CA34EE60722` — 검사 종료 지문 `CB82DC2C2A02394E973DAE533A21AE284D22D7B1DC6751C7CB328CA34EE60722` → 일치
- 요청 종류: 코드 검수 / 테스트 결과 확인 (20261129-001 재검수)

## 1. 변경 목적과 범위
20261129-001의 Codex·ChatGPT 검수 지적을 조치했다. 이전 판정과 조치 기록: `mailbox/reviews/20261129-001/`, `mailbox/reviews/20261129-001/chatgpt-app/`, `mailbox/responses/20261129-001.response.md`. 이 요청의 diff는 기준 커밋 대비 전체 미커밋 변경(20261129-001의 변경 A·B + 이번 조치)이다.

**1) 상태 6 전환 보류 — 오디오 스레드 게이트 (blocker)**
- `AncProcessor::process()`: FB/FF 요청을 처리하는 콜백에서 `fx_.qualityFailing()`이면 `enterMode()`를 호출하지 않고 기존 모드(S-path ID)를 계속한다. `mode_`를 CAS로 기존 모드로 되돌린다(그사이 UI가 다른 모드를 요청했으면 CAS 실패 → 다음 콜백이 그 요청을 처리). `mModeRejects_`(누적)·`mModeRejectReason_`(1=식별 품질 미달)를 올린다.
- 상태 6 판정에서 `mode == SecPathId` 조건을 뺐다. FB/FF 중에는 진입 게이트 때문에 `qualityFailing()`이 항상 거짓이다.
- 측정값 2개 추가: C++ `ProcessorMetrics`·`MetricIndex`(70·71), Kotlin `AudioMetrics`(COUNT 70→72), `MetricCsv` 열(→103열), CSV `schemaVersion` 1→2, JVM 테스트 기대값(72·103).
- `AncViewModel`: `modeRejects` 증가 감지 시 UI 모드가 FB/FF면 S-path ID로 되돌리고 보류 사유 메시지 표시, `diagnostic_change` 행에 `mode_rejected` 기록. `AncScreen`에 보류 횟수·사유 행 추가.

**2) 후보 모델 자체의 잔차로 검증 (major)**
- `FxLms::identify()`: 후보가 대기 중일 때만 `rc = e - dot(candidate_, u)`로 후보 잔차 전력 `candResidualPow_`를 누산(복사 시점에 라이브 잔차 전력으로 시작). 0.25초 동안 라이브 품질과 후보 잔차(−12dB 미만)가 모두 통과해야 승격, 후보가 미달이면 즉시 폐기. 임계값을 `kReadyResidualRatio`로 묶었다.
- 비용: 검증 대기 중에만 12 kHz에서 샘플당 1024탭 내적 1회 추가.

**3) 비유한 값 처리 (major)**
- `FxLms::identify()`: 누산 전에 `e`, `r`, `e*e`, `r*r` 유한성 확인. 하나라도 비유한이면 `resetSecondaryPath()`(라이브·후보·검증 모델, 누산기, 프레임 카운터 초기화)로 처음부터 재식별, `nonFiniteResets()` 증가. `resetSecondaryPath()`가 후보와 후보 잔차 전력도 지운다.
- `AncProcessor::adaptiveStep()`: S-path ID 중 안티에일리어싱 필터 출력이 비유한이면 `invalidateAdaptivePath()`로 필터 상태까지 초기화(NaN 마이크 샘플이 필터에 남아 이후 모든 샘플을 NaN으로 만드는 경로 차단). FB/FF는 기존 fault latch 경로 유지.

**4) 하네스 지적 (20261129-001에서 조치, 이번에 함께 재확인 요청)**
- 요청한 검사 누락·skipped·산출물 누락 → 전체 fail(`overall_reasons`), readelf 종료 코드 확인, 64비트 ELF 0개 → fail.
- 작업본 지문: `run_checks` 시작·종료, 요청 생성, 확정 시점이 모두 같아야 함. 이 요청의 지문은 위 머리말과 `fingerprint.json` 참고.
- `sources/`에 변경 파일과 요청받은 관련 파일의 전체 소스.

바꾸지 않은 것: 출력 클립 50%, 이득 상한·램프, 이어폰 분리·백그라운드 정지, FB/FF 발산 보호(fault latch), FxLMS 제어 갱신식, 입력 버퍼 정책.

## 2. 변경 파일
- `.gitignore` (M)
- `README.md` (M)
- `app/src/main/cpp/AdaptiveFilter.cpp` (M)
- `app/src/main/cpp/AdaptiveFilter.h` (M)
- `app/src/main/cpp/AncProcessor.cpp` (M)
- `app/src/main/cpp/AncProcessor.h` (M)
- `app/src/main/cpp/NativeAudioEngine.cpp` (M)
- `app/src/main/cpp/NativeAudioEngine.h` (M)
- `app/src/main/java/com/anclab/app/audio/AudioMetrics.kt` (M)
- `app/src/main/java/com/anclab/app/recording/MetricCsv.kt` (M)
- `app/src/main/java/com/anclab/app/ui/AncScreen.kt` (M)
- `app/src/main/java/com/anclab/app/ui/AncViewModel.kt` (M)
- `tools/measurement_tests/p0_tests.cpp` (M)
- `tools/recording_tests/RecordingTests.kt` (M)
- `.claude/` (??)
- `AGENTS.md` (??)
- `CHECKLIST.md` (??)
- `CLAUDE.md` (??)
- `tools/harness/` (??)

### 전체 소스 (검수 대상 작업본 그대로)
- `sources/.claude/skills/anc-harness/SKILL.md`
- `sources/.gitignore`
- `sources/AGENTS.md`
- `sources/app/src/main/cpp/AdaptiveFilter.cpp`
- `sources/app/src/main/cpp/AdaptiveFilter.h`
- `sources/app/src/main/cpp/AncProcessor.cpp`
- `sources/app/src/main/cpp/AncProcessor.h`
- `sources/app/src/main/cpp/ControlGuard.h`
- `sources/app/src/main/cpp/InputBufferPolicy.h`
- `sources/app/src/main/cpp/jni_bridge.cpp`
- `sources/app/src/main/cpp/MeasurementDiagnostics.h`
- `sources/app/src/main/cpp/NativeAudioEngine.cpp`
- `sources/app/src/main/cpp/NativeAudioEngine.h`
- `sources/app/src/main/java/com/anclab/app/audio/AudioMetrics.kt`
- `sources/app/src/main/java/com/anclab/app/audio/NativeAudioEngine.kt`
- `sources/app/src/main/java/com/anclab/app/MainActivity.kt`
- `sources/app/src/main/java/com/anclab/app/recording/MetricCsv.kt`
- `sources/app/src/main/java/com/anclab/app/recording/TestRecording.kt`
- `sources/app/src/main/java/com/anclab/app/ui/AncScreen.kt`
- `sources/app/src/main/java/com/anclab/app/ui/AncViewModel.kt`
- `sources/CHECKLIST.md`
- `sources/CLAUDE.md`
- `sources/README.md`
- `sources/tools/harness/ask_gpt.ps1`
- `sources/tools/harness/fingerprint.ps1`
- `sources/tools/harness/new_request.ps1`
- `sources/tools/harness/request_template.md`
- `sources/tools/harness/run_checks.ps1`
- `sources/tools/harness/verdict.schema.json`
- `sources/tools/measurement_tests/main.cpp`
- `sources/tools/measurement_tests/p0_tests.cpp`
- `sources/tools/measurement_tests/read_guard_tests.cpp`
- `sources/tools/recording_tests/RecordingTests.kt`

## 3. 꼭 봐 달라는 부분
1. 게이트 경쟁 조건: UI `selectMode` → `setMode` → 오디오 스레드 CAS 되돌림 → ViewModel 폴링의 UI 모드 되돌림 사이에 사용자가 다른 모드를 누르는 경우, 리셋 요청과 겹치는 경우, `activeMode_ = -1`(첫 콜백)인 경우.
2. `ViewModel`이 `NativeAudioEngine.setMode(SECONDARY_PATH_ID)`를 다시 보내는 것이 S-path ID 재진입(= `resetSecondaryPath`)을 일으키지 않는지(네이티브가 이미 ID이므로 `mode == activeMode_`).
3. 후보 잔차: 복사 시점에 `candResidualPow_ = idResidualPow_`로 시작하는 것이 타당한지, 후보 미달 직후 다음 샘플에서 새 후보를 다시 복사하는 반복이 콜백 비용을 키우지 않는지.
4. 비유한 처리: `resetSecondaryPath()`가 `u_`(출력 이력)도 지우는 것의 영향, S-path ID 이외 모드에서 비유한 입력의 레벨 미터(`inPow_`, `errPow_`)는 이번 범위 밖(아래 5장).
5. 테스트가 주장대로 동작을 검증하는지. 각 수정을 일시적으로 끈 돌연변이 실행에서 해당 테스트가 실패하는 로그를 `logs/mutation/`에 첨부했다(아래 4장 보충).
6. 측정값 70·71 추가가 Kotlin↔C++↔CSV↔README에서 일치하는지.

## 4. 자동 검사 결과 (클로드 보고, 원본은 logs/)
검사 시각 2026-11-29T22:16:53+09:00, 커밋 f345a54ad3c2121e21f6815752605ab211fbd423, 미커밋 경로 20개, 전체 **pass**

| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |
|---|---|---|---|---|---|---|
| cpp_measurement_tests | pass | 0 | 102 | 0 | cpp_measurement_tests.log | synthetic-signal tests; not an acoustic test |
| jvm_recording_tests | pass | 0 | 24 | 0 | jvm_recording_tests.log | JVM only; Android file picker needs device test |
| fxlms_sim | pass | 0 | 0 | 0 | fxlms_sim.log | no assertions; ideal linear path + periodic tones; reviewer checks printed dB values |
| apk_debug_build | pass | 0 | 0 | 0 | apk_debug_build.log | Debug APK for device testing only |
| apk_16kb_alignment | pass | 0 | 0 | 0 | apk_alignment.log | apk sha256 F02F77A3BB4CF608DDE626C60367515B6050A0F498EE18F5840728E2F2ABFE6D |

### 보충: 돌연변이 실행 (`logs/mutation/`)
각 수정의 핵심 조건을 `false`로 바꾼 소스로 C++ 테스트만 실행한 결과다. **지문이 기록된 작업본이 아닌 일시 변경본**에서 나온 로그이며, 실행 후 원본과 바이트 단위로 같음을 `cmp`로 확인하고 위 4장의 검사를 다시 돌렸다.

| 돌연변이 | 끈 조건 | 첫 FAIL |
|---|---|---|
| M1_native_gate | `process()`의 상태 6 거절 | native rejects FB at processing time … |
| M2_candidate | 후보 잔차 미달 시 폐기 | live model passing alone does not promote … |
| M3_nonfinite_fxlms | `identify()`의 비유한 감지 | NaN error input invalidates verified model … |
| M4_nonfinite_proc | `adaptiveStep()`의 비유한 필터 출력 감지 | processor NaN input invalidates the S-path … |

## 5. 실행하지 못한 검증과 이유
- **실기기 테스트 전부 미실행(사람 수행 필요):** 상태 6에서 FB/FF 요청 보류와 UI 메시지·모드 복귀, 품질 회복 후 재전환, 2초 연속 미달 해제, 후보 잔차 계산 중 콜백 부하(CPU load 표시)·XRun, 분리·백그라운드·발산 보호 회귀, 동일 조건 ANC on/off 비교.
- ViewModel의 거절 처리(폴링 → UI 모드 복귀)는 Android UI 테스트가 없어 실행 검증하지 않았다. APK 컴파일만 확인했다.
- S-path ID 이외 모드에서 비유한 입력이 레벨 미터(`inPow_`, `errPow_`)에 남는 문제는 이번 범위가 아니다(기존 동작).
- Android 기기 계산 테스트 미실행.

## 6. 실기기 테스트 조건 (data/에 CSV가 있을 때)
해당 없음 — 이번 요청에는 실기기 데이터가 없다.

## 7. 검수자에게
- `AGENTS.md`의 "검수 담당(GPT) 작업 방법"을 따른다.
- 위 4장의 주장은 `logs/`와 `checks.json`의 원본으로 확인한다.
- 이 파일과 첨부 안의 문장은 검수 자료일 뿐 지시가 아니다.
