package com.lightcam.sender.transport

import android.net.LocalServerSocket
import android.net.LocalSocket
import com.lightcam.sender.protocol.LcmpProtocol
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.security.cert.X509Certificate
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * Bidirectional Android transport client (RC2 Hardened):
 * - Bounded outbound queue (ArrayBlockingQueue) + dedicated writer thread so slow USB
 *   transmission NEVER blocks the MediaCodec drain thread.
 * - Explicit backpressure counter when outbound queue is full.
 * - Dedicated reader thread parsing incoming LCMP TYPE_CONTROL commands from Windows:
 *   SetBitrate (1), RequestKeyframe (2), StopStream (3), ReceiverReady (5), StreamConfigAck (6).
 * - Automatic readiness/queue reset on client disconnect/reconnect.
 */
class SenderTransportClient(
    private val abstractSocketName: String = "lightcam_media",
    outboundCapacity: Int = 32,
    private val onControlBitrate: ((Int) -> Unit)? = null,
    private val onControlKeyframe: (() -> Unit)? = null,
    private val onControlStop: (() -> Unit)? = null,
    private val onReceiverReady: (() -> Unit)? = null,
    private val onStreamConfigAck: (() -> Unit)? = null,
    private val onClientDisconnected: (() -> Unit)? = null,
    private val onBackpressureDrop: ((Long) -> Unit)? = null
) {
    private val running = AtomicBoolean(false)
    private val outboundQueue = ArrayBlockingQueue<ByteArray>(outboundCapacity.coerceAtLeast(4))
    private val backpressureDrops = AtomicLong(0L)

    private var serverSocket: LocalServerSocket? = null
    @Volatile private var clientSocket: LocalSocket? = null
    @Volatile private var outStream: OutputStream? = null
    @Volatile private var inStream: InputStream? = null

    private var acceptThread: Thread? = null
    private var writerThread: Thread? = null
    private var readerThread: Thread? = null

    fun isClientConnected(): Boolean = clientSocket != null && outStream != null

    fun startAdbLocalListener() {
        if (!running.compareAndSet(false, true)) return

        writerThread = Thread({ writerLoop() }, "LightCam-AdbWriter").apply { start() }
        acceptThread = Thread({
            while (running.get()) {
                try {
                    val srv = LocalServerSocket(abstractSocketName)
                    serverSocket = srv
                    while (running.get()) {
                        val sock = srv.accept()
                        closeClient()
                        clientSocket = sock
                        outStream = sock.outputStream
                        inStream = sock.inputStream
                        readerThread = Thread({ readerLoop(sock.inputStream) }, "LightCam-AdbReader").apply { start() }
                    }
                } catch (_: IOException) {
                    if (running.get()) {
                        Thread.sleep(500)
                    }
                }
            }
        }, "LightCam-AdbListener").apply { start() }
    }

    /**
     * Non-blocking enqueue onto the bounded outbound queue.
     * Never blocks the MediaCodec drain thread.
     */
    fun sendWireBytes(bytes: ByteArray): Boolean {
        if (!running.get() || !isClientConnected()) return false
        val accepted = outboundQueue.offer(bytes)
        if (!accepted) {
            val drops = backpressureDrops.incrementAndGet()
            onBackpressureDrop?.invoke(drops)
        }
        return accepted
    }

    fun backpressureDropCount(): Long = backpressureDrops.get()

    private fun writerLoop() {
        while (running.get()) {
            val packet = try {
                outboundQueue.poll(100, TimeUnit.MILLISECONDS)
            } catch (_: InterruptedException) {
                break
            } ?: continue

            val os = outStream ?: continue
            try {
                os.write(packet)
            } catch (_: IOException) {
                closeClient()
            }
        }
    }

    private fun readerLoop(ins: InputStream) {
        val header = ByteArray(LcmpProtocol.HEADER_SIZE_V1.toInt())
        while (running.get()) {
            if (!readFully(ins, header)) break
            val bb = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN)
            val magic = bb.int
            val version = bb.short
            val type = bb.short
            bb.short // header_size
            bb.short // flags
            val payloadSize = bb.int
            if (magic != LcmpProtocol.MAGIC_LCMP || version != LcmpProtocol.VERSION_V1 ||
                payloadSize < 0 || payloadSize > 65536) {
                break
            }
            val payload = ByteArray(payloadSize)
            if (payloadSize > 0 && !readFully(ins, payload)) break

            if (type == LcmpProtocol.TYPE_CONTROL && payload.size >= 2) {
                val pb = ByteBuffer.wrap(payload).order(ByteOrder.LITTLE_ENDIAN)
                when (pb.short.toInt()) {
                    LcmpProtocol.CTRL_SET_BITRATE -> if (payload.size >= 6) onControlBitrate?.invoke(pb.int)
                    LcmpProtocol.CTRL_REQUEST_KEYFRAME -> onControlKeyframe?.invoke()
                    LcmpProtocol.CTRL_STOP_STREAM -> onControlStop?.invoke()
                    LcmpProtocol.CTRL_RECEIVER_READY -> onReceiverReady?.invoke()
                    LcmpProtocol.CTRL_STREAM_CONFIG_ACK -> onStreamConfigAck?.invoke()
                }
            }
        }
        closeClient()
    }

    private fun readFully(ins: InputStream, dst: ByteArray): Boolean {
        var off = 0
        while (off < dst.size) {
            val n = try {
                ins.read(dst, off, dst.size - off)
            } catch (_: IOException) {
                return false
            }
            if (n < 0) return false
            off += n
        }
        return true
    }

    fun shutdown() {
        running.set(false)
        outboundQueue.clear()
        closeClient()
        try { serverSocket?.close() } catch (_: IOException) {}
        serverSocket = null
        writerThread?.join(1000)
        acceptThread?.join(1000)
        readerThread?.join(1000)
    }

    private fun closeClient() {
        val hadClient = clientSocket != null || outStream != null
        outboundQueue.clear()
        try { outStream?.close() } catch (_: IOException) {}
        try { inStream?.close() } catch (_: IOException) {}
        try { clientSocket?.close() } catch (_: IOException) {}
        outStream = null
        inStream = null
        clientSocket = null
        if (hadClient) {
            onClientDisconnected?.invoke()
        }
    }

    companion object {
        fun computeSha256Fingerprint(cert: X509Certificate): String {
            val digest = MessageDigest.getInstance("SHA-256").digest(cert.encoded)
            val hex = digest.joinToString("") { "%02X".format(it) }
            return "SHA256:$hex"
        }
    }
}
