# Review 20261129-002 - changes_requested

자동 검사 주장은 원본 로그와 종료 코드로 확인했다. 다만 검증 모델이 해제된 직후의 오래된 UI 측정값으로 FB/FF를 요청하면 네이티브 진입 게이트를 통과해 재식별이 멈출 수 있어 수정이 필요하다. 실기기 음향 성능은 검증되지 않았다.

# 검수 결과 — 20261129-002

**판정: changes_requested.** C++ 102개, JVM 24개, Python 시뮬레이션 실행, Debug APK 빌드와 16KB 정렬 검사는 첨부 로그 및 `checks.json`의 종료 코드 0과 일치한다. 돌연변이 4건도 각각 주장한 지점에서 실패했고, 첨부된 결과의 종료 코드는 1이다. Python 로그의 −29.8 dB 및 −26.0 dB는 합성 조건의 출력일 뿐 실기기 소음 감소 근거가 아니다.

## 수정 필요

`AncProcessor::process()`의 FB/FF 진입 게이트는 `qualityFailing()`만 검사한다. 이 값은 검증 모델이 해제되면 거짓이 된다. UI가 직전에 읽은 `secondaryState == 2`를 근거로 전환을 요청한 사이, 오디오 콜백에서 2초 연속 품질 미달로 모델이 해제되면 요청이 승인된다. FB/FF에서는 `identify()`가 호출되지 않으므로 자동 재식별도 진행되지 않는다. 게이트에서 검증 모델 존재와 현재 품질을 함께 확인하고, 모델 해제 경계의 전환 회귀 테스트를 추가해야 한다.

거절 통지를 처리하는 ViewModel에도 경합이 있다. 이전 요청의 거절 횟수가 폴링에 나타난 뒤 사용자가 새 FB/FF 요청을 보냈다면, 폴링 코드는 현재 선택을 무조건 S-path ID로 바꾸고 `setMode(ID)`를 보낸다. 새 요청이 이미 승인된 경우 `enterMode(ID)`가 검증 모델을 초기화할 수 있다. 거절된 요청과 현재 선택을 연결하거나 네이티브 현재 모드를 확인해 처리해야 한다.

후보 잔차 검증, 비유한 값 초기화, 측정 인덱스 70·71과 CSV 103열은 소스와 회귀 테스트에서 서로 일치한다. 오디오 콜백의 추가 후보 내적과 배열 복사에는 할당·락·I/O가 보이지 않는다. 출력 50% 클립, 기본 이득 5%, UI 상한 30%, 20 ms 램프 및 기존 정지·발산 보호 경로는 이번 변경에서 약화된 증거를 찾지 못했다. 실기기 콜백 부하와 안전 동작은 별도 확인이 필요하다.

## Findings

- **blocker** `app/src/main/cpp/AncProcessor.cpp:326` - 검증 모델이 해제된 경계에서 오래된 준비 상태에 근거한 FB/FF 요청을 네이티브가 승인한다.
  - evidence: 게이트는 `fx_.qualityFailing()`만 검사한다. `qualityFailing()`은 `hasSecPath_ && idBadFrames_ > 0`이고, `identify()`는 2초 연속 미달 시 `hasSecPath_ = false`로 만든다. FB/FF 경로에서는 `identify()`가 실행되지 않는다.
  - suggestion: FB/FF 진입 때 `!fx_.hasSecondaryPath()` 또는 품질 미달이면 요청을 보류하고 ID를 유지한다. 모델 해제 직전 UI 측정값을 사용한 전환 테스트를 추가한다.
- **major** `app/src/main/java/com/anclab/app/ui/AncViewModel.kt:367` - 과거 거절 통지가 이후의 FB/FF 선택을 취소할 수 있다.
  - evidence: 폴링은 거절 횟수 증가만으로 현재 `s.mode`가 FB/FF이면 ID로 바꾸고 `NativeAudioEngine.setMode(ID)`를 호출한다. 거절된 요청과 현재 선택의 동일성은 확인하지 않는다.
  - suggestion: 요청 번호나 네이티브 활성 모드로 거절을 해당 요청에 연결하고, 새로 승인된 전환을 이전 거절 통지로 되돌리지 않는 테스트를 추가한다.

## Test results

| check | claimed | verified | note |
|---|---|---|---|
| C++ 측정 회귀 | 102 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그에 PASS 102개와 최종 통과 문구가 있고 checks.json 종료 코드가 0이다. |
| JVM 기록 회귀 | 24 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그에 PASS 24개와 최종 통과 문구가 있고 종료 코드가 0이다. |
| Python FxLMS 시뮬레이션 | 실행 성공, S-path −29.8 dB, FB/FF 각 −26.0 dB | confirmed | 원본 로그의 출력 수치와 종료 코드 0을 확인했다. 단언 검사는 없으며 실기기 성능 근거가 아니다. |
| Debug APK 빌드 | 빌드 성공, 종료 코드 0 | confirmed | 로그에 BUILD SUCCESSFUL과 APK SHA-256이 있고 종료 코드가 0이다. |
| APK 16KB 정렬 | 정렬 검사 통과, 종료 코드 0 | confirmed | zipalign 종료 코드 0과 64비트 ELF 8개의 LOAD 정렬 PASS가 로그에 있다. 32비트 ABI는 검사 범위 밖으로 명시됐다. |
| 돌연변이 M1~M4 | 각 변경을 끄면 지정된 첫 테스트가 실패 | confirmed | 각 로그의 첫 FAIL 문구가 요청 표와 일치하고 각 checks.json의 C++ 종료 코드는 1이다. |
| 작업본 지문 일치 | 검사 시작·종료 및 요청 지문 일치 | not_verifiable | 첨부 메타데이터의 지문 문자열은 같지만 지문 생성 시점의 작업본을 독립적으로 재현할 원본 실행 로그는 없다. |

## Device tests required

- 상태 6 및 모델 해제 경계에서 FB/FF 요청 보류와 UI 복귀 확인
- 후보 잔차 계산 중 콜백 CPU 부하·XRun 확인
- 이어폰 분리·백그라운드 정지, 발산 후 무음 고정 확인
- 같은 조건의 bypass와 ANC 구간을 실기기 CSV로 비교

## Questions for human

