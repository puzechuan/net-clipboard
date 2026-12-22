package uts.sdk.modules.utsClipboardCapture

import android.accessibilityservice.AccessibilityService
import android.content.ClipboardManager
import android.content.Context
import android.view.accessibility.AccessibilityEvent

// 无障碍服务：用户手动开启后常驻，在后台监听系统剪贴板变化并入队。
// 注意：Android 10+ 官方限制「非默认输入法 / 非前台 App」读取剪贴板，
// 无障碍服务并不在官方豁免名单内，部分机型/ROM 上 getText() 可能返回 null，
// 此时无法捕获；前台自动采集与选中文本菜单是更可靠的兜底路径。
class ClipboardCaptureService : AccessibilityService() {
	private var clipboard: ClipboardManager? = null
	private var listener: ClipboardManager.OnPrimaryClipChangedListener? = null

	override fun onServiceConnected() {
		super.onServiceConnected()
		clipboard = getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
		listener = ClipboardManager.OnPrimaryClipChangedListener { onClipChanged() }
		clipboard?.addPrimaryClipChangedListener(listener)
	}

	private fun onClipChanged() {
		if (!CaptureStore.isEnabled(this)) return
		try {
			val clip = clipboard?.primaryClip ?: return
			if (clip.itemCount == 0) return
			val text = clip.getItemAt(0).text?.toString() ?: return
			if (text.isNotEmpty()) CaptureStore.enqueue(this, text)
		} catch (e: Exception) {
			// 系统拒绝读取（Android 10+ 限制）时静默跳过，不做上传
		}
	}

	override fun onAccessibilityEvent(event: AccessibilityEvent?) {
		// 事件本身不用于取文本，仅满足无障碍服务契约
	}

	override fun onInterrupt() {}

	override fun onDestroy() {
		try {
			clipboard?.removePrimaryClipChangedListener(listener)
		} catch (e: Exception) {
		}
		super.onDestroy()
	}
}
