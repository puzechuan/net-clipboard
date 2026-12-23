package uts.sdk.modules.utsClipboardCapture

import android.accessibilityservice.AccessibilityService
import android.content.ClipboardManager
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.view.accessibility.AccessibilityWindowInfo

// 无障碍服务：用户手动开启后常驻，捕获用户复制的文本并在后台直接上传。
//
// Android 10+ 系统限制「非默认输入法 / 非当前前台 App」读取系统剪贴板，无障碍服务也不豁免：
// 既收不到剪贴板变化回调，getPrimaryClip() 也返回 null。因此后台路径改为通过无障碍事件还原文本：
//   1) 原生菜单：选区变化事件（textSelectionStart/End）或长按节点文本 + 点击「复制」事件；
//   2) 聊天类 App（QQ / 微信等自绘弹窗）：长按事件取消息文本，随后弹出含「复制」的菜单窗口，
//      菜单项点击不会派发无障碍事件，因此监听菜单窗口消失且界面回到原会话，视为执行了复制。
// 剪贴板监听仍保留，用于 Android 10 以下或允许后台读取的 ROM 作为补充路径。
// 无法还原选中文本的 App（如 WebView 不暴露选区偏移）由回到 App 后的前台自动采集兜底。
class ClipboardCaptureService : AccessibilityService() {
	private var clipboard: ClipboardManager? = null
	private var listener: ClipboardManager.OnPrimaryClipChangedListener? = null
	private val mainHandler = Handler(Looper.getMainLooper())

	private data class Candidate(val pkg: String, val text: String, val at: Long)

	private class MenuSession(
		val pkg: String,
		val candidate: String?,
		val popupWindowId: Int,
		val baselineWindowIds: Set<Int>,
		val startedAt: Long,
	) {
		var cancelled = false
		var consumed = false
		var settleScheduled = false
	}

	private var lastSelection: Candidate? = null
	private var lastLongPress: Candidate? = null
	private var session: MenuSession? = null

	// 菜单窗口轮询：菜单项点击不会派发无障碍事件，只能通过窗口列表判断弹窗何时消失
	private val pollRunnable = object : Runnable {
		override fun run() {
			pollSession()
		}
	}

	override fun onServiceConnected() {
		super.onServiceConnected()
		clipboard = getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
		listener = ClipboardManager.OnPrimaryClipChangedListener { onClipChanged() }
		clipboard?.addPrimaryClipChangedListener(listener)
		// 服务（重新）连上时补传队列里积压的内容
		BackgroundUploader.submit(this)
	}

	private fun onClipChanged() {
		if (!CaptureStore.isEnabled(this)) return
		try {
			val clip = clipboard?.primaryClip ?: return
			if (clip.itemCount == 0) return
			val text = clip.getItemAt(0).text?.toString() ?: return
			if (text.isNotEmpty()) capture(text)
		} catch (e: Exception) {
			// 系统拒绝读取（Android 10+ 限制）时静默跳过
		}
	}

	override fun onAccessibilityEvent(event: AccessibilityEvent?) {
		val e = event ?: return
		val pkg = e.packageName?.toString() ?: return
		// 忽略本 App 自身的界面事件，避免回环
		if (pkg == packageName) return
		if (!CaptureStore.isEnabled(this)) return
		when (e.eventType) {
			AccessibilityEvent.TYPE_VIEW_TEXT_SELECTION_CHANGED -> handleSelection(e, pkg)
			AccessibilityEvent.TYPE_VIEW_LONG_CLICKED -> handleLongClick(e, pkg)
			AccessibilityEvent.TYPE_VIEW_CLICKED -> handleClick(e, pkg)
			AccessibilityEvent.TYPE_VIEW_TEXT_CHANGED -> handleTextChanged(pkg)
			AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED -> handleWindowState(e, pkg)
		}
	}

	private fun brief(s: String): String {
		val oneLine = s.replace("\n", "\\n")
		return if (oneLine.length > 90) oneLine.substring(0, 90) + "..." else oneLine
	}

	// 选区变化：节点文本 + 选区起止偏移 → 精确的选中文字（原生 TextView/EditText 可用）
	private fun handleSelection(e: AccessibilityEvent, pkg: String) {
		val node: AccessibilityNodeInfo = e.source ?: return
		val text = node.text?.toString() ?: return
		val start = try {
			node.textSelectionStart
		} catch (ex: Exception) {
			-1
		}
		val end = try {
			node.textSelectionEnd
		} catch (ex: Exception) {
			-1
		}
		if (start < 0 || end <= start || end > text.length) return
		val selected = text.substring(start, end)
		if (selected.isBlank()) return
		lastSelection = Candidate(pkg, selected, System.currentTimeMillis())
	}

	// 长按：记录被长按节点的文本（聊天类 App 长按整条消息后弹菜单复制）
	private fun handleLongClick(e: AccessibilityEvent, pkg: String) {
		val text = pickEventText(e, false) ?: return
		lastLongPress = Candidate(pkg, text, System.currentTimeMillis())
	}

	// 从事件/来源节点里挑一段最有可能是正文的文本（QQ 放在 event.text，微信放在 contentDescription）
	private fun pickEventText(e: AccessibilityEvent, includeDescription: Boolean): String? {
		val cands = ArrayList<String>()
		val src = try {
			e.source
		} catch (ex: Exception) {
			null
		}
		src?.text?.toString()?.let { cands.add(it) }
		for (t in e.text) {
			t?.toString()?.let { cands.add(it) }
		}
		if (includeDescription) {
			src?.contentDescription?.toString()?.let { cands.add(it) }
			e.contentDescription?.toString()?.let { cands.add(it) }
		} else {
			// 长按事件里 contentDescription 也常是消息正文（微信），source.text 为空时兜底
			val desc = e.contentDescription?.toString() ?: src?.contentDescription?.toString()
			if (desc != null && src?.text == null && e.text.isEmpty()) cands.add(desc)
		}
		var best: String? = null
		for (raw in cands) {
			val t = raw.trim()
			if (t.isNotEmpty() && (best == null || t.length > best.length)) best = t
		}
		return best
	}

	// 点击：命中复制类按钮时取最近候选文本并上传（原生菜单/系统文本选择工具栏）
	private fun handleClick(e: AccessibilityEvent, pkg: String) {
		if (!isCopyAction(e)) {
			// 菜单打开期间点到其他菜单项 → 不是复制动作
			val s = session
			if (s != null && s.pkg == pkg) s.cancelled = true
			return
		}
		val now = System.currentTimeMillis()
		val sel = lastSelection
		if (sel != null && sel.pkg == pkg && now - sel.at <= CANDIDATE_TTL_MS) {
			lastSelection = null
			lastLongPress = null
			consumeSession(pkg)
			capture(sel.text)
			return
		}
		val lp = lastLongPress
		if (lp != null && lp.pkg == pkg && now - lp.at <= CANDIDATE_TTL_MS) {
			lastSelection = null
			lastLongPress = null
			consumeSession(pkg)
			capture(lp.text)
		}
	}

	// 文本变化：引用/编辑输入框等不是复制动作，取消待确认的菜单会话
	private fun handleTextChanged(pkg: String) {
		val s = session
		if (s != null && s.pkg == pkg) s.cancelled = true
	}

	private fun handleWindowState(e: AccessibilityEvent, pkg: String) {
		if (looksLikeCopyMenu(e)) {
			startMenuSession(pkg)
			return
		}
		// 菜单之外的窗口变化（跳到转发页、弹确认框、翻译窗等）说明不是单纯的复制
		val s = session
		if (s != null && s.pkg == pkg) s.cancelled = true
	}

	// 菜单文本里含「复制」等标签（聊天类 App 的弹出菜单会带上所有菜单项文案）
	private fun looksLikeCopyMenu(e: AccessibilityEvent): Boolean {
		val labels = ArrayList<String>()
		for (t in e.text) {
			val label = t?.toString()?.trim() ?: continue
			if (label.isNotEmpty()) labels.add(label)
		}
		if (labels.size < 2) return false
		for (label in labels) {
			if (isCopyLabel(label)) return true
		}
		return false
	}

	private fun isCopyLabel(raw: String): Boolean {
		val label = raw.trim().lowercase()
		return label == "复制" || label == "複製" || label == "拷贝" || label == "拷貝" ||
			label == "copy" || label == "copy text" || label == "复制文本" || label == "複製文字"
	}

	private fun isCopyAction(e: AccessibilityEvent): Boolean {
		for (t in e.text) {
			if (t != null && isCopyLabel(t.toString())) return true
		}
		val src = try {
			e.source
		} catch (ex: Exception) {
			null
		}
		if (src != null) {
			if (src.text != null && isCopyLabel(src.text.toString())) return true
			if (src.contentDescription != null && isCopyLabel(src.contentDescription.toString())) return true
		}
		return false
	}

	private fun findCopyWindow(): AccessibilityWindowInfo? {
		try {
			val activeId = rootInActiveWindow?.windowId ?: -1
			val ws = windows
			var fallback: AccessibilityWindowInfo? = null
			for (w in ws) {
				// 只认应用窗口：系统层常驻窗口（无障碍按钮/剪贴板浮窗等）也带「复制」文案，但不会消失
				if (w.type != AccessibilityWindowInfo.TYPE_APPLICATION) continue
				val root = w.root ?: continue
				if (root.packageName?.toString() == packageName) continue
				if (!findNodeWithCopyLabel(root, 0)) continue
				if (w.id != activeId) return w
				fallback = w
			}
			return fallback
		} catch (e: Exception) {
			return null
		}
	}

	private fun findNodeWithCopyLabel(node: AccessibilityNodeInfo, depth: Int): Boolean {
		if (depth > 14) return false
		if (isCopyNode(node)) return true
		for (i in 0 until node.childCount) {
			val child = node.getChild(i) ?: continue
			if (findNodeWithCopyLabel(child, depth + 1)) return true
		}
		return false
	}

	private fun isCopyNode(node: AccessibilityNodeInfo): Boolean {
		val text = node.text?.toString()
		if (text != null && isCopyLabel(text)) return true
		val desc = node.contentDescription?.toString()
		if (desc != null && isCopyLabel(desc)) return true
		return false
	}

	private fun startMenuSession(pkg: String) {
		val now = System.currentTimeMillis()
		val lp = lastLongPress
		if (lp == null || lp.pkg != pkg || now - lp.at > LONG_PRESS_TTL_MS) return
		// 原生选区菜单（系统文本选择工具栏）会派发选区与点击事件，走 handleSelection/handleClick 即可，
		// 只有点击不会派发事件的 App 自绘菜单（QQ / 微信等）才需要按窗口消失推断
		val sel = lastSelection
		if (sel != null && sel.pkg == pkg && now - sel.at <= CANDIDATE_TTL_MS) return
		val popup = findCopyWindow() ?: return
		val baseline = HashSet<Int>()
		try {
			for (w in windows) baseline.add(w.id)
		} catch (e: Exception) {
		}
		endSession()
		session = MenuSession(pkg, lp.text, popup.id, baseline, now)
		Log.d(DEBUG_TAG, "menu session pkg=" + pkg + " popupId=" + popup.id + " candidate=" + brief(lp.text) + " baseline=" + baseline + " activeId=" + (rootInActiveWindow?.windowId ?: -1))
		mainHandler.postDelayed(pollRunnable, POLL_INTERVAL_MS)
	}

	private fun consumeSession(pkg: String) {
		val s = session
		if (s != null && s.pkg == pkg) {
			s.consumed = true
			endSession()
		}
	}

	private fun endSession() {
		mainHandler.removeCallbacks(pollRunnable)
		session = null
	}

	private fun pollSession() {
		val s = session ?: return
		if (s.cancelled || s.consumed) {
			Log.d(DEBUG_TAG, "session end cancelled=" + s.cancelled + " consumed=" + s.consumed)
			endSession()
			return
		}
		val now = System.currentTimeMillis()
		if (now - s.startedAt > MAX_SESSION_MS) {
			Log.d(DEBUG_TAG, "session timeout ids=" + describeWindows())
			endSession()
			return
		}
		val ids = HashSet<Int>()
		var extraAppWindow = false
		try {
			for (w in windows) {
				ids.add(w.id)
				if (w.id != s.popupWindowId && w.type == AccessibilityWindowInfo.TYPE_APPLICATION && !s.baselineWindowIds.contains(w.id)) {
					extraAppWindow = true
				}
			}
		} catch (e: Exception) {
		}
		if (ids.contains(s.popupWindowId)) {
			if (extraAppWindow) {
				// 菜单还开着就弹出了新页面/弹窗（转发、删除确认、翻译等）
				s.cancelled = true
				endSession()
				return
			}
			mainHandler.postDelayed(pollRunnable, POLL_INTERVAL_MS)
			return
		}
		// 菜单窗口已消失
		if (!s.settleScheduled) {
			s.settleScheduled = true
			mainHandler.postDelayed(pollRunnable, SETTLE_MS)
			return
		}
		val root = try {
			rootInActiveWindow
		} catch (e: Exception) {
			null
		}
		val stillSameApp = root == null || root.packageName?.toString() == s.pkg
		Log.d(DEBUG_TAG, "session settled cancelled=" + s.cancelled + " extraWin=" + extraAppWindow + " sameApp=" + stillSameApp)
		if (!s.cancelled && !extraAppWindow && stillSameApp && !s.candidate.isNullOrBlank()) {
			s.consumed = true
			capture(s.candidate!!)
		}
		endSession()
	}

	private fun describeWindows(): String {
		val sb = StringBuilder()
		try {
			for (w in windows) {
				sb.append(w.id).append(':').append(w.type).append(':').append(w.title).append(' ')
			}
		} catch (e: Exception) {
			sb.append("err ").append(e.message)
		}
		return sb.toString()
	}

	private fun capture(text: String) {
		val clean = text.trim()
		if (clean.isEmpty()) return
		Log.i(DEBUG_TAG, "capture len=" + clean.length + " text=" + brief(clean))
		CaptureStore.enqueue(this, clean)
		BackgroundUploader.submit(this)
	}

	override fun onInterrupt() {}

	override fun onDestroy() {
		endSession()
		try {
			clipboard?.removePrimaryClipChangedListener(listener)
		} catch (e: Exception) {
		}
		super.onDestroy()
	}

	companion object {
		private const val DEBUG_TAG = "ZetaiA11y"
		// 候选文本有效期：选区/长按到点「复制」一般在几秒内
		private const val CANDIDATE_TTL_MS = 60_000L
		private const val LONG_PRESS_TTL_MS = 15_000L
		private const val POLL_INTERVAL_MS = 100L
		private const val SETTLE_MS = 300L
		private const val MAX_SESSION_MS = 20_000L
	}
}
