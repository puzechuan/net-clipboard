package uts.sdk.modules.utsClipboardCapture

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

// 原生后台直传：Android 10+ 禁止后台进程读取系统剪贴板，
// 但无障碍服务捕获到文本后由本进程直接发 HTTP 请求上传是允许的，
// 因此不需要等用户回到 App 再触发 JS 层上传。
object BackgroundUploader {
	private const val TAG = "ZetaiUpload"
	private const val CONNECT_TIMEOUT_MS = 10000
	private const val READ_TIMEOUT_MS = 15000

	// 单线程串行上传，避免并发重复提交
	private val executor = Executors.newSingleThreadExecutor()
	private val mainHandler = Handler(Looper.getMainLooper())

	fun submit(ctx: Context) {
		val app = ctx.applicationContext
		try {
			executor.execute { uploadAll(app) }
		} catch (e: Exception) {
			Log.w(TAG, "submit failed: " + e.message)
		}
	}

	// 控制中心同步按钮使用：在调用线程等待队列全部上传完，返回是否全部成功
	fun flushSync(ctx: Context): Boolean {
		val app = ctx.applicationContext
		val latch = CountDownLatch(1)
		var ok = false
		try {
			executor.execute {
				try {
					ok = uploadAll(app)
				} finally {
					latch.countDown()
				}
			}
			if (!latch.await(20, TimeUnit.SECONDS)) return false
		} catch (e: Exception) {
			Log.w(TAG, "flushSync failed: " + e.message)
			return false
		}
		return ok
	}

	// 系统分享面板使用：先冲掉队列，再回调该条文本是否已成功出队
	// （false 表示仍在 pending 队列里，等回到 App 后由 JS 兜底重试）
	fun submitAndReport(ctx: Context, text: String, onResult: (Boolean) -> Unit) {
		val app = ctx.applicationContext
		try {
			executor.execute {
				uploadAll(app)
				val ok = !CaptureStore.hasPending(app, text)
				mainHandler.post { onResult(ok) }
			}
		} catch (e: Exception) {
			Log.w(TAG, "submitAndReport failed: " + e.message)
			mainHandler.post { onResult(false) }
		}
	}

	private fun uploadAll(ctx: Context): Boolean {
		val cfg = CaptureStore.getSyncConfig(ctx)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) return false
		val items = CaptureStore.pending(ctx)
		for (text in items) {
			if (text.isEmpty()) {
				CaptureStore.removePending(ctx, text)
				continue
			}
			if (text.length > cfg.maxLength) {
				CaptureStore.removePending(ctx, text)
				continue
			}
			if (uploadOne(ctx, cfg, text)) {
				CaptureStore.removePending(ctx, text)
			} else {
				// 网络异常或服务端拒绝：保留在队列里，等下次触发或回到 App 由 JS 兜底重试
				return false
			}
		}
		return true
	}

	private fun uploadOne(ctx: Context, cfg: CaptureStore.SyncConfig, text: String): Boolean {
		val now = System.currentTimeMillis()
		val rand = (Math.random() * 1_000_000_000L).toLong().toString(36)
		val clientId = now.toString(36) + rand.padStart(6, '0').take(6)
		val url = cfg.server.trimEnd('/') + "/api/clipboard"
		val body = JSONObject().apply {
			put("content", text)
			put("contentType", "text/plain")
			put("source", "phone")
			put("device", cfg.device)
			if (cfg.deviceId.isNotEmpty()) put("deviceId", cfg.deviceId)
			put("clientId", clientId)
		}.toString().toByteArray(Charsets.UTF_8)

		var conn: HttpURLConnection? = null
		return try {
			conn = URL(url).openConnection() as HttpURLConnection
			conn.requestMethod = "POST"
			conn.connectTimeout = CONNECT_TIMEOUT_MS
			conn.readTimeout = READ_TIMEOUT_MS
			conn.doOutput = true
			conn.setRequestProperty("Content-Type", "application/json")
			conn.setRequestProperty("X-Client", "app")
			conn.setRequestProperty("Authorization", "Bearer " + cfg.token)
			conn.outputStream.use { it.write(body) }
			val code = conn.responseCode
			if (code in 200..299) {
				Log.i(TAG, "upload ok len=" + text.length)
				true
			} else {
				Log.w(TAG, "upload rejected: HTTP " + code)
				try {
					conn.errorStream?.close()
				} catch (e: Exception) {
				}
				// 401 会话失效时保留队列，避免静默丢数据
				false
			}
		} catch (e: Exception) {
			Log.w(TAG, "upload failed: " + e.message)
			false
		} finally {
			try {
				conn?.disconnect()
			} catch (e: Exception) {
			}
		}
	}
}
