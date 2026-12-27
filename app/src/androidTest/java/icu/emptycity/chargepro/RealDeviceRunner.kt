package icu.emptycity.chargepro

import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.graphics.Bitmap
import android.os.Bundle
import android.os.SystemClock
import android.view.KeyEvent
import android.view.accessibility.AccessibilityNodeInfo
import java.io.File

/** Read-only real-device verification: connects and screenshots, never writes device state. */
class RealDeviceRunner : Instrumentation() {
    private val host = "192.168.10.129"
    private val results = mutableListOf<String>()
    override fun onCreate(arguments: Bundle?) { super.onCreate(arguments); start() }
    override fun onStart() {
        try {
            targetContext.startActivity(Intent(targetContext, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            waitText("ChargePro", 20000)
            click("离线")
            waitText("连接设备")
            val edit = waitNode { it.isEditable }
            check(edit.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, Bundle().apply {
                putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, host)
            }))
            click("连接此地址")
            waitText("设备在线", 25000)
            back()
            waitText("在线", 20000)
            SystemClock.sleep(2500)
            shot("real-01-monitor")
            click("协议"); waitText("快充协议"); SystemClock.sleep(1200); shot("real-02-protocol"); back()
            click("显示"); waitText("屏幕亮度"); SystemClock.sleep(800); shot("real-03-display"); back()
            click("更多"); waitText("设备 · 情侣 · 主题"); SystemClock.sleep(800); shot("real-04-more"); back()
            click("大屏"); waitText("WATT"); SystemClock.sleep(1200); shot("real-05-big"); back()
            results += "PASS read-only real device $host"
            finish(Activity.RESULT_OK, Bundle().apply { putString("stream", results.joinToString("\n")) })
        } catch (e: Throwable) {
            runCatching { shot("real-failure") }
            finish(Activity.RESULT_CANCELED, Bundle().apply { putString("stream", results.joinToString("\n") + "\nFAIL " + e.stackTraceToString()) })
        }
    }
    private fun all(n: AccessibilityNodeInfo?): List<AccessibilityNodeInfo> {
        if (n == null) return emptyList()
        val out = mutableListOf(n)
        for (i in 0 until n.childCount) out += all(n.getChild(i))
        return out
    }
    private fun nodes() = all(uiAutomation.rootInActiveWindow)
    private fun waitNode(timeout: Long = 12000, p: (AccessibilityNodeInfo) -> Boolean): AccessibilityNodeInfo {
        val end = SystemClock.uptimeMillis() + timeout
        while (SystemClock.uptimeMillis() < end) {
            nodes().firstOrNull { it.isVisibleToUser && p(it) }?.let { return it }
            SystemClock.sleep(150)
        }
        error("node not found")
    }
    private fun waitText(s: String, timeout: Long = 12000) = waitNode(timeout) { it.text?.toString() == s || it.contentDescription?.toString() == s }
    private fun click(s: String) {
        val end = SystemClock.uptimeMillis() + 15000
        while (SystemClock.uptimeMillis() < end) {
            val n = nodes().firstOrNull { it.isVisibleToUser && (it.text?.toString() == s || it.contentDescription?.toString() == s) }
            if (n != null) {
                var c: AccessibilityNodeInfo? = n
                while (c != null && !c.isClickable) c = c.parent
                if (c != null && c.isEnabled && c.performAction(AccessibilityNodeInfo.ACTION_CLICK)) { SystemClock.sleep(700); return }
            }
            SystemClock.sleep(250)
        }
        error("cannot click $s")
    }
    private fun back() { sendKeyDownUpSync(KeyEvent.KEYCODE_BACK); SystemClock.sleep(600) }
    private fun shot(name: String) {
        SystemClock.sleep(300)
        val img = uiAutomation.takeScreenshot() ?: error("no screenshot")
        val dir = File(targetContext.getExternalFilesDir(null), "real").apply { mkdirs() }
        File(dir, "$name.png").outputStream().use { img.compress(Bitmap.CompressFormat.PNG, 100, it) }
        img.recycle()
        results += "SCREEN $name"
    }
}
