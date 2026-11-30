package com.anclab.app.audio

/** C++ Oboe 엔진(JNI). 엔진 인스턴스는 네이티브 쪽에 하나만 존재한다. */
object NativeAudioEngine {
    init {
        System.loadLibrary("ancengine")
    }

    /** @return 0 이면 성공, 음수는 oboe::Result 코드 */
    fun start(inputDeviceId: Int, outputDeviceId: Int, inputChannels: Int): Int =
        nativeStart(inputDeviceId, outputDeviceId, inputChannels)

    fun stop() = nativeStop()
    /** @return 요청 번호. 네이티브가 이 요청을 거절하면 AudioMetrics.modeRejectSeq 가 같은 번호가 된다. */
    fun setMode(mode: AncMode): Int = nativeSetMode(mode.id)
    fun setParam(id: Int, value: Float) = nativeSetParam(id, value)
    fun resetAdaptive() = nativeResetAdaptive()
    fun resultText(code: Int): String = nativeResultText(code)

    private val buffer = FloatArray(AudioMetrics.COUNT)

    @Synchronized
    fun metrics(): AudioMetrics {
        nativeGetMetrics(buffer)
        return AudioMetrics.fromArray(buffer)
    }

    private external fun nativeStart(inputDeviceId: Int, outputDeviceId: Int, inputChannels: Int): Int
    private external fun nativeStop()
    private external fun nativeSetMode(mode: Int): Int
    private external fun nativeSetParam(id: Int, value: Float)
    private external fun nativeResetAdaptive()
    private external fun nativeGetMetrics(out: FloatArray)
    private external fun nativeResultText(code: Int): String
}
