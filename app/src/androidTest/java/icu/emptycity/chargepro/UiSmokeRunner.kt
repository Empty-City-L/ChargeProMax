package icu.emptycity.chargepro

import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Rect
import android.os.Bundle
import android.os.SystemClock
import android.view.KeyEvent
import android.view.accessibility.AccessibilityNodeInfo
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

class UiSmokeRunner : Instrumentation() {
    private val results = mutableListOf<String>()
    override fun onCreate(arguments: Bundle?) { super.onCreate(arguments); start() }
    override fun onStart() {
        try {
            targetContext.startActivity(Intent(targetContext, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            waitText("ChargePro")
            shot("01-offline")
            click("离线")
            waitText("连接设备")
            val edit = waitNode { it.isEditable }
            check(edit.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, Bundle().apply { putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, "127.0.0.1:8765") }))
            click("连接此地址")
            waitText("设备在线", 20_000)
            back()
            waitText("在线")
            shot("02-tech-monitor")
            // line-comp slope toggle: 100 -> 65 -> 100
            clickDesc("线补，")
            waitDesc("65mV/A")
            clickDesc("线补，")
            waitDesc("100mV/A")
            // night toggle: on=40, off restores previous (80)
            clickDesc("夜间，")
            waitDesc("背光 40%")
            shot("02b-night-on")
            clickDesc("夜间，")
            waitDesc("背光 80%")
            click("协议")
            waitText("快充协议")
            waitText("已同步", 20_000)
            click("四路关 PPS")
            waitText("四路开 PPS", 20_000)
            shot("03-protocol")
            click("四路开 PPS")
            waitText("四路关 PPS", 20_000)
            click("显示")
            waitText("屏幕亮度")
            click("40%")
            SystemClock.sleep(1200)
            click("蓝白卡片")
            SystemClock.sleep(1200)
            shot("04-display")
            click("更多")
            waitText("设备 · 情侣 · 主题")
            shot("05-more")
            for ((tile, header) in listOf("校准" to "电压电流校准", "网络" to "网络设置", "时间" to "时间同步", "天气" to "天气", "两张卡片" to "留言与纪念日", "功率记录" to "功率记录")) {
                scrollTop()
                click(tile)
                waitText(header)
                shot("screen-$tile")
                back()
                waitText("设备 · 情侣 · 主题")
            }
            scrollTop()
            clickContaining("风扇 ·")
            waitText("自动曲线")
            shot("06-fan")
            back()
            click("情侣空间", scroll = true)
            click("监控")
            waitText("ChargePro")
            shot("07-love-monitor")
            click("更多")
            click("浅蓝", scroll = true)
            click("监控")
            shot("08-sky-monitor")
            click("大屏")
            waitText("WATT")
            shot("09-big-portrait")
            uiAutomation.setRotation(1)
            SystemClock.sleep(1400)
            shot("10-big-landscape")
            click("八口")
            shot("11-eight-landscape")
            uiAutomation.setRotation(0)
            SystemClock.sleep(1000)
            back()
            click("显示")
            clickAfterHeader("图片与文件")
            waitText("设备文件")
            shot("12-files-empty")
            back()
            back()
            waitText("ChargePro")
            results += "PASS: navigation, protocol toggles, brightness, style, three themes, landscape, all detail screens"
            val out = Bundle().apply { putString("stream", results.joinToString("\n")); putString("screenshots", File(targetContext.getExternalFilesDir(null), "smoke").absolutePath) }
            finish(Activity.RESULT_OK, out)
        } catch (e: Throwable) {
            runCatching { shot("failure"); File(targetContext.getExternalFilesDir(null), "smoke/failure-tree.txt").writeText(tree()) }
            finish(Activity.RESULT_CANCELED, Bundle().apply { putString("stream", results.joinToString("\n") + "\nFAIL " + e.stackTraceToString() + "\nTREE\n" + tree()) })
        } finally { runCatching { uiAutomation.setRotation(-2) } }
    }

    private fun all(node: AccessibilityNodeInfo?): List<AccessibilityNodeInfo> {
        if (node == null) return emptyList()
        val out = mutableListOf(node)
        for (i in 0 until node.childCount) out += all(node.getChild(i))
        return out
    }
    private fun nodes() = all(uiAutomation.rootInActiveWindow)
    private fun tree() = nodes().joinToString("\n") { "${it.className}: ${it.text} | ${it.contentDescription} click=${it.isClickable} visible=${it.isVisibleToUser}" }
    private fun waitNode(timeout: Long = 10000, predicate: (AccessibilityNodeInfo) -> Boolean): AccessibilityNodeInfo {
        val end = SystemClock.uptimeMillis() + timeout
        while (SystemClock.uptimeMillis() < end) {
            nodes().firstOrNull { it.isVisibleToUser && predicate(it) }?.let { return it }
            SystemClock.sleep(150)
        }
        error("UI node not found; ${tree()}")
    }
    private fun waitText(s: String, timeout: Long = 10000) = waitNode(timeout) { it.text?.toString() == s || it.contentDescription?.toString() == s }
    private fun waitDesc(s: String, timeout: Long = 15000) = waitNode(timeout) { it.contentDescription?.toString()?.contains(s) == true }
    private fun clickDesc(prefix: String) = clickNode(waitNode { it.contentDescription?.toString()?.startsWith(prefix) == true })
    private fun clickNode(node: AccessibilityNodeInfo) {
        val label = node.text?.toString()
        val desc = node.contentDescription?.toString()
        val end = SystemClock.uptimeMillis() + 15000
        var last: AccessibilityNodeInfo? = null
        while (SystemClock.uptimeMillis() < end) {
            val fresh = nodes().firstOrNull { it.isVisibleToUser && ((label != null && it.text?.toString() == label) || (desc != null && it.contentDescription?.toString() == desc)) } ?: node
            var candidate: AccessibilityNodeInfo? = fresh
            while (candidate != null && !candidate.isClickable) candidate = candidate.parent
            last = candidate
            if (candidate != null && candidate.isEnabled && candidate.performAction(AccessibilityNodeInfo.ACTION_CLICK)) {
                SystemClock.sleep(700)
                return
            }
            SystemClock.sleep(250)
        }
        error("Unable to click $label (enabled=${last?.isEnabled})")
    }
    private fun click(s: String, scroll: Boolean = false) {
        if (scroll) {
            repeat(9) {
                nodes().firstOrNull { it.isVisibleToUser && (it.text?.toString() == s || it.contentDescription?.toString() == s) }?.let { n -> clickNode(n); return }
                nodes().firstOrNull { it.isScrollable }?.performAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)
                SystemClock.sleep(400)
            }
        }
        clickNode(waitText(s))
    }
    private fun clickContaining(s: String) = clickNode(waitNode { it.text?.contains(s) == true })
    private fun clickAfterHeader(header: String) {
        repeat(10) {
            val flat = nodes()
            val idx = flat.indexOfFirst { it.isVisibleToUser && it.text?.toString() == header }
            if (idx >= 0) {
                val target = flat.drop(idx + 1).firstOrNull { it.isClickable && it.isVisibleToUser }
                if (target != null && target.isEnabled && target.performAction(AccessibilityNodeInfo.ACTION_CLICK)) {
                    SystemClock.sleep(700); return
                }
            }
            flat.firstOrNull { it.isScrollable }?.performAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)
            SystemClock.sleep(350)
        }
        error("No clickable row after header $header")
    }
    private fun scrollTop() {
        repeat(5) {
            val node = nodes().firstOrNull { it.isScrollable } ?: return
            if (!node.performAction(AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD)) return
            SystemClock.sleep(180)
        }
    }
    private fun back() { sendKeyDownUpSync(KeyEvent.KEYCODE_BACK); SystemClock.sleep(600) }
    private fun shot(name: String) {
        SystemClock.sleep(400)
        val image = uiAutomation.takeScreenshot() ?: error("Screenshot unavailable")
        val dir = File(targetContext.getExternalFilesDir(null), "smoke").apply { mkdirs() }
        File(dir, "$name.png").outputStream().use { image.compress(Bitmap.CompressFormat.PNG, 100, it) }
        image.recycle()
        results += "SCREEN $name"
    }
}
