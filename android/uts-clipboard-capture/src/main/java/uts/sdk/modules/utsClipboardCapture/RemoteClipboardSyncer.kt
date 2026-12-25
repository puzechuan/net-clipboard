package uts.sdk.modules.utsClipboardCapture

import android.app.ActivityManager
import android.app.AppOpsManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

// 跨设备自动写入：常驻前台服务定时拉取最新历史，
// 发现「其他设备」的新记录就写入本机系统剪贴板。
// 注意：部分系统（如 ColorOS / Android 16）把 WRITE_CLIPBOARD 的 AppOps 设为 foreground，
// 后台调用 setPrimaryClip 会被静默拒绝（不抛异常）。此时先把内容暂存为 pending：
// - 回到 App 前台时自动补写；
// - 同时发一条可点按的通知，点通知由透明的 RemoteCopyActivity 在前台完成写入。
object RemoteClipboardSyncer {
	private const val TAG = "ZetaiRemote"
	private const val POLL_LIMIT = 50
	private const val CONNECT_TIMEOUT_MS = 8000
	private const val READ_TIMEOUT_MS = 10000
	private const val REMOTE_CHANNEL_ID = "zetai_remote_clip"
	private const val REMOTE_NOTIFY_ID = 20261224
	private const val WRITE_CLIPBOARD_OP = "android:write_clipboard"

	private val executor = Executors.newSingleThreadExecutor()
	private val mainHandler = Handler(Looper.getMainLooper())
	private val inFlight = AtomicBoolean(false)

	fun poll(ctx: Context) {
		val app = ctx.applicationContext
		if (!CaptureStore.isRemoteWriteEnabled(app)) return
		if (!inFlight.compareAndSet(false, true)) return
		try {
			executor.execute {
				try {
					pollOnce(app)
				} catch (e: Exception) {
					Log.w(TAG, "poll failed: " + e.message)
				} finally {
					inFlight.set(false)
				}
			}
		} catch (e: Exception) {
			inFlight.set(false)
			Log.w(TAG, "schedule failed: " + e.message)
		}
	}

	// 控制中心同步按钮：立即拉取一次远端内容（在调用方线程执行，前台调用可正常写入剪贴板）
	fun syncNow(ctx: Context): Boolean {
		val app = ctx.applicationContext
		if (!CaptureStore.isRemoteWriteEnabled(app)) return true
		if (!inFlight.compareAndSet(false, true)) return true
		return try {
			pollOnce(app)
		} catch (e: Exception) {
			Log.w(TAG, "syncNow failed: " + e.message)
			false
		} finally {
			inFlight.set(false)
		}
	}

	private fun pollOnce(ctx: Context): Boolean {
		// 先处理之前因后台限制而暂存的远程内容（App 若在前台则可直接写入）
		flushPending(ctx)

		val cfg = CaptureStore.getSyncConfig(ctx)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) return false
		val items = fetchLatest(ctx, cfg) ?: return false

		var maxId = 0L
		for (i in 0 until items.length()) {
			val id = items.optJSONObject(i)?.optLong("id", 0L) ?: 0L
			if (id > maxId) maxId = id
		}

		// 开启 / 切换账号后的第一次成功拉取只记录游标，不把历史内容写进剪贴板
		if (CaptureStore.needsRemoteBaseline(ctx)) {
			CaptureStore.finishRemoteBaseline(ctx, maxId)
			Log.i(TAG, "baseline lastId=" + maxId)
			return true
		}

		val lastId = CaptureStore.getRemoteLastId(ctx)
		if (maxId <= lastId) return true

		// 只挑「游标之后 + 不是本机设备」的记录里最新的一条写入；
		// 本机自己上传的记录只推进游标，不做回写，避免回环。
		var remoteId = 0L
		var remoteText: String? = null
		for (i in 0 until items.length()) {
			val item = items.optJSONObject(i) ?: continue
			val id = item.optLong("id", 0L)
			if (id <= lastId) continue
			val device = item.optString("device", "")
			val deviceId = item.optString("device_id", "")
			// 优先按设备 ID 判断是否本机上传；旧记录无 device_id 时回退设备名
			val isOwn = if (deviceId.isNotEmpty() && cfg.deviceId.isNotEmpty()) {
				deviceId == cfg.deviceId
			} else {
				device == cfg.device
			}
			if (isOwn) continue
			val content = item.optString("content", "")
			if (content.isEmpty()) continue
			if (id > remoteId) {
				remoteId = id
				remoteText = content
			}
		}

		CaptureStore.setRemoteLastId(ctx, maxId)
		if (remoteText == null) return true

		Log.i(TAG, "remote clip received id=" + remoteId + " len=" + remoteText.length)
		deliver(ctx, remoteText)
		return true
	}

	private fun deliver(ctx: Context, text: String) {
		if (canWriteClipboard(ctx)) {
			val ok = onMainSync { writeNow(ctx, text) }
			if (ok) {
				CaptureStore.clearRemotePending(ctx)
				cancelNotify(ctx)
				Log.i(TAG, "clipboard written len=" + text.length)
				return
			}
		}
		// 后台写入被系统拒绝（或写入后校验失败）：暂存 + 通知，回前台/点通知补写
		CaptureStore.setRemotePending(ctx, text)
		notifyRemote(ctx, text)
		Log.i(TAG, "clipboard deferred (background write blocked) len=" + text.length)
	}

	// 回到前台时由 UTS 调用：把暂存的远程内容立即写入剪贴板
	fun flushPending(ctx: Context): Boolean {
		val app = ctx.applicationContext
		val text = CaptureStore.getRemotePending(app)
		if (text.isEmpty()) return false
		if (!CaptureStore.isRemoteWriteEnabled(app)) {
			clearPending(app)
			return false
		}
		if (!canWriteClipboard(app)) return false
		val ok = onMainSync { writeNow(app, text) }
		if (ok) {
			CaptureStore.clearRemotePending(app)
			cancelNotify(app)
			Log.i(TAG, "pending remote clip written len=" + text.length)
		}
		return ok
	}

	// 关闭开关 / 退出登录时清理暂存与通知
	fun clearPending(ctx: Context) {
		val app = ctx.applicationContext
		CaptureStore.clearRemotePending(app)
		cancelNotify(app)
	}

	// 当前是否允许写系统剪贴板（前台始终可以；后台取决于 AppOps WRITE_CLIPBOARD）
	private fun canWriteClipboard(ctx: Context): Boolean {
		val app = ctx.applicationContext
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return true
		val foreground = isAppForeground()
		return try {
			val ops = app.getSystemService(Context.APP_OPS_SERVICE) as? AppOpsManager
				?: return foreground
			val mode = ops.unsafeCheckOpNoThrow(WRITE_CLIPBOARD_OP, android.os.Process.myUid(), app.packageName)
			if (mode == AppOpsManager.MODE_ALLOWED) true
			else if (mode == AppOpsManager.MODE_FOREGROUND) foreground
			else false
		} catch (e: Throwable) {
			foreground
		}
	}

	private fun isAppForeground(): Boolean {
		return try {
			val info = ActivityManager.RunningAppProcessInfo()
			ActivityManager.getMyMemoryState(info)
			info.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND
		} catch (e: Exception) {
			false
		}
	}

	// 写入剪贴板并尽量校验：ColorOS 后台写入不抛异常，但读取回来仍是旧内容
	fun writeNow(ctx: Context, text: String): Boolean {
		val app = ctx.applicationContext
		return try {
			val cm = app.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return false
			// 先打「本 App 写回」标记，时间窗内无障碍服务不会把这次写入当成用户复制再上传
			CaptureStore.markLocalWrite(app, text)
			cm.setPrimaryClip(ClipData.newPlainText("ZETAI", text))
			try {
				val clip = cm.primaryClip
				val got = if (clip != null && clip.itemCount > 0) clip.getItemAt(0).text?.toString() else null
				if (got == null) true else got == text
			} catch (e: Exception) {
				true
			}
		} catch (e: Exception) {
			Log.w(TAG, "write clipboard failed: " + e.message)
			false
		}
	}

	private fun onMainSync(action: () -> Boolean): Boolean {
		if (Looper.myLooper() == Looper.getMainLooper()) return action()
		val latch = CountDownLatch(1)
		var result = false
		mainHandler.post {
			try {
				result = action()
			} finally {
				latch.countDown()
			}
		}
		try {
			latch.await(3, TimeUnit.SECONDS)
		} catch (e: Exception) {
		}
		return result
	}

	private fun fetchLatest(ctx: Context, cfg: CaptureStore.SyncConfig): org.json.JSONArray? {
		val url = cfg.server.trimEnd('/') + "/api/clipboard/history?limit=" + POLL_LIMIT
		var conn: HttpURLConnection? = null
		return try {
			conn = URL(url).openConnection() as HttpURLConnection
			conn.requestMethod = "GET"
			conn.connectTimeout = CONNECT_TIMEOUT_MS
			conn.readTimeout = READ_TIMEOUT_MS
			conn.setRequestProperty("X-Client", "app")
			conn.setRequestProperty("Authorization", "Bearer " + cfg.token)
			val code = conn.responseCode
			if (code !in 200..299) {
				Log.w(TAG, "poll rejected: HTTP " + code)
				try {
					conn.errorStream?.close()
				} catch (e: Exception) {
				}
				return null
			}
			val body = conn.inputStream.bufferedReader(Charsets.UTF_8).use { it.readText() }
			JSONObject(body).optJSONArray("items")
		} catch (e: Exception) {
			Log.w(TAG, "fetch failed: " + e.message)
			null
		} finally {
			try {
				conn?.disconnect()
			} catch (e: Exception) {
			}
		}
	}

	// ===== 后台被拦截时：通知栏点按写入 =====

	private fun notifyRemote(ctx: Context, text: String) {
		try {
			val app = ctx.applicationContext
			val nm = app.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
				if (nm.getNotificationChannel(REMOTE_CHANNEL_ID) == null) {
					val channel = NotificationChannel(
						REMOTE_CHANNEL_ID,
						app.getString(R.string.zetai_remote_channel),
						NotificationManager.IMPORTANCE_DEFAULT
					)
					channel.description = app.getString(R.string.zetai_remote_channel_desc)
					channel.setShowBadge(false)
					nm.createNotificationChannel(channel)
				}
			}
			val intent = Intent(app, RemoteCopyActivity::class.java).apply {
				addFlags(
					Intent.FLAG_ACTIVITY_NEW_TASK
						or Intent.FLAG_ACTIVITY_NO_ANIMATION
						or Intent.FLAG_ACTIVITY_EXCLUDE_FROM_RECENTS
				)
			}
			var flags = PendingIntent.FLAG_UPDATE_CURRENT
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
				flags = flags or PendingIntent.FLAG_IMMUTABLE
			}
			val pi = PendingIntent.getActivity(app, 2, intent, flags)
			val preview = text.replace('\n', ' ').trim().let {
				if (it.length > 80) it.substring(0, 80) + "…" else it
			}
			val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
				Notification.Builder(app, REMOTE_CHANNEL_ID)
			} else {
				Notification.Builder(app)
			}
			builder.setSmallIcon(R.drawable.ic_zetai_notify)
				.setContentTitle(app.getString(R.string.zetai_remote_title))
				.setContentText(preview)
				.setStyle(Notification.BigTextStyle().bigText(preview))
				.setAutoCancel(true)
				.setContentIntent(pi)
				.addAction(0, app.getString(R.string.zetai_remote_action), pi)
				.setCategory(Notification.CATEGORY_MESSAGE)
				.setVisibility(Notification.VISIBILITY_PRIVATE)
			nm.notify(REMOTE_NOTIFY_ID, builder.build())
			Log.i(TAG, "remote notification posted")
		} catch (e: Exception) {
			Log.w(TAG, "notify failed: " + e.message)
		}
	}

	fun cancelNotify(ctx: Context) {
		try {
			val nm = ctx.applicationContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
			nm?.cancel(REMOTE_NOTIFY_ID)
		} catch (e: Exception) {
		}
	}
}
