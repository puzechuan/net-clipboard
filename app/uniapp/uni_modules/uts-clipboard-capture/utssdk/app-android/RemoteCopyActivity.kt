package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.os.Bundle
import android.widget.Toast

// 透明的通知落地页：用户点按「收到其他设备剪贴板内容」通知后，
// Activity 短暂进入前台（系统此时允许写剪贴板），写入后立即结束回到原来的应用。
class RemoteCopyActivity : Activity() {
	private var handled = false

	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
	}

	override fun onResume() {
		super.onResume()
		if (handled) return
		handled = true
		val app = applicationContext
		val text = CaptureStore.getRemotePending(app)
		val ok = text.isNotEmpty() && CaptureStore.isRemoteWriteEnabled(app) && RemoteClipboardSyncer.writeNow(app, text)
		if (ok) CaptureStore.clearRemotePending(app)
		RemoteClipboardSyncer.cancelNotify(app)
		val msg = if (ok) getString(R.string.zetai_remote_copied) else getString(R.string.zetai_remote_copy_failed)
		Toast.makeText(app, msg, Toast.LENGTH_SHORT).show()
		finish()
		overridePendingTransition(0, 0)
	}
}
