package uts.sdk.modules.utsClipboardCapture

import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log

// 常驻前台服务：提升进程优先级，减少系统在后台清理时连同无障碍服务一起杀掉；
// 同时每 4 秒轮询一次服务端，把其他设备复制的内容写入本机剪贴板（可在设置里开关）。
class KeepAliveService : Service() {
	private val channelId = "zetai_sync_keepalive"
	private val pollHandler = Handler(Looper.getMainLooper())
	private val pollRunnable = object : Runnable {
		override fun run() {
			// 常驻服务存活时顺带每小时上报一次登录状态（内部按时间节流）
			SessionHeartbeat.maybeReport(applicationContext)
			RemoteClipboardSyncer.poll(applicationContext)
			pollHandler.postDelayed(this, REMOTE_POLL_INTERVAL_MS)
		}
	}

	override fun onBind(intent: Intent?): IBinder? = null

	override fun onCreate() {
		super.onCreate()
		ensureChannel()
	}

	override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
		try {
			val notification = buildNotification()
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
				startForeground(NOTIFY_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
			} else {
				startForeground(NOTIFY_ID, notification)
			}
			KeepAliveManager.running = true
		} catch (e: Exception) {
			Log.w(TAG, "startForeground failed: " + e.message)
			KeepAliveManager.running = false
			stopSelf()
			return START_NOT_STICKY
		}
		// 立刻检查一次（二次启动时可能已有待写入的远程内容），随后按间隔轮询
		pollHandler.removeCallbacks(pollRunnable)
		pollHandler.post(pollRunnable)
		return START_STICKY
	}

	override fun onDestroy() {
		KeepAliveManager.running = false
		pollHandler.removeCallbacks(pollRunnable)
		super.onDestroy()
	}

	private fun ensureChannel() {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
		try {
			val manager = getSystemService(NotificationManager::class.java) ?: return
			if (manager.getNotificationChannel(channelId) != null) return
			val channel = NotificationChannel(
				channelId,
				getString(R.string.zetai_keepalive_channel),
				NotificationManager.IMPORTANCE_LOW
			)
			channel.description = getString(R.string.zetai_keepalive_channel_desc)
			channel.setShowBadge(false)
			channel.enableVibration(false)
			channel.setSound(null, null)
			manager.createNotificationChannel(channel)
		} catch (e: Exception) {
			Log.w(TAG, "create channel failed: " + e.message)
		}
	}

	@SuppressLint("InlinedApi")
	private fun buildNotification(): Notification {
		val launch = packageManager.getLaunchIntentForPackage(packageName)?.apply {
			addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
		}
		var pending: PendingIntent? = null
		if (launch != null) {
			val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
				PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
			} else {
				PendingIntent.FLAG_UPDATE_CURRENT
			}
			pending = PendingIntent.getActivity(this, 0, launch, flags)
		}

		val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
			Notification.Builder(this, channelId)
		} else {
			Notification.Builder(this)
		}
		builder.setSmallIcon(R.drawable.ic_zetai_notify)
			.setContentTitle(getString(R.string.zetai_keepalive_title))
			.setContentText(getString(R.string.zetai_keepalive_text))
			.setOngoing(true)
			.setOnlyAlertOnce(true)
			.setShowWhen(false)
			.setCategory(Notification.CATEGORY_SERVICE)
			.setVisibility(Notification.VISIBILITY_PUBLIC)
		if (pending != null) builder.setContentIntent(pending)
		return builder.build()
	}

	companion object {
		private const val TAG = "ZetaiKeepAlive"
		private const val NOTIFY_ID = 20261223
		private const val REMOTE_POLL_INTERVAL_MS = 4000L
	}
}
