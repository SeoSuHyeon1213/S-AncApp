package com.anclab.app.recording

import java.io.BufferedWriter
import java.io.File
import java.io.OutputStream
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.UUID
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.RejectedExecutionException

/** Monotonic schedule: delayed polling produces one actual sample, never fabricated catch-up rows. */
class RecordingInterval(private val milliseconds: Long, private val start: Long) {
    init { require(milliseconds > 0) }
    private var next = milliseconds
    fun due(now: Long): Boolean {
        val elapsed = now - start
        if (elapsed < next) return false
        next = (elapsed / milliseconds + 1) * milliseconds
        return true
    }
}

data class RecordingStatus(
    val active: Boolean = false,
    val rows: Long = 0,
    val fileName: String? = null,
    val files: List<String> = emptyList(),
    val error: String? = null,
)

object TestCsv {
    val contextColumns = listOf(
        "schemaVersion", "sessionId", "rowType", "utcTime", "sessionElapsedMs", "metricAgeMs", "detail",
        "appVersion", "device", "androidApi", "timeZone", "intervalSeconds", "engine", "mode",
        "selectedInputId", "selectedInputName", "selectedOutputId", "selectedOutputName",
        "requestedStereo", "unprocessedSupported", "mediaVolume", "mediaVolumeMax",
        "settingGain", "settingDelaySamples", "settingLpfHz", "settingToneHz", "settingTonePhaseDeg", "settingMu", "settingIdMu", "settingLeakage", "settingProbeLevel",
    )
    val columns = contextColumns + MetricCsv.columns
    private fun cell(value: Any?): String {
        val s = value?.toString().orEmpty()
        return if (s.any { it == ',' || it == '"' || it == '\r' || it == '\n' })
            "\"" + s.replace("\"", "\"\"") + "\"" else s
    }
    fun row(values: List<Any?>): String {
        require(values.size == columns.size) { "CSV column mismatch: ${values.size}/${columns.size}" }
        return values.joinToString(",", transform = ::cell) + "\r\n"
    }
    fun utc(epochMillis: Long): String = Instant.ofEpochMilli(epochMillis).toString()
}

/** Only this worker touches files; audio callbacks and the UI never perform recording disk I/O. */
class TestRecording(
    private val directory: File,
    private val onStatus: (RecordingStatus) -> Unit,
    private val onFailure: (String) -> Unit,
) {
    private val worker = ThreadPoolExecutor(1, 1, 0, TimeUnit.MILLISECONDS,
        ArrayBlockingQueue(1024), { task -> Thread(task, "anc-test-recording") })
    private var writer: BufferedWriter? = null
    private var status = RecordingStatus()

    init { enqueue { directory.mkdirs(); status = status.copy(files = files()); publish() } }

    fun begin(epochMillis: Long): String {
        val stamp = DateTimeFormatter.ofPattern("yyyyMMdd_HHmmss_SSS").withZone(ZoneId.systemDefault())
            .format(Instant.ofEpochMilli(epochMillis))
        val name = "ANC_Lab_${stamp}_${UUID.randomUUID().toString().take(8)}.csv"
        enqueue {
            closeWriter()
            status = RecordingStatus(fileName = name, files = files())
            try {
                check(directory.isDirectory || directory.mkdirs()) { "기록 폴더를 만들 수 없습니다." }
                writer = File(directory, name).outputStream().bufferedWriter(Charsets.UTF_8)
                writer!!.write("\uFEFF" + TestCsv.columns.joinToString(",") + "\r\n")
                writer!!.flush()
                status = status.copy(active = true, files = files())
                publish()
            } catch (e: Exception) { fail(e) }
        }
        return name
    }

    fun append(values: List<Any?>) = enqueue {
        val w = writer ?: return@enqueue
        try {
            w.write(TestCsv.row(values)); w.flush()
            status = status.copy(rows = status.rows + 1)
            publish()
        } catch (e: Exception) { fail(e) }
    }

    fun finish() = enqueue {
        try { closeWriter() } catch (e: Exception) { fail(e) }
        status = status.copy(active = false, files = files())
        publish()
    }

    fun export(name: String, open: () -> OutputStream?, done: (String?) -> Unit) = enqueue {
        try {
            require(name in files()) { "선택한 기록이 없습니다." }
            check(!status.active || name != status.fileName) { "테스트를 종료한 뒤 저장하세요." }
            val stream = open() ?: error("저장 파일을 열 수 없습니다.")
            stream.use { output -> File(directory, name).inputStream().use { it.copyTo(output) } }
            done(null)
        } catch (e: Exception) { done(e.message ?: "파일 저장 실패") }
    }

    // shutdown drains queued rows and the final close even after the ViewModel is cleared.
    fun shutdown() { enqueue { closeWriter() }; worker.shutdown() }
    fun awaitClosed(seconds: Long): Boolean = worker.awaitTermination(seconds, TimeUnit.SECONDS)

    private fun files(): List<String> = directory.listFiles().orEmpty()
        .filter { it.isFile && it.name.startsWith("ANC_Lab_") && it.extension == "csv" }
        .sortedByDescending { it.name }.map { it.name }
    private fun publish() { onStatus(status) }
    private fun closeWriter() { val old = writer; writer = null; old?.close() }
    private fun fail(e: Exception) {
        runCatching { closeWriter() }
        val message = e.message ?: "기록 파일 쓰기 실패"
        status = status.copy(active = false, error = message, files = files())
        publish(); onFailure(message)
    }
    private fun enqueue(action: () -> Unit) {
        try { worker.execute { try { action() } catch (e: Exception) { fail(e) } } }
        catch (_: RejectedExecutionException) { onFailure("기록 대기열이 가득 찼거나 종료되었습니다. 일부 기록이 누락될 수 있습니다.") }
    }
}
