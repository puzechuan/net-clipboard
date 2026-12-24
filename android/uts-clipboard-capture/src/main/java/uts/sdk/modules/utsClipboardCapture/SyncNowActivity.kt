package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.ClipboardManager
import android.content.Context
import android.graphics.Color
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.View
import android.widget.Toast
import java.util.concurrent.Executors

// 控制中心同步按钮的落地页：透明 Activity 让进程短暂回到前台，
// 保证能读取当前剪贴板，并把其他设备的内容写入本机剪贴板（后台写入会被 ColorOS 等系统拦截）。
class SyncNowActivity : Activity() {
	private val executor = Executors.newSingleThreadExecutor()
	private val mainHandler = Handler(Looper.getMainLooper())
	private var started = false
	private var currentToast: Toast? = null

	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
		// 放一个透明占位 View：ColorOS 的 TransparentWindowDetector 会把空窗口提前关闭，
		// 从桌面快捷方式冷启动时会导致同步还没跑完 Activity 就被系统 CLOSE。
		setContentView(View(this).apply { setBackgroundColor(Color.TRANSPARENT) })
	}

	// 拿到窗口焦点后确保能读取剪贴板（Android 10+ 仅前台/输入法可读）
	override fun onWindowFocusChanged(hasFocus: Boolean) {
		super.onWindowFocusChanged(hasFocus)
		if (hasFocus) startSync()
	}

	// 兜底：不依赖焦点回调，进入前台后极短延迟即开始同步，
	// 避免桌面快捷方式过渡动画期间被系统提前结束（150ms 通常已拿到窗口焦点）
	override fun onResume() {
		super.onResume()
		mainHandler.postDelayed({ startSync() }, 150)
	}

	private fun startSync() {
		if (started) return
		started = true
		Log.i(TAG, "startSync hasFocus=" + hasWindowFocus())
		val app = applicationContext
		val cfg = CaptureStore.getSyncConfig(app)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) {
			toast(getString(R.string.zetai_tile_need_login))
			mainHandler.postDelayed({ finish() }, 600)
			return
		}
		toast(getString(R.string.zetai_tile_syncing))
		// 当前系统剪贴板内容入队（跳过本 App 刚写回的内容，避免回环）
		val clipText = readClipboardText()
		Log.i(TAG, "clipboard read len=" + clipText.length)
		if (clipText.isNotEmpty() && clipText.length <= cfg.maxLength) {
			CaptureStore.enqueueManual(app, clipText)
		}
		executor.execute {
			val uploadOk = BackgroundUploader.flushSync(app)
			val remoteOk = RemoteClipboardSyncer.syncNow(app)
			Log.i(TAG, "sync done uploadOk=" + uploadOk + " remoteOk=" + remoteOk)
			mainHandler.post {
				if (!isFinishing && !isDestroyed) {
					toast(getString(if (uploadOk && remoteOk) R.string.zetai_tile_done else R.string.zetai_tile_failed))
					mainHandler.postDelayed({ finish() }, 600)
				}
			}
		}
	}

	private fun readClipboardText(): String {
		return try {
			val cm = getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return ""
			val clip = cm.primaryClip ?: return ""
			if (clip.itemCount <= 0) return ""
			val text = clip.getItemAt(0)?.coerceToText(this)?.toString() ?: return ""
			text.trim()
		} catch (e: Exception) {
			""
		}
	}

	private fun toast(msg: String) {
		try {
			currentToast?.cancel()
			currentToast = Toast.makeText(applicationContext, msg, Toast.LENGTH_SHORT)
			currentToast?.show()
		} catch (e: Exception) {
		}
	}

	override fun onDestroy() {
		started = true
		mainHandler.removeCallbacksAndMessages(null)
		currentToast?.cancel()
		executor.shutdownNow()
		super.onDestroy()
	}

	companion object {
		private const val TAG = "ZetaiTileSync"
	}
}
