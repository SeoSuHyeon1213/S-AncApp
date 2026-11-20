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
) {
    companion object {
        const val COUNT = 27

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
