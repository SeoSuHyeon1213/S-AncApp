package com.anclab.app.ui

import android.app.Application
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Handler
import android.net.Uri
import android.os.Build
import android.os.SystemClock
import java.io.File
import java.time.ZoneId
import com.anclab.app.recording.*
import android.os.Looper
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.anclab.app.audio.AncMode
import com.anclab.app.audio.AudioDevices
import com.anclab.app.audio.AudioLoop
import com.anclab.app.audio.AudioMetrics
import com.anclab.app.audio.DeviceItem
import com.anclab.app.audio.ModeRejectPolicy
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
    val recordingIntervalSeconds: Int = 1,
    val recording: RecordingStatus = RecordingStatus(),
    val selectedRecording: String? = null,
    val exportBusy: Boolean = false,
)

class AncViewModel(app: Application) : AndroidViewModel(app) {

    private val audioManager = app.getSystemService(AudioManager::class.java)
    private val kotlinLoop = AudioLoop()
    private var nativeActive = false
    /** 마지막 NativeAudioEngine.setMode 요청 번호. 거절 통지가 이 요청에 대한 것인지 가리는 데 쓴다. */
    private var lastModeSeq = 0
    private var pollJob: Job? = null

    private val _state = MutableStateFlow(
        AncUiState(unprocessedSupported = AudioDevices.supportsUnprocessed(audioManager))
    )
    val state: StateFlow<AncUiState> = _state.asStateFlow()

    private val recorder = TestRecording(File(app.filesDir, "test-recordings"),
        onStatus = { status -> viewModelScope.launch {
            _state.update { it.copy(recording = status,
                selectedRecording = it.selectedRecording ?: status.files.firstOrNull()) }
        } },
        onFailure = { message -> viewModelScope.launch { showMessage("기록 오류: $message") } },
    )
    private var sessionName: String? = null
    private var sessionInput: DeviceItem? = null
    private var sessionOutput: DeviceItem? = null
    private var recordingStartMs = 0L
    private var metricTimeMs = 0L
    private var interval: RecordingInterval? = null
    private var pendingExport: String? = null
    private val version = app.packageManager.getPackageInfo(app.packageName, 0).versionName.orEmpty()

    fun setRecordingInterval(seconds: Int) {
        if (!_state.value.running && seconds in listOf(1, 2, 5, 10, 30))
            _state.update { it.copy(recordingIntervalSeconds = seconds) }
    }

    fun selectRecording(name: String) {
        if (!_state.value.exportBusy && name in _state.value.recording.files)
            _state.update { it.copy(selectedRecording = name) }
    }

    fun prepareExport(): String? {
        val s = _state.value
        if (s.running || s.recording.active || s.exportBusy) return null
        val name = s.selectedRecording?.takeIf { it in s.recording.files } ?: return null
        pendingExport = name
        _state.update { it.copy(exportBusy = true) }
        return name
    }

    fun exportRecording(uri: Uri?) {
        val name = pendingExport
        pendingExport = null
        if (uri == null || name == null) {
            _state.update { it.copy(exportBusy = false) }
            if (uri != null) showMessage("기록을 다시 선택하고 CSV 저장을 눌러주세요.")
            return
        }
        recorder.export(name, { getApplication<Application>().contentResolver.openOutputStream(uri, "wt") }) { error ->
            viewModelScope.launch {
                _state.update { it.copy(exportBusy = false) }
                showMessage(if (error == null) "CSV 파일을 저장했습니다." else "CSV 저장 실패: $error (앱 내부 기록은 유지됩니다.)")
            }
        }
    }

    private fun readMetrics(engine: EngineType): AudioMetrics = when (engine) {
        EngineType.OBOE -> NativeAudioEngine.metrics()
        EngineType.KOTLIN -> AudioMetrics(
            running = kotlinLoop.isRunning, sampleRate = kotlinLoop.sampleRate,
            bufferSize = kotlinLoop.bufferFrames, inputChannels = 1,
            inputRmsDb = kotlinLoop.inputRmsDb, outputRmsDb = kotlinLoop.outputRmsDb,
        )
    }

    private fun record(type: String, detail: String = "") {
        val name = sessionName ?: return
        val s = _state.value
        val now = SystemClock.elapsedRealtime()
        val input = sessionInput
        val output = sessionOutput
        val p = s.settings
        val context: List<Any?> = listOf(
            // schemaVersion 3: modeHolding 열 추가 (측정값 75개, 106열). 2: modeRejects, modeRejectReason, modeRejectSeq, activeMode (74개, 105열)
            3, name.removeSuffix(".csv"), type, TestCsv.utc(System.currentTimeMillis()),
            now - recordingStartMs, (now - metricTimeMs).coerceAtLeast(0), detail,
            version, "${Build.MANUFACTURER} ${Build.MODEL}", Build.VERSION.SDK_INT, ZoneId.systemDefault().id,
            s.recordingIntervalSeconds, s.engine.name, s.mode.name,
            input?.id, input?.let { "${it.typeLabel} ${it.name}" } ?: "system default",
            output?.id, output?.let { "${it.typeLabel} ${it.name}" }.orEmpty(),
            s.stereoInput, s.unprocessedSupported,
            audioManager.getStreamVolume(AudioManager.STREAM_MUSIC), audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC),
            p.gain, p.delaySamples, p.lpfHz, p.toneHz, p.tonePhaseDeg, p.mu, p.idMu, p.leakage, p.probeLevel,
        )
        recorder.append(context + MetricCsv.values(s.metrics, s.engine == EngineType.OBOE))
    }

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
        val control = mode == AncMode.FXLMS_FEEDBACK || mode == AncMode.FXLMS_FEEDFORWARD
        // 상태 6(품질 잠시 미달, 검증 모델 보관 중)에서도 요청을 보낸다. 네이티브가 품질 회복을
        // 최대 1초 기다렸다가 진입하거나, 회복되지 않으면 거절한다(화면 터치 순간의 짧은 미달 대응).
        if (control && (!s.running || (s.metrics.secondaryState != 2 && s.metrics.secondaryState != 6))) {
            showMessage("S-path ID에서 '준비됨'을 확인한 뒤 중지하지 않고 ANC 모드로 전환하세요.")
            return
        }
        if (control && s.metrics.secondaryState == 6) {
            showMessage("식별 품질이 잠시 기준 미달입니다. 회복되면 바로 전환합니다(최대 1초 대기).")
        }
        if (s.running && mode != s.mode) record("mode_request", "${s.mode.name} -> ${mode.name}")
        _state.update { it.copy(mode = mode) }
        if (s.running) {
            when (s.engine) {
                EngineType.OBOE -> lastModeSeq = NativeAudioEngine.setMode(mode)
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
        if (_state.value.running) record("reset_request")
        if (_state.value.engine == EngineType.OBOE) NativeAudioEngine.resetAdaptive()
    }

    fun showMessage(text: String) = _state.update { it.copy(message = text) }
    fun dismissMessage() = _state.update { it.copy(message = null) }

    /** RECORD_AUDIO 권한 확인 후 호출 */
    fun start() {
        val s = _state.value
        if (s.running || s.exportBusy) return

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
                lastModeSeq = NativeAudioEngine.setMode(s.mode)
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
        sessionInput = s.inputs.firstOrNull { it.id == s.selectedInputId }
        sessionOutput = s.outputs.firstOrNull { it.id == s.selectedOutputId }
        val initial = readMetrics(s.engine)
        recordingStartMs = SystemClock.elapsedRealtime()
        metricTimeMs = recordingStartMs
        interval = RecordingInterval(s.recordingIntervalSeconds * 1000L, recordingStartMs)
        sessionName = recorder.begin(System.currentTimeMillis())
        _state.update { it.copy(running = true, message = null, metrics = initial, selectedRecording = sessionName) }
        record("start")
        startPolling(s.engine)
    }

    fun stop(reason: String? = null) {
        pollJob?.cancel()
        pollJob = null
        val wasRunning = _state.value.running
        if (wasRunning) {
            // Capture final metrics while stream settings and latency are still available.
            runCatching { readMetrics(_state.value.engine) }.onSuccess { m ->
                metricTimeMs = SystemClock.elapsedRealtime()
                _state.update { it.copy(metrics = m) }
            }
        }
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
        if (wasRunning) {
            record("stop", reason ?: "user_stop")
            sessionName = null
            interval = null
            recorder.finish()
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
                val previous = _state.value.metrics
                val m = readMetrics(engine)
                metricTimeMs = SystemClock.elapsedRealtime()
                _state.update { it.copy(metrics = m) }
                // 네이티브가 FB/FF 요청을 거절함(UI가 '준비됨'을 읽은 뒤 처리 시점에 품질 미달 또는 모델 해제).
                // 거절 통지가 UI의 마지막 요청에 대한 것일 때만 UI 모드를 네이티브 실행 모드로 맞춘다.
                // 더 새 요청이 있으면 네이티브가 그 요청을 따로 처리하므로 건드리지 않는다. setMode는 다시 보내지 않는다.
                val rejected = engine == EngineType.OBOE && ModeRejectPolicy.newReject(previous, m)
                if (engine == EngineType.OBOE && ModeRejectPolicy.rejectsLatest(previous, m, lastModeSeq)) {
                    _state.update { it.copy(mode = ModeRejectPolicy.modeAfterReject(m)) }
                    showMessage(ModeRejectPolicy.message(m.modeRejectReason))
                }
                val events = buildList {
                    if (rejected) add("mode_rejected")
                    if (engine == EngineType.OBOE && m.modeHolding != previous.modeHolding) add("mode_holding")
                    if (m.divergences != previous.divergences) add("divergence")
                    if (m.controlState != previous.controlState) add("control_state")
                    if (m.secondaryState != previous.secondaryState) add("s_path_state")
                    if (m.readErrors != previous.readErrors) add("read_error")
                    if (m.readFallback != previous.readFallback) add("read_fallback")
                }
                if (events.isNotEmpty()) record("diagnostic_change", events.joinToString("|"))
                if (interval?.due(metricTimeMs) == true) record("sample")
                if (m.disconnected || !m.running) {
                    stop(if (m.disconnected) "오디오 장치 연결이 끊어져 중지했습니다."
                        else kotlinLoop.lastError?.let { "오디오 오류: $it" } ?: "오디오 스트림이 정지했습니다.")
                    return@launch
                }
            }
        }
    }

    override fun onCleared() {
        stop()
        recorder.shutdown()
        audioManager.unregisterAudioDeviceCallback(deviceCallback)
        super.onCleared()
    }
}
