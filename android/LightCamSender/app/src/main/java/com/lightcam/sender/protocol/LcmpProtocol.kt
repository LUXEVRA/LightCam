package com.lightcam.sender.protocol

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.CRC32

/**
 * Exact Kotlin implementation of LightCam LCMP v1 (48-byte little-endian header)
 * and backward-compatible LCMP v1.1 StreamConfig binary payload matching C++20.
 */
object LcmpProtocol {
    const val MAGIC_LCMP = 0x4C434D50 // "LCMP"
    const val VERSION_V1: Short = 1
    const val HEADER_SIZE_V1: Short = 48

    const val MAGIC_LCSC = 0x4C435343 // "LCSC"
    const val STREAM_CONFIG_V11: Short = 0x0101
    const val MAX_DEVICE_ID_BYTES = 128
    const val MAX_CODEC_INIT_DATA_BYTES = 64 * 1024

    const val TYPE_VIDEO: Short = 1
    const val TYPE_AUDIO: Short = 2
    const val TYPE_CONTROL: Short = 3
    const val TYPE_DEVICE_INFO: Short = 4
    const val TYPE_STREAM_CONFIG: Short = 5
    const val TYPE_DIAGNOSTICS: Short = 6

    const val FLAG_KEYFRAME: Int = 0x0001
    const val FLAG_CODEC_CONFIG: Int = 0x0002
    const val FLAG_HAS_CHECKSUM: Int = 0x0004
    const val FLAG_END_OF_STREAM: Int = 0x0008
    const val FLAG_COLOR_BT709: Int = 0x0010
    const val FLAG_COLOR_FULL_RANGE: Int = 0x0040

    const val CODEC_UNKNOWN: Byte = 0
    const val CODEC_H264: Byte = 1
    const val CODEC_HEVC: Byte = 2
    const val CODEC_AV1: Byte = 3
    const val CODEC_OPUS: Byte = 10
    const val CODEC_AAC: Byte = 11
    const val CODEC_PCM: Byte = 12

    const val CTRL_SET_BITRATE: Int = 1
    const val CTRL_REQUEST_KEYFRAME: Int = 2
    const val CTRL_STOP_STREAM: Int = 3
    const val CTRL_SET_PROFILE: Int = 4
    const val CTRL_RECEIVER_READY: Int = 5
    const val CTRL_STREAM_CONFIG_ACK: Int = 6

    data class StreamConfigV11(
        val deviceId: String,
        val videoCodec: Byte,
        val pixelFormat: Byte = 1, // 1 = NV12
        val colorSpace: Byte = 1,  // 0 = BT.601, 1 = BT.709
        val colorRange: Byte = 0,  // 0 = Limited, 1 = Full
        val orientation: Byte = 0, // 0 = Landscape, 1 = Portrait
        val audioCodec: Byte = CODEC_UNKNOWN,
        val codecProfile: Int = 0,
        val codecLevel: Int = 0,
        val physicalWidth: Int,
        val physicalHeight: Int,
        val encodedWidth: Int,
        val encodedHeight: Int,
        val fps: Int,
        val bitrateBps: Long,
        val timebaseNum: Int = 1,
        val timebaseDen: Int = 1_000_000,
        val frameDurationUs: Long = 16_667L,
        val audioSampleRateHz: Int = 0,
        val audioChannels: Short = 0,
        val audioFrameDurationUs: Int = 0,
        val supportedCapabilities: Int = 0,
        val codecInitData: ByteArray = ByteArray(0)
    )

    fun computeCrc32(data: ByteArray): Int {
        val crc = CRC32()
        crc.update(data)
        return crc.value.toInt()
    }

    fun serializePacket(
        type: Short,
        flags: Int,
        streamId: Int,
        sequenceNumber: Long,
        monotonicTimestampUs: Long,
        codec: Byte,
        orientation: Byte,
        frameWidth: Int,
        frameHeight: Int,
        payload: ByteArray
    ): ByteArray {
        val includeCrc = (flags and FLAG_HAS_CHECKSUM) != 0
        val crc = if (includeCrc) computeCrc32(payload) else 0
        val buf = ByteBuffer.allocate(HEADER_SIZE_V1 + payload.size).order(ByteOrder.LITTLE_ENDIAN)
        buf.putInt(MAGIC_LCMP)
        buf.putShort(VERSION_V1)
        buf.putShort(type)
        buf.putShort(HEADER_SIZE_V1)
        buf.putShort(flags.toShort())
        buf.putInt(payload.size)
        buf.putInt(streamId)
        buf.putLong(sequenceNumber)
        buf.putLong(monotonicTimestampUs)
        buf.put(codec)
        buf.put(orientation)
        buf.putShort(frameWidth.toShort())
        buf.putShort(frameHeight.toShort())
        buf.putShort(0) // reserved
        buf.putInt(crc)
        buf.put(payload)
        return buf.array()
    }

    fun serializeStreamConfigV11(cfg: StreamConfigV11): ByteArray {
        val devBytes = cfg.deviceId.toByteArray(Charsets.UTF_8)
        require(devBytes.isNotEmpty() && devBytes.size <= MAX_DEVICE_ID_BYTES) {
            "deviceId must be 1..128 bytes"
        }
        require(cfg.codecInitData.size <= MAX_CODEC_INIT_DATA_BYTES) {
            "codecInitData exceeds 64 KiB cap"
        }

        val totalSize = 4 + 2 + 2 + devBytes.size + 6 + (4 * 12) + (8 * 2) + 2 + 4 + cfg.codecInitData.size
        val buf = ByteBuffer.allocate(totalSize).order(ByteOrder.LITTLE_ENDIAN)
        buf.putInt(MAGIC_LCSC)
        buf.putShort(STREAM_CONFIG_V11)
        buf.putShort(devBytes.size.toShort())
        buf.put(devBytes)

        buf.put(cfg.videoCodec)
        buf.put(cfg.pixelFormat)
        buf.put(cfg.colorSpace)
        buf.put(cfg.colorRange)
        buf.put(cfg.orientation)
        buf.put(cfg.audioCodec)

        buf.putInt(cfg.codecProfile)
        buf.putInt(cfg.codecLevel)
        buf.putInt(cfg.physicalWidth)
        buf.putInt(cfg.physicalHeight)
        buf.putInt(cfg.encodedWidth)
        buf.putInt(cfg.encodedHeight)
        buf.putInt(cfg.fps)
        buf.putLong(cfg.bitrateBps)
        buf.putInt(cfg.timebaseNum)
        buf.putInt(cfg.timebaseDen)
        buf.putLong(cfg.frameDurationUs)
        buf.putInt(cfg.audioSampleRateHz)
        buf.putShort(cfg.audioChannels)
        buf.putInt(cfg.audioFrameDurationUs)
        buf.putInt(cfg.supportedCapabilities)

        buf.putInt(cfg.codecInitData.size)
        buf.put(cfg.codecInitData)
        return buf.array()
    }
}
