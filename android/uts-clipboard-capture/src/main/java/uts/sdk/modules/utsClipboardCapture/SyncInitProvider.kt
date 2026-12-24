package uts.sdk.modules.utsClipboardCapture

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.net.Uri

// 在 Application.onCreate 之前安装主页面同步监听，
// 保证桌面快捷方式 / 小组件冷启动时，主页面创建的第一个回调就能捕获 ACTION_SYNC_NOW。
class SyncInitProvider : ContentProvider() {
	override fun onCreate(): Boolean {
		context?.let { SyncOnMainLauncher.install(it) }
		return true
	}

	override fun query(
		uri: Uri,
		projection: Array<String>?,
		selection: String?,
		selectionArgs: Array<String>?,
		sortOrder: String?
	): Cursor? = null

	override fun getType(uri: Uri): String? = null
	override fun insert(uri: Uri, values: ContentValues?): Uri? = null
	override fun delete(uri: Uri, selection: String?, selectionArgs: Array<String>?): Int = 0
	override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<String>?): Int = 0
}
