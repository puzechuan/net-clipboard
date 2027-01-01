package uts.sdk.modules.utsClipboardCapture

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.os.Build
import android.util.Log
import android.widget.RemoteViews

// 桌面小组件：点击后直接进入主页面，在前台同步当前剪贴板，同步完成后自动关闭主页面。
// Android 10+ 只有前台应用/输入法可读取剪贴板，因此由主页面承接；
// 不使用透明悬浮 Activity，避免 ColorOS 桌面状态栏变黑与图标重载。
class SyncWidgetProvider : AppWidgetProvider() {
	override fun onUpdate(context: Context, appWidgetManager: AppWidgetManager, appWidgetIds: IntArray) {
		Log.i(TAG, "onUpdate ids=" + appWidgetIds.joinToString(","))
		for (appWidgetId in appWidgetIds) {
			updateWidget(context, appWidgetManager, appWidgetId)
		}
	}

	override fun onEnabled(context: Context) {
		super.onEnabled(context)
		Log.i(TAG, "widget enabled")
	}

	private fun updateWidget(context: Context, manager: AppWidgetManager, appWidgetId: Int) {
		val views = RemoteViews(context.packageName, R.layout.zetai_sync_widget)
		val intent = Intent(SyncOnMainLauncher.ACTION_SYNC_NOW).apply {
			component = ComponentName(context.packageName, "io.dcloud.uniappxv.UniAppActivity")
			addCategory(Intent.CATEGORY_DEFAULT)
			addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
		}
		val flags = PendingIntent.FLAG_UPDATE_CURRENT or
			(if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) PendingIntent.FLAG_IMMUTABLE else 0)
		val pendingIntent = PendingIntent.getActivity(context, 0, intent, flags)
		views.setOnClickPendingIntent(R.id.zetai_widget_root, pendingIntent)
		views.setOnClickPendingIntent(R.id.zetai_widget_icon, pendingIntent)
		views.setOnClickPendingIntent(R.id.zetai_widget_title, pendingIntent)
		views.setOnClickPendingIntent(R.id.zetai_widget_subtitle, pendingIntent)
		manager.updateAppWidget(appWidgetId, views)
		Log.i(TAG, "updateWidget id=" + appWidgetId + " action=" + intent.action + " target=" + intent.component)
	}

	companion object {
		private const val TAG = "ZetaiWidget"

		// App 回到前台时重绑所有已添加的小组件：ColorOS 在进程重启后可能丢失
		// RemoteViews 的点击 PendingIntent，重新 updateAppWidget 可恢复「点击直接同步」。
		fun updateAll(context: Context) {
			try {
				val manager = AppWidgetManager.getInstance(context)
				val ids = manager.getAppWidgetIds(ComponentName(context, SyncWidgetProvider::class.java))
				if (ids.isNotEmpty()) {
					SyncWidgetProvider().onUpdate(context, manager, ids)
				}
			} catch (e: Exception) {
				Log.w(TAG, "updateAll failed: " + e.message)
			}
		}
	}
}
