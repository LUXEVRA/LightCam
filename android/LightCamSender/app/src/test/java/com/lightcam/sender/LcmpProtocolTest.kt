package com.lightcam.sender

import com.lightcam.sender.protocol.LcmpProtocol
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class LcmpProtocolTest {

    @Test
    fun serializePacketMatchesLcmpV1HeaderLayout() {
        val payload = byteArrayOf(0x00, 0x00, 0x00, 0x01, 0x65)
        val wire = LcmpProtocol.serializePacket(
            type = LcmpProtocol.TYPE_VIDEO,
            flags = LcmpProtocol.FLAG_KEYFRAME or LcmpProtocol.FLAG_HAS_CHECKSUM or LcmpProtocol.FLAG_COLOR_BT709,
            streamId = 1,
            sequenceNumber = 42L,
            monotonicTimestampUs = 123456L,
            codec = LcmpProtocol.CODEC_H264,
            orientation = 0,
            frameWidth = 2560,
            frameHeight = 1440,
            payload = payload
        )

        assertEquals(48 + payload.size, wire.size)
        val bb = ByteBuffer.wrap(wire).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(LcmpProtocol.MAGIC_LCMP, bb.int)
        assertEquals(LcmpProtocol.VERSION_V1, bb.short)
        assertEquals(LcmpProtocol.TYPE_VIDEO, bb.short)
        assertEquals(LcmpProtocol.HEADER_SIZE_V1, bb.short)
        bb.short // flags
        assertEquals(payload.size, bb.int)
        assertEquals(1, bb.int)
        assertEquals(42L, bb.long)
        assertEquals(123456L, bb.long)
        // Cross-language golden-vector byte prefix matching C++ test_lcmp_golden_vectors.cpp
        assertEquals(0x50.toByte(), wire[0])
        assertEquals(0x4D.toByte(), wire[1])
        assertEquals(0x43.toByte(), wire[2])
        assertEquals(0x4C.toByte(), wire[3])
        assertEquals(0x15.toByte(), wire[10])
        assertEquals(0x2A.toByte(), wire[20])
    }

    @Test
    fun serializeStreamConfigV11ContainsMagicAndVersion() {
        val cfg = LcmpProtocol.StreamConfigV11(
            deviceId = "Samsung-M17-5G",
            videoCodec = LcmpProtocol.CODEC_H264,
            physicalWidth = 1080,
            physicalHeight = 2340,
            encodedWidth = 1920,
            encodedHeight = 1080,
            fps = 60,
            bitrateBps = 16_000_000L,
            codecInitData = byteArrayOf(0x00, 0x00, 0x00, 0x01, 0x67)
        )
        val bytes = LcmpProtocol.serializeStreamConfigV11(cfg)
        val bb = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(LcmpProtocol.MAGIC_LCSC, bb.int)
        assertEquals(LcmpProtocol.STREAM_CONFIG_V11, bb.short)
        assertTrue(bytes.size > 70)
    }
}
