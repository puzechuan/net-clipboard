package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.widget.Toast

// 系统分享面板「同步到 ZETAI 剪切板」：接收其他 App 分享的文本，
// 入队后立即由原生直传（与选中文本菜单、无障碍服务共用队列与同步配置）。
// 属于用户显式操作，不受「后台监听」开关限制；未登录时提示并打开 App。
class ShareSyncActivity : Activity() {
	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
		handleShare(intent)
		finish()
	}

	private fun handleShare(intent: Intent?) {
		if (intent == null) return
		val text = extractText(intent)
		if (text.isEmpty()) {
			toast(getString(R.string.zetai_share_empty))
			return
		}
		val cfg = CaptureStore.getSyncConfig(this)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) {
			toast(getString(R.string.zetai_share_need_login))
			openApp()
			return
		}
		if (text.length > cfg.maxLength) {
			toast(getString(R.string.zetai_share_too_long))
			return
		}
		CaptureStore.enqueueExplicit(this, text)
		toast(getString(R.string.zetai_share_syncing))
		BackgroundUploader.submitAndReport(this, text) { ok ->
			toast(getString(if (ok) R.string.zetai_share_done else R.string.zetai_share_failed))
		}
	}

	// 大多数 App 通过 EXTRA_TEXT 传递正文；个别 App 只放在 ClipData 里
	private fun extractText(intent: Intent): String {
		val extra = intent.getCharSequenceExtra(Intent.EXTRA_TEXT)?.toString() ?: ""
		if (extra.isNotBlank()) return extra.trim()
		val clip = intent.clipData
		if (clip != null && clip.itemCount > 0) {
			try {
				val fromClip = clip.getItemAt(0).coerceToText(this)?.toString() ?: ""
				if (fromClip.isNotBlank()) return fromClip.trim()
			} catch (e: Exception) {
			}
		}
		return ""
	}

	private fun openApp() {
		try {
			val launch = packageManager.getLaunchIntentForPackage(packageName) ?: return
			launch.addFlags(
				Intent.FLAG_ACTIVITY_NEW_TASK
					or Intent.FLAG_ACTIVITY_CLEAR_TOP
					or Intent.FLAG_ACTIVITY_SINGLE_TOP
			)
			startActivity(launch)
		} catch (e: Exception) {
		}
	}

	private fun toast(msg: String) {
		try {
			Toast.makeText(applicationContext, msg, Toast.LENGTH_SHORT).show()
		} catch (e: Exception) {
		}
	}
}
