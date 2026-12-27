package icu.emptycity.chargepro.data

import android.content.Context
import java.io.File

data class PowerSample(val t: Long, val total: Float, val ch: FloatArray)

// 10 秒一个点、保留 7 天；内存里另留最近 1 小时的 2 秒原始点给曲线用
class PowerHistory(context: Context) {
    private val file = File(context.filesDir, "power_history.csv")
    private val persisted = ArrayDeque<PowerSample>()
    private val live = ArrayDeque<PowerSample>()
    private var lastPersistT = 0L
    private var dirty = false

    companion object {
        const val PERSIST_STEP_MS = 10_000L
        const val KEEP_MS = 7L * 24 * 3600 * 1000
        const val LIVE_MS = 3600_000L
    }

    init { load() }

    @Synchronized
    fun add(total: Float, ch: FloatArray) {
        val now = System.currentTimeMillis()
        live.addLast(PowerSample(now, total, ch))
        while (live.isNotEmpty() && now - live.first().t > LIVE_MS) live.removeFirst()
        if (now - lastPersistT >= PERSIST_STEP_MS) {
            lastPersistT = now
            persisted.addLast(PowerSample(now, total, ch))
            while (persisted.isNotEmpty() && now - persisted.first().t > KEEP_MS) persisted.removeFirst()
            dirty = true
        }
    }

    @Synchronized
    fun liveSamples(): List<PowerSample> = live.toList()

    @Synchronized
    fun samplesSince(ms: Long): List<PowerSample> {
        val from = System.currentTimeMillis() - ms
        return persisted.filter { it.t >= from }
    }

    @Synchronized
    fun energyWh(ms: Long): Float {
        val s = samplesSince(ms)
        if (s.size < 2) return 0f
        var wh = 0.0
        for (i in 1 until s.size) {
            val dtH = (s[i].t - s[i - 1].t) / 3600_000.0
            if (s[i].t - s[i - 1].t in 1..30_000) wh += (s[i].total + s[i - 1].total) / 2 * dtH
        }
        return wh.toFloat()
    }

    @Synchronized
    fun peak(ms: Long): PowerSample? = samplesSince(ms).maxByOrNull { it.total }

    @Synchronized
    fun flush() {
        if (!dirty) return
        val atomic = android.util.AtomicFile(file)
        val output = try { atomic.startWrite() } catch (e: java.io.IOException) {
            android.util.Log.w("ChargePro", "Power history cannot be opened", e)
            return
        }
        try {
            val writer = output.bufferedWriter()
            persisted.forEach { s -> writer.write("${s.t},${s.total},${s.ch.joinToString(";")}\n") }
            writer.flush()
            atomic.finishWrite(output)
            dirty = false
        } catch (e: Exception) {
            atomic.failWrite(output)
            android.util.Log.w("ChargePro", "Power history save failed", e)
        }
    }

    private fun load() {
        if (!file.exists()) return
        val now = System.currentTimeMillis()
        runCatching {
            file.forEachLine { line ->
                val p = line.split(',')
                if (p.size >= 2) {
                    val t = p[0].toLongOrNull() ?: return@forEachLine
                    if (now - t > KEEP_MS) return@forEachLine
                    val total = p[1].toFloatOrNull() ?: return@forEachLine
                    val ch = p.getOrNull(2)?.split(';')?.mapNotNull { it.toFloatOrNull() }?.toFloatArray() ?: FloatArray(4)
                    persisted.addLast(PowerSample(t, total, ch))
                }
            }
        }
        lastPersistT = persisted.lastOrNull()?.t ?: 0L
    }
}
