package com.nexus.sovereign

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Color
import android.net.Uri
import android.net.http.SslError
import android.os.Build
import android.os.Bundle
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.webkit.PermissionRequest
import android.webkit.SslErrorHandler
import android.webkit.WebChromeClient
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import java.io.ByteArrayInputStream
import java.security.cert.CertificateFactory
import java.security.cert.X509Certificate

class MainActivity : Activity() {
  companion object {
    private const val REQ_RECORD_AUDIO = 4041
    init {
      System.loadLibrary("nexus_native")
    }
  }

  private external fun nativeProbeNexusEndpoint(host: String, port: Int, timeoutMs: Int): Boolean
  private external fun nativeVerifyCertPinSha256(certDerBytes: ByteArray, expectedPinHex: String): Boolean
  private external fun nativeValidatePinFormat(pin: String): Boolean
  private external fun nativeGetRuntimeTelemetry(): String

  private lateinit var webView: WebView
  private val serverUrl: String get() = BuildConfig.NEXUS_SERVER_URL
  private val expectedCertPinSha256: String get() = BuildConfig.NEXUS_CERT_PIN_SHA256

  @SuppressLint("SetJavaScriptEnabled")
  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    enableEdgeToEdgeImmersive()

    webView = WebView(this).apply {
      setBackgroundColor(Color.BLACK)
      setLayerType(View.LAYER_TYPE_HARDWARE, null)
      settings.javaScriptEnabled = true
      settings.domStorageEnabled = true
      settings.mediaPlaybackRequiresUserGesture = false
      settings.mixedContentMode = WebSettings.MIXED_CONTENT_NEVER_ALLOW
    }
    setContentView(webView)

    val sovereignOrigin = Uri.parse(serverUrl)

    webView.webChromeClient = object : WebChromeClient() {
      override fun onPermissionRequest(request: PermissionRequest) {
        val origin = request.origin
        val isSameHost = origin?.host.equals(sovereignOrigin.host, ignoreCase = true)
        val wantsAudio = request.resources.contains(PermissionRequest.RESOURCE_AUDIO_CAPTURE)
        if (isSameHost && wantsAudio) {
          request.grant(arrayOf(PermissionRequest.RESOURCE_AUDIO_CAPTURE))
        } else {
          request.deny()
        }
      }
    }

    webView.webViewClient = object : WebViewClient() {
      override fun onReceivedSslError(view: WebView, handler: SslErrorHandler, error: SslError) {
        val derBytes = extractDerCertificate(error)
        val pinOk = derBytes != null &&
            expectedCertPinSha256.length == 64 &&
            nativeVerifyCertPinSha256(derBytes, expectedCertPinSha256)
        if (pinOk) {
          handler.proceed()
        } else {
          // Reject any unpinned or mismatched certificate strictly
          handler.cancel()
        }
      }
    }

    if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
      requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), REQ_RECORD_AUDIO)
    } else {
      loadSovereignViewport()
    }
  }

  override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
    super.onRequestPermissionsResult(requestCode, permissions, grantResults)
    if (requestCode == REQ_RECORD_AUDIO) {
      loadSovereignViewport()
    }
  }

  private fun loadSovereignViewport() {
    val parsed = Uri.parse(serverUrl)
    val host = parsed.host ?: "127.0.0.1"
    val port = if (parsed.port > 0) parsed.port else 3443
    Thread {
      val reachable = nativeProbeNexusEndpoint(host, port, 2500)
      val telemetry = nativeGetRuntimeTelemetry()
      runOnUiThread {
        if (reachable || telemetry.isNotEmpty()) {
          webView.loadUrl(serverUrl)
        }
      }
    }.start()
  }

  private fun extractDerCertificate(error: SslError): ByteArray? {
    return try {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        error.certificate.x509Certificate?.encoded
      } else {
        val bundle = android.net.http.SslCertificate.saveState(error.certificate)
        val raw = bundle.getByteArray("x509-certificate") ?: return null
        val cf = CertificateFactory.getInstance("X.509")
        val cert = cf.generateCertificate(ByteArrayInputStream(raw)) as X509Certificate
        cert.encoded
      }
    } catch (_: Exception) {
      null
    }
  }

  private fun enableEdgeToEdgeImmersive() {
    window.statusBarColor = Color.TRANSPARENT
    window.navigationBarColor = Color.TRANSPARENT
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
      window.setDecorFitsSystemWindows(false)
      window.insetsController?.let { controller ->
        controller.hide(WindowInsets.Type.statusBars() or WindowInsets.Type.navigationBars())
        controller.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
      }
    }
  }
}
