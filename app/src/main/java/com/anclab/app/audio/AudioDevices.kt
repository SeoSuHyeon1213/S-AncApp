package com.anclab.app.audio

import android.media.AudioDeviceInfo
import android.media.AudioManager

data class DeviceItem(
    val id: Int,
    val name: String,
    val typeLabel: String,
    val channelCounts: List<Int>,
)

object AudioDevices {

    private val wiredOutputTypes = setOf(
        AudioDeviceInfo.TYPE_WIRED_HEADSET,
        AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
        AudioDeviceInfo.TYPE_USB_HEADSET,
        AudioDeviceInfo.TYPE_USB_DEVICE,
    )

    private val inputTypes = setOf(
        AudioDeviceInfo.TYPE_BUILTIN_MIC,
        AudioDeviceInfo.TYPE_WIRED_HEADSET,
        AudioDeviceInfo.TYPE_USB_HEADSET,
        AudioDeviceInfo.TYPE_USB_DEVICE,
    )

    /** 스피커가 아닌 유선(3.5mm / USB) 출력 장치 */
    fun wiredOutputs(am: AudioManager): List<AudioDeviceInfo> =
        am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).filter { it.type in wiredOutputTypes }

    fun inputs(am: AudioManager): List<AudioDeviceInfo> =
        am.getDevices(AudioManager.GET_DEVICES_INPUTS).filter { it.type in inputTypes }

    fun find(am: AudioManager, id: Int, flag: Int): AudioDeviceInfo? =
        am.getDevices(flag).firstOrNull { it.id == id }

    fun toItem(d: AudioDeviceInfo) = DeviceItem(
        id = d.id,
        name = d.productName?.toString().orEmpty().ifBlank { "(이름 없음)" },
        typeLabel = typeLabel(d.type),
        channelCounts = d.channelCounts.toList(),
    )

    fun supportsUnprocessed(am: AudioManager): Boolean =
        am.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED) == "true"

    fun typeLabel(type: Int): String = when (type) {
        AudioDeviceInfo.TYPE_BUILTIN_MIC -> "내장 마이크"
        AudioDeviceInfo.TYPE_WIRED_HEADSET -> "유선 헤드셋"
        AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "유선 헤드폰"
        AudioDeviceInfo.TYPE_USB_HEADSET -> "USB 헤드셋"
        AudioDeviceInfo.TYPE_USB_DEVICE -> "USB 오디오"
        AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "내장 스피커"
        else -> "type $type"
    }
}
