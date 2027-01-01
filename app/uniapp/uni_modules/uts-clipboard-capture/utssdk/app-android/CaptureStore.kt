package uts.sdk.modules.utsClipboardCapture

import android.content.Context
import android.content.SharedPreferences
import org.json.JSONArray

// 原生侧共享存储：Activity / Service / 后台上传 / UTS 入口共用同一个 SharedPreferences。
// 原生负责捕获文本、后台直传；失败时保留在 pending 队列，由 JS 层回到前台时兜底重试。
object CaptureStore {
	private const val PREF = "zetai_capture"
	private const val KEY_ENABLED = "enabled"
	private const val KEY_PENDING = "pending"
	private const val KEY_LOCAL_TEXT = "local_text"
	private const val KEY_LOCAL_AT = "local_at"
	private const val KEY_SERVER = "sync_server"
	private const val KEY_TOKEN = "sync_token"
	private const val KEY_DEVICE = "sync_device"
	private const val KEY_DEVICE_ID = "sync_device_id"
	private const val KEY_MAX_LENGTH = "sync_max_length"
	// 跨设备自动写入：开关、轮询游标（最后处理到的记录 id）、首次基线标记
	private const val KEY_REMOTE_WRITE = "remote_write"
	private const val KEY_REMOTE_LAST_ID = "remote_last_id"
	private const val KEY_REMOTE_BASELINE = "remote_baseline"
	private const val KEY_REMOTE_PENDING = "remote_pending"
	// 上次原生心跳上报时间（毫秒），用于按小时节流
	private const val KEY_HEARTBEAT_AT = "session_heartbeat_at"
	private const val ECHO_WINDOW_MS = 3000L
	private const val DEFAULT_MAX_LENGTH = 100000

	private val lock = Any()

	data class SyncConfig(val server: String, val token: String, val device: String, val deviceId: String, val maxLength: Int)

	private fun prefs(ctx: Context): SharedPreferences =
		ctx.applicationContext.getSharedPreferences(PREF, Context.MODE_PRIVATE)

	fun setEnabled(ctx: Context, enabled: Boolean) {
		prefs(ctx).edit().putBoolean(KEY_ENABLED, enabled).apply()
	}

	fun isEnabled(ctx: Context): Boolean = prefs(ctx).getBoolean(KEY_ENABLED, false)

	// 由 JS 层在同步配置时写入：服务地址、会话 token、设备名、设备 ID、单条长度上限
	fun setSyncConfig(ctx: Context, server: String, token: String, device: String, maxLength: String, deviceId: String) {
		val limit = maxLength.toIntOrNull()?.takeIf { it > 0 } ?: DEFAULT_MAX_LENGTH
		synchronized(lock) {
			val p = prefs(ctx)
			val oldServer = p.getString(KEY_SERVER, "") ?: ""
			val oldToken = p.getString(KEY_TOKEN, "") ?: ""
			val editor = p.edit()
				.putString(KEY_SERVER, server)
				.putString(KEY_TOKEN, token)
				.putString(KEY_DEVICE, device)
				.putString(KEY_DEVICE_ID, deviceId)
				.putInt(KEY_MAX_LENGTH, limit)
			// 切换账号或服务器后重新建立远程游标，避免把旧账号的进度带到新账号
			if (oldServer != server || oldToken != token) {
				editor.putBoolean(KEY_REMOTE_BASELINE, true)
				editor.remove(KEY_REMOTE_PENDING)
				editor.remove(KEY_HEARTBEAT_AT)
			}
			editor.apply()
		}
		// 控制中心同步按钮：仅在登录（有 token 与服务器）后启用，退出登录即禁用
		SyncTileManager.setLoggedIn(ctx, server.isNotEmpty() && token.isNotEmpty())
	}

	fun getSyncConfig(ctx: Context): SyncConfig {
		val p = prefs(ctx)
		return SyncConfig(
			server = p.getString(KEY_SERVER, "") ?: "",
			token = p.getString(KEY_TOKEN, "") ?: "",
			device = p.getString(KEY_DEVICE, "") ?: "",
			deviceId = p.getString(KEY_DEVICE_ID, "") ?: "",
			maxLength = p.getInt(KEY_MAX_LENGTH, DEFAULT_MAX_LENGTH).takeIf { it > 0 } ?: DEFAULT_MAX_LENGTH,
		)
	}

	// 由本 App 写回系统剪贴板时打标记，时间窗内相同内容不再入队（打断回环）
	fun markLocalWrite(ctx: Context, text: String) {
		prefs(ctx).edit()
			.putString(KEY_LOCAL_TEXT, text)
			.putLong(KEY_LOCAL_AT, System.currentTimeMillis())
			.apply()
	}

	private fun isLocalWrite(ctx: Context, text: String): Boolean {
		val p = prefs(ctx)
		val last = p.getString(KEY_LOCAL_TEXT, "") ?: ""
		val at = p.getLong(KEY_LOCAL_AT, 0L)
		return last.isNotEmpty() && last == text && System.currentTimeMillis() - at < ECHO_WINDOW_MS
	}

	private fun parsePending(p: SharedPreferences): JSONArray {
		return try {
			JSONArray(p.getString(KEY_PENDING, "[]") ?: "[]")
		} catch (e: Exception) {
			JSONArray()
		}
	}

	// 入队：去空、去回环、去重复（同一段文本只入队一次）
	fun enqueue(ctx: Context, text: String) {
		if (text.isEmpty()) return
		if (!isEnabled(ctx)) return
		if (isLocalWrite(ctx, text)) return
		appendPending(ctx, text)
	}

	// 用户显式发起（系统分享面板「同步到 ZETAI 剪切板」）：不受后台监听开关与回环标记限制
	fun enqueueExplicit(ctx: Context, text: String) {
		if (text.isEmpty()) return
		appendPending(ctx, text)
	}

	// 控制中心同步按钮：上传当前剪贴板，同样不受后台监听开关限制，但跳过刚由本 App 写回的内容
	fun enqueueManual(ctx: Context, text: String) {
		if (text.isEmpty()) return
		if (isLocalWrite(ctx, text)) return
		appendPending(ctx, text)
	}

	// 去重后追加到待上传队列
	private fun appendPending(ctx: Context, text: String) {
		synchronized(lock) {
			val p = prefs(ctx)
			val arr = parsePending(p)
			for (i in 0 until arr.length()) {
				if (arr.optString(i) == text) return
			}
			arr.put(text)
			p.edit().putString(KEY_PENDING, arr.toString()).apply()
		}
	}

	// 某条文本是否仍在待上传队列里（分享页用来判断本次上传是否成功）
	fun hasPending(ctx: Context, text: String): Boolean {
		if (text.isEmpty()) return false
		synchronized(lock) {
			val arr = parsePending(prefs(ctx))
			for (i in 0 until arr.length()) {
				if (arr.optString(i) == text) return true
			}
			return false
		}
	}

	// 上传失败时把文本退回队列，下次回到前台重试
	fun requeue(ctx: Context, text: String) {
		if (text.isEmpty()) return
		synchronized(lock) {
			val p = prefs(ctx)
			val arr = parsePending(p)
			for (i in 0 until arr.length()) {
				if (arr.optString(i) == text) return
			}
			arr.put(text)
			p.edit().putString(KEY_PENDING, arr.toString()).apply()
		}
	}

	// 取走全部待上传文本并清空队列（JS 层下单次 flush 调用）
	fun drain(ctx: Context): Array<String> {
		synchronized(lock) {
			val p = prefs(ctx)
			val arr = parsePending(p)
			val out = ArrayList<String>()
			for (i in 0 until arr.length()) {
				val s = arr.optString(i)
				if (s.isNotEmpty()) out.add(s)
			}
			p.edit().putString(KEY_PENDING, "[]").apply()
			return out.toTypedArray()
		}
	}

	// 只读快照，不消费队列（供原生后台上传逐条确认成功后移除）
	fun pending(ctx: Context): Array<String> {
		synchronized(lock) {
			val arr = parsePending(prefs(ctx))
			val out = ArrayList<String>()
			for (i in 0 until arr.length()) {
				val s = arr.optString(i)
				if (s.isNotEmpty()) out.add(s)
			}
			return out.toTypedArray()
		}
	}

	// ===== 跨设备自动写入（其他设备复制的内容写入本机剪贴板） =====	// 由 JS 层同步开关；每次从关到开都重新建立基线，
	// 避免把开启前的历史记录一次性写进剪贴板。
	fun setRemoteWrite(ctx: Context, enabled: Boolean) {
		synchronized(lock) {
			val p = prefs(ctx)
			val was = p.getBoolean(KEY_REMOTE_WRITE, false)
			val editor = p.edit().putBoolean(KEY_REMOTE_WRITE, enabled)
			if (enabled && !was) editor.putBoolean(KEY_REMOTE_BASELINE, true)
			if (!enabled) editor.putBoolean(KEY_REMOTE_BASELINE, false)
			editor.apply()
		}
	}

	fun isRemoteWriteEnabled(ctx: Context): Boolean =
		prefs(ctx).getBoolean(KEY_REMOTE_WRITE, false)

	fun needsRemoteBaseline(ctx: Context): Boolean =
		prefs(ctx).getBoolean(KEY_REMOTE_BASELINE, false)

	// 首次开启后建立游标：只记录当前最新记录 id，不写剪贴板
	fun finishRemoteBaseline(ctx: Context, lastId: Long) {
		synchronized(lock) {
			prefs(ctx).edit()
				.putLong(KEY_REMOTE_LAST_ID, lastId)
				.putBoolean(KEY_REMOTE_BASELINE, false)
				.apply()
		}
	}

	fun getRemoteLastId(ctx: Context): Long = prefs(ctx).getLong(KEY_REMOTE_LAST_ID, 0L)

	fun setRemoteLastId(ctx: Context, lastId: Long) {
		synchronized(lock) {
			prefs(ctx).edit().putLong(KEY_REMOTE_LAST_ID, lastId).apply()
		}
	}

	// 后台被系统禁止写剪贴板时，暂存最新一条远程内容，等回到前台或点通知后再写入
	fun setRemotePending(ctx: Context, text: String) {
		if (text.isEmpty()) return
		synchronized(lock) {
			prefs(ctx).edit().putString(KEY_REMOTE_PENDING, text).apply()
		}
	}

	fun getRemotePending(ctx: Context): String =
		prefs(ctx).getString(KEY_REMOTE_PENDING, "") ?: ""

	fun clearRemotePending(ctx: Context) {
		synchronized(lock) {
			prefs(ctx).edit().remove(KEY_REMOTE_PENDING).apply()
		}
	}

	// 后台直传成功后从队列中移除该条
	fun removePending(ctx: Context, text: String) {
		if (text.isEmpty()) return
		synchronized(lock) {
			val p = prefs(ctx)
			val arr = parsePending(p)
			val next = JSONArray()
			for (i in 0 until arr.length()) {
				val s = arr.optString(i)
				if (s.isNotEmpty() && s != text) next.put(s)
			}
			p.edit().putString(KEY_PENDING, next.toString()).apply()
		}
	}

	// 原生心跳上次成功上报时间（毫秒）
	fun getHeartbeatAt(ctx: Context): Long = prefs(ctx).getLong(KEY_HEARTBEAT_AT, 0L)

	fun setHeartbeatAt(ctx: Context, at: Long) {
		synchronized(lock) {
			prefs(ctx).edit().putLong(KEY_HEARTBEAT_AT, at).apply()
		}
	}
}
