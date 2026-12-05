package com.lightcam.sender

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.MediaFormat
import android.media.projection.MediaProjectionManager
import android.os.Bundle
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.Spinner
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import com.lightcam.sender.capabilities.AndroidDeviceCapabilityReport
import com.lightcam.sender.capabilities.DeviceCapabilityProbe
import com.lightcam.sender.capture.MediaProjectionCaptureService

data class SelectablePreset(
    val label: String,
    val width: Int,
    val height: Int,
    val fps: Int,
    val bitrateBps: Int,
    val mimeType: String
)

class MainActivity : AppCompatActivity() {

    private lateinit var statusView: TextView
    private lateinit var presetSpinner: Spinner
    private lateinit var audioCheckBox: CheckBox
    private var presets: List<SelectablePreset> = emptyList()

    private val audioPermissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (!granted) {
            audioCheckBox.isChecked = false
            statusView.text = "Status: Audio permission denied; continuing with video-only capture."
        }
        launchScreenCaptureConsent()
    }

    private val projectionLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        if (result.resultCode == Activity.RESULT_OK && result.data != null) {
            val chosen = presets.getOrNull(presetSpinner.selectedItemPosition)
                ?: SelectablePreset("1080p30 H.264", 1920, 1080, 30, 10_000_000, MediaFormat.MIMETYPE_VIDEO_AVC)
            val svcIntent = Intent(this, MediaProjectionCaptureService::class.java).apply {
                putExtra(MediaProjectionCaptureService.EXTRA_RESULT_CODE, result.resultCode)
                putExtra(MediaProjectionCaptureService.EXTRA_RESULT_DATA, result.data)
                putExtra(MediaProjectionCaptureService.EXTRA_WIDTH, chosen.width)
                putExtra(MediaProjectionCaptureService.EXTRA_HEIGHT, chosen.height)
                putExtra(MediaProjectionCaptureService.EXTRA_FPS, chosen.fps)
                putExtra(MediaProjectionCaptureService.EXTRA_BITRATE, chosen.bitrateBps)
                putExtra(MediaProjectionCaptureService.EXTRA_MIME, chosen.mimeType)
                putExtra(MediaProjectionCaptureService.EXTRA_AUDIO_ENABLED, audioCheckBox.isChecked)
            }
            ContextCompat.startForegroundService(this, svcIntent)
            val audioNote = if (audioCheckBox.isChecked) " + Audio" else " (Video Only)"
            statusView.text = "Status: Capturing ${chosen.label}$audioNote — waiting for Windows receiver handshake."
        } else {
            statusView.text = "Status: Screen capture permission denied by user."
        }
    }

    private fun launchScreenCaptureConsent() {
        val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
        projectionLauncher.launch(mpm.createScreenCaptureIntent())
    }

    private fun buildCapabilityAwarePresets(caps: AndroidDeviceCapabilityReport): List<SelectablePreset> {
        val list = mutableListOf<SelectablePreset>()
        val hwH264 = caps.encoders.firstOrNull { it.mimeType == MediaFormat.MIMETYPE_VIDEO_AVC && it.isHardwareAccelerated }
        val hwHevc = caps.encoders.firstOrNull { it.mimeType == MediaFormat.MIMETYPE_VIDEO_HEVC && it.isHardwareAccelerated }
        val primary = hwH264 ?: caps.encoders.firstOrNull()

        fun addIfSupported(name: String, w: Int, h: Int, fps: Int, bps: Int, mime: String, maxFps: Int) {
            if (maxFps >= fps) {
                val tag = if (caps.isUpscaledTarget(w, h)) " [Upscaled]" else ""
                list += SelectablePreset("$name$tag", w, h, fps, bps, mime)
            }
        }

        if (primary != null) {
            addIfSupported("1080p30 H.264", 1920, 1080, 30, 12_000_000, primary.mimeType, primary.maxFpsAt1080p)
            addIfSupported("1080p60 H.264", 1920, 1080, 60, 20_000_000, primary.mimeType, primary.maxFpsAt1080p)
            addIfSupported("1440p30 QHD H.264", 2560, 1440, 30, 22_000_000, primary.mimeType, primary.maxFpsAt1440p)
            addIfSupported("1440p60 QHD H.264", 2560, 1440, 60, 35_000_000, primary.mimeType, primary.maxFpsAt1440p)
            addIfSupported("4K30 UHD H.264", 3840, 2160, 30, 40_000_000, primary.mimeType, primary.maxFpsAt4k)
            addIfSupported("4K60 UHD H.264", 3840, 2160, 60, 65_000_000, primary.mimeType, primary.maxFpsAt4k)
        }
        if (hwHevc != null) {
            addIfSupported("1440p60 QHD HEVC", 2560, 1440, 60, 26_000_000, hwHevc.mimeType, hwHevc.maxFpsAt1440p)
            addIfSupported("4K60 UHD HEVC", 3840, 2160, 60, 50_000_000, hwHevc.mimeType, hwHevc.maxFpsAt4k)
        }
        if (list.isEmpty()) {
            list += SelectablePreset("1080p30 H.264 (Fallback)", 1920, 1080, 30, 10_000_000, MediaFormat.MIMETYPE_VIDEO_AVC)
        }
        return list
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val caps = DeviceCapabilityProbe.probe(this)
        presets = buildCapabilityAwarePresets(caps)

        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(32, 48, 32, 32)
        }

        statusView = TextView(this).apply {
            text = buildString {
                appendLine("LightCam Android Sender (v1.0.0-rc2)")
                appendLine("Device: ${caps.manufacturer} ${caps.model} (Android ${caps.androidVersion}, API ${caps.apiLevel})")
                appendLine("Physical Display: ${caps.physicalWidth}x${caps.physicalHeight}")
                appendLine("Refresh Rates: ${caps.supportedRefreshRatesHz.joinToString(", ")} Hz")
                appendLine("Detected Encoders: ${caps.encoders.size} (${caps.encoders.count { it.isHardwareAccelerated }} HW)")
            }
        }

        presetSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(
                this@MainActivity,
                android.R.layout.simple_spinner_dropdown_item,
                presets.map { it.label }
            )
        }

        audioCheckBox = CheckBox(this).apply {
            text = "Include Audio Capture (System/Mic — requires RECORD_AUDIO)"
            isChecked = false
        }

        val startBtn = Button(this).apply {
            text = "Start Screen Capture"
            setOnClickListener {
                if (audioCheckBox.isChecked &&
                    ContextCompat.checkSelfPermission(this@MainActivity, Manifest.permission.RECORD_AUDIO)
                    != PackageManager.PERMISSION_GRANTED
                ) {
                    audioPermissionLauncher.launch(Manifest.permission.RECORD_AUDIO)
                } else {
                    launchScreenCaptureConsent()
                }
            }
        }

        val stopBtn = Button(this).apply {
            text = "Stop Capture"
            setOnClickListener {
                val stopIntent = Intent(this@MainActivity, MediaProjectionCaptureService::class.java).apply {
                    action = MediaProjectionCaptureService.ACTION_STOP
                }
                startService(stopIntent)
                statusView.text = "Status: Capture stopped."
            }
        }

        layout.addView(statusView)
        layout.addView(presetSpinner)
        layout.addView(audioCheckBox)
        layout.addView(startBtn)
        layout.addView(stopBtn)
        setContentView(layout)
    }
}
