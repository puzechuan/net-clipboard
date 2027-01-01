package uts.sdk.modules.utsClipboardCapture

import android.app.PendingIntent
import android.content.Intent
import android.os.Build
import android.service.quicksettings.Tile
import android.service.quicksettings.TileService
import android.util.Log

// 控制中心（快捷设置）里的「ZETAI 同步」按钮：
// 仅登录后由 SyncTileManager 启用组件（未登录时系统控制中心无法添加）；
// 点按后拉起透明的 SyncNowActivity，在前台完成「上传当前剪贴板 + 拉取其他设备内容」。
class SyncTileService : TileService() {
	override fun onStartListening() {
		super.onStartListening()
		try {
			val tile = qsTile ?: return
			if (SyncTileManager.isLoggedIn(applicationContext)) {
				tile.state = Tile.STATE_INACTIVE
				if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
					tile.subtitle = getString(R.string.zetai_tile_subtitle)
				}
			} else {
				tile.state = Tile.STATE_UNAVAILABLE
			}
			tile.updateTile()
		} catch (e: Exception) {
			Log.w(TAG, "update tile failed: " + e.message)
		}
	}

	override fun onClick() {
		super.onClick()
		if (!SyncTileManager.isLoggedIn(applicationContext)) return
		try {
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && isLocked) {
				unlockAndRun { launchSync() }
			} else {
				launchSync()
			}
		} catch (e: Exception) {
			Log.w(TAG, "onClick failed: " + e.message)
		}
	}

	private fun launchSync() {
		val app = applicationContext
		val intent = Intent(app, SyncNowActivity::class.java).apply {
			addFlags(
				Intent.FLAG_ACTIVITY_NEW_TASK
					or Intent.FLAG_ACTIVITY_NO_ANIMATION
					or Intent.FLAG_ACTIVITY_EXCLUDE_FROM_RECENTS
			)
		}
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
			var flags = PendingIntent.FLAG_UPDATE_CURRENT
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
				flags = flags or PendingIntent.FLAG_IMMUTABLE
			}
			val pending = PendingIntent.getActivity(app, 3, intent, flags)
			startActivityAndCollapse(pending)
		} else {
			@Suppress("DEPRECATION")
			startActivityAndCollapse(intent)
		}
	}

	companion object {
		private const val TAG = "ZetaiTile"
	}
}
