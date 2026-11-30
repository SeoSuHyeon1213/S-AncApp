package com.anclab.app.audio

/**
 * 네이티브 엔진이 FloatArray로 내보내는 측정값.
 * 인덱스는 cpp/NativeAudioEngine.h 의 MetricIndex 와 반드시 일치해야 한다.
 */
data class AudioMetrics(
    val running: Boolean = false,
    val sampleRate: Int = 0,
    val framesPerBurst: Int = 0,
    val bufferSize: Int = 0,
    val outputLowLatency: Boolean = false,
    val outputExclusive: Boolean = false,
    val inputLowLatency: Boolean = false,
    val inputExclusive: Boolean = false,
    val inputChannels: Int = 0,
    val xruns: Int = 0,
    val outputLatencyMs: Float = -1f,
    val inputRmsDb: Float = -120f,
    val outputRmsDb: Float = -120f,
    val probeLastMs: Float = -1f,
    val probeMedianMs: Float = -1f,
    val probeCount: Int = 0,
    val toneAmpDb: Float = -120f,
    val tonePhaseDeg: Float = 0f,
    val cpuLoad: Float = 0f,
    val weightNorm: Float = 0f,
    val idResidualDb: Float = 0f,
    val divergences: Int = 0,
    /** 0: 없음, 1: 2채널(참조+오차) 입력 필요, 2: 2차 경로 식별(S-path ID) 먼저 필요 */
    val requirement: Int = 0,
    val disconnected: Boolean = false,
    val inputUnderruns: Int = 0,
    val decimatedRate: Int = 0,
    val errorRmsDb: Float = -120f,
    val missingFrames: Long = 0,
    val discardedFrames: Long = 0,
    val discardEvents: Int = 0,
    val missingPercent: Float = 0f,
    val elapsedSeconds: Float = 0f,
    /** 0 안정화 중, 1 신호 부족, 2 변동 중, 3 안정 (진단 기준) */
    val phaseStatus: Int = 0,
    val phaseSpeed: Float = 0f,
    val toneFraction: Float = 0f,
    val discontinuities: Int = 0,
    val clockPpm: Float = 0f,
    /** 0 수집 중, 1 추정값 있음, 2 API 미지원 */
    val clockState: Int = 0,
    val inputXRuns: Int = -1,
    val startupDiscarded: Long = 0,
    val readErrors: Int = 0,
    val inputBurst: Int = 0,
    val inputCushion: Int = 0,
    val primingFrames: Long = 0,
    val bufferPriming: Boolean = true,
    /** 0 미식별, 1 식별 중, 2 준비됨, 3 품질 부족, 4 재식별 필요, 5 입력 안정화, 6 품질 저하(검증 모델 보관) */
    val secondaryState: Int = 0,
    val identificationSeconds: Float = 0f,
    val recoveryMs: Float = 0f,
    val callbackFrames: Int = 0,
    val readFallback: Boolean = false,
    val queryMismatches: Int = 0,
    val lastAvailable: Int = -1,
    val lastReadFrames: Int = 0,
    val lastGapReason: Int = 0,
    val lastGapSeconds: Float = 0f,
    val lastReadError: Int = 0,
    val controlState: Float = 0f,
    val faultReason: Float = 0f,
    val faultSeconds: Float = 0f,
    val faultMu: Float = 0f,
    val faultGain: Float = 0f,
    val faultInputDb: Float = 0f,
    val faultOutput: Float = 0f,
    val faultNorm: Float = 0f,
    val nonfiniteCount: Float = 0f,
    val outputLimitCount: Float = 0f,
    val normLimitCount: Float = 0f,
    val clippedFrames: Float = 0f,
    val faultClippedFrames: Float = 0f,
    val controlSeconds: Float = 0f,
    /** 네이티브가 거절한 FB/FF 요청 누적 수와 마지막 사유 (0 없음, 1 식별 품질 미달·상태 6, 2 검증 모델 해제·재식별 필요). */
    val modeRejects: Int = 0,
    val modeRejectReason: Int = 0,
    /** 마지막으로 거절된 요청 번호(NativeAudioEngine.setMode 반환값, 0 없음). */
    val modeRejectSeq: Int = 0,
    /** 오디오 스레드가 실제로 실행 중인 모드 id (-1 시작 전). */
    val activeMode: Int = -1,
    /** FB/FF 요청이 식별 품질 회복을 기다리는 중(최대 1초, 이후 거절). */
    val modeHolding: Boolean = false,

) {
    companion object {
        const val COUNT = 75

        fun fromArray(a: FloatArray): AudioMetrics {
            require(a.size >= COUNT)
            return AudioMetrics(
                running = a[0] > 0.5f,
                sampleRate = a[1].toInt(),
                framesPerBurst = a[2].toInt(),
                bufferSize = a[3].toInt(),
                outputLowLatency = a[4] > 0.5f,
                outputExclusive = a[5] > 0.5f,
                inputLowLatency = a[6] > 0.5f,
                inputExclusive = a[7] > 0.5f,
                inputChannels = a[8].toInt(),
                xruns = a[9].toInt(),
                outputLatencyMs = a[10],
                inputRmsDb = a[11],
                outputRmsDb = a[12],
                probeLastMs = a[13],
                probeMedianMs = a[14],
                probeCount = a[15].toInt(),
                toneAmpDb = a[16],
                tonePhaseDeg = a[17],
                cpuLoad = a[18],
                weightNorm = a[19],
                idResidualDb = a[20],
                divergences = a[21].toInt(),
                requirement = a[22].toInt(),
                disconnected = a[23] > 0.5f,
                inputUnderruns = a[24].toInt(),
                decimatedRate = a[25].toInt(),
                errorRmsDb = a[26],
                missingFrames = a[27].toLong(),
                discardedFrames = a[28].toLong(),
                discardEvents = a[29].toInt(),
                missingPercent = a[30],
                elapsedSeconds = a[31],
                phaseStatus = a[32].toInt(),
                phaseSpeed = a[33],
                toneFraction = a[34],
                discontinuities = a[35].toInt(),
                clockPpm = a[36],
                clockState = a[37].toInt(),
                inputXRuns = a[38].toInt(),
                startupDiscarded = a[39].toLong(),
                readErrors = a[40].toInt(),
                inputBurst = a[41].toInt(),
                inputCushion = a[42].toInt(),
                primingFrames = a[43].toLong(),
                bufferPriming = a[44] > 0.5f,
                secondaryState = a[45].toInt(),
                identificationSeconds = a[46],
                recoveryMs = a[47],
                callbackFrames = a[48].toInt(),
                readFallback = a[49] > 0.5f,
                queryMismatches = a[50].toInt(),
                lastAvailable = a[51].toInt(),
                lastReadFrames = a[52].toInt(),
                lastGapReason = a[53].toInt(),
                lastGapSeconds = a[54],
                lastReadError = a[55].toInt(),
                controlState = a[56],
                faultReason = a[57],
                faultSeconds = a[58],
                faultMu = a[59],
                faultGain = a[60],
                faultInputDb = a[61],
                faultOutput = a[62],
                faultNorm = a[63],
                nonfiniteCount = a[64],
                outputLimitCount = a[65],
                normLimitCount = a[66],
                clippedFrames = a[67],
                faultClippedFrames = a[68],
                controlSeconds = a[69],
                modeRejects = a[70].toInt(),
                modeRejectReason = a[71].toInt(),
                modeRejectSeq = a[72].toInt(),
                activeMode = a[73].toInt(),
                modeHolding = a[74] > 0.5f,

            )
        }
    }
}

/** 처리 모드. id 는 cpp/AncProcessor.h 의 Mode 와 일치. */
enum class AncMode(val id: Int, val label: String, val nativeOnly: Boolean, val description: String) {
    MONITOR(1, "Monitor", false, "마이크 입력을 그대로 이어폰으로 전달 (경로/끊김 확인)"),
    INVERT(2, "Invert", false, "위상 반전 + 지연 보정 + 저역통과 (고정 개방 루프)"),
    TONE(3, "Tone", true, "단일 주파수 톤 출력, 위상/이득 수동 조정 + 마이크 lock-in 측정"),
    LATENCY_PROBE(4, "Latency", true, "짧은 버스트를 출력해 마이크로 되돌아오는 왕복 지연 측정"),
    SECONDARY_PATH_ID(5, "S-path ID", true, "백색잡음으로 이어폰→오차 마이크 경로(S) 추정"),
    FXLMS_FEEDFORWARD(6, "FxLMS FF", true, "참조 마이크(ch0) + 오차 마이크(ch1) 피드포워드 FxLMS"),
    FXLMS_FEEDBACK(7, "FxLMS FB", true, "오차 마이크 1개로 참조를 합성하는 피드백 FxLMS"),
}

/** 파라미터 id. cpp/AncProcessor.h 의 Param 과 일치. */
object ParamId {
    const val GAIN = 0
    const val DELAY_SAMPLES = 1
    const val LPF_HZ = 2
    const val TONE_HZ = 3
    const val TONE_PHASE_DEG = 4
    const val MU = 5
    const val LEAKAGE = 6
    const val PROBE_LEVEL = 7
    const val ID_MU = 8
}

/**
 * 네이티브 FB/FF 전환 거절 통지 해석. 거절 통지는 요청 번호(modeRejectSeq)로 특정 요청에 묶인다.
 * UI가 마지막으로 보낸 요청이 거절된 경우에만 UI 모드를 되돌린다. 더 새 요청이 있으면 그 요청이
 * 네이티브에서 따로 처리되므로 오래된 거절 통지로 덮어쓰지 않는다. 되돌릴 때 setMode를 다시
 * 보내지 않는다(엔진은 이미 기존 모드를 유지 중이며, 재요청은 enterMode로 모델을 초기화할 수 있다).
 */
object ModeRejectPolicy {
    /** 이번 폴링 사이에 새 거절이 있었는지(진단 이벤트 기록용, 요청 번호와 무관). */
    fun newReject(previous: AudioMetrics, current: AudioMetrics): Boolean =
        current.modeRejects > previous.modeRejects

    /** 새 거절이 UI의 마지막 요청(latestRequestSeq)에 대한 것인지. */
    fun rejectsLatest(previous: AudioMetrics, current: AudioMetrics, latestRequestSeq: Int): Boolean =
        newReject(previous, current) && latestRequestSeq > 0 && current.modeRejectSeq == latestRequestSeq

    /** 거절 뒤 UI가 표시할 모드: 네이티브가 실제로 실행 중인 모드, 알 수 없으면 S-path ID. */
    fun modeAfterReject(current: AudioMetrics): AncMode =
        AncMode.entries.firstOrNull { it.id == current.activeMode } ?: AncMode.SECONDARY_PATH_ID

    fun message(reason: Int): String = when (reason) {
        2 -> "ANC 전환 보류: 검증된 경로 모델이 해제되어 재식별이 필요합니다. S-path ID를 계속합니다. '준비됨'으로 돌아오면 다시 전환하세요."
        else -> "ANC 전환 보류: 1초 동안 식별 품질이 회복되지 않았습니다. S-path ID를 계속합니다. '준비됨'으로 돌아오면 다시 전환하세요."
    }
}
