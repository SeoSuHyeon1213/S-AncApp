# Review 20261129-001 (ChatGPT 앱) - changes_requested

사용자가 ChatGPT 앱 응답을 대화에 붙여 넣은 것을 클로드가 그대로 옮겨 적었다. 원본은 `verdict.json`.

자동 검사 다섯 건의 결과는 원본 로그와 종료 코드에 일치합니다. 상태 6에서 Kotlin의 전환 보류와 네이티브의 FB/FF 진입 허용이 충돌하므로 변경을 요청합니다.

## 요약
상태 6의 전환 보류를 오디오 스레드에서도 적용하고, 재검수에서 UI 측정값과 실제 전환 시점 사이의 경쟁 조건을 검증해야 합니다.

## 지적 사항
- **blocker** `app/src/main/cpp/AncProcessor.cpp:137` — 상태 6에서 네이티브가 FB/FF 진입을 허용. 오디오 스레드에서 전환 순간 품질 확인, 거절 시 ID 계속 실행·사유 전달, UI가 2를 읽은 뒤 6으로 바뀌는 경쟁 조건 테스트.
- **major** `app/src/main/cpp/AdaptiveFilter.cpp:130` — 승격 대상 후보가 아니라 라이브 s_의 잔차로 0.25초 품질을 판정. 후보 자체의 예측 잔차로 평가하고, 라이브만 통과할 때 후보가 승격되지 않는 테스트 추가.
- **major** `app/src/main/cpp/AdaptiveFilter.cpp:108` — r·e가 유한성 검사 없이 전력 누산기에 들어가 NaN이 남으면 복구되지 않음. 누산 전 검사, 모델·누산기 초기화 또는 재식별 요구, NaN·무한대·오버플로 테스트.
- **major** `tools/harness/run_checks.ps1:153` — fail 행만 보고 전체 판정. 요청한 검사 누락·APK 누락·ELF 0개·readelf 비정상 종료도 통과로 이어질 수 있음.
- **major** `tools/harness/new_request.ps1:70` — 검사 로그와 검수 diff가 같은 작업본에서 나왔다는 지문 없음.

## 테스트 결과 대조
| check | verified | note |
|---|---|---|
| cpp_measurement_tests | confirmed | 87 통과 / 0 실패, 종료 0 |
| jvm_recording_tests | confirmed | 24 통과 / 0 실패, 종료 0 |
| fxlms_sim | confirmed | −29.8 dB, 242/242, FB·FF −26.0 dB, ‖W‖ 1.384 (합성) |
| apk_debug_build | confirmed | 빌드 성공, 세 ABI |
| apk_16kb_alignment | confirmed | zipalign 0, 64비트 8개 0x4000 |
| overall | confirmed | 커밋·경로 수 일치 |
| 검사 작업본과 변경분의 동일성 | not_verifiable | 작업본 지문 없음 |

## 실기기에서 확인할 것
- 짧은 소음 후 상태 6과 복귀, 상태 6·UI 갱신 사이 FB/FF 전환 보류
- 연속 품질 미달 시 검증 모델 해제와 재식별 (입력 누락·XRun·이득 변경은 별도 원인)
- 이어폰 미착용 상태에서 출력 한도, 분리·백그라운드 정지, 발산 후 무음 유지, 콜백 부하
- 동일 음원·배치·측정 위치에서 ANC 켜기/끄기 비교

## 사람에게 묻는 것
- 재검수 패킷에 NativeAudioEngine, AudioMetrics, MetricCsv, AncProcessor, AncScreen, AncViewModel, MainActivity, ControlGuard 전체 소스와 검사 시점 작업본 지문 포함 요청.
