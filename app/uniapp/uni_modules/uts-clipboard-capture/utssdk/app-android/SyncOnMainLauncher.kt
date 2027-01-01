package uts.sdk.modules.utsClipboardCapture

import android.app.Activity
import android.app.Application
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.widget.Toast
import java.util.concurrent.Executors

// 桌面小组件 / 桌面图标长按「立即同步」的落地入口：
// 直接打开主页面（UniAppActivity），在前台完成同步后自动关闭主页面；
// 不再使用透明悬浮 Activity，彻底避免 ColorOS 桌面状态栏变黑与图标重载。
object SyncOnMainLauncher {
	private const val TAG = "ZetaiMainSync"
	const val ACTION_SYNC_NOW = "com.zetai.clipboard.ACTION_SYNC_NOW"
	private const val MAIN_ACTIVITY_NAME = "io.dcloud.uniappxv.UniAppActivity"

	private val mainHandler = Handler(Looper.getMainLooper())
	private val executor = Executors.newSingleThreadExecutor()
	@Volatile
	private var installed = false
	@Volatile
	private var running = false

	fun install(ctx: Context) {
		if (installed) return
		val app = ctx.applicationContext as? Application ?: return
		installed = true
		app.registerActivityLifecycleCallbacks(object : Application.ActivityLifecycleCallbacks {
			override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) = check(activity)
			override fun onActivityStarted(activity: Activity) = check(activity)
			override fun onActivityResumed(activity: Activity) = check(activity)
			override fun onActivityPaused(activity: Activity) {}
			override fun onActivityStopped(activity: Activity) {}
			override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
			override fun onActivityDestroyed(activity: Activity) {}
		})
		Log.i(TAG, "installed")
	}

	private fun check(activity: Activity) {
		if (running) return
		if (activity.javaClass.name != MAIN_ACTIVITY_NAME) return
		val intent = activity.intent ?: return
		if (intent.action != ACTION_SYNC_NOW) return
		running = true
		// 消费掉 action，避免配置变化等导致 Activity 重建时重复同步
		intent.action = Intent.ACTION_MAIN
		Log.i(TAG, "main sync launch")
		toast(activity, "正在同步…")
		// 等主页面渲染出来后再读剪贴板并同步
		mainHandler.postDelayed({ runSync(activity) }, 400)
	}

	private fun runSync(activity: Activity) {
		val app = activity.applicationContext
		val cfg = CaptureStore.getSyncConfig(app)
		if (cfg.server.isEmpty() || cfg.token.isEmpty() || cfg.device.isEmpty()) {
			toast(activity, "请先登录账号")
			mainHandler.postDelayed({ finish(activity) }, 600)
			return
		}
		val clipText = readClipboardText(activity)
		Log.i(TAG, "clipboard read len=" + clipText.length)
		if (clipText.isNotEmpty() && clipText.length <= cfg.maxLength) {
			CaptureStore.enqueueManual(app, clipText)
		}
		executor.execute {
			val uploadOk = BackgroundUploader.flushSync(app)
			val remoteOk = RemoteClipboardSyncer.syncNow(app)
			Log.i(TAG, "sync done uploadOk=" + uploadOk + " remoteOk=" + remoteOk)
			mainHandler.post {
				toast(activity, if (uploadOk && remoteOk) "同步完成" else "同步失败")
				mainHandler.postDelayed({ finish(activity) }, 600)
			}
		}
	}

	private fun finish(activity: Activity) {
		running = false
		try {
			if (!activity.isFinishing && !activity.isDestroyed) activity.finish()
		} catch (e: Exception) {
			Log.w(TAG, "finish failed: " + e.message)
		}
	}

	private fun readClipboardText(ctx: Context): String {
		return try {
			val cm = ctx.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return ""
			val clip = cm.primaryClip ?: return ""
			if (clip.itemCount <= 0) return ""
			clip.getItemAt(0)?.coerceToText(ctx)?.toString()?.trim() ?: ""
		} catch (e: Exception) {
			""
		}
	}

	private fun toast(ctx: Context, msg: String) {
		try {
			Toast.makeText(ctx.applicationContext, msg, Toast.LENGTH_SHORT).show()
		} catch (e: Exception) {
		}
	}
}
