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
fun AncScreen(state: AncUiState, viewModel: AncViewModel, onStartRequested: () -> Unit) {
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
            MetricsCard(state)
            PhaseCalculatorCard()
            Spacer(Modifier.height(24.dp))
        }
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
        when (state.metrics.requirement) {
            1 -> Warning("이 모드는 2채널 입력(참조 + 오차 마이크)이 필요합니다. 출력은 무음입니다.")
            2 -> Warning("먼저 S-path ID 모드로 2차 경로를 식별하세요. 출력은 무음입니다.")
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
            enabled = state.outputs.isNotEmpty(),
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
                "실행하면 실제 스트림 설정과 지연이 표시됩니다.",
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
            MetricRow("Burst", if (m.framesPerBurst > 0) "${m.framesPerBurst} frames" else "—")
            MetricRow(
                "출력 모드",
                "${if (m.outputLowLatency) "LowLatency" else "일반"} / ${if (m.outputExclusive) "Exclusive" else "Shared"}",
            )
            MetricRow(
                "입력 모드",
                "${if (m.inputLowLatency) "LowLatency" else "일반"} / ${if (m.inputExclusive) "Exclusive" else "Shared"} · ${m.inputChannels}ch",
            )
            MetricRow("출력 지연(추정)", if (m.outputLatencyMs >= 0) "${fmt(m.outputLatencyMs, 1)} ms" else "—")
            MetricRow("XRun / 입력 부족", "${m.xruns} / ${m.inputUnderruns}")
            MetricRow("콜백 CPU", pct(m.cpuLoad))
            when (state.mode) {
                AncMode.LATENCY_PROBE -> {
                    MetricRow("왕복 지연 (최근)", if (m.probeLastMs >= 0) "${fmt(m.probeLastMs, 2)} ms" else "측정 중…")
                    MetricRow("왕복 지연 (중앙값)", if (m.probeMedianMs >= 0) "${fmt(m.probeMedianMs, 2)} ms" else "—")
                    MetricRow("측정 횟수", "${m.probeCount}")
                }
                AncMode.TONE -> {
                    MetricRow("마이크 @${state.settings.toneHz.toInt()}Hz", "${fmt(m.toneAmpDb, 1)} dBFS")
                    MetricRow("마이크 위상 (출력 기준)", "${fmt(m.tonePhaseDeg, 0)}°")
                }
                AncMode.SECONDARY_PATH_ID -> {
                    MetricRow("식별 잔차", "${fmt(m.idResidualDb, 1)} dB")
                    MetricRow("처리 샘플레이트", "${m.decimatedRate} Hz")
                }
                AncMode.FXLMS_FEEDFORWARD, AncMode.FXLMS_FEEDBACK -> {
                    MetricRow("‖W‖", fmt(m.weightNorm, 3))
                    MetricRow("발산 리셋", "${m.divergences}")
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
        Text(value, style = MaterialTheme.typography.bodyMedium, fontFamily = FontFamily.Monospace)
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
