package com.anclab.app.ui

import android.app.Application
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Handler
import android.os.Looper
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.anclab.app.audio.AncMode
import com.anclab.app.audio.AudioDevices
import com.anclab.app.audio.AudioLoop
import com.anclab.app.audio.AudioMetrics
import com.anclab.app.audio.DeviceItem
import com.anclab.app.audio.NativeAudioEngine
import com.anclab.app.audio.ParamId
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

enum class EngineType(val label: String) {
    KOTLIN("Kotlin AudioRecord"),
    OBOE("C++ Oboe"),
}

data class AncSettings(
    val gain: Float = 0.05f,
    val delaySamples: Int = 0,
    val lpfHz: Float = 500f,
    val toneHz: Float = 100f,
    val tonePhaseDeg: Float = 0f,
    val mu: Float = 0.005f,
    val idMu: Float = 0.05f,
    val leakage: Float = 1e-5f,
    val probeLevel: Float = 0.3f,
)

data class AncUiState(
    val engine: EngineType = EngineType.OBOE,
    val mode: AncMode = AncMode.MONITOR,
    val running: Boolean = false,
    val settings: AncSettings = AncSettings(),
    val outputs: List<DeviceItem> = emptyList(),
    val inputs: List<DeviceItem> = emptyList(),
    val selectedOutputId: Int? = null,
    /** null = 시스템 기본 마이크 */
    val selectedInputId: Int? = null,
    val stereoInput: Boolean = false,
    val unprocessedSupported: Boolean = false,
    val metrics: AudioMetrics = AudioMetrics(),
    val message: String? = null,
)

class AncViewModel(app: Application) : AndroidViewModel(app) {

    private val audioManager = app.getSystemService(AudioManager::class.java)
    private val kotlinLoop = AudioLoop()
    private var nativeActive = false
    private var pollJob: Job? = null

    private val _state = MutableStateFlow(
        AncUiState(unprocessedSupported = AudioDevices.supportsUnprocessed(audioManager))
    )
    val state: StateFlow<AncUiState> = _state.asStateFlow()

    private val deviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
            refreshDevices()
        }

        override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
            val selected = _state.value.selectedOutputId
            val lostOutput = removedDevices.any { it.id == selected }
            refreshDevices()
            // 이어폰이 뽑히면 스피커로 새지 않도록 즉시 중지
            if (lostOutput && _state.value.running) {
                stop("유선 출력 장치가 분리되어 중지했습니다.")
            }
        }
    }

    init {
        audioManager.registerAudioDeviceCallback(deviceCallback, Handler(Looper.getMainLooper()))
        refreshDevices()
    }

    fun refreshDevices() {
        val outputs = AudioDevices.wiredOutputs(audioManager).map(AudioDevices::toItem)
        val inputs = AudioDevices.inputs(audioManager).map(AudioDevices::toItem)
        _state.update { s ->
            s.copy(
                outputs = outputs,
                inputs = inputs,
                selectedOutputId = s.selectedOutputId?.takeIf { id -> outputs.any { it.id == id } }
                    ?: outputs.firstOrNull()?.id,
                selectedInputId = s.selectedInputId?.takeIf { id -> inputs.any { it.id == id } },
            )
        }
    }

    fun selectEngine(engine: EngineType) {
        if (engine == _state.value.engine) return
        if (_state.value.running) stop()
        _state.update { s ->
            s.copy(
                engine = engine,
                mode = if (engine == EngineType.KOTLIN && s.mode.nativeOnly) AncMode.MONITOR else s.mode,
            )
        }
    }

    fun selectMode(mode: AncMode) {
        val s = _state.value
        if (mode.nativeOnly && s.engine == EngineType.KOTLIN) return
        _state.update { it.copy(mode = mode) }
        if (s.running) {
            when (s.engine) {
                EngineType.OBOE -> NativeAudioEngine.setMode(mode)
                EngineType.KOTLIN -> kotlinLoop.invert = mode == AncMode.INVERT
            }
        }
    }

    fun selectOutput(id: Int) {
        if (_state.value.running) stop()
        _state.update { it.copy(selectedOutputId = id) }
    }

    fun selectInput(id: Int?) {
        if (_state.value.running) stop()
        _state.update { it.copy(selectedInputId = id) }
    }

    fun setStereoInput(enabled: Boolean) {
        if (_state.value.running) stop()
        _state.update { it.copy(stereoInput = enabled) }
    }

    fun updateSettings(transform: (AncSettings) -> AncSettings) {
        val next = transform(_state.value.settings)
        _state.update { it.copy(settings = next) }
        pushSettings(next)
    }

    fun resetAdaptive() {
        if (_state.value.engine == EngineType.OBOE) NativeAudioEngine.resetAdaptive()
    }

    fun showMessage(text: String) = _state.update { it.copy(message = text) }
    fun dismissMessage() = _state.update { it.copy(message = null) }

    /** RECORD_AUDIO 권한 확인 후 호출 */
    fun start() {
        val s = _state.value
        if (s.running) return

        val output = s.selectedOutputId?.let {
            AudioDevices.find(audioManager, it, AudioManager.GET_DEVICES_OUTPUTS)
        }
        if (output == null) {
            showMessage("유선 이어폰(3.5mm 또는 USB-C)을 연결하세요. 스피커 출력은 차단됩니다.")
            return
        }
        val input = s.selectedInputId?.let {
            AudioDevices.find(audioManager, it, AudioManager.GET_DEVICES_INPUTS)
        }

        when (s.engine) {
            EngineType.KOTLIN -> {
                kotlinLoop.gain = s.settings.gain
                kotlinLoop.invert = s.mode == AncMode.INVERT
                kotlinLoop.start(input, output, s.unprocessedSupported)
            }
            EngineType.OBOE -> {
                pushSettings(s.settings)
                NativeAudioEngine.setMode(s.mode)
                val code = NativeAudioEngine.start(
                    inputDeviceId = input?.id ?: 0,
                    outputDeviceId = output.id,
                    inputChannels = if (s.stereoInput) 2 else 1,
                )
                if (code != 0) {
                    showMessage("오디오 스트림을 열지 못했습니다: ${NativeAudioEngine.resultText(code)}")
                    return
                }
                nativeActive = true
            }
        }
        _state.update { it.copy(running = true, message = null) }
        startPolling(s.engine)
    }

    fun stop(reason: String? = null) {
        pollJob?.cancel()
        pollJob = null
        kotlinLoop.stop()
        if (nativeActive) {
            NativeAudioEngine.stop()
            nativeActive = false
        }
        _state.update {
            it.copy(
                running = false,
                metrics = it.metrics.copy(running = false),
                message = reason ?: it.message,
            )
        }
    }

    private fun pushSettings(s: AncSettings) {
        kotlinLoop.gain = s.gain
        if (_state.value.engine != EngineType.OBOE) return
        NativeAudioEngine.setParam(ParamId.GAIN, s.gain)
        NativeAudioEngine.setParam(ParamId.DELAY_SAMPLES, s.delaySamples.toFloat())
        NativeAudioEngine.setParam(ParamId.LPF_HZ, s.lpfHz)
        NativeAudioEngine.setParam(ParamId.TONE_HZ, s.toneHz)
        NativeAudioEngine.setParam(ParamId.TONE_PHASE_DEG, s.tonePhaseDeg)
        NativeAudioEngine.setParam(ParamId.MU, s.mu)
        NativeAudioEngine.setParam(ParamId.ID_MU, s.idMu)
        NativeAudioEngine.setParam(ParamId.LEAKAGE, s.leakage)
        NativeAudioEngine.setParam(ParamId.PROBE_LEVEL, s.probeLevel)
    }

    private fun startPolling(engine: EngineType) {
        pollJob?.cancel()
        pollJob = viewModelScope.launch {
            while (isActive) {
                delay(100)
                when (engine) {
                    EngineType.OBOE -> {
                        val m = NativeAudioEngine.metrics()
                        _state.update { it.copy(metrics = m) }
                        if (m.disconnected) {
                            stop("오디오 장치 연결이 끊어져 중지했습니다.")
                            return@launch
                        }
                    }
                    EngineType.KOTLIN -> {
                        val m = AudioMetrics(
                            running = kotlinLoop.isRunning,
                            sampleRate = kotlinLoop.sampleRate,
                            bufferSize = kotlinLoop.bufferFrames,
                            inputChannels = 1,
                            inputRmsDb = kotlinLoop.inputRmsDb,
                            outputRmsDb = kotlinLoop.outputRmsDb,
                        )
                        _state.update { it.copy(metrics = m) }
                        if (!kotlinLoop.isRunning) {
                            stop(kotlinLoop.lastError?.let { "오디오 오류: $it" })
                            return@launch
                        }
                    }
                }
            }
        }
    }

    override fun onCleared() {
        stop()
        audioManager.unregisterAudioDeviceCallback(deviceCallback)
        super.onCleared()
    }
}
