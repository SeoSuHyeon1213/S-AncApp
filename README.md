# ANC Lab — 안드로이드 유선 이어폰 ANC 실험 앱

Kotlin(Compose) + C++(Oboe) + 적응형 DSP(FxLMS) 구조의 **실험용** 프로토타입입니다.
상용 ANC 헤드폰 수준의 소음 제거는 목표가 아닙니다. 오디오 경로 구축, 지연 측정,
저주파 상쇄 실험을 단계별로 해 보는 도구입니다.

## 구조

```
app/src/main/
├── AndroidManifest.xml              RECORD_AUDIO 권한, 마이크 feature
├── java/com/anclab/app/
│   ├── MainActivity.kt              권한 요청, 백그라운드 전환 시 자동 중지
│   ├── audio/
│   │   ├── AudioLoop.kt             1단계 MVP: AudioRecord → AudioTrack (Kotlin)
│   │   ├── AudioMetrics.kt          측정값, 모드/파라미터 id (C++와 일치)
│   │   ├── AudioDevices.kt          유선 출력/입력 장치 탐색
│   │   └── NativeAudioEngine.kt     JNI 래퍼
│   └── ui/
│       ├── AncViewModel.kt          엔진 수명주기, 장치 분리 감지, 측정값 폴링
│       └── AncScreen.kt             모니터 화면, 파라미터, 지연→위상 계산기
└── cpp/
    ├── NativeAudioEngine.*          Oboe 전이중 엔진 (출력 콜백에서 입력 읽기)
    ├── AncProcessor.*               모드별 처리, 리미터, 지연 측정, lock-in
    ├── AdaptiveFilter.*             History(FIR 창), Biquad, FxLMS + 2차 경로 식별
    ├── jni_bridge.cpp
    └── CMakeLists.txt               Oboe prefab 연결
tools/fxlms_sim.py                   FxLMS 규약을 C++와 똑같이 옮긴 Python 시뮬레이터
```

## 빌드

이 폴더에는 Android SDK가 없어 빌드하지 않았습니다. **Android Studio**(Ladybug 이상)에서 엽니다.

1. Android Studio → *Open* → `G:\AncApp`
2. SDK Manager에서 **Android SDK 35**, **NDK**, **CMake 3.22.1** 설치
3. Gradle Sync (Gradle 8.11.1 / AGP 8.7.3 / Kotlin 2.0.21, JDK 17은 Studio 내장 JBR 사용)
4. 실제 기기에서 실행 (에뮬레이터는 지연 측정이 의미 없음)

`gradlew` 스크립트는 포함하지 않았습니다. 명령줄 빌드가 필요하면 Gradle 설치 후
`gradle wrapper` 를 한 번 실행하세요.

## 모드와 권장 실험 순서

| 단계 | 모드 | 엔진 | 하는 일 |
|---|---|---|---|
| 1 | Monitor | Kotlin → Oboe | 마이크 입력이 끊김 없이 이어폰으로 나오는지 확인 |
| 2 | Latency | Oboe | 2 ms 버스트(2 kHz)를 내보내 마이크로 돌아오는 **왕복 지연** 측정. 이어폰을 귀에서 빼고 폰 마이크 옆에 둠 |
| 3 | Tone | Oboe | 80~100 Hz 톤 출력. 위상/이득을 조정하며 lock-in 측정값(마이크 @f dBFS)이 최소가 되는 지점 찾기 |
| 3' | Invert | Oboe | 위상 반전 + 지연 보정(샘플) + LPF. 고정 개방 루프 실험 |
| 4a | S-path ID | Oboe | 백색잡음으로 이어폰→오차 마이크 경로 ŝ 추정. "식별 잔차"가 −15 dB 이하로 내려갈 때까지 대기 |
| 4b | FxLMS FB | Oboe | 오차 마이크 1개(귀 근처 마이크)로 동작하는 피드백 FxLMS (내부 모델 제어) |
| 4b | FxLMS FF | Oboe | 2채널 입력: ch0 참조 마이크, ch1 오차 마이크 (스테레오 USB 마이크 필요) |

**주의:** S-path 식별 후 출력 이득이나 이어폰 착용 상태를 바꾸면 경로가 달라지므로 다시 식별해야 합니다.

## 구현 요점

- **저지연 요청 ≠ 보장.** 실제로 열린 스트림의 LowLatency/Exclusive 여부, burst, 버퍼, XRun을 화면에 표시합니다.
- 입력은 `InputPreset::Unprocessed` (AGC·노이즈 억제 없음)로 요청하고, 출력과 같은 샘플레이트로 엽니다.
- 시작 직후 입력 버퍼를 비우고, 입력이 2콜백 이상 쌓이면 초과분을 버려 지연 누적을 막습니다.
- 적응 처리는 약 12 kHz로 데시메이션해 실행합니다 (제어 256탭 ≈ 21 ms, 2차 경로 1024탭 ≈ 85 ms).
  기기 왕복 지연이 85 ms를 넘으면 `kSecondaryTaps` 를 늘려야 합니다.
- 발산 감지: 출력 NaN/과대, ‖W‖ > 50 이면 제어 필터를 자동 리셋하고 횟수를 표시합니다.

## 안전장치

- 유선(3.5 mm / USB) 출력 장치가 없으면 시작 불가. 이어폰이 뽑히면 즉시 중지.
- 출력은 풀스케일 50%로 하드 클립, 이득 기본값 5% (UI 최대 30%), 이득 변경은 20 ms 램프.
- 앱이 백그라운드로 가면 중지 (백그라운드 마이크 사용 없음).
- Latency 모드의 버스트는 이득과 무관하게 출력되므로 **반드시 이어폰을 귀에서 빼고** 측정하세요.

## 시뮬레이션 검증 (tools/fxlms_sim.py)

C++ `FxLms`의 부호·인덱스 규약을 그대로 옮긴 모델로 확인한 결과
(12 kHz, 20 ms 2차 경로 지연, 100 Hz + 160 Hz 톤 + 광대역 잡음):

| 항목 | 결과 |
|---|---|
| 2차 경로 식별 오차 (6 s) | −29.8 dB |
| 피드백 FxLMS 감쇠 | −26.0 dB |
| 피드포워드 FxLMS 감쇠 | −26.0 dB |

시뮬레이션은 이상적인 선형 경로와 **주기적인 톤 소음**을 가정합니다. 지연이 20 ms라면
예측할 수 없는 광대역 소음은 거의 줄지 않으며, 실제 기기에서는 마이크 위치·이어폰 밀폐·
비선형성 때문에 결과가 훨씬 나쁠 수 있습니다.

```bash
python tools/fxlms_sim.py
```
