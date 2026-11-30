# 인수인계 — ANC Lab (안드로이드 유선 이어폰 노이즈 캔슬링 실험 앱) (2026-11-30 작성)

> 교육기관 계정 만료에 대비해 작성한 인수인계 문서입니다. 상세 지침은 `CLAUDE.md`, `AGENTS.md`, `CHECKLIST.md`에 있습니다. 보고와 질문은 **한국어로** 해 주세요.

## 한 줄 요약
Kotlin(Compose) UI, C++ Oboe 오디오 엔진, FxLMS 적응 필터로 만든 ANC **실험용** 프로토타입입니다.

## 환경
- Android Studio, AGP 8.13.2, Kotlin 2.0.21, compileSdk 35, minSdk 27, Oboe 1.9.3
- GitHub: `https://github.com/SeoSuHyeon1213/S-AncApp`
- 검수: GPT(Codex CLI / ChatGPT 앱)와 `mailbox/` 우편함으로 주고받습니다. 스크립트는 `tools/harness/`에 있습니다.
- `local.properties`는 SDK 경로가 들어 있는 로컬 전용 파일이라 git에 없습니다. 새 PC에서는 Android Studio가 다시 만듭니다.

## ⚠ 커밋 상태 — 가장 중요
- **커밋하지 않은 수정 17개, 미추적 9개가 있습니다.** C++ 엔진 핵심(`AdaptiveFilter`, `AncProcessor`, `NativeAudioEngine`, `jni_bridge`)이 포함됩니다.
- `CLAUDE.md`, `AGENTS.md`, `CHECKLIST.md`, `mailbox/`, 테스트 가이드 문서들도 **아직 git에 없습니다.**
- 이 PC 밖에는 백업이 없으니 먼저 커밋하고 push하는 것을 권장합니다. 루트의 `*.obj`, `*.exe`는 빌드 산출물이라 올리지 않아도 됩니다.

## 지금 진행 중인 작업 (CHECKLIST.md)
**S-path 검증 모델과 품질 저하 히스테리시스 검수** (2026-11-29 시작)
- [ ] 사람이 하는 재시험: `ANC_Lab_20261129-004_Device_Test_Guide.md`의 R1~R5
- [ ] 결과 CSV를 새 번호로 GPT에 분석 요청 → 원인 판정 → 필요하면 식별 잡음 크기나 S-path 모델 길이 조정
- [ ] FB 발산 원인 분석(별도 작업): 이 기기에서 FB가 4~5초 만에 발산합니다.
- [ ] **청력 안전(사람이 결정해야 함)**: 발산을 감지하기까지 클립 출력이 약 2.4초 나갑니다. 정지 정책을 바꿀지 정해야 합니다.

## 알려진 문제
- 이어폰을 마이크 가까이 대도 S-path 식별이 잘 안 됩니다. 테스트 기기는 CX31993 DAC, 유코텍 RE-1 Pro, AZLA입니다.
- FB 전환 버튼을 여러 번 눌러도 전환이 막히는 간헐적 문제가 있었고, 대기 방식으로 수정했습니다.

## 테스트 안전 수칙
미디어 음량은 5/15 이하, 이득은 5~10%로 하고, FB 전환은 이어폰을 귀에서 뺀 상태로 시작합니다.
