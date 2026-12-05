package com.lightcam.sender.audio

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.MediaRecorder
import android.media.projection.MediaProjection
import android.os.Build
import android.os.SystemClock
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

data class CapturedAudioChunk(
    val pcmBytes: ByteArray,
    val monotonicTimestampUs: Long,
    val sequenceNumber: Long,
    val sampleRateHz: Int,
    val channels: Int
)

/**
 * Android AudioPlaybackCapture (API 29+) + optional Microphone capture.
 * Respects Android OS and source app capture policies without attempting any bypass.
 */
class AndroidAudioCapture(
    private val sampleRateHz: Int = 48_000,
    private val channels: Int = 2,
    private val onAudioChunk: (CapturedAudioChunk) -> Unit
) {
    private val running = AtomicBoolean(false)
    private val seq = AtomicLong(0L)
    private var record: AudioRecord? = null
    private var thread: Thread? = null

    @SuppressLint("MissingPermission")
    fun startPlaybackCapture(projection: MediaProjection): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return false
        stop()

        val config = AudioPlaybackCaptureConfiguration.Builder(projection)
            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
            .addMatchingUsage(AudioAttributes.USAGE_GAME)
            .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
            .build()

        val channelMask = if (channels == 1) AudioFormat.CHANNEL_IN_MONO else AudioFormat.CHANNEL_IN_STEREO
        val format = AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(sampleRateHz)
            .setChannelMask(channelMask)
            .build()

        val minBuf = AudioRecord.getMinBufferSize(sampleRateHz, channelMask, AudioFormat.ENCODING_PCM_16BIT)
        val rec = AudioRecord.Builder()
            .setAudioFormat(format)
            .setBufferSizeInBytes(minBuf.coerceAtLeast(3840) * 2)
            .setAudioPlaybackCaptureConfig(config)
            .build()

        return startRecordLoop(rec)
    }

    @SuppressLint("MissingPermission")
    fun startMicrophoneCapture(): Boolean {
        stop()
        val channelMask = if (channels == 1) AudioFormat.CHANNEL_IN_MONO else AudioFormat.CHANNEL_IN_STEREO
        val minBuf = AudioRecord.getMinBufferSize(sampleRateHz, channelMask, AudioFormat.ENCODING_PCM_16BIT)
        val rec = AudioRecord(
            MediaRecorder.AudioSource.MIC,
            sampleRateHz,
            channelMask,
            AudioFormat.ENCODING_PCM_16BIT,
            minBuf.coerceAtLeast(3840) * 2
        )
        return startRecordLoop(rec)
    }

    private fun startRecordLoop(rec: AudioRecord): Boolean {
        if (rec.state != AudioRecord.STATE_INITIALIZED) {
            rec.release()
            return false
        }
        record = rec
        running.set(true)
        rec.startRecording()
        val chunkBytes = (sampleRateHz / 50) * channels * 2 // 20 ms PCM16
        thread = Thread({
            val buf = ByteArray(chunkBytes)
            while (running.get()) {
                val n = rec.read(buf, 0, buf.size)
                if (n > 0) {
                    val tsUs = SystemClock.elapsedRealtimeNanos() / 1000L
                    onAudioChunk(
                        CapturedAudioChunk(
                            pcmBytes = buf.copyOf(n),
                            monotonicTimestampUs = tsUs,
                            sequenceNumber = seq.incrementAndGet(),
                            sampleRateHz = sampleRateHz,
                            channels = channels
                        )
                    )
                }
            }
        }, "LightCam-AudioCapture").apply { start() }
        return true
    }

    fun stop() {
        running.set(false)
        try { record?.stop() } catch (_: Exception) {}
        thread?.join(500)
        thread = null
        try { record?.release() } catch (_: Exception) {}
        record = null
    }
}
