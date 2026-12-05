package com.lightcam.sender.encoder

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.os.Build
import android.os.Bundle
import android.view.Surface
import com.lightcam.sender.protocol.LcmpProtocol
import java.io.ByteArrayOutputStream
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

data class EncoderConfig(
    val mimeType: String = MediaFormat.MIMETYPE_VIDEO_AVC,
    val width: Int = 1920,
    val height: Int = 1080,
    val fps: Int = 60,
    val bitrateBps: Int = 16_000_000,
    val iFrameIntervalSec: Int = 2,
    val colorStandard: Int = MediaFormat.COLOR_STANDARD_BT709,
    val colorRange: Int = MediaFormat.COLOR_RANGE_LIMITED,
    val lowLatency: Boolean = true
)

data class EncodedFrameCallbackData(
    val bytes: ByteArray,
    val monotonicTimestampUs: Long,
    val isKeyframe: Boolean,
    val isCodecConfig: Boolean,
    val sequenceNumber: Long,
    val width: Int,
    val height: Int
)

/**
 * Hardware Surface-input MediaCodec video encoder (Repaired in Part 1):
 * - Handles INFO_OUTPUT_FORMAT_CHANGED and extracts CSD buffers (csd-0/csd-1/csd-2: SPS/PPS/VPS).
 * - Preserves actual MediaCodec BufferInfo.presentationTimeUs (never substitutes dequeue wall-clock).
 * - Properly drains until BUFFER_FLAG_END_OF_STREAM during shutdown.
 */
class SurfaceVideoEncoder(
    private val onEncodedPacket: (EncodedFrameCallbackData) -> Unit,
    private val onError: (String) -> Unit
) {
    private var codec: MediaCodec? = null
    private var inputSurface: Surface? = null
    private var drainThread: Thread? = null
    private val running = AtomicBoolean(false)
    private val eosSignaled = AtomicBoolean(false)
    private val seqCounter = AtomicLong(0L)
    @Volatile
    private var activeConfig: EncoderConfig = EncoderConfig()

    fun start(config: EncoderConfig): Surface {
        stop()
        activeConfig = config
        eosSignaled.set(false)

        val format = MediaFormat.createVideoFormat(config.mimeType, config.width, config.height).apply {
            setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
            setInteger(MediaFormat.KEY_BIT_RATE, config.bitrateBps)
            setInteger(MediaFormat.KEY_FRAME_RATE, config.fps)
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, config.iFrameIntervalSec)
            setInteger(MediaFormat.KEY_COLOR_STANDARD, config.colorStandard)
            setInteger(MediaFormat.KEY_COLOR_RANGE, config.colorRange)
            setInteger(MediaFormat.KEY_PRIORITY, 0)
            if (config.lowLatency && Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                setInteger(MediaFormat.KEY_LOW_LATENCY, 1)
            }
        }

        val mc = MediaCodec.createEncoderByType(config.mimeType)
        mc.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
        val surface = mc.createInputSurface()
        mc.start()

        codec = mc
        inputSurface = surface
        running.set(true)

        drainThread = Thread({ drainLoop(mc) }, "LightCam-EncoderDrain").apply { start() }
        return surface
    }

    fun updateBitrate(newBitrateBps: Int) {
        val mc = codec ?: return
        if (!running.get() || newBitrateBps <= 0) return
        val params = Bundle().apply {
            putInt(MediaCodec.PARAMETER_KEY_VIDEO_BITRATE, newBitrateBps)
        }
        try {
            mc.setParameters(params)
            activeConfig = activeConfig.copy(bitrateBps = newBitrateBps)
        } catch (e: IllegalStateException) {
            onError("Dynamic bitrate update failed: ${e.message}")
        }
    }

    fun requestKeyFrame() {
        val mc = codec ?: return
        if (!running.get()) return
        val params = Bundle().apply {
            putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0)
        }
        try {
            mc.setParameters(params)
        } catch (e: IllegalStateException) {
            onError("Keyframe request failed: ${e.message}")
        }
    }

    fun reconfigure(newConfig: EncoderConfig): Surface = start(newConfig)

    fun stop() {
        if (running.get()) {
            eosSignaled.set(true)
            try {
                codec?.signalEndOfInputStream()
            } catch (_: Exception) {
                running.set(false)
            }
            // Wait for drainLoop to observe BUFFER_FLAG_END_OF_STREAM (with 2s safeguard)
            drainThread?.join(2000)
        }
        running.set(false)
        drainThread?.join(500)
        drainThread = null
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        inputSurface?.release()
        inputSurface = null
    }

    private fun extractCsdFromFormat(fmt: MediaFormat): ByteArray {
        val out = ByteArrayOutputStream()
        for (key in listOf("csd-0", "csd-1", "csd-2")) {
            val bb = fmt.getByteBuffer(key) ?: continue
            val dup = bb.duplicate()
            val bytes = ByteArray(dup.remaining())
            dup.get(bytes)
            out.write(bytes)
        }
        return out.toByteArray()
    }

    private fun drainLoop(mc: MediaCodec) {
        val info = MediaCodec.BufferInfo()
        while (running.get() || eosSignaled.get()) {
            val outIdx = try {
                mc.dequeueOutputBuffer(info, 10_000L)
            } catch (e: IllegalStateException) {
                if (running.get()) onError("MediaCodec dequeue failed: ${e.message}")
                break
            }

            if (outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                val csd = extractCsdFromFormat(mc.outputFormat)
                if (csd.isNotEmpty()) {
                    onEncodedPacket(
                        EncodedFrameCallbackData(
                            bytes = csd,
                            monotonicTimestampUs = 0L,
                            isKeyframe = false,
                            isCodecConfig = true,
                            sequenceNumber = seqCounter.incrementAndGet(),
                            width = activeConfig.width,
                            height = activeConfig.height
                        )
                    )
                }
                continue
            }

            if (outIdx == MediaCodec.INFO_TRY_AGAIN_LATER) {
                if (eosSignaled.get()) continue
                continue
            }

            if (outIdx >= 0) {
                val outBuf = mc.getOutputBuffer(outIdx)
                val isEos = (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0
                if (outBuf != null && info.size > 0) {
                    outBuf.position(info.offset)
                    outBuf.limit(info.offset + info.size)
                    val data = ByteArray(info.size)
                    outBuf.get(data)

                    val isConfig = (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0
                    val isKey = (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0
                    // Preserve ACTUAL MediaCodec presentation timestamp (never substitute dequeue clock).
                    val actualPtsUs = info.presentationTimeUs

                    onEncodedPacket(
                        EncodedFrameCallbackData(
                            bytes = data,
                            monotonicTimestampUs = actualPtsUs,
                            isKeyframe = isKey,
                            isCodecConfig = isConfig,
                            sequenceNumber = seqCounter.incrementAndGet(),
                            width = activeConfig.width,
                            height = activeConfig.height
                        )
                    )
                }
                mc.releaseOutputBuffer(outIdx, false)
                if (isEos) {
                    running.set(false)
                    eosSignaled.set(false)
                    break
                }
            }
        }
    }

    companion object {
        fun mimeToLcmpCodec(mime: String): Byte = when (mime) {
            MediaFormat.MIMETYPE_VIDEO_HEVC -> LcmpProtocol.CODEC_HEVC
            MediaFormat.MIMETYPE_VIDEO_AV1 -> LcmpProtocol.CODEC_AV1
            else -> LcmpProtocol.CODEC_H264
        }
    }
}
