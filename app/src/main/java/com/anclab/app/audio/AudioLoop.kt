package com.anclab.app.audio

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Process
import android.util.Log
import kotlin.concurrent.thread
import kotlin.math.log10
import kotlin.math.max

/**
 * 1단계 MVP: AudioRecord → (게인/반전) → AudioTrack.
 *
 * ANC가 아니라 "마이크 입력을 유선 이어폰으로 전달"하는 경로 검증용이다.
 * 지연이 크므로(보통 수십 ms) 실제 상쇄 실험은 Oboe 엔진에서 진행한다.
 */
class AudioLoop {

    @Volatile var gain: Float = 0.05f
    @Volatile var invert: Boolean = false

    @Volatile var inputRmsDb: Float = -120f
        private set
    @Volatile var outputRmsDb: Float = -120f
        private set
    @Volatile var sampleRate: Int = SAMPLE_RATE
        private set
    @Volatile var bufferFrames: Int = 0
        private set
    @Volatile var lastError: String? = null
        private set

    @Volatile private var running = false
    private var worker: Thread? = null

    val isRunning: Boolean get() = running

    /**
     * RECORD_AUDIO 권한을 받은 뒤 호출해야 한다.
     * @param inputDevice null이면 시스템 기본 마이크
     * @param outputDevice 유선 이어폰 장치. 스피커로 새지 않도록 반드시 지정 권장
     */
    @SuppressLint("MissingPermission")
    fun start(
        inputDevice: AudioDeviceInfo?,
        outputDevice: AudioDeviceInfo?,
        unprocessedSource: Boolean,
    ) {
        if (running) return

        val inputMin = AudioRecord.getMinBufferSize(
            SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT
        )
        val outputMin = AudioTrack.getMinBufferSize(
            SAMPLE_RATE, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT
        )
        require(inputMin > 0 && outputMin > 0) { "지원하지 않는 오디오 형식" }

        val bufferBytes = max(inputMin, outputMin) * 2
        bufferFrames = bufferBytes / 2
        lastError = null
        running = true

        worker = thread(name = "AudioLoop") {
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)

            var record: AudioRecord? = null
            var track: AudioTrack? = null
            try {
                val source = if (unprocessedSource) {
                    MediaRecorder.AudioSource.UNPROCESSED
                } else {
                    MediaRecorder.AudioSource.MIC
                }
                record = AudioRecord.Builder()
                    .setAudioSource(source)
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(SAMPLE_RATE)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                            .build()
                    )
                    .setBufferSizeInBytes(bufferBytes)
                    .build()

                track = AudioTrack.Builder()
                    .setAudioAttributes(
                        AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_MEDIA)
                            .setContentType(AudioAttributes.CONTENT_TYPE_UNKNOWN)
                            .build()
                    )
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(SAMPLE_RATE)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                            .build()
                    )
                    .setBufferSizeInBytes(bufferBytes)
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                    .build()

                check(record.state == AudioRecord.STATE_INITIALIZED) { "AudioRecord 초기화 실패" }
                check(track.state == AudioTrack.STATE_INITIALIZED) { "AudioTrack 초기화 실패" }

                if (inputDevice != null) record.setPreferredDevice(inputDevice)
                if (outputDevice != null) track.setPreferredDevice(outputDevice)

                val buffer = ShortArray(BLOCK_FRAMES)
                record.startRecording()
                track.play()

                while (running) {
                    val count = record.read(buffer, 0, buffer.size)
                    if (count <= 0) continue

                    // ---- DSP 위치: 현재는 게인 + 위상 반전만 ----
                    val g = gain.coerceIn(0f, MAX_GAIN) * if (invert) -1f else 1f
                    var inSum = 0.0
                    var outSum = 0.0
                    for (i in 0 until count) {
                        val x = buffer[i] / 32768f
                        val y = (x * g).coerceIn(-OUTPUT_CEILING, OUTPUT_CEILING)
                        inSum += x * x
                        outSum += y * y
                        buffer[i] = (y * 32767f).toInt().toShort()
                    }
                    inputRmsDb = toDb(inSum / count)
                    outputRmsDb = toDb(outSum / count)

                    var offset = 0
                    while (running && offset < count) {
                        val written = track.write(buffer, offset, count - offset)
                        if (written <= 0) break
                        offset += written
                    }
                }
            } catch (t: Throwable) {
                Log.e(TAG, "AudioLoop 오류", t)
                lastError = t.message ?: t.javaClass.simpleName
            } finally {
                running = false
                record?.stopSafely()
                track?.stopSafely()
                record?.release()
                track?.release()
                inputRmsDb = -120f
                outputRmsDb = -120f
            }
        }
    }

    fun stop() {
        running = false
        worker?.join(1000)
        worker = null
    }

    private fun AudioRecord.stopSafely() {
        try { stop() } catch (_: Exception) {}
    }

    private fun AudioTrack.stopSafely() {
        try { pause(); flush(); stop() } catch (_: Exception) {}
    }

    private fun toDb(meanSquare: Double): Float =
        if (meanSquare <= 1e-12) -120f else (10.0 * log10(meanSquare)).toFloat()

    companion object {
        private const val TAG = "AudioLoop"
        const val SAMPLE_RATE = 48000
        private const val BLOCK_FRAMES = 256
        const val MAX_GAIN = 0.5f
        private const val OUTPUT_CEILING = 0.5f
    }
}
