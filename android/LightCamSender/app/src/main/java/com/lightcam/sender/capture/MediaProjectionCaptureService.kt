package com.lightcam.sender.capture

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.MediaFormat
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.lightcam.sender.audio.AndroidAudioCapture
import com.lightcam.sender.capabilities.DeviceCapabilityProbe
import com.lightcam.sender.encoder.EncoderConfig
import com.lightcam.sender.encoder.SurfaceVideoEncoder
import com.lightcam.sender.protocol.LcmpProtocol
import com.lightcam.sender.transport.SenderTransportClient
import java.util.concurrent.atomic.AtomicLong

/**
 * Android 14+ compliant foreground service owning MediaProjection, VirtualDisplay,
 * SurfaceVideoEncoder, optional AndroidAudioCapture, LCMP v1.1 StreamConfig/Ack
 * readiness gating, and clean teardown.
 */
class MediaProjectionCaptureService : Service() {

    private var mediaProjection: MediaProjection? = null
    private var virtualDisplay: VirtualDisplay? = null
    private var encoder: SurfaceVideoEncoder? = null
    private var audioCapture: AndroidAudioCapture? = null
    private var transport: SenderTransportClient? = null
    private val mainHandler = Handler(Looper.getMainLooper())
    private var activeConfig = EncoderConfig()
    private var audioEnabled = false

    @Volatile private var receiverReady = false
    @Volatile private var streamConfigAcked = false
    @Volatile private var cachedStreamConfigWire: ByteArray? = null
    private val preHandshakeDrops = AtomicLong(0L)

    private val projectionCallback = object : MediaProjection.Callback() {
        override fun onStop() {
            stopCaptureGracefully()
            stopSelf()
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopCaptureGracefully()
            stopSelf()
            return START_NOT_STICKY
        }

        val wantAudio = intent?.getBooleanExtra(EXTRA_AUDIO_ENABLED, false) ?: false
        val hasAudioPerm = ContextCompat.checkSelfPermission(
            this, Manifest.permission.RECORD_AUDIO
        ) == PackageManager.PERMISSION_GRANTED
        audioEnabled = wantAudio && hasAudioPerm

        startForegroundNotification(includeMicrophone = audioEnabled)

        val resultCode = intent?.getIntExtra(EXTRA_RESULT_CODE, -1) ?: -1
        val resultData: Intent? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent?.getParcelableExtra(EXTRA_RESULT_DATA, Intent::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent?.getParcelableExtra(EXTRA_RESULT_DATA)
        }

        if (resultCode == -1 || resultData == null) {
            stopSelf()
            return START_NOT_STICKY
        }

        val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
        val projection = mpm.getMediaProjection(resultCode, resultData)
        if (projection == null) {
            stopSelf()
            return START_NOT_STICKY
        }

        projection.registerCallback(projectionCallback, mainHandler)
        mediaProjection = projection

        val deviceCaps = DeviceCapabilityProbe.probe(this)
        val width = intent?.getIntExtra(EXTRA_WIDTH, 1920) ?: 1920
        val height = intent?.getIntExtra(EXTRA_HEIGHT, 1080) ?: 1080
        val fps = intent?.getIntExtra(EXTRA_FPS, 60) ?: 60
        val bitrate = intent?.getIntExtra(EXTRA_BITRATE, 16_000_000) ?: 16_000_000
        val mime = intent?.getStringExtra(EXTRA_MIME) ?: MediaFormat.MIMETYPE_VIDEO_AVC

        activeConfig = EncoderConfig(
            mimeType = mime,
            width = width,
            height = height,
            fps = fps,
            bitrateBps = bitrate
        )

        val client = SenderTransportClient(
            onControlBitrate = { newBps -> encoder?.updateBitrate(newBps) },
            onControlKeyframe = { encoder?.requestKeyFrame() },
            onControlStop = { mainHandler.post { stopCaptureGracefully(); stopSelf() } },
            onReceiverReady = {
                receiverReady = true
                cachedStreamConfigWire?.let { wire -> transport?.sendWireBytes(wire) }
            },
            onStreamConfigAck = {
                streamConfigAcked = true
                encoder?.requestKeyFrame()
                if (audioEnabled) {
                    startAudioCaptureIfPermitted()
                }
            },
            onClientDisconnected = {
                receiverReady = false
                streamConfigAcked = false
                audioCapture?.stop()
                audioCapture = null
            }
        )
        client.startAdbLocalListener()
        transport = client

        val enc = SurfaceVideoEncoder(
            onEncodedPacket = { frame ->
                if (frame.isCodecConfig) {
                    val sc = LcmpProtocol.StreamConfigV11(
                        deviceId = "${deviceCaps.manufacturer}-${deviceCaps.model}",
                        videoCodec = SurfaceVideoEncoder.mimeToLcmpCodec(activeConfig.mimeType),
                        audioCodec = if (audioEnabled) LcmpProtocol.CODEC_PCM else LcmpProtocol.CODEC_UNKNOWN,
                        physicalWidth = deviceCaps.physicalWidth,
                        physicalHeight = deviceCaps.physicalHeight,
                        encodedWidth = activeConfig.width,
                        encodedHeight = activeConfig.height,
                        fps = activeConfig.fps,
                        bitrateBps = activeConfig.bitrateBps.toLong(),
                        colorSpace = if (activeConfig.colorStandard == MediaFormat.COLOR_STANDARD_BT709) 1 else 0,
                        colorRange = if (activeConfig.colorRange == MediaFormat.COLOR_RANGE_FULL) 1 else 0,
                        orientation = if (activeConfig.height > activeConfig.width) 1 else 0,
                        frameDurationUs = if (activeConfig.fps > 0) 1_000_000L / activeConfig.fps else 16_667L,
                        audioSampleRateHz = if (audioEnabled) 48_000 else 0,
                        audioChannels = if (audioEnabled) 2 else 0,
                        audioFrameDurationUs = if (audioEnabled) 20_000 else 0,
                        codecInitData = frame.bytes
                    )
                    val scBytes = LcmpProtocol.serializeStreamConfigV11(sc)
                    val scWire = LcmpProtocol.serializePacket(
                        type = LcmpProtocol.TYPE_STREAM_CONFIG,
                        flags = LcmpProtocol.FLAG_HAS_CHECKSUM,
                        streamId = 0,
                        sequenceNumber = 1L,
                        monotonicTimestampUs = frame.monotonicTimestampUs,
                        codec = SurfaceVideoEncoder.mimeToLcmpCodec(activeConfig.mimeType),
                        orientation = sc.orientation,
                        frameWidth = activeConfig.width,
                        frameHeight = activeConfig.height,
                        payload = scBytes
                    )
                    cachedStreamConfigWire = scWire
                    if (receiverReady || client.isClientConnected()) {
                        client.sendWireBytes(scWire)
                    }
                    return@SurfaceVideoEncoder
                }

                // Gate video transmission on receiver StreamConfigAck handshake.
                if (!streamConfigAcked) {
                    preHandshakeDrops.incrementAndGet()
                    return@SurfaceVideoEncoder
                }

                var pktFlags = LcmpProtocol.FLAG_HAS_CHECKSUM or LcmpProtocol.FLAG_COLOR_BT709
                if (frame.isKeyframe) pktFlags = pktFlags or LcmpProtocol.FLAG_KEYFRAME
                if (activeConfig.colorRange == MediaFormat.COLOR_RANGE_FULL) {
                    pktFlags = pktFlags or LcmpProtocol.FLAG_COLOR_FULL_RANGE
                }

                val wire = LcmpProtocol.serializePacket(
                    type = LcmpProtocol.TYPE_VIDEO,
                    flags = pktFlags,
                    streamId = 1,
                    sequenceNumber = frame.sequenceNumber,
                    monotonicTimestampUs = frame.monotonicTimestampUs,
                    codec = SurfaceVideoEncoder.mimeToLcmpCodec(activeConfig.mimeType),
                    orientation = if (frame.height > frame.width) 1 else 0,
                    frameWidth = frame.width,
                    frameHeight = frame.height,
                    payload = frame.bytes
                )
                client.sendWireBytes(wire)
            },
            onError = { /* Reported to diagnostics channel */ }
        )

        val surface = enc.start(activeConfig)
        encoder = enc
        virtualDisplay = projection.createVirtualDisplay(
            "LightCamVirtualDisplay",
            activeConfig.width,
            activeConfig.height,
            resources.displayMetrics.densityDpi,
            DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
            surface,
            null,
            mainHandler
        )

        return START_NOT_STICKY
    }

    private fun startAudioCaptureIfPermitted() {
        if (audioCapture != null) return
        val proj = mediaProjection ?: return
        val client = transport ?: return
        val cap = AndroidAudioCapture(
            sampleRateHz = 48_000,
            channels = 2,
            onAudioChunk = { chunk ->
                if (!streamConfigAcked) return@AndroidAudioCapture
                val wire = LcmpProtocol.serializePacket(
                    type = LcmpProtocol.TYPE_AUDIO,
                    flags = LcmpProtocol.FLAG_HAS_CHECKSUM,
                    streamId = 2,
                    sequenceNumber = chunk.sequenceNumber,
                    monotonicTimestampUs = chunk.monotonicTimestampUs,
                    codec = LcmpProtocol.CODEC_PCM,
                    orientation = 0,
                    frameWidth = 0,
                    frameHeight = 0,
                    payload = chunk.pcmBytes
                )
                client.sendWireBytes(wire)
            }
        )
        val started = cap.startPlaybackCapture(proj) || cap.startMicrophoneCapture()
        if (started) {
            audioCapture = cap
        }
    }

    fun handleOrientationOrResolutionChange(newWidth: Int, newHeight: Int) {
        val enc = encoder ?: return
        val vd = virtualDisplay ?: return
        activeConfig = activeConfig.copy(width = newWidth, height = newHeight)
        streamConfigAcked = false
        cachedStreamConfigWire = null
        val newSurface = enc.reconfigure(activeConfig)
        vd.resize(newWidth, newHeight, resources.displayMetrics.densityDpi)
        vd.surface = newSurface
    }

    override fun onDestroy() {
        stopCaptureGracefully()
        super.onDestroy()
    }

    private fun stopCaptureGracefully() {
        audioCapture?.stop()
        audioCapture = null
        virtualDisplay?.release()
        virtualDisplay = null
        encoder?.stop()
        encoder = null
        mediaProjection?.unregisterCallback(projectionCallback)
        mediaProjection?.stop()
        mediaProjection = null
        transport?.shutdown()
        transport = null
        receiverReady = false
        streamConfigAcked = false
        cachedStreamConfigWire = null
    }

    private fun startForegroundNotification(includeMicrophone: Boolean) {
        val channelId = "lightcam_capture_channel"
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val channel = NotificationChannel(
            channelId,
            "LightCam Screen Capture",
            NotificationManager.IMPORTANCE_LOW
        )
        nm.createNotificationChannel(channel)

        val notification: Notification = NotificationCompat.Builder(this, channelId)
            .setContentTitle("LightCam Active")
            .setContentText("Mirroring Android screen to LightCam Desktop")
            .setSmallIcon(android.R.drawable.ic_menu_camera)
            .setOngoing(true)
            .build()

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && includeMicrophone) {
            startForeground(
                NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
            )
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION)
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    companion object {
        const val ACTION_STOP = "com.lightcam.sender.ACTION_STOP"
        const val EXTRA_RESULT_CODE = "result_code"
        const val EXTRA_RESULT_DATA = "result_data"
        const val EXTRA_WIDTH = "width"
        const val EXTRA_HEIGHT = "height"
        const val EXTRA_FPS = "fps"
        const val EXTRA_BITRATE = "bitrate"
        const val EXTRA_MIME = "mime"
        const val EXTRA_AUDIO_ENABLED = "audio_enabled"
        private const val NOTIFICATION_ID = 4101
    }
}
