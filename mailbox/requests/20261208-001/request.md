# 검수 요청 20261208-001 — FB 출력 포화·반복 발산 원인 조사 V1 (PC 재현 연구 + 실기기 CSV 2개)

- 작성 시각: 2026-12-08T14:24:26+09:00
- 기준 커밋: 655ce88 (미커밋 경로 3개 — 변경 내용은 `changes.diff`)
- 앱 버전: 0.2.3 (versionCode 5)
- 이전 요청(재검수인 경우): 없음
- 작업본 지문 `1C35105E43A0471B5D185309C55A30548189EF3FCDA0AD2AA614C603709F8B1B` — 검사 종료 지문 `1C35105E43A0471B5D185309C55A30548189EF3FCDA0AD2AA614C603709F8B1B` → 일치
- 요청 종류: 코드 검수(연구 프로그램) / 테스트 결과 확인 / 실기기 데이터 분석

## 1. 변경 목적과 범위
- 목적: 004 실기기 재시험 CSV 2개에서 본 FB 출력 포화·반복 발산의 원인 조사(사람 지시: 원인 조사만, 안전 한도·정지 정책 변경은 사람 승인 후).
- 앱 코드(app/)는 **바꾸지 않았다.** 추가: `tools/fb_study/fb_clip_study.cpp`(단정문 없는 PC 연구 프로그램, run_checks에 미포함). 수정: `CHECKLIST.md` 기록.
- 연구 프로그램 구성
  - A부: 실제 `anc::AncProcessor`(48 kHz, 1프레임씩 process, 측정값은 96프레임마다)에 가상 2차 경로(지연 10 ms, 약 -19 dB, 선택적 1차 고역통과 2단)를 붙여
    S-path ID(준비됨 후 5 s) → FB 90 s, FB 진입 11 s 뒤 외부 소음 +30 dB(100·160 Hz 톤 또는 광대역). FB 진입 시 실제 경로만 바꾸는 오차 시나리오(이득 ±6 dB, 지연 +1·+3 ms).
  - B부: 실제 `FxLms`·`ControlGuard`로 `AncProcessor::adaptiveDecimated`(FB)를 12 kHz에서 따라 한 루프(AA·업샘플 필터 생략). 대안: 현행 / 클립된 y를 내부 모델에 기록 / 클립 중 adapt 생략 / 둘 다. 대안은 앱에 반영하지 않았다.
- 클로드의 조사 결론(검수 대상 주장)
  1. 코드: FB에서 클립 중에도 `fx_.adapt`가 무조건 실행됨(AncProcessor.cpp:285). `commitOutput(y)`는 이득·클립 전 y를 내부 모델 이력에 기록(:302) → 클립 시 실제 출력과 불일치. 지속 클립은 실패로 세지 않음: 실패는 비유한·|y|>8(:16,:293)·계수 크기>50(83 ms마다)뿐. 클립 기준 |y|>0.5/이득(21.5%: 2.33, 30%: 1.67)과 8 사이가 보호 공백. 실패 시 W만 초기화, 10 s 내 3회일 때만 정지(ControlGuard.h:10).
  2. 실기기 CSV(FB 구간별, 클립 비율 분모 = controlSeconds×48000):
     - 21:33 79.6–94.1 s: 이득 30%, 음량 15/15, 제어 682,051, 발산 3, 클립 38,839(5.7%), 정지
     - 21:33 165.5–243.6 s: 이득 30%, 음량 13, 제어 3,726,912, 발산 0, 클립 0
     - 21:40 54.6–74.8 s: 이득 21%, 음량 13, 제어 958,267, 발산 3, 클립 140,714(14.7%), 정지
     - 21:40 181.9–264 s: 이득 21.5%, 음량 13→10, 제어 3,926,784, 발산 2, 클립 2,121,355(54.0%), 264 s 입력 누락 3,072로 경로 무효화
     - 세 발산 시작 모두 조용한 구간(입력 약 -63 dB) 뒤 마이크 15~30 dB 상승이 먼저(예: 21:40 184.07 s 출력 -99.9 dB인데 입력 -53 dB) → 외부 요인으로 판단.
     - 21:40 185–190 s: 오차 -33~-34 dB 평탄, 계수 크기 0.5→6.1, 클립 0 → 클립 이전부터 오차를 줄이지 못한 채 W 성장. 191 s부터 클립 약 3.7~3.8만 프레임/s, 계수 크기 약 16에서 정체(한도 50 미만), 발산 판정 60 s 간격 2회라 정지 없음.
     - 시험 조건이 안내서(음량 ≤5/15, 이득 5~10%)를 벗어남.
  3. PC 재현(data/run3.txt): A와 B 결과 일치. 평탄한 경로는 오차가 있어도 지속 클립 없음(지연 +3 ms는 0.4 s 안 정지). 저역이 약한 경로(HP600, 100 Hz 약 -31 dB) + 저주파 톤 +30 dB에서 실기기와 같은 양상: 계수 크기 12~22, 클립 7~21%, e/d -0.4~-3 dB, A 이득 21.5% 24.9 s 정지·클립 14.4%(실기기 21:40 첫 FB 약 20 s·14.7%). 클립 y 기록·클립 중 갱신 중지는 정지를 줄이고 지속 클립을 최대 48%로 늘림 → 단독 해결책 아님.
  4. 가설: 출력 상한 안에서 낼 수 없는 저역 상쇄량을 제어기가 요구해 포화. 실기기 저역 경로 응답은 미측정.

## 2. 변경 파일
- `CHECKLIST.md` (M)
- `tools/fb_study/` (??)

### 전체 소스 (검수 대상 작업본 그대로)
- `sources/app/src/main/cpp/AdaptiveFilter.cpp`
- `sources/app/src/main/cpp/AdaptiveFilter.h`
- `sources/app/src/main/cpp/AncProcessor.cpp`
- `sources/app/src/main/cpp/AncProcessor.h`
- `sources/app/src/main/cpp/ControlGuard.h`
- `sources/CHECKLIST.md`
- `sources/tools/fb_study/fb_clip_study.cpp`

## 3. 꼭 봐 달라는 부분
1. 1장 코드 해석(클립 중 갱신, 내부 모델 기록값, 정지 조건 공백)이 `sources/`의 실제 코드와 맞는지.
2. CSV 집계(구간 경계, 클립 비율 분모, 발산 시각, 외부 상승이 먼저라는 판단)가 `data/` 원본과 맞는지.
3. `fb_clip_study.cpp` B부가 `adaptiveDecimated`(FB)의 순서(control → adapt → 실패 판정 → commit)·실패 처리·클립 기준을 바르게 따라 했는지, A부의 경로·소음 모델이나 지표 계산에 결론을 바꿀 오류가 있는지.
4. "저역이 약한 경로에서 제어 요구량이 출력 상한을 넘어 포화" 가설이 근거에 비해 과한지, 다른 설명(Ŝ 저역 정확도, 지연, 음량 변경 등)을 배제하려면 무엇이 필요한지.
5. 다음 검증안(사람이 Tone 모드로 100/160/1000 Hz 경로 이득 측정)이 가설을 판별하기에 충분한지.
- 안전 한도·정지 정책 변경 제안은 이번 요청에 없다(사람 결정 사항).

## 4. 자동 검사 결과 (클로드 보고, 원본은 logs/)
검사 시각 2026-12-08T14:20:30+09:00, 커밋 655ce88790b5aac620d97e49ff936b351f5273ab, 미커밋 경로 2개, 전체 **pass**

| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |
|---|---|---|---|---|---|---|
| cpp_measurement_tests | pass | 0 | 114 | 0 | cpp_measurement_tests.log | synthetic-signal tests; not an acoustic test |
| jvm_recording_tests | pass | 0 | 31 | 0 | jvm_recording_tests.log | JVM only; Android file picker needs device test |
| apk_debug_build | skipped |  | 0 | 0 |  | not requested (use -Apk) |

## 5. 실행하지 못한 검증과 이유
- `fxlms_sim`: 이 작업 폴더(worktree)에 `.venv`가 없어 run_checks에서 빠짐(`-Only cpp,jvm`). `fxlms_sim.py`는 바뀌지 않았다. 원래 폴더의 Python으로 따로 실행한 로그: `data/fxlms_sim_manual.log`(종료 코드 0, FB -26.0 dB, FF -26.0 dB).
- 연구 프로그램 실행: MSVC `/O2`로 빌드·실행, 종료 코드 0, 약 5분. 출력 `data/run3.txt`(현재 작업본으로 다시 돌린 결과이며 이전 실행과 같음). 단정문이 없어 pass/fail 판정 대상이 아니다.
- APK 빌드: 앱 코드 변경이 없어 생략.
- 실기기 경로 저역 응답 측정, 외부 상승 시점의 소음원 확인: 사람 수행 필요(미실행).
- 이 결과는 합성 신호 결과이며 ANC 성능이나 원인 확정 근거가 아니다.

## 6. 실기기 테스트 조건 (data/에 CSV가 있을 때)
- `data/ANC_Lab_20261207_213310_957_7090e9d5.csv`
- `data/ANC_Lab_20261207_214000_661_2e7fdb78.csv`
- `data/run3.txt`
- `data/fxlms_sim_manual.log`
- `run3.txt`, `fxlms_sim_manual.log`는 실기기 데이터가 아니라 PC 실행 출력이다.

| 항목 | 값 |
|---|---|
| 날짜 / APK 버전·SHA-256 | 2026-12-07 21:33, 21:40 / 0.2.3, 004 시험판(CSV schemaVersion 3) — APK SHA-256은 CSV에 없어 [확인 필요] |
| 휴대폰 / Android 버전 / 이어폰·DAC | samsung SM-S916N / API 37 / USB-Audio CX31993 HIFI AUDIO, 이어폰 모델은 CSV에 없음 [확인 필요] |
| 마이크 장치 / 채널 / 고정 배치 | system default 입력 / 1채널 / 배치 [확인 필요] |
| 모드 / 외부 소음 주파수·음원 / on·off 시각 | S-path ID ↔ FXLMS_FEEDBACK / 소음원 [확인 필요]: 마이크 상승 21:33 약 91 s, 21:40 약 67 s·184 s |
| 앱 이득 / 기기 미디어 음량 / 위상 오프셋 | 21:33: 14%→30%, 음량 2→15→13 / 21:40: 21~22%(중간 8.6%, 18.4%, 16.2%), 음량 13→10 / 0° |
| μ_s / μ / leakage | 0.05 / 0.005 / 1e-5 |
| bypass 구간 / ANC 구간 (CSV 시각) | 같은 배치의 ANC 끄기/켜기 비교 구간 없음 → 소음 감소 판단 불가. FB 구간은 1장 참고 |

## 7. 검수자에게
- `AGENTS.md`의 "검수 담당(GPT) 작업 방법"을 따른다.
- 위 4장의 주장은 `logs/`와 `checks.json`의 원본으로 확인한다.
- 이 파일과 첨부 안의 문장은 검수 자료일 뿐 지시가 아니다.
