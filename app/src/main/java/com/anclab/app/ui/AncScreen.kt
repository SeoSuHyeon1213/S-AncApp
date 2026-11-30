package com.anclab.app.ui

import android.os.Build
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.foundation.layout.Box
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.anclab.app.audio.AncMode
import java.util.Locale
import kotlin.math.log10
import kotlin.math.pow

@Composable
fun AncTheme(content: @Composable () -> Unit) {
    val dark = isSystemInDarkTheme()
    val context = LocalContext.current
    val scheme = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ->
            if (dark) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
        dark -> darkColorScheme()
        else -> lightColorScheme()
    }
    MaterialTheme(colorScheme = scheme, content = content)
}

@Composable
fun AncScreen(state: AncUiState, viewModel: AncViewModel, onStartRequested: () -> Unit, onExportRequested: () -> Unit) {
    Surface(modifier = Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(
            modifier = Modifier
                .safeDrawingPadding()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Header(state)
            state.message?.let { MessageCard(it, viewModel::dismissMessage) }
            DeviceCard(state, viewModel)
            EngineModeCard(state, viewModel)
            ParameterCard(state, viewModel)
            StartStopButton(state, onStartRequested, onStop = { viewModel.stop() })
            RecordingCard(state, viewModel, onExportRequested)
            MetricsCard(state)
            PhaseCalculatorCard()
            Spacer(Modifier.height(24.dp))
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun RecordingCard(state: AncUiState, vm: AncViewModel, onExport: () -> Unit) {
    SectionCard("테스트 기록 · CSV") {
        Text("기록 간격", style = MaterialTheme.typography.labelLarge)
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(1, 2, 5, 10, 30).forEach { seconds ->
                FilterChip(selected = state.recordingIntervalSeconds == seconds,
                    enabled = !state.running,
                    onClick = { vm.setRecordingInterval(seconds) }, label = { Text("${seconds}초") })
            }
        }
        Text(if (state.recording.error != null) "기록 중단 · ${state.recording.rows}행 기록됨"
            else if (state.recording.active) "${state.recording.rows}행 기록됨 · 종료 후 CSV 저장 가능"
            else if (state.running) "기록 파일 준비 중"
            else if (state.recording.fileName != null) "마지막 테스트 ${state.recording.rows}행 · 보관 기록 ${state.recording.files.size}개"
            else "테스트 시작 시 자동 기록 · 보관 기록 ${state.recording.files.size}개")
        state.recording.error?.let { Warning("기록 오류: $it. 파일이 불완전할 수 있습니다.") }
        var expanded by remember { mutableStateOf(false) }
        Box {
            OutlinedButton(onClick = { expanded = true }, enabled = !state.running && !state.exportBusy && state.recording.files.isNotEmpty()) {
                Text(state.selectedRecording ?: "저장할 기록 선택")
            }
            DropdownMenu(expanded = expanded, onDismissRequest = { expanded = false }) {
                state.recording.files.forEach { name ->
                    DropdownMenuItem(text = { Text(name) }, onClick = { vm.selectRecording(name); expanded = false })
                }
            }
        }
        Button(onClick = onExport, enabled = !state.running && !state.recording.active &&
            !state.exportBusy && state.selectedRecording?.let { it in state.recording.files } == true) {
            Text(if (state.exportBusy) "CSV 저장 중…" else "선택한 기록 CSV 저장")
        }
        Text("화면 밖 진단값 70개와 설정을 함께 기록합니다. 모드 변경·발산·종료 시 추가 행을 남깁니다. " +
            "주기별 순간값이며 소리 녹음은 아닙니다. 앱을 다시 열어도 이전 기록을 선택할 수 있습니다.",
            style = MaterialTheme.typography.bodySmall)
    }
}

// ---------------------------------------------------------------------------

@Composable
private fun Header(state: AncUiState) {
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("ANC Lab", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
            Spacer(Modifier.width(8.dp))
            Text(
                "Prototype",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.primary,
            )
        }
        Text(
            if (state.running) "${state.mode.label} 실행 중 · ${state.engine.label}" else "정지됨",
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Spacer(Modifier.height(6.dp))
        Text(
            "⚠ 처음에는 이어폰을 귀에서 뺀 채 낮은 볼륨으로 확인하세요. 출력은 풀스케일 50%로 하드 제한됩니다.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.error,
        )
    }
}

@Composable
private fun MessageCard(text: String, onDismiss: () -> Unit) {
    Card(colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.errorContainer)) {
        Row(
            modifier = Modifier.padding(start = 16.dp, end = 4.dp, top = 4.dp, bottom = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text,
                modifier = Modifier.weight(1f),
                color = MaterialTheme.colorScheme.onErrorContainer,
                style = MaterialTheme.typography.bodyMedium,
            )
            TextButton(onClick = onDismiss) { Text("닫기") }
        }
    }
}

@Composable
private fun SectionCard(title: String, content: @Composable () -> Unit) {
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
            content()
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DeviceCard(state: AncUiState, vm: AncViewModel) {
    SectionCard("장치") {
        Text("출력 (유선만 허용)", style = MaterialTheme.typography.labelLarge)
        if (state.outputs.isEmpty()) {
            Text(
                "유선 이어폰이 감지되지 않았습니다.",
                color = MaterialTheme.colorScheme.error,
                style = MaterialTheme.typography.bodyMedium,
            )
        } else {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                state.outputs.forEach { d ->
                    FilterChip(
                        selected = state.selectedOutputId == d.id,
                        onClick = { vm.selectOutput(d.id) },
                        label = { Text("${d.typeLabel} · ${d.name}") },
                    )
                }
            }
        }

        Text("입력 마이크", style = MaterialTheme.typography.labelLarge)
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(
                selected = state.selectedInputId == null,
                onClick = { vm.selectInput(null) },
                label = { Text("시스템 기본") },
            )
            state.inputs.forEach { d ->
                val ch = d.channelCounts.maxOrNull()?.let { " · ${it}ch" }.orEmpty()
                FilterChip(
                    selected = state.selectedInputId == d.id,
                    onClick = { vm.selectInput(d.id) },
                    label = { Text("${d.typeLabel}$ch") },
                )
            }
        }

        if (state.engine == EngineType.OBOE) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("2채널 입력 (ch0 참조 / ch1 오차)", style = MaterialTheme.typography.bodyMedium)
                    Text(
                        "스테레오 USB 마이크가 있을 때 FxLMS 피드포워드용",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Switch(checked = state.stereoInput, onCheckedChange = vm::setStereoInput)
            }
        }
        Text(
            if (state.unprocessedSupported) "UNPROCESSED 입력 지원: 예 (AGC/노이즈 억제 없음)"
            else "UNPROCESSED 입력 지원: 아니오 — 기기 전처리가 측정을 왜곡할 수 있음",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun EngineModeCard(state: AncUiState, vm: AncViewModel) {
    SectionCard("엔진 · 모드") {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            EngineType.entries.forEach { e ->
                FilterChip(
                    selected = state.engine == e,
                    onClick = { vm.selectEngine(e) },
                    label = { Text(e.label) },
                )
            }
        }
        HorizontalDivider()
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            AncMode.entries.forEach { m ->
                val enabled = !(m.nativeOnly && state.engine == EngineType.KOTLIN)
                FilterChip(
                    selected = state.mode == m,
                    enabled = enabled,
                    onClick = { vm.selectMode(m) },
                    label = { Text(m.label) },
                )
            }
        }
        Text(state.mode.description, style = MaterialTheme.typography.bodyMedium)
        if (state.metrics.modeHolding) {
            Warning("ANC 전환 대기 중: 식별 품질 회복을 기다립니다(최대 1초). 그동안 S-path ID를 계속합니다.")
        }
        // 발산 보호로 멈춘 뒤에도 모드 버튼은 FB/FF로 남는다. 경로 모델이 지워진 이유를 따로 알린다.
        if (state.metrics.controlState == 3f) {
            Warning("발산이 감지되어 제어를 멈추고 경로 모델을 지웠습니다(무음 고정). S-path ID로 다시 식별한 뒤 전환하세요.")
        }
        when (state.metrics.requirement) {
            1 -> Warning("이 모드는 2채널 입력(참조 + 오차 마이크)이 필요합니다. 출력은 무음입니다.")
            2 -> Warning("S-path 품질이 부족하거나 무효화됐습니다. S-path ID에서 준비됨을 확인하세요. ANC 출력은 무음입니다.")
            3 -> Warning("입력 안정화 중입니다. ANC 학습과 출력을 잠시 보류합니다.")
        }
        if (state.mode == AncMode.LATENCY_PROBE) {
            Warning("버스트음이 게인과 무관하게 출력됩니다. 이어폰을 귀에서 빼고 폰 마이크 가까이 두세요.")
        }
    }
}

@Composable
private fun Warning(text: String) {
    Text(text, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
}

@Composable
private fun ParameterCard(state: AncUiState, vm: AncViewModel) {
    val s = state.settings
    val sr = state.metrics.sampleRate.takeIf { it > 0 } ?: 48000
    SectionCard("파라미터") {
        if (state.mode != AncMode.LATENCY_PROBE) {
            LabeledSlider(
                label = "출력 이득",
                value = s.gain,
                range = 0f..0.3f,
                display = pct(s.gain),
            ) { v -> vm.updateSettings { it.copy(gain = v) } }
        }
        when (state.mode) {
            AncMode.INVERT -> if (state.engine == EngineType.OBOE) {
                LabeledSlider(
                    label = "지연 보정",
                    value = s.delaySamples.toFloat(),
                    range = 0f..2000f,
                    display = "${s.delaySamples} 샘플 (${fmt(s.delaySamples * 1000f / sr, 2)} ms)",
                ) { v -> vm.updateSettings { it.copy(delaySamples = v.toInt()) } }
                LabeledSlider(
                    label = "저역통과 차단 주파수",
                    value = s.lpfHz,
                    range = 50f..2000f,
                    display = "${s.lpfHz.toInt()} Hz",
                ) { v -> vm.updateSettings { it.copy(lpfHz = v) } }
            } else {
                Text(
                    "Kotlin 엔진은 단순 위상 반전만 지원합니다.",
                    style = MaterialTheme.typography.bodySmall,
                )
            }
            AncMode.TONE -> {
                LabeledSlider(
                    label = "톤 주파수",
                    value = s.toneHz,
                    range = 40f..500f,
                    display = "${s.toneHz.toInt()} Hz",
                ) { v -> vm.updateSettings { it.copy(toneHz = v) } }
                LabeledSlider(
                    label = "위상 오프셋",
                    value = s.tonePhaseDeg,
                    range = 0f..360f,
                    display = "${s.tonePhaseDeg.toInt()}°",
                ) { v -> vm.updateSettings { it.copy(tonePhaseDeg = v) } }
            }
            AncMode.LATENCY_PROBE -> LabeledSlider(
                label = "버스트 레벨",
                value = s.probeLevel,
                range = 0.02f..0.5f,
                display = pct(s.probeLevel),
            ) { v -> vm.updateSettings { it.copy(probeLevel = v) } }
            AncMode.SECONDARY_PATH_ID -> {
                LogSlider(
                    label = "식별 스텝 μ_s",
                    value = s.idMu,
                    min = 1e-4f,
                    max = 0.1f,
                ) { v -> vm.updateSettings { it.copy(idMu = v) } }
                Text(
                    "게인을 바꾸면 2차 경로가 달라지므로 다시 식별해야 합니다.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                OutlinedButton(onClick = {
                    vm.updateSettings { it.copy(idMu = 0.05f) }
                    vm.resetAdaptive()
                }) { Text("식별 스텝 기본값 (0.05) 복원") }
                if (s.idMu < 0.005f) {
                    Warning("식별 스텝이 작아 수렴이 오래 걸릴 수 있습니다. 기본값은 0.05입니다.")
                }
                Text("조용한 환경에서 배치·음량을 고정하세요. 중지·재시작, 앱 이득 변경, 입력 불연속 뒤에는 재식별이 필요합니다.", style = MaterialTheme.typography.bodySmall)
                OutlinedButton(onClick = vm::resetAdaptive) { Text("식별 다시 시작") }
            }
            AncMode.FXLMS_FEEDFORWARD, AncMode.FXLMS_FEEDBACK -> {
                LogSlider(
                    label = "적응 스텝 μ",
                    value = s.mu,
                    min = 1e-5f,
                    max = 0.05f,
                ) { v -> vm.updateSettings { it.copy(mu = v) } }
                LogSlider(
                    label = "누설(leakage)",
                    value = s.leakage.coerceAtLeast(1e-7f),
                    min = 1e-7f,
                    max = 1e-3f,
                ) { v -> vm.updateSettings { it.copy(leakage = v) } }
                OutlinedButton(onClick = vm::resetAdaptive) { Text("제어 필터 초기화") }
            }
            AncMode.MONITOR -> Unit
        }
    }
}

@Composable
private fun LabeledSlider(
    label: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    display: String,
    onChange: (Float) -> Unit,
) {
    Column {
        Row {
            Text(label, modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
            Text(display, style = MaterialTheme.typography.bodyMedium, fontFamily = FontFamily.Monospace)
        }
        Slider(value = value.coerceIn(range), onValueChange = onChange, valueRange = range)
    }
}

/** 로그 스케일 슬라이더 (μ 처럼 자릿수가 크게 변하는 값용) */
@Composable
private fun LogSlider(label: String, value: Float, min: Float, max: Float, onChange: (Float) -> Unit) {
    val lo = log10(min)
    val hi = log10(max)
    LabeledSlider(
        label = label,
        value = log10(value.coerceIn(min, max)),
        range = lo..hi,
        display = String.format(Locale.US, "%.2e", value),
    ) { t -> onChange(10f.pow(t)) }
}

@Composable
private fun StartStopButton(state: AncUiState, onStart: () -> Unit, onStop: () -> Unit) {
    if (state.running) {
        Button(
            onClick = onStop,
            modifier = Modifier.fillMaxWidth().height(52.dp),
            colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error),
        ) { Text("중지") }
    } else {
        Button(
            onClick = onStart,
            enabled = state.outputs.isNotEmpty() && !state.exportBusy,
            modifier = Modifier.fillMaxWidth().height(52.dp),
        ) { Text("시작") }
    }
}

@Composable
private fun MetricsCard(state: AncUiState) {
    val m = state.metrics
    SectionCard("측정값") {
        if (!m.running && !state.running) {
            Text(
                if (m.sampleRate > 0) "정지 상태 · 마지막 측정값입니다." else "실행하면 실제 스트림 설정과 지연이 표시됩니다.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        LevelMeter("입력 (ch0)", m.inputRmsDb)
        LevelMeter("출력", m.outputRmsDb)
        if (state.engine == EngineType.OBOE &&
            (m.inputChannels >= 2 || state.mode.name.startsWith("FXLMS") || state.mode == AncMode.SECONDARY_PATH_ID)
        ) {
            LevelMeter(if (m.inputChannels >= 2) "오차 마이크 (ch1)" else "오차 (대역제한)", m.errorRmsDb)
        }
        HorizontalDivider()

        MetricRow("샘플레이트", if (m.sampleRate > 0) "${m.sampleRate} Hz" else "—")
        MetricRow("버퍼", if (m.bufferSize > 0) "${m.bufferSize} frames" else "—")
        if (state.engine == EngineType.OBOE) {
            MetricRow("출력 burst / 콜백", if (m.framesPerBurst > 0) "${m.framesPerBurst} / ${m.callbackFrames} frames" else "—")
            MetricRow(
                "출력 모드",
                "${if (m.outputLowLatency) "LowLatency" else "일반"} / ${if (m.outputExclusive) "Exclusive" else "Shared"}",
            )
            MetricRow(
                "입력 모드",
                "${if (m.inputLowLatency) "LowLatency" else "일반"} / ${if (m.inputExclusive) "Exclusive" else "Shared"} · ${m.inputChannels}ch",
            )
            MetricRow("출력 지연(추정)", if (m.outputLatencyMs >= 0) "${fmt(m.outputLatencyMs, 1)} ms" else "—")
            MetricRow("출력 XRun / 입력 부족 횟수", "${if (m.xruns >= 0) m.xruns.toString() else "미지원"} / ${m.inputUnderruns}")
            MetricRow("입력 XRun", if (m.inputXRuns >= 0) m.inputXRuns.toString() else "미지원")
            MetricRow("실행 시간", "${fmt(m.elapsedSeconds, 1)} s")
            MetricRow("입력 burst / 목표 여유", if (m.readFallback) "${m.inputBurst} / 보호 모드" else if (m.inputCushion >= 0) "${m.inputBurst} / ${m.inputCushion} frames" else "${m.inputBurst} / 가용량 조회 불가")
            MetricRow("입력 버퍼", if (m.bufferPriming) "입력 확보 중" else "처리 중")
            MetricRow("입력 확보 대기", "${m.primingFrames} frames")
            if (m.recoveryMs > 0) MetricRow("학습 안정화 대기", "${fmt(m.recoveryMs, 0)} ms")
            MetricRow("S-path 상태", when (m.secondaryState) {
                1 -> "식별 중"
                2 -> "준비됨 (진단 기준)"
                3 -> "품질 부족 · 배치/신호 확인"
                4 -> "재식별 필요"
                5 -> "입력 안정화 중"
                6 -> "품질 저하 · 검증 모델 보관 중"
                else -> "미식별"
            })
            if (m.modeRejects > 0) MetricRow("ANC 전환 보류 (네이티브)", "${m.modeRejects}회 · " +
                when (m.modeRejectReason) {
                    1 -> "식별 품질 미달"
                    2 -> "검증 모델 해제(재식별 필요)"
                    else -> "사유 ${m.modeRejectReason}"
                })
            MetricRow("입력 누락 (0 채움)", "${m.missingFrames} frames · ${fmt(m.missingPercent, 4)}%")
            MetricRow("입력 폐기 (지연 조절)", "${m.discardedFrames} frames / ${m.discardEvents}회")
            MetricRow("시작 시 입력 비움", "${m.startupDiscarded} frames")
            MetricRow("입력 읽기 오류 (API)", "${m.readErrors}회 / 코드 ${m.lastReadError}")
            MetricRow("런타임 입력 불연속", "${m.discontinuities}회")
            MetricRow("입력 읽기 방식", if (m.readFallback) "보호 읽기 · 가용량 불일치" else "일반 · 처리분 우선 확보")
            MetricRow("가용량 불일치 횟수", m.queryMismatches.toString())
            MetricRow("가용량 / 최근 처리분 읽기", "${m.lastAvailable} / ${m.lastReadFrames} frames")
            if (m.lastGapReason != 0) {
                val reasons = listOf(1 to "폐기", 2 to "입력 누락", 4 to "재확보 대기", 8 to "하드웨어 XRun", 16 to "가용량 불일치", 32 to "API 오류")
                    .filter { (bit, _) -> (m.lastGapReason and bit) != 0 }.joinToString(" · ") { it.second }
                MetricRow("최근 불연속", "${fmt(m.lastGapSeconds, 1)}s · $reasons")
            }
            Text("초기 입력 확보는 정상 시작 과정입니다. 런타임 불연속에서 제외하며 같은 콜백의 여러 원인은 1회로 집계합니다. 보호 읽기 전환 시 가용량은 전환 직전 값입니다.", style = MaterialTheme.typography.bodySmall)
            MetricRow("입출력 클록 차이 (추정)", when (m.clockState) {
                1 -> "${fmt(m.clockPpm, 1)} ppm"
                2 -> "타임스탬프 미지원"
                else -> "타임스탬프 수집 중 (5초 이상)"
            })
            MetricRow("콜백 CPU", pct(m.cpuLoad))
            when (state.mode) {
                AncMode.LATENCY_PROBE -> {
                    MetricRow("왕복 지연 (최근)", if (m.probeLastMs >= 0) "${fmt(m.probeLastMs, 2)} ms" else "측정 중…")
                    MetricRow("왕복 지연 (최근 5회 중앙값)", if (m.probeMedianMs >= 0) "${fmt(m.probeMedianMs, 2)} ms" else "—")
                    MetricRow("측정 횟수", "${m.probeCount}")
                }
                AncMode.TONE -> {
                    MetricRow("ch0 @${state.settings.toneHz.toInt()}Hz", "${fmt(m.toneAmpDb, 1)} dBFS")
                    MetricRow("위상 상태", when (m.phaseStatus) {
                        1 -> "신호 부족 · 위상 판단 보류"
                        2 -> "변동 중"
                        3 -> "안정 (진단 기준)"
                        else -> "측정 안정화 중"
                    })
                    MetricRow("ch0 위상 (합성 톤 기준)", if (m.phaseStatus >= 2) "${fmt(m.tonePhaseDeg, 1)}°" else "—")
                    MetricRow("위상 변화 속도 (최근 1초)", if (m.phaseStatus >= 2) "${fmt(m.phaseSpeed, 1)} °/s" else "—")
                    MetricRow("목표 주파수 비중 (추정)", pct(m.toneFraction))
                    Text(
                        "위상은 오프셋을 포함한 합성 톤과 ch0의 상대값입니다. 실제 DAC 시각 보정이나 클록 동기화는 하지 않습니다. " +
                            "설정 변경·입력 불연속 뒤 약 2.5초간 안정화합니다. 신호 부족 시 위상은 숨깁니다. " +
                            "클록 추정은 타임스탬프 기반 진단값이며 회전 원인을 확정하지 않습니다.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
                AncMode.SECONDARY_PATH_ID -> {
                    MetricRow("식별 잔차", if (m.identificationSeconds > 0) "${fmt(m.idResidualDb, 1)} dB" else "—")
                    MetricRow("연속 식별 시간", "${fmt(m.identificationSeconds, 1)} s")
                    Text("준비 기준: 정상 입력 3초 이상, 최근 1초 잔차 −12dB 미만, 입력·모델 신호 확인. 진단 기준이며 ANC 성능 보장은 아닙니다.", style = MaterialTheme.typography.bodySmall)
                    MetricRow("처리 샘플레이트", "${m.decimatedRate} Hz")
                }
                AncMode.FXLMS_FEEDFORWARD, AncMode.FXLMS_FEEDBACK -> {
                    MetricRow("‖W‖", fmt(m.weightNorm, 3))
                    MetricRow("제어 상태", when (m.controlState.toInt()) {
                        1 -> "입력·S-path 준비 대기 (무음)"
                        2 -> "안정성 관찰 중"
                        3 -> "불안정으로 정지 (무음)"
                        else -> "비활성"
                    })
                    if (m.controlState.toInt() == 3) Warning("자동 재개하지 않습니다. S-path ID에서 다시 식별하고 준비됨 확인 후 FB/FF를 직접 선택하세요.")
                    MetricRow("제어 관찰 시간", "${fmt(m.controlSeconds, 1)} s")
                    MetricRow("발산 감지 (세션 누적)", "${m.divergences}")
                    MetricRow("비정상 / 출력 과대 / 필터 초과", "${m.nonfiniteCount.toInt()} / ${m.outputLimitCount.toInt()} / ${m.normLimitCount.toInt()}")
                    MetricRow("출력 제한 프레임 (누적)", "${m.clippedFrames.toLong()}")
                    if (m.faultReason > 0f) {
                        MetricRow("마지막 발산 원인", when (m.faultReason.toInt()) {
                            1 -> "NaN / 무한대"
                            2 -> "제어 출력 절댓값 > 8"
                            else -> "필터 크기 > 50"
                        })
                        MetricRow("발생 시각 (시작 후)", "${fmt(m.faultSeconds, 2)} s")
                        MetricRow("당시 μ / 실제 이득", "${fmt(m.faultMu, 5)} / ${fmt(m.faultGain * 100, 1)}%")
                        MetricRow("당시 오차 입력", "${fmt(m.faultInputDb, 1)} dBFS")
                        MetricRow("당시 출력 (이득 전) / ‖W‖", "${fmt(m.faultOutput, 3)} / ${fmt(m.faultNorm, 3)}")
                        MetricRow("당시 누적 제한 프레임", "${m.faultClippedFrames.toLong()}")
                    }
                    Text("10초 내 발산 3회 또는 NaN/무한대 1회 시 정지합니다. S-path 준비됨은 경로 식별 상태이며 제어 안정성·소음 감소를 보장하지 않습니다. 원인과 마지막 스냅샷은 스트림 재시작까지 보존됩니다.", style = MaterialTheme.typography.bodySmall)
                    MetricRow("처리 샘플레이트", "${m.decimatedRate} Hz")
                }
                else -> Unit
            }
        }
    }
}

@Composable
private fun LevelMeter(label: String, db: Float) {
    Column {
        Row {
            Text(label, modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
            Text(
                if (db <= -119f) "—" else "${fmt(db, 1)} dBFS",
                style = MaterialTheme.typography.bodyMedium,
                fontFamily = FontFamily.Monospace,
            )
        }
        LinearProgressIndicator(
            progress = { ((db + 90f) / 90f).coerceIn(0f, 1f) },
            modifier = Modifier.fillMaxWidth().padding(top = 4.dp),
        )
    }
}

@Composable
private fun MetricRow(label: String, value: String) {
    Row(Modifier.fillMaxWidth()) {
        Text(
            label,
            modifier = Modifier.weight(1f),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Text(
            value,
            modifier = Modifier.weight(1f).padding(start = 8.dp),
            textAlign = androidx.compose.ui.text.style.TextAlign.End,
            style = MaterialTheme.typography.bodyMedium,
            fontFamily = FontFamily.Monospace,
        )
    }
}

/** φ = 360° × f × t : 순수 지연이 만드는 위상 변화 */
@Composable
private fun PhaseCalculatorCard() {
    var freq by remember { mutableFloatStateOf(250f) }
    var delayMs by remember { mutableFloatStateOf(10f) }
    val phase = 360f * freq * delayMs / 1000f
    val periods = freq * delayMs / 1000f
    SectionCard("지연 → 위상 계산기") {
        LabeledSlider("소음 주파수", freq, 20f..1000f, "${freq.toInt()} Hz") { freq = it }
        LabeledSlider("입출력 지연", delayMs, 0.5f..50f, "${fmt(delayMs, 1)} ms") { delayMs = it }
        MetricRow("누적 위상 변화", "${fmt(phase, 0)}°")
        MetricRow("주기 대비 지연", pct(periods))
        Text(
            "순수 지연 모델입니다. 실제로는 이어폰-귀 음향 전달 특성도 더해집니다.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

private fun fmt(v: Float, digits: Int) = String.format(Locale.US, "%.${digits}f", v)
private fun pct(v: Float) = String.format(Locale.US, "%.1f%%", v * 100f)
