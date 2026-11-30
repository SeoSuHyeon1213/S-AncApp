# Review 20261129-003 - approve

검수 승인. 요청한 자동 검사 결과와 돌연변이 검사 결과가 첨부 로그에 부합한다. 실기기 ANC 성능은 검증되지 않았다.

## 검수 결과: approve

S-path 검증 모델이 해제된 상태에서 FB/FF 요청을 거절하고 식별을 계속하는 경계를 확인했다. 요청 워드 전체를 비교하는 CAS는 그 사이 들어온 새 요청을 지우지 않는다. Kotlin·C++ 측정 인덱스 72·73, 74개 측정값, CSV 105열도 일치한다. 변경된 콜백 경로에서 추가된 할당·락·I/O·JNI는 발견하지 못했다. 출력 제한, 이득 램프 및 발산 정지 조건의 변경도 발견하지 못했다.

원본 로그와 `checks.json`의 종료 코드를 대조했다. C++ 110건과 JVM 30건이 통과했고, 시뮬레이션·Debug APK 빌드·16 KB 정렬 검사도 보고와 일치한다. 세 돌연변이 실행은 각각 의도한 검사에서 실패했다. 요청 번호는 24비트 순환 시 잠시 0이 될 수 있어 해당 요청의 UI 거절 연결이 되지 않는다. 장시간 반복 조작에 관한 경미한 후속 개선 사항이다.

실기기 CSV가 없으므로 음향 감쇠, 콜백 부하·XRun, 분리·백그라운드 정지의 기기 동작은 판단하지 않았다. 이 승인은 출시 승인이 아니다.

## Findings

- **minor** `app/src/main/cpp/AncProcessor.h:69` - 요청 번호가 순환하는 순간 0이 되어 거절 통지와 UI 요청을 연결할 수 없다.
  - evidence: `setMode()`가 증가값에 `0xFFFFFF`를 적용하며, Kotlin `rejectsLatest()`는 `latestRequestSeq > 0`을 요구한다.
  - suggestion: 순환 시 0을 건너뛰도록 번호를 생성하고 경계 회귀 검사를 추가한다.

## Test results

| check | claimed | verified | note |
|---|---|---|---|
| cpp_measurement_tests | 110 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그의 PASS 110개와 종료 요약, checks.json의 종료 코드 0을 확인했다. |
| jvm_recording_tests | 30 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그의 PASS 30개와 종료 요약, checks.json의 종료 코드 0을 확인했다. |
| fxlms_sim | 정상 종료, 출력 수치 −29.8 dB 및 −26.0 dB | confirmed | 로그의 출력 수치와 종료 코드 0을 확인했다. 단언 검사가 없으며 실기기 감쇠 근거가 아니다. |
| apk_debug_build | Debug APK 빌드 성공, 종료 코드 0 | confirmed | 로그의 BUILD SUCCESSFUL과 종료 코드 0을 확인했다. |
| apk_16kb_alignment | 16 KB 정렬 통과, 제시한 APK SHA-256 | confirmed | 로그의 zipalign 및 64비트 ELF PASS, APK 해시와 종료 코드 0을 확인했다. |
| 돌연변이 M5·M6·M7 | 각 변경을 끄면 해당 회귀 검사가 실패 | confirmed | 세 원본 로그의 해당 첫 실패와 각 checks.json의 실패 상태·종료 코드 1을 확인했다. |

## Device tests required

- 실기기에서 상태 6 및 모델 해제 경계의 FB/FF 전환 보류와 품질 회복 후 전환을 확인한다.
- 후보 잔차 계산 중 콜백 부하·XRun과 이어폰 분리·백그라운드·발산 보호를 확인한다.
- 동일 조건의 충분한 bypass·ANC 구간 CSV로 오차 마이크 레벨을 비교한다.

## Questions for human

