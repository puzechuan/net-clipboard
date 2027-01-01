package uts.sdk.modules.utsClipboardCapture

import android.content.Context
import android.util.Log
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

// 原生登录状态心跳：常驻前台服务存活时每小时向 /api/heartbeat 上报一次。
// 服务端据此刷新「最近登录时间」并把会话有效期顺延 7 天；
// 连续 7 天没有上报过的会话会失效（注销该设备登录状态）。
object SessionHeartbeat {
	private const val TAG = "ZetaiHeartbeat"
	private const val INTERVAL_MS = 60 * 60 * 1000L
	private const val CONNECT_TIMEOUT_MS = 10000
	private const val READ_TIMEOUT_MS = 10000

	private val executor = Executors.newSingleThreadExecutor()

	// 由常驻服务每 4 秒轮询时顺带调用；未满 1 小时直接返回，不产生网络请求
	fun maybeReport(ctx: Context) {
		val app = ctx.applicationContext
		val cfg = CaptureStore.getSyncConfig(app)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) return
		val now = System.currentTimeMillis()
		if (now - CaptureStore.getHeartbeatAt(app) < INTERVAL_MS) return
		try {
			executor.execute {
				try {
					if (report(app, cfg)) {
						CaptureStore.setHeartbeatAt(app, System.currentTimeMillis())
					}
				} catch (e: Exception) {
					Log.w(TAG, "heartbeat failed: " + e.message)
				}
			}
		} catch (e: Exception) {
			Log.w(TAG, "schedule failed: " + e.message)
		}
	}

	private fun report(ctx: Context, cfg: CaptureStore.SyncConfig): Boolean {
		val url = cfg.server.trimEnd('/') + "/api/heartbeat"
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
			conn.outputStream.use { it.write("{}".toByteArray(Charsets.UTF_8)) }
			val code = conn.responseCode
			if (code in 200..299) {
				Log.i(TAG, "heartbeat ok")
				true
			} else {
				Log.w(TAG, "heartbeat rejected: HTTP " + code)
				try {
					conn.errorStream?.close()
				} catch (e: Exception) {
				}
				false
			}
		} catch (e: Exception) {
			Log.w(TAG, "heartbeat request failed: " + e.message)
			false
		} finally {
			try {
				conn?.disconnect()
			} catch (e: Exception) {
			}
		}
	}
}
