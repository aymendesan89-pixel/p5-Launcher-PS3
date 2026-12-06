package com.p5launcher.translator

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import com.google.mlkit.vision.common.InputImage
import com.google.mlkit.vision.text.TextRecognition
import com.google.mlkit.vision.text.latin.TextRecognizerOptions
import java.io.BufferedWriter
import java.io.OutputStreamWriter
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

class MainActivity : ComponentActivity() {
    private lateinit var previewView: PreviewView
    private lateinit var ipInput: EditText
    private lateinit var status: TextView
    private lateinit var lastText: TextView
    private lateinit var cameraExecutor: ExecutorService
    private lateinit var networkExecutor: ExecutorService
    private val recognizer by lazy { TextRecognition.getClient(TextRecognizerOptions.DEFAULT_OPTIONS) }
    private val connecting = AtomicBoolean(false)
    @Volatile private var socket: Socket? = null
    @Volatile private var writer: BufferedWriter? = null
    @Volatile private var lastSent = ""
    @Volatile private var lastSentAt = 0L
    @Volatile private var cameraStarted = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        cameraExecutor = Executors.newSingleThreadExecutor()
        networkExecutor = Executors.newSingleThreadExecutor()

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(20, 20, 20, 12)
        }
        val heading = TextView(this).apply {
            text = "PS3 GAME TRANSLATOR"
            textSize = 22f
        }
        ipInput = EditText(this).apply {
            hint = "PS3 IP address (example: 192.168.1.20)"
            singleLine = true
            setText("")
        }
        val connectButton = Button(this).apply { text = "Connect to PS3" }
        status = TextView(this).apply { text = "Enter the PS3 IP. Both devices must use the same Wi-Fi." }
        previewView = PreviewView(this).apply {
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f
            )
        }
        lastText = TextView(this).apply {
            text = "Recognized text will appear here."
            textSize = 16f
        }
        root.addView(heading)
        root.addView(ipInput)
        root.addView(connectButton)
        root.addView(status)
        root.addView(previewView)
        root.addView(lastText)
        setContentView(root)

        connectButton.setOnClickListener {
            if (socket?.isConnected == true && socket?.isClosed == false) {
                disconnectFromPs3()
                connectButton.text = "Connect to PS3"
            } else {
                connectToPs3(ipInput.text.toString().trim())
                connectButton.text = "Disconnect"
            }
        }

        if (hasCameraPermission()) startCamera()
        else ActivityCompat.requestPermissions(this, arrayOf(Manifest.permission.CAMERA), CAMERA_REQUEST)
    }

    private fun hasCameraPermission() =
        ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == CAMERA_REQUEST && grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) startCamera()
        else status.text = "Camera permission is required for OCR."
    }

    private fun startCamera() {
        if (cameraStarted) return
        cameraStarted = true
        val providerFuture = ProcessCameraProvider.getInstance(this)
        providerFuture.addListener({
            val provider = providerFuture.get()
            val preview = Preview.Builder().build().also { it.setSurfaceProvider(previewView.surfaceProvider) }
            val analysis = ImageAnalysis.Builder()
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build()
            analysis.setAnalyzer(cameraExecutor) { proxy ->
                val mediaImage = proxy.image
                if (mediaImage == null) {
                    proxy.close()
                } else {
                    val image = InputImage.fromMediaImage(mediaImage, proxy.imageInfo.rotationDegrees)
                    recognizer.process(image)
                        .addOnSuccessListener { result ->
                            val text = result.text.trim()
                            if (text.isNotEmpty()) onRecognizedText(text)
                        }
                        .addOnFailureListener { error ->
                            runOnUiThread { status.text = "OCR error: ${error.localizedMessage ?: "unknown"}" }
                        }
                        .addOnCompleteListener { proxy.close() }
                }
            }
            try {
                provider.unbindAll()
                provider.bindToLifecycle(this, CameraSelector.DEFAULT_BACK_CAMERA, preview, analysis)
                status.text = "Camera ready. Connect to the PS3 to send recognized text."
            } catch (e: Exception) {
                status.text = "Camera start failed: ${e.localizedMessage}"
                cameraStarted = false
            }
        }, ContextCompat.getMainExecutor(this))
    }

    private fun onRecognizedText(text: String) {
        runOnUiThread { lastText.text = text }
        val now = System.currentTimeMillis()
        // Avoid flooding the PS3 with the same subtitle on every camera frame.
        if (text == lastSent && now - lastSentAt < 2500L) return
        if (text == lastSent) return
        lastSent = text
        lastSentAt = now
        networkExecutor.execute {
            try {
                val out = writer
                if (out != null && socket?.isConnected == true && socket?.isClosed == false) {
                    synchronized(out) {
                        out.write(text.replace("\n", " "))
                        out.write("\n")
                        out.flush()
                    }
                    runOnUiThread { status.text = "Text sent to PS3." }
                }
            } catch (e: Exception) {
                runOnUiThread { status.text = "Send failed: ${e.localizedMessage}" }
                disconnectFromPs3()
            }
        }
    }

    private fun connectToPs3(host: String) {
        if (host.isBlank()) {
            status.text = "Enter the PS3 IP address first."
            return
        }
        if (!connecting.compareAndSet(false, true)) return
        status.text = "Connecting to ${host}:45454 ..."
        networkExecutor.execute {
            try {
                val newSocket = Socket()
                newSocket.connect(InetSocketAddress(host, 45454), 5000)
                newSocket.tcpNoDelay = true
                socket = newSocket
                writer = BufferedWriter(OutputStreamWriter(newSocket.getOutputStream(), Charsets.UTF_8))
                runOnUiThread { status.text = "Connected. Point the camera at game text." }
            } catch (e: Exception) {
                runOnUiThread { status.text = "Connection failed: ${e.localizedMessage}" }
                disconnectFromPs3()
            } finally {
                connecting.set(false)
            }
        }
    }

    private fun disconnectFromPs3() {
        try { writer?.close() } catch (_: Exception) {}
        try { socket?.close() } catch (_: Exception) {}
        writer = null
        socket = null
        lastSent = ""
        runOnUiThread { status.text = "Disconnected from PS3." }
    }

    override fun onDestroy() {
        disconnectFromPs3()
        cameraExecutor.shutdown()
        networkExecutor.shutdown()
        recognizer.close()
        super.onDestroy()
    }

    companion object {
        private const val CAMERA_REQUEST = 41
    }
}
