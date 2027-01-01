package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.widget.Toast

// 系统「选中文本」菜单项：用户在任意 App 选中文字后点「同步到 ZETAI」。
// 入队后立即尝试原生后台直传；上传失败保留在队列，回到 App 后由 JS 层兜底重试。
class ProcessTextActivity : Activity() {
	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
		val text = intent?.getCharSequenceExtra(Intent.EXTRA_PROCESS_TEXT)?.toString() ?: ""
		if (text.isNotEmpty()) {
			CaptureStore.enqueue(this, text)
			BackgroundUploader.submit(this)
			Toast.makeText(this, "已同步到 ZETAI", Toast.LENGTH_SHORT).show()
		}
		finish()
	}
}
