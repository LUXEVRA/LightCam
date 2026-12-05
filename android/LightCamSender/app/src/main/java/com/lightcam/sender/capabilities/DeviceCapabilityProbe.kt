package com.lightcam.sender.capabilities

import android.content.Context
import android.hardware.display.DisplayManager
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Build
import android.view.Display

data class EncoderCapabilityReport(
    val codecName: String,
    val mimeType: String,
    val isHardwareAccelerated: Boolean,
    val maxWidth: Int,
    val maxHeight: Int,
    val maxFpsAt1080p: Int,
    val maxFpsAt1440p: Int,
    val maxFpsAt4k: Int,
    val minBitrateBps: Int,
    val maxBitrateBps: Int,
    val profiles: List<Int>,
    val levels: List<Int>,
    val supportsLowLatency: Boolean
)

data class AndroidDeviceCapabilityReport(
    val manufacturer: String,
    val model: String,
    val androidVersion: String,
    val apiLevel: Int,
    val physicalWidth: Int,
    val physicalHeight: Int,
    val supportedRefreshRatesHz: List<Float>,
    val encoders: List<EncoderCapabilityReport>
) {
    /**
     * Honest classification: never advertises upscaled 4K as native 4K detail.
     */
    fun isUpscaledTarget(targetWidth: Int, targetHeight: Int): Boolean {
        val physLong = maxOf(physicalWidth, physicalHeight)
        val physShort = minOf(physicalWidth, physicalHeight)
        val tgtLong = maxOf(targetWidth, targetHeight)
        val tgtShort = minOf(targetWidth, targetHeight)
        return tgtLong > physLong || tgtShort > physShort
    }
}

object DeviceCapabilityProbe {
    private val supportedMimes = listOf(
        MediaFormat.MIMETYPE_VIDEO_AVC,
        MediaFormat.MIMETYPE_VIDEO_HEVC,
        MediaFormat.MIMETYPE_VIDEO_AV1
    )

    fun probe(context: Context): AndroidDeviceCapabilityReport {
        val dm = context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager
        val display = dm.getDisplay(Display.DEFAULT_DISPLAY)
        val mode = display?.mode
        val physW = mode?.physicalWidth ?: 0
        val physH = mode?.physicalHeight ?: 0
        val refreshRates = display?.supportedModes
            ?.map { it.refreshRate }
            ?.distinct()
            ?.sorted()
            ?: emptyList()

        val codecList = MediaCodecList(MediaCodecList.REGULAR_CODECS)
        val encoders = mutableListOf<EncoderCapabilityReport>()

        for (info in codecList.codecInfos) {
            if (!info.isEncoder) continue
            for (mime in info.supportedTypes) {
                if (mime !in supportedMimes) continue
                val caps = try {
                    info.getCapabilitiesForType(mime)
                } catch (_: IllegalArgumentException) {
                    continue
                }
                val vc = caps.videoCapabilities ?: continue
                val isHw = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    info.isHardwareAccelerated && !info.isSoftwareOnly
                } else {
                    !info.name.startsWith("OMX.google.", ignoreCase = true) &&
                        !info.name.startsWith("c2.android.", ignoreCase = true)
                }

                val maxW = vc.supportedWidths.upper
                val maxH = vc.supportedHeights.upper
                val fps1080 = queryMaxFps(vc, 1920, 1080)
                val fps1440 = queryMaxFps(vc, 2560, 1440)
                val fps4k = queryMaxFps(vc, 3840, 2160)
                val lowLatency = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    caps.isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency)
                } else {
                    false
                }

                encoders += EncoderCapabilityReport(
                    codecName = info.name,
                    mimeType = mime,
                    isHardwareAccelerated = isHw,
                    maxWidth = maxW,
                    maxHeight = maxH,
                    maxFpsAt1080p = fps1080,
                    maxFpsAt1440p = fps1440,
                    maxFpsAt4k = fps4k,
                    minBitrateBps = vc.bitrateRange.lower,
                    maxBitrateBps = vc.bitrateRange.upper,
                    profiles = caps.profileLevels.map { it.profile }.distinct(),
                    levels = caps.profileLevels.map { it.level }.distinct(),
                    supportsLowLatency = lowLatency
                )
            }
        }

        return AndroidDeviceCapabilityReport(
            manufacturer = Build.MANUFACTURER,
            model = Build.MODEL,
            androidVersion = Build.VERSION.RELEASE,
            apiLevel = Build.VERSION.SDK_INT,
            physicalWidth = physW,
            physicalHeight = physH,
            supportedRefreshRatesHz = refreshRates,
            encoders = encoders
        )
    }

    private fun queryMaxFps(vc: MediaCodecInfo.VideoCapabilities, w: Int, h: Int): Int {
        return try {
            if (!vc.isSizeSupported(w, h)) 0
            else vc.getSupportedFrameRatesFor(w, h).upper.toInt()
        } catch (_: IllegalArgumentException) {
            0
        }
    }
}
