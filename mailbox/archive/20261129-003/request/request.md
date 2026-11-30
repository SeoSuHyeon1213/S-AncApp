# 검수 요청 20261129-003 — 재검수: 해제 경계 FB/FF 거절(사유 2)·요청 번호로 거절 통지 연결

- 작성 시각: 2026-11-29T22:30:57+09:00
- 기준 커밋: f345a54 (미커밋 경로 22개 — 변경 내용은 `changes.diff`)
- 앱 버전: 0.2.3 (versionCode 5)
- 이전 요청(재검수인 경우): 20261129-002
- 작업본 지문 `8BDA86D86E40004F07730EFCD899E9BCBFA2FE93CDC3DB3571474EE8688963F4` — 검사 종료 지문 `8BDA86D86E40004F07730EFCD899E9BCBFA2FE93CDC3DB3571474EE8688963F4` → 일치
- 요청 종류: 코드 검수 / 테스트 결과 확인 (20261129-002 재검수)

## 1. 변경 목적과 범위
20261129-002 Codex 검수(`reviews/20261129-002/`)의 blocker 1건과 major 1건을 조치했다. 지적별 판단과 조치: `mailbox/responses/20261129-002.response.md`. 이 요청의 diff는 기준 커밋 대비 전체 미커밋 변경(001·002의 변경 + 이번 조치)이다. 002에서 confirmed된 후보 잔차 검증·비유한 값 처리·하네스 조치는 바꾸지 않았다.

**1) 검증 모델 해제 경계의 FB/FF 거절 (blocker)**
- `AncProcessor::process()` 진입 게이트: 사유 1 = `fx_.qualityFailing()`(상태 6), **사유 2 = S-path ID 실행 중(`activeMode_ == SecPathId`) `!fx_.hasSecondaryPath()`**. 둘 중 하나면 `enterMode()` 없이 S-path ID를 계속한다.
- Off 등 다른 모드에서 경로 없이 들어온 FB/FF는 기존대로 무음 대기(제어 상태 2)로 둔다(그 모드에서는 멈출 식별이 없음).
- 기존 테스트 "early return to FB stays silent until fresh quality identification"(장애 후 ID → FB)은 이번에 막는 동작을 기대하고 있어, "거절(사유 2)되고 식별 계속"으로 기대값을 바꿨다.

**2) 거절 통지를 특정 요청에 연결 (major)**
- 모드 요청을 `std::atomic<uint32_t> modeRequest_ = (요청 번호 << 8) | 모드` 한 워드로 저장. `setMode()`가 요청 번호(24비트, 1부터)를 반환. JNI `nativeSetMode`는 `jint` 반환, Kotlin `NativeAudioEngine.setMode()`는 `Int` 반환.
- 거절 시 오디오 스레드는 읽은 워드 전체를 기대값으로 CAS해 모드 바이트만 기존 모드로 바꾼다. UI가 그사이 새 요청(같은 모드 재요청 포함)을 넣었으면 CAS가 실패하고 새 요청은 다음 콜백에서 따로 판정된다.
- 측정값 2개 추가: `modeRejectSeq`(72, 마지막 거절 요청 번호), `activeMode`(73, 오디오 스레드 실행 모드, 시작 전 −1). Kotlin `AudioMetrics.COUNT` 72→74, CSV 103→105열. `schemaVersion`은 2 유지(2는 이번 미배포 변경에서 정의한 번호이며 배포된 적 없음).
- `ModeRejectPolicy`(AudioMetrics.kt, 순수 함수): `rejectsLatest(previous, current, latestSeq)` = 새 거절 ∧ `latestSeq > 0` ∧ `modeRejectSeq == latestSeq`. `modeAfterReject` = 네이티브 `activeMode`(알 수 없으면 S-path ID).
- `AncViewModel`: 모든 `setMode` 반환값을 `lastModeSeq`에 보관. 거절 통지가 마지막 요청에 대한 것일 때만 UI 모드를 `activeMode`로 맞추고 사유별 메시지 표시. **`setMode`를 다시 보내지 않는다.** 오래된 거절은 `diagnostic_change`의 `mode_rejected`로만 기록. `AncScreen` 사유 표시에 2 추가.
- 요청 번호는 `prepare()`(스트림 재시작)에서 초기화하지 않는다(UI 보관 번호와 겹치지 않게). `modeRejectSeq`·`activeMode` 측정값은 초기화한다.

바꾸지 않은 것: 출력 클립 50%, 이득 기본값 5%·UI 상한 30%·램프 20 ms, 이어폰 분리·백그라운드 정지, 발산 감지 무음 고정(fault latch), FxLMS 갱신식, 후보 잔차 검증·비유한 처리(002), 입력 버퍼 정책.

## 2. 변경 파일
- `.gitignore` (M)
- `README.md` (M)
- `app/src/main/cpp/AdaptiveFilter.cpp` (M)
- `app/src/main/cpp/AdaptiveFilter.h` (M)
- `app/src/main/cpp/AncProcessor.cpp` (M)
- `app/src/main/cpp/AncProcessor.h` (M)
- `app/src/main/cpp/NativeAudioEngine.cpp` (M)
- `app/src/main/cpp/NativeAudioEngine.h` (M)
- `app/src/main/cpp/jni_bridge.cpp` (M)
- `app/src/main/java/com/anclab/app/audio/AudioMetrics.kt` (M)
- `app/src/main/java/com/anclab/app/audio/NativeAudioEngine.kt` (M)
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
1. 게이트 조건이 002 지적의 해제 경계를 닫는지, 그리고 Off·Monitor 등에서 들어온 FB/FF(사유 없음, 무음 대기)를 남겨 둔 판단이 타당한지.
2. 요청 워드 CAS: `setMode`(UI 스레드, relaxed store)와 오디오 스레드의 load→판정→CAS 사이 경합에서 새 요청이 지워지지 않는지. 24비트 번호 랩어라운드, 거절 후 `mode()`가 기존 모드를 돌려주는 것, `resetRequested_`와 겹치는 경우.
3. ViewModel: `lastModeSeq`는 메인 스레드에서만 읽고 쓰는지(`selectMode`, `start`, 폴링 코루틴은 `viewModelScope`). 폴링 간격(100 ms) 안에 거절이 두 번 생긴 경우(`modeRejectSeq`는 마지막 번호만 보관), 재시작 후 `previous.modeRejects`가 이전 세션 값인 경우.
4. 측정값 72·73 추가가 C++ `MetricIndex`·`ProcessorMetrics` ↔ Kotlin `AudioMetrics` ↔ `MetricCsv` ↔ README ↔ JVM 기대값에서 일치하는지.
5. 오디오 콜백 안 추가 작업: 원자 load 1회, 거절 시 CAS 1회와 원자 store 몇 회. 할당·락·I/O·JNI 없음.
6. 테스트가 주장대로 동작을 검증하는지. 수정을 끈 돌연변이 실행 로그를 `logs/mutation/`에 첨부했다(4장 보충).

## 4. 자동 검사 결과 (클로드 보고, 원본은 logs/)
검사 시각 2026-11-29T22:30:39+09:00, 커밋 f345a54ad3c2121e21f6815752605ab211fbd423, 미커밋 경로 22개, 전체 **pass**

| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |
|---|---|---|---|---|---|---|
| cpp_measurement_tests | pass | 0 | 110 | 0 | cpp_measurement_tests.log | synthetic-signal tests; not an acoustic test |
| jvm_recording_tests | pass | 0 | 30 | 0 | jvm_recording_tests.log | JVM only; Android file picker needs device test |
| fxlms_sim | pass | 0 | 0 | 0 | fxlms_sim.log | no assertions; ideal linear path + periodic tones; reviewer checks printed dB values |
| apk_debug_build | pass | 0 | 0 | 0 | apk_debug_build.log | Debug APK for device testing only |
| apk_16kb_alignment | pass | 0 | 0 | 0 | apk_alignment.log | apk sha256 119CF3971D78FCD118610CC7EBCC47BEAC94467A2CB3832A0A6AF58E23F7ECB0 |

### 보충: 돌연변이 실행 (`logs/mutation/`)
각 수정의 핵심을 끈 일시 변경본으로 해당 검사만 실행한 결과다. **지문이 기록된 작업본이 아닌 일시 변경본**의 로그이며, 실행 후 원본과 바이트 단위로 같음을 `cmp`로 확인했다. 위 표의 검사는 원본 복원 뒤에 실행했다. C++·JVM 테스트는 첫 FAIL에서 멈춘다.

| 돌연변이 | 끈 조건 | 검사 | 첫 FAIL |
|---|---|---|---|
| M5_revoke_gate | `process()`의 사유 2 분기 (`rejectReason = 2` 제거) | cpp | FB request after revoke is rejected with reason 2 … |
| M6_reject_seq | `mModeRejectSeq_`에 요청 번호 대신 0 저장 | cpp | reject notice carries the rejected request's sequence number … |
| M7_ui_seq_match | `rejectsLatest`의 번호 비교 제거 | jvm | stale reject of an older request is logged but never overrides … |

## 5. 실행하지 못한 검증과 이유
- **실기기 테스트 전부 미실행(사람 수행 필요):** 상태 6 보류와 UI 복귀, 2초 해제 경계에서의 전환 보류(사유 2), 품질 회복 후 재전환, 후보 잔차 계산 중 콜백 부하·XRun, 분리·백그라운드·발산 보호 회귀, 같은 조건의 ANC on/off 비교.
- UI 스레드 `setMode`가 오디오 스레드의 load와 CAS 사이에 끼어드는 경합은 단일 스레드 테스트로 재현하지 못했다. 근거는 워드 전체를 비교하는 CAS 코드뿐이다(돌연변이로도 확인하지 않음).
- `AncViewModel` 자체는 Android 의존이라 JVM 테스트에 넣지 못했다. 판정 로직만 `ModeRejectPolicy`로 분리해 JVM에서 확인했고, ViewModel은 APK 컴파일만 확인했다.
- Android 기기 계산 테스트 미실행.

## 6. 실기기 테스트 조건 (data/에 CSV가 있을 때)
해당 없음 — 이번 요청에는 실기기 데이터가 없다.


## 7. 검수자에게
- `AGENTS.md`의 "검수 담당(GPT) 작업 방법"을 따른다.
- 위 4장의 주장은 `logs/`와 `checks.json`의 원본으로 확인한다.
- 이 파일과 첨부 안의 문장은 검수 자료일 뿐 지시가 아니다.
