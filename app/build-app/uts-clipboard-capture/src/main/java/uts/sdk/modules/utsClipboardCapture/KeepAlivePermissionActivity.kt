package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle

// 透明 Activity：仅用于在 Android 13+ 弹 POST_NOTIFICATIONS 运行时授权，拿到结果后立即关闭。
class KeepAlivePermissionActivity : Activity() {
	override fun onCreate(savedInstanceState: Bundle?) {
		super.onCreate(savedInstanceState)
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
			checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED
		) {
			requestPermissions(arrayOf("android.permission.POST_NOTIFICATIONS"), KeepAliveManager.REQUEST_CODE)
		} else {
			finish()
		}
	}

	override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
		super.onRequestPermissionsResult(requestCode, permissions, grantResults)
		val granted = grantResults.isNotEmpty() && grantResults[0] == PackageManager.PERMISSION_GRANTED
		// 授权前服务已启动时通知会被系统拦下，授权成功后立刻刷新一次通知
		if (granted && KeepAliveManager.running) {
			try {
				KeepAliveManager.start(this)
			} catch (e: Exception) {
			}
		}
		finish()
	}
}
