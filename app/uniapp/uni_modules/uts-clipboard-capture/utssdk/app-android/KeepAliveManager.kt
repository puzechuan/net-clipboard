package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.PowerManager
import android.provider.Settings
import android.util.Log

// 后台保活与系统设置引导：
// - 常驻前台通知只提升进程优先级、降低被 OEM 清理的概率，不能绕过 Android 10+ 的后台剪贴板限制；
// - 电池优化白名单（忽略电池优化）减少系统休眠/省电策略杀掉进程与无障碍服务的概率。
object KeepAliveManager {
	private const val TAG = "ZetaiKeepAlive"
	private const val NOTIFICATION_REQUEST_CODE = 10021

	@Volatile
	var running: Boolean = false

	fun start(ctx: Context) {
		val app = ctx.applicationContext
		// 前台启动时顺带刷新桌面小组件的点击绑定
		SyncWidgetProvider.updateAll(app)
		try {
			val intent = Intent(app, KeepAliveService::class.java)
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
				app.startForegroundService(intent)
			} else {
				app.startService(intent)
			}
		} catch (e: Exception) {
			Log.w(TAG, "start keepalive failed: " + e.message)
		}
	}

	fun stop(ctx: Context) {
		val app = ctx.applicationContext
		try {
			app.stopService(Intent(app, KeepAliveService::class.java))
		} catch (e: Exception) {
			Log.w(TAG, "stop keepalive failed: " + e.message)
		}
	}

	fun isRunning(): Boolean = running

	// 是否已加入电池优化白名单（忽略电池优化 / 允许后台运行）
	fun isIgnoringBatteryOptimizations(ctx: Context): Boolean {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) return true
		return try {
			val pm = ctx.getSystemService(Context.POWER_SERVICE) as? PowerManager ?: return false
			pm.isIgnoringBatteryOptimizations(ctx.packageName)
		} catch (e: Exception) {
			false
		}
	}

	// 优先弹系统「允许应用始终在后台运行」确认框；不支持时退回到电池优化列表页
	fun requestIgnoreBatteryOptimization(ctx: Context) {
		val app = ctx.applicationContext
		if (isIgnoringBatteryOptimizations(app)) return
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
			try {
				val intent = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS)
				intent.data = Uri.parse("package:" + app.packageName)
				intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
				app.startActivity(intent)
				return
			} catch (e: Exception) {
				Log.w(TAG, "request ignore battery optimization failed: " + e.message)
			}
		}
		try {
			val intent = Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)
			intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
			app.startActivity(intent)
		} catch (e: Exception) {
			Log.w(TAG, "open battery optimization settings failed: " + e.message)
		}
	}

	// Android 13+ 后台常驻通知需要运行时授权 POST_NOTIFICATIONS，通过透明 Activity 请求
	fun requestNotificationPermission(ctx: Context) {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return
		val app = ctx.applicationContext
		try {
			if (app.checkSelfPermission("android.permission.POST_NOTIFICATIONS") == PackageManager.PERMISSION_GRANTED) return
			val intent = Intent(app, KeepAlivePermissionActivity::class.java)
			intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NO_ANIMATION)
			app.startActivity(intent)
		} catch (e: Exception) {
			Log.w(TAG, "request notification permission failed: " + e.message)
		}
	}

	internal const val REQUEST_CODE = NOTIFICATION_REQUEST_CODE
}
