package com.anclab.app.recording

import com.anclab.app.audio.AncMode
import com.anclab.app.audio.AudioMetrics
import com.anclab.app.audio.ModeRejectPolicy
import java.io.ByteArrayOutputStream
import java.io.File
import java.lang.reflect.Modifier
import java.nio.file.Files
import java.util.Locale
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

private var checks = 0
private fun verify(ok: Boolean, message: String) {
    check(ok) { message }; checks++; println("PASS: $message")
}
private fun await(latch: CountDownLatch) { check(latch.await(15, TimeUnit.SECONDS)) { "worker timeout" } }
private fun parse(text: String): List<List<String>> {
    val rows = mutableListOf<List<String>>(); var row = mutableListOf<String>()
    val cell = StringBuilder(); var quoted = false; var i = 0
    while (i < text.length) {
        val c = text[i++]
        when {
            c == '"' && quoted && i < text.length && text[i] == '"' -> { cell.append('"'); i++ }
            c == '"' -> quoted = !quoted
            c == ',' && !quoted -> { row.add(cell.toString()); cell.clear() }
            c == '\r' && !quoted -> {
                check(text[i++] == '\n'); row.add(cell.toString()); cell.clear(); rows.add(row); row = mutableListOf()
            }
            else -> cell.append(c)
        }
    }
    check(!quoted && cell.isEmpty() && row.isEmpty()); return rows
}
private fun values(type: String, detail: String = ""): List<Any?> {
    val context = MutableList<Any?>(TestCsv.contextColumns.size) { "" }
    context[TestCsv.contextColumns.indexOf("rowType")] = type
    context[TestCsv.contextColumns.indexOf("detail")] = detail
    return context + MetricCsv.values(AudioMetrics(faultMu = 0.005f, divergences = 3, faultReason = 2f), true)
}

fun main() {
    val timer = RecordingInterval(1000, 5000)
    verify(!timer.due(5999) && timer.due(6000) && !timer.due(6000), "one-second interval has no duplicates or early samples")
    verify(timer.due(10999) && !timer.due(10999) && timer.due(11000), "delayed polling skips absent samples instead of fabricating catch-up rows")
    val slow = RecordingInterval(30000, 0)
    verify(!slow.due(29999) && slow.due(30000) && !slow.due(30001), "30-second interval obeys elapsed monotonic time")
    verify(runCatching { RecordingInterval(0, 0) }.isFailure, "zero interval rejected")

    // Native FB/FF reject notices are tied to the request sequence number.
    val before = AudioMetrics(modeRejects = 1, modeRejectSeq = 4, activeMode = 5)
    val rejectedLatest = AudioMetrics(modeRejects = 2, modeRejectSeq = 7, modeRejectReason = 2, activeMode = 5)
    verify(ModeRejectPolicy.rejectsLatest(before, rejectedLatest, 7) &&
        ModeRejectPolicy.modeAfterReject(rejectedLatest) == AncMode.SECONDARY_PATH_ID,
        "reject of the latest request reverts the UI to the native active mode")
    verify(ModeRejectPolicy.newReject(before, rejectedLatest) && !ModeRejectPolicy.rejectsLatest(before, rejectedLatest, 8),
        "stale reject of an older request is logged but never overrides a newer request")
    verify(!ModeRejectPolicy.rejectsLatest(before, before.copy(), 4) && !ModeRejectPolicy.newReject(before, before.copy()),
        "no new reject, no revert even when the old reject sequence matches")
    verify(!ModeRejectPolicy.rejectsLatest(AudioMetrics(), AudioMetrics(modeRejects = 1), 0),
        "missing request sequence never matches")
    verify(ModeRejectPolicy.modeAfterReject(AudioMetrics(activeMode = -1)) == AncMode.SECONDARY_PATH_ID &&
        ModeRejectPolicy.modeAfterReject(AudioMetrics(activeMode = 1)) == AncMode.MONITOR,
        "revert target follows the native active mode, S-path ID when unknown")
    verify(ModeRejectPolicy.message(2) != ModeRejectPolicy.message(1), "revoke and quality rejects show distinct reasons")
    val holdArray = FloatArray(AudioMetrics.COUNT).also { it[74] = 1f; it[73] = 5f }
    verify(AudioMetrics.fromArray(holdArray).modeHolding && AudioMetrics.fromArray(holdArray).activeMode == 5 &&
        !AudioMetrics.fromArray(FloatArray(AudioMetrics.COUNT)).modeHolding, "native hold flag maps from index 74")

    val metricFields = AudioMetrics::class.java.declaredFields.filter { !Modifier.isStatic(it.modifiers) }.map { it.name }.toSet()
    verify(MetricCsv.columns.toSet() == metricFields && MetricCsv.columns.size == 75, "every AudioMetrics field is present exactly once")
    verify(TestCsv.columns.size == 106 && TestCsv.columns.distinct().size == 106, "context and metric headers have 106 unique columns")
    val kotlin = MetricCsv.values(AudioMetrics(), false)
    verify(kotlin.count { it != null } == 6 && kotlin[MetricCsv.columns.indexOf("faultReason")] == null,
        "unsupported Kotlin diagnostics are blank, not false zeroes")
    val text = "한글, \"quoted\"\r\nnext line"
    val original = Locale.getDefault(); Locale.setDefault(Locale.GERMANY)
    val parsed = parse(TestCsv.row(values("sample", text))).single()
    Locale.setDefault(original)
    verify(parsed[TestCsv.columns.indexOf("detail")] == text, "Korean text, commas, quotes and multiline reasons survive CSV round trip")
    verify(parsed[TestCsv.columns.indexOf("faultMu")] == "0.005", "numeric decimal format is independent of phone locale")
    verify(runCatching { TestCsv.row(listOf("bad")) }.isFailure, "malformed row width rejected")

    val directory = Files.createTempDirectory("anc-recording-tests").toFile()
    val errors = CopyOnWriteArrayList<String>()
    val states = CopyOnWriteArrayList<RecordingStatus>()
    val recording = TestRecording(directory, states::add, errors::add)
    val first = recording.begin(1795810000000)
    recording.append(values("start")); repeat(300) { recording.append(values("sample", "row $it")) }
    recording.append(values("diagnostic_change", "divergence|control_state"))
    recording.append(values("stop", "background_stop")); recording.finish()
    val exported = ByteArrayOutputStream(); val done = CountDownLatch(1)
    recording.export(first, { exported }) { verify(it == null, "finished test exports without error"); done.countDown() }
    await(done)
    val rows = parse(exported.toString("UTF-8").removePrefix("\uFEFF"))
    verify(exported.toByteArray().take(3) == listOf(0xEF.toByte(), 0xBB.toByte(), 0xBF.toByte()), "UTF-8 BOM supports Korean spreadsheet opening")
    verify(rows.size == 304 && rows.all { it.size == 106 }, "300 snapshots plus start/event/stop retain every row and column in order")
    verify(rows[1][2] == "start" && rows.last()[2] == "stop" && rows.last()[6] == "background_stop", "final stop reason is flushed after all prior records")
    verify(states.last().rows == 303L && !states.last().active, "completed row count and writer state agree")
    val preserved = File(directory, first).readBytes()

    val failed = CountDownLatch(1)
    recording.export(first, { throw java.io.IOException("provider unavailable") }) {
        verify(it?.contains("provider unavailable") == true, "save-provider errors are returned for retry"); failed.countDown()
    }
    await(failed)
    verify(File(directory, first).readBytes().contentEquals(preserved), "failed export never destroys the internal original")
    val traversal = CountDownLatch(1)
    recording.export("../outside.csv", { ByteArrayOutputStream() }) {
        verify(it != null, "export only accepts a retained session filename"); traversal.countDown()
    }
    await(traversal)
    val second = recording.begin(1795810000000)
    recording.append(values("start")); recording.append(values("stop")); recording.finish()
    recording.shutdown(); verify(recording.awaitClosed(15), "shutdown drains final rows and closes files")
    verify(first != second && File(directory, first).readBytes().contentEquals(preserved), "same-time second test preserves earlier test instead of overwriting it")
    verify(errors.isEmpty(), "successful recording reports no hidden write errors")

    val ready = CountDownLatch(1); var recovered = emptyList<String>()
    val reopened = TestRecording(directory, { recovered = it.files; ready.countDown() }, errors::add)
    await(ready)
    verify(first in recovered && second in recovered, "app restart discovers previous session files")
    val retry = CountDownLatch(1)
    reopened.export(first, { ByteArrayOutputStream() }) { verify(it == null, "retained file can be exported after recorder restart"); retry.countDown() }
    await(retry); reopened.shutdown(); check(reopened.awaitClosed(15))

    val notDirectory = File(directory, "blocked"); notDirectory.writeText("not a directory")
    val ioError = CountDownLatch(1)
    val broken = TestRecording(notDirectory, {}, { ioError.countDown() })
    broken.begin(1795810000000); await(ioError)
    verify(true, "recording filesystem failure is surfaced instead of silently losing a test")
    broken.shutdown(); check(broken.awaitClosed(15))
    println("All $checks recording tests passed.")
}
