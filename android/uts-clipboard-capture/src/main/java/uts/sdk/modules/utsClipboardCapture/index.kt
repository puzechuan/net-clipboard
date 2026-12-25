@file:Suppress("UNCHECKED_CAST", "USELESS_CAST", "INAPPLICABLE_JVM_NAME", "UNUSED_ANONYMOUS_PARAMETER", "SENSELESS_COMPARISON", "NAME_SHADOWING", "UNNECESSARY_NOT_NULL_ASSERTION")
package uts.sdk.modules.utsClipboardCapture
import android.content.Intent
import android.provider.Settings
import io.dcloud.uniapp.*
import io.dcloud.uniapp.extapi.*
import io.dcloud.uniappxv.runtime.*
import io.dcloud.uts.*
import io.dcloud.uts.Map
import io.dcloud.uts.Set
import io.dcloud.uts.autoregister.UTSAutoRegister
import kotlin.properties.Delegates
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import io.dcloud.uts.UTSAndroid
typealias Configure = (enabled: Boolean) -> Unit
typealias DrainPending = () -> UTSArray<String>
typealias RequeuePending = (text: String) -> Unit
typealias MarkLocalWrite = (text: String) -> Unit
typealias IsAccessibilityEnabled = () -> Boolean
typealias OpenAccessibilitySettings = () -> Unit
typealias SetSyncConfig = (server: String, token: String, device: String, maxLength: String, deviceId: String) -> Unit
typealias IsIgnoringBatteryOptimizations = () -> Boolean
typealias RequestIgnoreBatteryOptimization = () -> Unit
typealias StartKeepAlive = () -> Unit
typealias StopKeepAlive = () -> Unit
typealias IsKeepAliveRunning = () -> Boolean
typealias RequestNotificationPermission = () -> Unit
typealias SetRemoteWrite = (enabled: Boolean) -> Unit
typealias FlushRemoteWrite = () -> Boolean
typealias RequestAddSyncTile = () -> Boolean
val SERVICE_SUFFIX = "uts.sdk.modules.utsClipboardCapture.ClipboardCaptureService"
val launchCtx = UTSAndroid.getAppContext()
if (launchCtx != null) {
    SyncOnMainLauncher.install(launchCtx)
}
val configure: Configure = fun(enabled: Boolean): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    SyncOnMainLauncher.install(ctx)
    CaptureStore.setEnabled(ctx, enabled)
}
val drainPending: DrainPending = fun(): UTSArray<String> {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return _uA()
    }
    val native = CaptureStore.drain(ctx)
    return UTSArray.fromNative(native)
}
val requeuePending: RequeuePending = fun(text: String): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    CaptureStore.requeue(ctx, text)
}
val markLocalWrite: MarkLocalWrite = fun(text: String): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    CaptureStore.markLocalWrite(ctx, text)
}
val isAccessibilityEnabled: IsAccessibilityEnabled = fun(): Boolean {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return false
    }
    try {
        val enabled = Settings.Secure.getInt(ctx.getContentResolver(), Settings.Secure.ACCESSIBILITY_ENABLED, 0)
        if (enabled === 0) {
            return false
        }
        val list = Settings.Secure.getString(ctx.getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES) ?: ""
        return list.indexOf(ctx.getPackageName() + "/" + SERVICE_SUFFIX) >= 0
    }
     catch (e: Throwable) {
        return false
    }
}
val openAccessibilitySettings: OpenAccessibilitySettings = fun(): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    val intent = Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)
    intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    ctx.startActivity(intent)
}
val setSyncConfig: SetSyncConfig = fun(server: String, token: String, device: String, maxLength: String, deviceId: String): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    CaptureStore.setSyncConfig(ctx, server, token, device, maxLength, deviceId)
    if (token.length === 0) {
        RemoteClipboardSyncer.clearPending(ctx)
    }
}
val startKeepAlive: StartKeepAlive = fun(): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    KeepAliveManager.start(ctx)
}
val stopKeepAlive: StopKeepAlive = fun(): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    KeepAliveManager.stop(ctx)
}
val isKeepAliveRunning: IsKeepAliveRunning = fun(): Boolean {
    return KeepAliveManager.isRunning()
}
val isIgnoringBatteryOptimizations: IsIgnoringBatteryOptimizations = fun(): Boolean {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return true
    }
    return KeepAliveManager.isIgnoringBatteryOptimizations(ctx)
}
val requestIgnoreBatteryOptimization: RequestIgnoreBatteryOptimization = fun(): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    KeepAliveManager.requestIgnoreBatteryOptimization(ctx)
}
val requestNotificationPermission: RequestNotificationPermission = fun(): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    KeepAliveManager.requestNotificationPermission(ctx)
}
val setRemoteWrite: SetRemoteWrite = fun(enabled: Boolean): Unit {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return
    }
    CaptureStore.setRemoteWrite(ctx, enabled)
    if (!enabled) {
        RemoteClipboardSyncer.clearPending(ctx)
    }
}
val flushRemoteWrite: FlushRemoteWrite = fun(): Boolean {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return false
    }
    return RemoteClipboardSyncer.flushPending(ctx)
}
val requestAddSyncTile: RequestAddSyncTile = fun(): Boolean {
    val ctx = UTSAndroid.getAppContext()
    if (ctx == null) {
        return false
    }
    return SyncTileManager.requestAddTile(ctx)
}
open class UniUTSMethodRegister {
    companion object {
        @UTSAutoRegister
        fun registerUTSMethod(): Unit {
            UTSBridge.registerUTSMethod("uts-clipboard-capture", fun(methodId: Number, params: kotlin.Array<Any?>): Any? {
                when (methodId) {
                    0 -> 
                        {
                            when (params.size) {
                                1 -> 
                                    return configure(params[0] as Boolean)
                                else -> 
                                    throw UTSError("configure parameters length error, got " + params.size + " parameters")
                            }
                        }
                    1 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return drainPending()
                                else -> 
                                    throw UTSError("drainPending parameters length error, got " + params.size + " parameters")
                            }
                        }
                    2 -> 
                        {
                            when (params.size) {
                                1 -> 
                                    return requeuePending(params[0] as String)
                                else -> 
                                    throw UTSError("requeuePending parameters length error, got " + params.size + " parameters")
                            }
                        }
                    3 -> 
                        {
                            when (params.size) {
                                1 -> 
                                    return markLocalWrite(params[0] as String)
                                else -> 
                                    throw UTSError("markLocalWrite parameters length error, got " + params.size + " parameters")
                            }
                        }
                    4 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return isAccessibilityEnabled()
                                else -> 
                                    throw UTSError("isAccessibilityEnabled parameters length error, got " + params.size + " parameters")
                            }
                        }
                    5 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return openAccessibilitySettings()
                                else -> 
                                    throw UTSError("openAccessibilitySettings parameters length error, got " + params.size + " parameters")
                            }
                        }
                    6 -> 
                        {
                            when (params.size) {
                                5 -> 
                                    return setSyncConfig(params[0] as String, params[1] as String, params[2] as String, params[3] as String, params[4] as String)
                                else -> 
                                    throw UTSError("setSyncConfig parameters length error, got " + params.size + " parameters")
                            }
                        }
                    7 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return startKeepAlive()
                                else -> 
                                    throw UTSError("startKeepAlive parameters length error, got " + params.size + " parameters")
                            }
                        }
                    8 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return stopKeepAlive()
                                else -> 
                                    throw UTSError("stopKeepAlive parameters length error, got " + params.size + " parameters")
                            }
                        }
                    9 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return isKeepAliveRunning()
                                else -> 
                                    throw UTSError("isKeepAliveRunning parameters length error, got " + params.size + " parameters")
                            }
                        }
                    10 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return isIgnoringBatteryOptimizations()
                                else -> 
                                    throw UTSError("isIgnoringBatteryOptimizations parameters length error, got " + params.size + " parameters")
                            }
                        }
                    11 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return requestIgnoreBatteryOptimization()
                                else -> 
                                    throw UTSError("requestIgnoreBatteryOptimization parameters length error, got " + params.size + " parameters")
                            }
                        }
                    12 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return requestNotificationPermission()
                                else -> 
                                    throw UTSError("requestNotificationPermission parameters length error, got " + params.size + " parameters")
                            }
                        }
                    13 -> 
                        {
                            when (params.size) {
                                1 -> 
                                    return setRemoteWrite(params[0] as Boolean)
                                else -> 
                                    throw UTSError("setRemoteWrite parameters length error, got " + params.size + " parameters")
                            }
                        }
                    14 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return flushRemoteWrite()
                                else -> 
                                    throw UTSError("flushRemoteWrite parameters length error, got " + params.size + " parameters")
                            }
                        }
                    15 -> 
                        {
                            when (params.size) {
                                0 -> 
                                    return requestAddSyncTile()
                                else -> 
                                    throw UTSError("requestAddSyncTile parameters length error, got " + params.size + " parameters")
                            }
                        }
                    else -> 
                        throw UTSError("methodId " + methodId + " not found in module uts-clipboard-capture")
                }
            }
            )
        }
    }
}
