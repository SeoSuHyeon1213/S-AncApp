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
    fun setMode(mode: AncMode) = nativeSetMode(mode.id)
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
    private external fun nativeSetMode(mode: Int)
    private external fun nativeSetParam(id: Int, value: Float)
    private external fun nativeResetAdaptive()
    private external fun nativeGetMetrics(out: FloatArray)
    private external fun nativeResultText(code: Int): String
}
