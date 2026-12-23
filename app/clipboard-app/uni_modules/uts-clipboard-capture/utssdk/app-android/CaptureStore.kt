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
	private const val KEY_MAX_LENGTH = "sync_max_length"
	private const val ECHO_WINDOW_MS = 3000L
	private const val DEFAULT_MAX_LENGTH = 100000

	private val lock = Any()

	data class SyncConfig(val server: String, val token: String, val device: String, val maxLength: Int)

	private fun prefs(ctx: Context): SharedPreferences =
		ctx.applicationContext.getSharedPreferences(PREF, Context.MODE_PRIVATE)

	fun setEnabled(ctx: Context, enabled: Boolean) {
		prefs(ctx).edit().putBoolean(KEY_ENABLED, enabled).apply()
	}

	fun isEnabled(ctx: Context): Boolean = prefs(ctx).getBoolean(KEY_ENABLED, false)

	// 由 JS 层在同步配置时写入：服务地址、会话 token、设备名、单条长度上限
	fun setSyncConfig(ctx: Context, server: String, token: String, device: String, maxLength: String) {
		val limit = maxLength.toIntOrNull()?.takeIf { it > 0 } ?: DEFAULT_MAX_LENGTH
		prefs(ctx).edit()
			.putString(KEY_SERVER, server)
			.putString(KEY_TOKEN, token)
			.putString(KEY_DEVICE, device)
			.putInt(KEY_MAX_LENGTH, limit)
			.apply()
	}

	fun getSyncConfig(ctx: Context): SyncConfig {
		val p = prefs(ctx)
		return SyncConfig(
			server = p.getString(KEY_SERVER, "") ?: "",
			token = p.getString(KEY_TOKEN, "") ?: "",
			device = p.getString(KEY_DEVICE, "") ?: "",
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
}
