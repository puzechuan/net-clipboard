package uts.sdk.modules.utsClipboardCapture

import android.content.Context
import android.content.SharedPreferences
import org.json.JSONArray

// 原生侧共享存储：Activity / Service / UTS 入口共用同一个 SharedPreferences。
// 原生只负责把捕获到的文本入队，真正的上传由 JS 层复用登录态与 pushClipboard 完成。
object CaptureStore {
	private const val PREF = "zetai_capture"
	private const val KEY_ENABLED = "enabled"
	private const val KEY_PENDING = "pending"
	private const val KEY_LOCAL_TEXT = "local_text"
	private const val KEY_LOCAL_AT = "local_at"
	private const val ECHO_WINDOW_MS = 3000L

	private fun prefs(ctx: Context): SharedPreferences =
		ctx.applicationContext.getSharedPreferences(PREF, Context.MODE_PRIVATE)

	fun setEnabled(ctx: Context, enabled: Boolean) {
		prefs(ctx).edit().putBoolean(KEY_ENABLED, enabled).apply()
	}

	fun isEnabled(ctx: Context): Boolean = prefs(ctx).getBoolean(KEY_ENABLED, false)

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

	// 入队：去空、去回环、去重复（同一段文本只入队一次）
	fun enqueue(ctx: Context, text: String) {
		if (text.isEmpty()) return
		if (!isEnabled(ctx)) return
		if (isLocalWrite(ctx, text)) return
		val p = prefs(ctx)
		val arr = try {
			JSONArray(p.getString(KEY_PENDING, "[]") ?: "[]")
		} catch (e: Exception) {
			JSONArray()
		}
		for (i in 0 until arr.length()) {
			if (arr.optString(i) == text) return
		}
		arr.put(text)
		p.edit().putString(KEY_PENDING, arr.toString()).apply()
	}

	// 上传失败时把文本退回队列，下次回到前台重试
	fun requeue(ctx: Context, text: String) {
		if (text.isEmpty()) return
		val p = prefs(ctx)
		val arr = try {
			JSONArray(p.getString(KEY_PENDING, "[]") ?: "[]")
		} catch (e: Exception) {
			JSONArray()
		}
		for (i in 0 until arr.length()) {
			if (arr.optString(i) == text) return
		}
		arr.put(text)
		p.edit().putString(KEY_PENDING, arr.toString()).apply()
	}

	// 取走全部待上传文本并清空队列（JS 层下单次 flush 调用）
	fun drain(ctx: Context): Array<String> {
		val p = prefs(ctx)
		val arr = try {
			JSONArray(p.getString(KEY_PENDING, "[]") ?: "[]")
		} catch (e: Exception) {
			JSONArray()
		}
		val out = ArrayList<String>()
		for (i in 0 until arr.length()) {
			val s = arr.optString(i)
			if (s.isNotEmpty()) out.add(s)
		}
		p.edit().putString(KEY_PENDING, "[]").apply()
		return out.toTypedArray()
	}
}
