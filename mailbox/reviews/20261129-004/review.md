# Review 20261129-004 - approve

자동 검사 주장은 원본 로그와 종료 코드로 확인됐다. 전환 대기 구현과 측정 인덱스도 일치한다. 다만 첨부된 이전 시험판 CSV에서 긴 클립 출력과 발산 정지가 관찰돼 새 시험판의 실기기 안전성·소음 감소 효과는 확인되지 않았다.

## 검수 결과
20261129-004: **approve**. 이는 코드·제출 자료 검수 결과이며 출시 승인이나 실제 ANC 성능 확인이 아니다.

C++ 114건, JVM 31건, 시뮬레이션, Debug APK 빌드, 16KB 정렬의 보고값을 로그와 `checks.json` 종료 코드로 대조했다. 네 돌연변이 실행도 각각 보고된 첫 실패를 로그에서 확인했다. 시뮬레이션의 −26.0 dB는 이상적인 합성 경로의 출력일 뿐 실기기 상쇄량이 아니다.

오디오 콜백의 새 대기 경로는 요청 워드 비교, 프레임 누적, 원자 측정값 기록으로 이루어져 있으며 새 할당·락·I/O·JNI는 보이지 않는다. 요청 번호를 포함한 CAS는 더 새 요청을 되돌리지 않는다. 출력 0.5 클립, 기존 이득 상한·램프, 발산 정지 정책은 변경되지 않았다. C++ 인덱스 74, Kotlin 배열 75개, CSV 106열, schemaVersion 3과 README 설명이 맞는다.

첨부 CSV는 이전 003 시험판의 schemaVersion 2 자료다. 요청 9회 중 8회가 사유 1로 거절됐고, 마지막 FB 진입 뒤 출력 한도 오류 3회와 `controlState` 3이 기록됐다. XRun은 0, 입력 불연속은 최대 2, 콜백 CPU 최대치는 약 22%다. `clippedFrames` 최대 115,410은 48 kHz 기준 약 2.4초다. 외부 소음 조건과 bypass 비교 구간이 없어 소음 감소량이나 화면 터치가 품질 저하의 원인인지는 판단할 수 없다.

품질이 단 한 콜백에서 회복돼도 진입하는 정책과 이전 시험판의 장시간 클립 관찰은 새 시험판에서 사람의 실기기 확인이 필요하다.

## Findings

- **major** `mailbox/requests/20261129-004/data/ANC_Lab_20261129_224950_256_8329008a.csv` - 이전 시험판에서 발산 정지 전에 클립 출력이 상당 기간 누적됐다.
  - evidence: `clippedFrames` 최대 115,410(48 kHz 기준 약 2.4초), `faultReason` 2가 약 216.1·218.1·219.0초에 나타나고 마지막에 `controlState` 3으로 전환됐다. 이번 변경은 이 보호 정책을 수정하지 않았다.
  - suggestion: 사람에게 최대 음량 조건의 관찰 결과와 클립 지속 시간을 알리고 안전 한도·정지 정책 변경 여부를 결정받는다. 새 시험판 시험은 이어폰을 귀에서 뺀 상태에서 시작한다.
- **minor** `app/src/main/cpp/AncProcessor.cpp:343` - 대기 중 품질이 한 콜백만 회복돼도 FB/FF에 진입한다.
  - evidence: `qualityFailing()`이 거짓이 된 콜백에서는 `hold`가 해제되고 곧바로 `enterMode(mode)`가 호출된다. 첨부 CSV에서는 준비 상태 2와 품질 미달 6이 자주 교차했다.
  - suggestion: 새 시험판에서 진입 직후의 품질·클립·발산을 관찰하고, 순간 회복으로 진입하는 문제가 재현되면 연속 통과 시간을 요구하는 방안을 검토한다.

## Test results

| check | claimed | verified | note |
|---|---|---|---|
| cpp_measurement_tests | 114 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그의 PASS 114건과 완료 문구, checks.json의 종료 코드 0을 확인했다. |
| jvm_recording_tests | 31 PASS, 0 FAIL, 종료 코드 0 | confirmed | 원본 로그의 PASS 31건과 완료 문구, checks.json의 종료 코드 0을 확인했다. |
| fxlms_sim | 정상 종료, 합성 경로 출력 −29.8 dB 및 FB·FF −26.0 dB | confirmed | 출력 수치와 종료 코드 0을 확인했다. 단언 검사는 없으며 실기기 소음 감소의 증거가 아니다. |
| apk_debug_build | Debug APK 빌드 성공, 종료 코드 0 | confirmed | 로그의 BUILD SUCCESSFUL과 checks.json의 종료 코드 0을 확인했다. |
| apk_16kb_alignment | ZIP 및 64비트 ELF 정렬 통과, 종료 코드 0 | confirmed | 로그의 zipalign 종료 코드 0, 64비트 ELF PASS와 보고된 APK 해시를 확인했다. 32비트 ABI는 검사 범위 밖으로 명시돼 있다. |
| 돌연변이 검사 M8~M11 | 각 변경본에서 지정된 테스트가 첫 실패 | confirmed | 네 원본 로그의 첫 FAIL 문구와 각 checks.json의 C++ 종료 코드 1을 확인했다. 변경본 복원 사실의 독립적인 바이트 비교 기록은 첨부되지 않았다. |
| 003 시험판 실기기 CSV 분석 | 요청 9회 중 거절 8회, 발산 오류 3회, XRun 0, 불연속 2, CPU 최대 약 22% | confirmed | CSV의 요청·진단 행과 각 열 최대값을 대조했다. 원인 추정과 실제 상쇄 성능은 이 CSV만으로 검증할 수 없다. |

## Device tests required

- 새 Debug APK에서 상태 6의 FB/FF 요청이 회복 후 전환되거나 1초 후 거절되는지 확인
- 연속 누름·다른 모드 선택·발산 정지 안내 문구 확인
- 이어폰을 귀에서 뺀 상태에서 전환 직후 클립 누적·발산·출력 수준 확인
- 동일 조건의 충분한 bypass/ANC 구간을 기록해 오차 마이크 수준 비교

## Questions for human

- 이전 시험판에서 최대 음량·이득 조건으로 약 2.4초의 클립 출력이 누적됐습니다. 발산 감지 전 출력 정책이나 안전 한도 변경을 검토할까요?
