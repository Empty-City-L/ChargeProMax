package icu.emptycity.chargepro.ui.screens

import android.view.WindowManager
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.Meas
import icu.emptycity.chargepro.data.Ports
import icu.emptycity.chargepro.data.PowerSample
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.Screen
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassIconButton
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.Segmented
import kotlinx.coroutines.delay

@Composable
fun KeepScreenOn() {
    val ctx = LocalContext.current
    DisposableEffect(Unit) {
        val w = (ctx as? android.app.Activity)?.window
        w?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        onDispose { w?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) }
    }
}

@Composable
fun BigPowerScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val meas by vm.meas.collectAsStateWithLifecycle()
    val status by vm.status.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val tick by vm.measTick.collectAsStateWithLifecycle()
    val hasReading = tick > 0L
    var mode by remember { mutableIntStateOf(vm.prefs.bigMode.coerceIn(0, 2)) }
    val samples = remember(vm, tick) { vm.history.liveSamples() }
    KeepScreenOn()

    BoxWithConstraints(
        Modifier.fillMaxSize()
            .background(Brush.radialGradient(listOf(t.glow.copy(alpha = t.glow.alpha * 0.45f), Color.Transparent), radius = 900f))
            .safeDrawingPadding()
    ) {
        val landscape = maxWidth > maxHeight
        val numberHeight = if (landscape) (maxHeight * 0.30f).coerceIn(60.dp, 130.dp) else 170.dp
        Column(Modifier.fillMaxSize().padding(horizontal = 16.dp, vertical = 6.dp)) {
            // Navigation and explicit mode selection stay above the scrolling content.
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                GlassIconButton("‹", onClick = { nav.tab = Screen.MONITOR })
                Spacer(Modifier.width(10.dp))
                Column(Modifier.weight(1f)) {
                    Text("${status.ap.ifBlank { "ChargePro" }} · 常亮", color = t.ink, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(
                        when { !hasReading -> "等待设备读数"; !online -> "离线 · 以下为上次读数（已过期）"; else -> "实时总输出" },
                        color = if (online) t.success else t.warn,
                        style = MaterialTheme.typography.labelSmall
                    )
                }
            }
            Segmented(listOf("总功率", "八口", "曲线"), mode, {
                mode = it
                vm.prefs.bigMode = it
            }, Modifier.padding(vertical = 6.dp))
            Column(
                Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState()).padding(bottom = 8.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                when (mode) {
                    0 -> if (landscape) {
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(20.dp), verticalAlignment = Alignment.CenterVertically) {
                            BigTotal(meas, hasReading, numberHeight, Modifier.weight(1.15f))
                            ChannelShares(meas, hasReading, Modifier.weight(1f))
                        }
                    } else {
                        BigTotal(meas, hasReading, numberHeight, Modifier.fillMaxWidth())
                        ChannelShares(meas, hasReading, Modifier.fillMaxWidth().padding(top = 12.dp))
                    }
                    1 -> {
                        FittedPowerText(if (hasReading) "${f1(meas.totalOut)} W" else "— W", MaterialTheme.typography.displayMedium, 64.dp)
                        Ports.displayOrder.chunked(if (landscape) 4 else 2).forEach { row ->
                            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                                row.forEach { idx ->
                                    if (hasReading) {
                                        PortCard(idx, meas.ports[idx], Modifier.weight(1f)) { nav.push(Screen.PORT, idx) }
                                    } else {
                                        GlassCard(Modifier.weight(1f)) {
                                            Text(Ports.name(idx), color = t.ink)
                                            Text("— W", color = t.muted, style = MaterialTheme.typography.titleLarge)
                                            Text("暂无读数", color = t.muted, style = MaterialTheme.typography.labelSmall)
                                        }
                                    }
                                }
                            }
                        }
                    }
                    else -> {
                        Text("最近 10 分钟 · 总输出", color = t.muted, style = MaterialTheme.typography.labelMedium)
                        FittedPowerText(if (hasReading) "${f1(meas.totalOut)} W" else "— W", MaterialTheme.typography.displayMedium, 64.dp)
                        PowerCurve(samples, Modifier.fillMaxWidth().height(if (landscape) 130.dp else 260.dp))
                        Text("横轴按采样时间定位；超过 30 秒的缺口不连线。", color = t.muted2, style = MaterialTheme.typography.labelSmall)
                    }
                }
            }
        }
    }
}

@Composable
private fun BigTotal(meas: Meas, hasReading: Boolean, numberHeight: Dp, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        FittedPowerText(if (hasReading) f1(meas.totalOut) else "—", MaterialTheme.typography.displayLarge.copy(fontSize = 180.sp), numberHeight)
        Text("WATT", color = t.muted, style = MaterialTheme.typography.labelLarge.copy(letterSpacing = 4.sp))
        Row(Modifier.fillMaxWidth().padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            BigKv("输入", if (hasReading && meas.inaOk) "${f2(meas.vin)} V" else "—", Modifier.weight(1f))
            BigKv("电流", if (hasReading && meas.inaOk) "${f2(meas.iin)} A" else "—", Modifier.weight(1f))
            BigKv("温度", if (hasReading && meas.tmpOk) "${f1(meas.temp)} ℃" else "—", Modifier.weight(1f))
        }
    }
}

@Composable
private fun ChannelShares(meas: Meas, hasReading: Boolean, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Column(modifier, verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text("通道输出占比 · 占总输出功率", color = t.muted, style = MaterialTheme.typography.labelMedium)
        for (ch in 0 until 4) {
            val power = meas.channelPower(ch)
            val share = if (hasReading && meas.totalOut > 0f) (power / meas.totalOut).coerceIn(0f, 1f) else 0f
            Column {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("通道 ${ch + 1}", color = t.ink, style = MaterialTheme.typography.labelMedium)
                    Text(if (hasReading) "${f1(power)} W · ${f1(share * 100)}%" else "—", color = t.ink, style = MaterialTheme.typography.labelMedium)
                }
                PowerBar(share, Modifier.fillMaxWidth().padding(top = 4.dp), height = 8.dp)
            }
        }
    }
}

@Composable
private fun BigKv(label: String, value: String, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        Text(label, color = t.muted, style = MaterialTheme.typography.labelMedium)
        FittedPowerText(value, MaterialTheme.typography.titleLarge, 32.dp)
    }
}

@Composable
private fun FittedPowerText(text: String, style: TextStyle, height: Dp) {
    val measurer = rememberTextMeasurer()
    val density = LocalDensity.current
    BoxWithConstraints(Modifier.fillMaxWidth().height(height), contentAlignment = Alignment.Center) {
        val widthPx = constraints.maxWidth
        val heightPx = with(density) { height.roundToPx() }
        val fittedStyle = remember(text, style, widthPx, heightPx, density, measurer) {
            var low = 0.1f
            var high = style.fontSize.value
            repeat(16) {
                val candidate = (low + high) / 2f
                val layout = measurer.measure(
                    text, style.copy(fontSize = candidate.sp, lineHeight = (candidate * 1.08f).sp),
                    softWrap = false, maxLines = 1
                )
                if (layout.size.width <= widthPx && layout.size.height <= heightPx) low = candidate else high = candidate
            }
            style.copy(fontSize = low.sp, lineHeight = (low * 1.08f).sp, textAlign = TextAlign.Center)
        }
        GradientText(text, fittedStyle, Modifier.fillMaxWidth())
    }
}

private data class CurvePoint(val sample: PowerSample, val segment: Int)

// Mark real gaps BEFORE reducing points, so downsampling does not invent gaps or bridge them.
private fun reducedCurve(samples: List<PowerSample>): List<CurvePoint> {
    var segment = 0
    var previous: Long? = null
    val points = samples.filter { it.total.isFinite() && it.total >= 0f }.sortedBy { it.t }.map { sample ->
        previous?.let { if (sample.t - it > 30_000L) segment++ }
        previous = sample.t
        CurvePoint(sample, segment)
    }
    if (points.size <= 700) return points
    // Keep endpoints and each bucket's extrema (at most 700 points), including short peaks.
    val result = ArrayList<CurvePoint>(700)
    result.add(points.first())
    for (bucket in 0 until 349) {
        val from = 1 + ((points.size - 2).toLong() * bucket / 349).toInt()
        val end = 1 + ((points.size - 2).toLong() * (bucket + 1) / 349).toInt()
        var min = from
        var max = from
        for (i in from until end) {
            if (points[i].sample.total < points[min].sample.total) min = i
            if (points[i].sample.total > points[max].sample.total) max = i
        }
        result.add(points[minOf(min, max)])
        if (min != max) result.add(points[maxOf(min, max)])
    }
    result.add(points.last())
    return result
}

@Composable
fun PowerCurve(samples: List<PowerSample>, modifier: Modifier = Modifier, windowMs: Long = 600_000L) {
    val t = LocalTheme.current
    val points = remember(samples) { reducedCurve(samples) }
    // Keep the time axis moving even after the device stops delivering samples.
    val clock = produceState(System.currentTimeMillis()) {
        while (true) {
            delay(1_000L)
            value = System.currentTimeMillis()
        }
    }
    Canvas(modifier.clip(MaterialTheme.shapes.medium).background(t.chipOff)) {
        val pad = 12.dp.toPx()
        val w = size.width - pad * 2
        val h = size.height - pad * 2
        if (w <= 0f || h <= 0f || windowMs <= 0L) return@Canvas
        val now = clock.value
        val visible = points.filter { it.sample.t in (now - windowMs)..now }
        val maxV = (visible.maxOfOrNull { it.sample.total } ?: 10f).coerceAtLeast(10f) * 1.15f
        for (i in 1..3) {
            val y = pad + h * i / 4f
            drawLine(t.muted2.copy(alpha = 0.25f), Offset(pad, y), Offset(pad + w, y), 1f)
        }
        if (visible.isEmpty()) return@Canvas
        fun point(s: PowerSample) = Offset(
            pad + w * (1.0 - (now - s.t).toDouble() / windowMs).toFloat(),
            pad + h * (1f - s.total / maxV)
        )
        visible.groupBy { it.segment }.values.forEach { run ->
            val path = Path()
            val fill = Path()
            val first = point(run.first().sample)
            path.moveTo(first.x, first.y)
            fill.moveTo(first.x, pad + h)
            fill.lineTo(first.x, first.y)
            run.drop(1).forEach {
                val p = point(it.sample)
                path.lineTo(p.x, p.y)
                fill.lineTo(p.x, p.y)
            }
            val last = point(run.last().sample)
            fill.lineTo(last.x, pad + h)
            fill.close()
            if (run.size == 1) drawCircle(t.accent, 2.dp.toPx(), first)
            else {
                drawPath(fill, Brush.verticalGradient(listOf(t.accent.copy(alpha = 0.35f), Color.Transparent)))
                drawPath(path, Brush.horizontalGradient(t.accentGradient), style = Stroke(2.5.dp.toPx(), cap = StrokeCap.Round))
            }
        }
        val last = point(visible.last().sample)
        drawCircle(t.accent.copy(alpha = 0.35f), 9.dp.toPx(), last)
        drawCircle(Color.White, 4.dp.toPx(), last)
    }
}
