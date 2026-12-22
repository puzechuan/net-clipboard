package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.widget.Toast

// 系统「选中文本」菜单项：用户在任意 App 选中文字后点「同步到 ZETAI」。
// 只把文本入队，不在这里做网络请求；回到 App 后由 JS 层统一上传。
class ProcessTextActivity : Activity() {
	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
		val text = intent?.getCharSequenceExtra(Intent.EXTRA_PROCESS_TEXT)?.toString() ?: ""
		if (text.isNotEmpty()) {
			CaptureStore.enqueue(this, text)
			Toast.makeText(this, "已加入同步队列，回到 ZETAI 后上传", Toast.LENGTH_SHORT).show()
		}
		finish()
	}
}
