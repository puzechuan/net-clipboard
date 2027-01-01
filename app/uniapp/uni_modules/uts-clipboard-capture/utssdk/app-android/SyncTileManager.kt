package uts.sdk.modules.utsClipboardCapture

import android.app.StatusBarManager
import android.content.ComponentName
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.drawable.Icon
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.service.quicksettings.TileService
import android.util.Log
import android.widget.Toast
import java.util.concurrent.Executor

// 控制中心（快捷设置）同步磁贴的登录门槛管理：
// 未登录时禁用 SyncTileService 组件，系统控制中心的「编辑/添加磁贴」列表里不会出现它；
// 登录（setSyncConfig 写入 token）后启用，退出登录时再次禁用并自动从控制中心移除。
object SyncTileManager {
	private const val TAG = "ZetaiTile"

	private fun component(ctx: Context): ComponentName =
		ComponentName(ctx.packageName, SyncTileService::class.java.name)

	fun setLoggedIn(ctx: Context, loggedIn: Boolean) {
		val app = ctx.applicationContext
		try {
			val pm = app.packageManager
			val comp = component(app)
			val current = pm.getComponentEnabledSetting(comp)
			val enabled = current == PackageManager.COMPONENT_ENABLED_STATE_ENABLED
			if (loggedIn == enabled) return
			if (loggedIn) {
				pm.setComponentEnabledSetting(
					comp,
					PackageManager.COMPONENT_ENABLED_STATE_ENABLED,
					PackageManager.DONT_KILL_APP
				)
				requestListening(app, comp)
			} else {
				pm.setComponentEnabledSetting(
					comp,
					PackageManager.COMPONENT_ENABLED_STATE_DISABLED,
					PackageManager.DONT_KILL_APP
				)
			}
			Log.i(TAG, "tile component " + (if (loggedIn) "enabled" else "disabled"))
		} catch (e: Exception) {
			Log.w(TAG, "toggle tile failed: " + e.message)
		}
	}

	private fun requestListening(ctx: Context, comp: ComponentName) {
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.N) return
		try {
			TileService.requestListeningState(ctx, comp)
		} catch (e: Exception) {
			Log.w(TAG, "requestListeningState failed: " + e.message)
		}
	}

	// 设置页「添加到控制中心」：Android 13+ 弹系统确认框，结果用 Toast 提示；
	// 低版本或请求失败返回 false，由页面给出「在控制中心编辑中添加」的指引。
	fun requestAddTile(ctx: Context): Boolean {
		val app = ctx.applicationContext
		if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return false
		if (!isLoggedIn(app)) {
			toast(app, app.getString(R.string.zetai_tile_add_need_login))
			return true
		}
		return try {
			// 登录后正常已启用；这里再兜底一次，避免组件状态被系统重置
			setLoggedIn(app, true)
			val sbm = app.getSystemService(Context.STATUS_BAR_SERVICE) as? StatusBarManager ?: return false
			val comp = component(app)
			val label = app.getString(R.string.zetai_tile_label)
			val icon = Icon.createWithResource(app, R.drawable.ic_zetai_notify)
			val executor = Executor { command -> Handler(Looper.getMainLooper()).post(command) }
			sbm.requestAddTileService(comp, label, icon, executor) { result ->
				val msg = when (result) {
					StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ADDED -> R.string.zetai_tile_add_done
					StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ALREADY_ADDED -> R.string.zetai_tile_add_already
					StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_NOT_ADDED -> R.string.zetai_tile_add_cancelled
					3 -> R.string.zetai_tile_add_cancelled // TILE_ADD_REQUEST_RESULT_DIALOG_DISMISSED（@hide）
					StatusBarManager.TILE_ADD_REQUEST_ERROR_APP_NOT_IN_FOREGROUND -> R.string.zetai_tile_add_need_foreground
					else -> R.string.zetai_tile_add_failed
				}
				toast(app, app.getString(msg))
			}
			true
		} catch (e: Exception) {
			Log.w(TAG, "requestAddTile failed: " + e.message)
			false
		}
	}

	fun isLoggedIn(ctx: Context): Boolean {
		val cfg = CaptureStore.getSyncConfig(ctx)
		return cfg.server.isNotEmpty() && cfg.token.isNotEmpty() && cfg.device.isNotEmpty()
	}

	private fun toast(ctx: Context, msg: String) {
		try {
			Toast.makeText(ctx, msg, Toast.LENGTH_SHORT).show()
		} catch (e: Exception) {
		}
	}
}
