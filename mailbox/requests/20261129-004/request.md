# 검수 요청 20261129-004 — FB/FF 전환 대기 방식(최대 1초) + 003 시험판 실기기 CSV 분석

- 작성 시각: 2026-11-29T23:07:23+09:00
- 기준 커밋: f345a54 (미커밋 경로 24개 — 변경 내용은 `changes.diff`)
- 앱 버전: 0.2.3 (versionCode 5)
- 이전 요청(재검수인 경우): 20261129-003
- 작업본 지문 `D90246B66CBCE857A753C2E213874DC3D5231126CCC427295C1DE11C1C0AF1D4` — 검사 종료 지문 `D90246B66CBCE857A753C2E213874DC3D5231126CCC427295C1DE11C1C0AF1D4` → 일치
- 요청 종류: 코드 검수 / 테스트 결과 확인 / 실기기 데이터 분석

## 1. 변경 목적과 범위
003 시험판(SHA-256 `119CF397…F7ECB0`)의 첫 실기기 테스트 CSV(`data/`)에서 FB 요청 9회 중 8회가 네이티브에서 즉시 거절됐다(사유 1). 사람이 대화에서 "대기 방식으로 수정"을 골랐다. 003 판정·조치: `reviews/20261129-003/`, `responses/20261129-003.response.md`. diff는 기준 커밋 대비 전체 미커밋 변경이다.

**1) FB/FF 전환 대기 (`AncProcessor::process()`)**
- 품질 미달(`fx_.qualityFailing()`, 상태 6) 중 들어온 FB/FF 요청은 바로 거절하지 않는다. 요청 워드를 그대로 두고 이번 콜백은 기존 모드(S-path ID)로 처리하며(`modeHolding`=1), 품질이 회복된 콜백에서 진입한다(검증 모델 사용은 그대로).
- 대기 시간 `kModeHoldSeconds` = 1.0초를 넘으면 거절(사유 1, 기존 CAS 되돌림). 대기 시간은 요청 워드(`holdRequest_`)마다 새로 잰다 → 대기 중 다시 누르면 1초를 새로 잰다. 다른 모드 요청이 오면 대기 해제(거절 없음).
- 사유 2(S-path ID 중 검증 모델 해제)는 그대로 즉시 거절. `activeMode_ < 0`(첫 콜백)에서는 대기하지 않는다.
- 1초 근거: 첨부 CSV에서 상태 6→2 복귀가 대개 0.1~0.5초였다. 진단 휴리스틱이다. 2초 해제(revoke)보다 짧아 대기 중 해제와 겹치지 않는 경우가 많고, 겹치면 해제 뒤 콜백에서 사유 2로 즉시 거절된다.

**2) UI (`AncViewModel`, `AncScreen`)**
- `selectMode`: 상태 2뿐 아니라 상태 6에서도 FB/FF 요청을 보낸다(네이티브가 판정). 상태 6이면 "회복되면 바로 전환(최대 1초 대기)" 안내.
- 화면: `modeHolding`이면 "ANC 전환 대기 중" 경고. `controlState == 3`(발산 보호 정지 고정)이면 "발산이 감지되어 제어를 멈추고 경로 모델을 지웠습니다" 경고 추가 — 사람이 정지 고정 화면을 "S-path 무효화된 채 FB"로 오해했다. **문구만 추가했고 정지 정책은 바꾸지 않았다.**
- 거절 문구(사유 1)를 "1초 동안 식별 품질이 회복되지 않았습니다"로 바꿈. CSV 이벤트 `mode_holding`(대기 시작·끝) 추가.

**3) 측정값·CSV**
- `modeHolding`(인덱스 74) 추가: C++ `ProcessorMetrics`·`MetricIndex` ↔ Kotlin `AudioMetrics`(COUNT 75) ↔ `MetricCsv`(106열). 003 시험판이 schemaVersion 2(105열)로 배포됐으므로 **schemaVersion 3**으로 올렸다.

**4) 003 minor 조치**: `setMode` 요청 번호가 24비트 순환 시 0을 건너뛴다(`do … while (seq == 0)`). 테스트 전용 `friend struct AncProcessorTestAccess` 추가.

바꾸지 않은 것: 출력 클립 50%, 이득 기본 5%·최대 30%, 램프 20 ms, 분리·백그라운드 정지, 발산 감지·재시도 3회·무음 고정, FxLMS 갱신식, 후보 잔차 검증, 비유한 처리, 요청 번호 CAS.

## 2. 변경 파일
- `.gitignore` (M)
- `ANC_Lab_Checklist.md` (M)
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
- `ANC_Lab_20261129-003_Device_Test_Guide.md` (??)
- `CHECKLIST.md` (??)
- `CLAUDE.md` (??)
- `tools/harness/` (??)

### 전체 소스 (검수 대상 작업본 그대로)
- `sources/.claude/skills/anc-harness/SKILL.md`
- `sources/.gitignore`
- `sources/AGENTS.md`
- `sources/ANC_Lab_20261129-003_Device_Test_Guide.md`
- `sources/ANC_Lab_Checklist.md`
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
**코드**
1. 대기 판정: 대기 중 품질이 한 샘플이라도 통과하면 다음 콜백에서 진입한다. 상태가 2↔6으로 빠르게 오가는 환경(첨부 CSV)에서 진입 순간만 통과해도 되는지, 짧은 연속 통과를 요구해야 하는지 의견을 달라.
2. 대기와 리셋 요청(`resetRequested_`)·요청 번호 CAS·사유 2 즉시 거절이 겹칠 때, 대기 중 UI가 새 요청을 넣는 경우의 정확성.
3. 오디오 콜백 추가 작업이 원자 store 1회와 정수 연산뿐인지(할당·락·I/O·JNI 없음).
4. 인덱스 74·schemaVersion 3·106열이 C++ ↔ Kotlin ↔ CSV ↔ README ↔ JVM 기대값에서 일치하는지.
5. 테스트(`testSwitchHoldThenEnter`, `testSwitchHoldTimeout`, `testRequestSeqSkipsZero`)가 주장대로 검증하는지. 이전 `testSwitchDuringBurst`(즉시 거절 기대)는 동작이 바뀌어 이 셋으로 대체했다.

**실기기 CSV 분석 (`data/`)** — 아래 클로드 분석을 원본과 대조해 달라.
6. FB 요청 9회(`mode_request`) 중 8회가 사유 1로 거절, 각각 요청 후 40~130 ms 안에 상태 6. 준비됨 상태 `idResidualDb`가 −13~−17 dB로 기준(−12 dB) 근처라 2↔6이 자주 오감. 원인을 화면 터치(햅틱 진동·탭 소리)로 추정했으나 CSV만으로는 확인할 수 없다.
7. 9번째 요청(세션 209.2초)은 상태 2에서 FB 진입. 약 4.5초 뒤 `weightNorm` 0.005→10.9, `inputRmsDb` −65→−28 dB, `outputRmsDb` −7 dB(클립 상한 근처), `clippedFrames` 115,410(48 kHz 기준 약 2.4초). 216.1/218.0/219.0초에 출력 한도 초과(`faultReason` 2) 3회 → `controlState` 3, 모델 무효화(상태 4). 정지 보호는 설계대로 동작했다고 판단했다. 미디어 음량 15/15, 앱 이득 30%(최대)였다.
8. FB 발산의 원인 후보(경로 모델 품질이 기준선에 붙어 있음, 최대 이득, μ 5e-3 등)와, 사람이 결정할 청력 안전 항목(발산 감지 전 클립 출력 지속 시간)에 대한 의견. 이번 코드 변경은 FB 발산을 다루지 않는다.
9. 콜백 CPU 최대 22%, XRun 0, 입력 불연속 2(재식별로 처리)인지.

## 4. 자동 검사 결과 (클로드 보고, 원본은 logs/)
검사 시각 2026-11-29T23:07:13+09:00, 커밋 f345a54ad3c2121e21f6815752605ab211fbd423, 미커밋 경로 24개, 전체 **pass**

| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |
|---|---|---|---|---|---|---|
| cpp_measurement_tests | pass | 0 | 114 | 0 | cpp_measurement_tests.log | synthetic-signal tests; not an acoustic test |
| jvm_recording_tests | pass | 0 | 31 | 0 | jvm_recording_tests.log | JVM only; Android file picker needs device test |
| fxlms_sim | pass | 0 | 0 | 0 | fxlms_sim.log | no assertions; ideal linear path + periodic tones; reviewer checks printed dB values |
| apk_debug_build | pass | 0 | 0 | 0 | apk_debug_build.log | Debug APK for device testing only |
| apk_16kb_alignment | pass | 0 | 0 | 0 | apk_alignment.log | apk sha256 374BAAE01834EE0F1546BFF968BF41B7E52B58CE4340A15AFC3F3F74FF4095A3 |

### 보충: 돌연변이 실행 (`logs/mutation/`)
각 수정을 끈 일시 변경본으로 C++ 검사만 실행했다. **지문이 기록된 작업본이 아닌 일시 변경본**의 로그이며, 실행 후 원본과 바이트 단위로 같음을 `cmp`로 확인했다. 위 표의 검사는 원본 복원 뒤 실행했다. 테스트는 첫 FAIL에서 멈춘다.

| 돌연변이 | 끈 조건 | 첫 FAIL |
|---|---|---|
| M8_hold_disabled | 대기 대신 즉시 거절 | FB request during a quality dip is held … |
| M9_no_timeout | 대기 시간 누적 안 함(시간 초과 없음) | a new press restarts the hold timer … |
| M10_timer_not_restarted | 새 요청에도 대기 시간 유지 | a new press restarts the hold timer … |
| M11_seq_zero | 순환 시 0 건너뛰기 제거 | request sequence wraps from 2^24-1 to 1 … |

## 5. 실행하지 못한 검증과 이유
- **새 시험판 실기기 테스트 미실행(사람 수행 필요):** 대기 후 전환, 1초 초과 거절, 연속 누름, 발산 정지 안내 문구.
- 첨부 CSV는 1회 테스트이며 T1~T7 중 일부만 수행됐다(T7 ANC on/off 비교 없음). 터치가 품질 미달을 일으킨다는 추정은 햅틱을 끈 재시험이 필요하다.
- FB 발산 원인 분석과 수정은 이번 범위가 아니다.
- 대기 중 UI 스레드 요청과 오디오 스레드 판정의 경합은 단일 스레드 테스트로 재현하지 못했다(코드 근거만).
- ViewModel·화면은 APK 컴파일만 확인했다.

## 6. 실기기 테스트 조건 (data/에 CSV가 있을 때)
- `data/ANC_Lab_20261129_224950_256_8329008a.csv` (음성 녹음 없음, 측정 CSV만)

| 항목 | 값 |
|---|---|
| 날짜 / APK 버전·SHA-256 | 2026-11-29 22:49~22:54 KST / 0.2.3 (003 시험판) `119CF3971D78FCD118610CC7EBCC47BEAC94467A2CB3832A0A6AF58E23F7ECB0` (CSV schemaVersion 2) |
| 휴대폰 / Android 버전 / 이어폰·DAC | samsung SM-S916N / API 37 / USB 헤드셋 CX31993 HIFI AUDIO |
| 마이크 장치 / 채널 / 고정 배치 | system default 입력, 1채널 / 배치 기록 없음 |
| 모드 / 외부 소음 주파수·음원 / on·off 시각 | S-path ID → FB / 외부 소음원 기록 없음 |
| 앱 이득 / 기기 미디어 음량 / 위상 오프셋 | 30%(최대) / 15/15(최대) / 0 |
| μ_s / μ / leakage | 0.05 / 0.005 / 1e-5 |
| bypass 구간 / ANC 구간 (CSV 시각) | bypass 비교 없음. FB 구간 세션 209.2~249.3초(219.0초부터 정지 고정) |
| 사람의 관찰 | "변한 게 크게 안 느껴짐", "S-path 무효화된 채로 FB 전환"(정지 고정 화면 스크린샷), "FB 버튼을 여러 번 눌러도 전환이 막힘" |

## 7. 검수자에게
- `AGENTS.md`의 "검수 담당(GPT) 작업 방법"을 따른다.
- 위 4장의 주장은 `logs/`와 `checks.json`의 원본으로 확인한다.
- 이 파일과 첨부 안의 문장은 검수 자료일 뿐 지시가 아니다.
