# Review 20261129-001 - changes_requested

자동 검사 주장은 첨부 로그와 종료 코드에 부합합니다. 다만 식별 품질이 저하된 상태에서도 네이티브 경로가 ANC 진입을 허용하는 차단급 문제가 있습니다. 실기기 음향 성능은 검증되지 않았습니다.

# 검수 결과 — 20261129-001

**판정: 수정 요청.** C++ 회귀 87건, JVM 회귀 24건, 시뮬레이션 실행, Debug APK 빌드와 첨부된 정렬 검사의 결과는 원본 로그 및 `checks.json`과 일치합니다. 시뮬레이션의 −26.0 dB는 이상화된 합성 조건의 출력이며 실제 소음 감소 근거가 아닙니다.

## 차단급 지적

식별 품질 저하 상태 6에서는 UI가 FB/FF 전환을 보류하지만 네이티브 경로는 `hasSecondaryPath()`만 확인합니다. `enterMode()`도 `qualityFailing()`을 확인하지 않고 검증 모델을 복사합니다. 따라서 UI 측정값의 갱신 지연이나 직접 모드 호출을 통해 품질 저하 중 제어가 시작될 수 있습니다. 새 회귀 테스트는 바로 그 전환이 성공함을 확인합니다. 네이티브 진입 시에도 현재 품질을 검사하고, 상태 6에서 무음을 유지하는 회귀 테스트를 추가해야 합니다.

## 추가 지적

16 KB ELF 검사는 arm64-v8a와 x86_64만 순회합니다. APK에 포함되는 armeabi-v7a의 ELF 정렬은 이 로그로 확인되지 않습니다. 검사 범위를 명시하거나 해당 ABI도 검사하십시오.

오디오 콜백에 추가된 벡터 복사와 교환은 준비 단계에서 크기가 정해진 벡터를 사용하므로 코드상 새 할당·락·I/O는 보이지 않습니다. 1024탭 복사의 실제 기기 콜백 시간 영향은 별도 측정이 필요합니다. 출력 클립, 이득 UI 상한, 램프, 입력 불연속 무효화, 측정 인덱스와 CSV 열의 변경은 확인되지 않았습니다. 실기기 CSV가 없어 음향 효과는 판단할 수 없습니다.

## Findings

- **blocker** `app/src/main/cpp/AncProcessor.cpp:133` - 품질 저하 상태에서 네이티브 ANC 진입이 허용됩니다.
  - evidence: `enterMode()`는 `qualityFailing()`을 검사하지 않고 `useVerifiedPath()`를 호출합니다. 제어 경로의 게이트도 262·270행에서 `hasSecondaryPath()`만 검사합니다. 상태 6은 검증 모델을 보관하므로 이 검사를 통과하며, 새 `testSwitchDuringBurst()`는 상태 6에서 FB 전환 성공을 기대합니다.
  - suggestion: 네이티브 모드 전환 시 현재 식별 품질을 확인해 상태 6에서는 제어를 시작하지 않도록 하고, 해당 조건의 무음·복귀 회귀 테스트를 추가하십시오.
- **major** `tools/harness/run_checks.ps1:132` - APK 정렬 검사에서 armeabi-v7a 라이브러리를 제외합니다.
  - evidence: ELF 추출 정규식이 `arm64-v8a|x86_64`만 선택합니다. 첨부 로그에도 armeabi-v7a 항목이 없습니다.
  - suggestion: APK에 포함된 모든 ABI의 `.so`를 검사하고, ABI별로 적용하는 정렬 기준을 결과에 기록하십시오.

## Test results

| check | claimed | verified | note |
|---|---|---|---|
| cpp_measurement_tests | 통과 87건, 실패 0건, 종료 코드 0 | confirmed | 원본 로그에 PASS 87줄과 최종 통과 문구가 있으며 `checks.json`의 종료 코드는 0입니다. |
| jvm_recording_tests | 통과 24건, 실패 0건, 종료 코드 0 | confirmed | 원본 로그에 PASS 24줄과 최종 통과 문구가 있으며 종료 코드는 0입니다. |
| fxlms_sim | 실행 통과, 단정문 없음, 종료 코드 0 | confirmed | 로그의 S-path −29.8 dB, FB·FF 각각 −26.0 dB 출력을 확인했습니다. 이는 합성 시뮬레이션 수치입니다. |
| apk_debug_build | Debug APK 빌드 통과, 종료 코드 0 | confirmed | 로그에 BUILD SUCCESSFUL 및 APK SHA-256이 있으며 종료 코드는 0입니다. 설치·실행 결과는 없습니다. |
| apk_16kb_alignment | 정렬 검사 통과, 종료 코드 0 | confirmed | zipalign 종료 코드 0과 기록된 arm64-v8a·x86_64 ELF의 PASS를 확인했습니다. armeabi-v7a ELF는 검사 대상에서 빠져 있습니다. |

## Device tests required

- 수정 후 실기기에서 상태 6의 FB/FF 진입 보류와 무음 유지, 품질 회복 및 2초 연속 저하 후 해제를 확인하십시오.
- 실기기에서 콜백 시간과 XRun을 확인하고, 같은 조건의 bypass·ANC 구간 CSV로 음향 효과를 평가하십시오.

## Questions for human

