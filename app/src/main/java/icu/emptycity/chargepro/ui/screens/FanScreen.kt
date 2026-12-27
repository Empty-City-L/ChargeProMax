package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ProgressRing
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle
import kotlin.math.abs
import kotlin.math.roundToInt

private enum class FanConfirmation { OFF, LOWER_MAX, MANUAL_OFF }

@Composable
fun FanScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val fan by vm.fan.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    var manual by remember { mutableFloatStateOf(fan.manual.toFloat()) }
    var start by remember { mutableFloatStateOf(fan.start) }
    var full by remember { mutableFloatStateOf(fan.full) }
    var minp by remember { mutableFloatStateOf(fan.minp.toFloat()) }
    var max by remember { mutableFloatStateOf(fan.max.toFloat()) }
    var floor by remember { mutableFloatStateOf(fan.floor) }
    var manualDirty by remember { mutableStateOf(false) }
    var curveDirty by remember { mutableStateOf(false) }
    var confirmation by remember { mutableStateOf<FanConfirmation?>(null) }
    val canWrite = online && !busy
    val editable = canWrite && confirmation == null
    val curveValid = start in 0f..120f && full in 1f..150f && full >= start + 1f &&
        minp in 0f..100f && max in minp..100f && floor in 45f..90f

    LaunchedEffect(fan, busy) {
        // A request is not an acknowledgement. Preserve drafts on failure/mismatched echoes.
        if (!busy && manualDirty && fan.manual == manual.toInt()) manualDirty = false
        if (!busy && curveDirty && abs(fan.start - start) < 0.051f && abs(fan.full - full) < 0.051f &&
            fan.minp == minp.toInt() && fan.max == max.toInt() && abs(fan.floor - floor) < 0.051f) curveDirty = false
        if (!manualDirty) manual = fan.manual.toFloat()
        if (!curveDirty) {
            start = fan.start
            full = fan.full
            minp = fan.minp.toFloat()
            max = fan.max.toFloat()
            floor = fan.floor
        }
    }
    fun saveCurve() {
        if (vm.online.value && !vm.busy.value && curveValid) {
            vm.setFan(start = start, minp = minp.toInt(), full = full, max = max.toInt(), floor = floor)
        }
    }
    fun saveManual() {
        if (vm.online.value && !vm.busy.value) vm.setFan(manual = manual.toInt())
    }

    PageColumn {
        ScreenHeader("风扇", "PWM 25kHz · GPIO15", onBack = { nav.pop() })
        if (!online || busy) Text(if (busy) "正在等待设备回读，暂不可修改" else "离线 · 显示上次状态，暂不可修改", color = t.warn, style = MaterialTheme.typography.bodySmall)
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                ProgressRing(fan.applied / 100f, Modifier.size(96.dp), stroke = 9.dp) {
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        GradientText("${fan.applied}", MaterialTheme.typography.headlineLarge)
                        Text("% 占空比", color = t.muted, style = MaterialTheme.typography.labelSmall)
                    }
                }
                Spacer(Modifier.width(18.dp))
                Column(Modifier.weight(1f)) {
                    Kv("机身温度", if (fan.tmpOk) "${f1(fan.temp)} ℃" else "传感器离线")
                    Spacer(Modifier.height(8.dp))
                    Kv("状态", if (fan.forced) "过温强制 MAX ${fan.max}%" else listOf("自动曲线", "手动固定", "已关闭").getOrElse(fan.mode) { "—" })
                    Text("已配置 MAX：${fan.max}%", color = t.muted, style = MaterialTheme.typography.labelSmall)
                }
            }
        }
        if (fan.max < 100 || fan.mode == 2) {
            Text("注意：${if (fan.mode == 2) "关闭模式在强制线以下不转；" else ""}过温强制也只使用已配置的 MAX ${fan.max}%，并不保证 100% 转速。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
        }

        SectionTitle("模式")
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf("自动", "手动", "关闭").forEachIndexed { index, label ->
                Chip(label, fan.mode == index, {
                    if (editable) {
                        if (index == 2) confirmation = FanConfirmation.OFF
                        else vm.setFan(mode = index, label = "风扇：$label")
                    }
                }, Modifier.weight(1f), enabled = editable)
            }
        }

        if (fan.mode == 1) {
            SectionTitle("手动转速", "${manual.toInt()}%")
            GlassCard(Modifier.fillMaxWidth()) {
                FanSlider(manual, { manual = it.roundToInt().toFloat(); manualDirty = true }, 0f..100f, editable) {
                    if (editable && manualDirty) {
                        if (manual.toInt() == 0) confirmation = FanConfirmation.MANUAL_OFF else saveManual()
                    }
                }
                if (manualDirty) PrimaryButton("应用手动转速", {
                    if (editable) {
                        if (manual.toInt() == 0) confirmation = FanConfirmation.MANUAL_OFF else saveManual()
                    }
                }, Modifier.fillMaxWidth(), enabled = editable)
            }
        }

        SectionTitle("自动曲线", "温度 → 占空比")
        GlassCard(Modifier.fillMaxWidth()) {
            Text("草稿预览 · 强制线以上 MAX ${max.toInt()}%", color = t.muted, style = MaterialTheme.typography.labelMedium)
            CurvePreview(start, full, minp, max, floor, if (fan.tmpOk) fan.temp else Float.NaN, Modifier.fillMaxWidth().height(130.dp))
            ParamSlider("起转温度", "${f1(start)} ℃", start, 0f..120f, editable) {
                start = (it * 10).roundToInt() / 10f
                full = maxOf(full, start + 1f)
                curveDirty = true
            }
            ParamSlider("起转转速", "${minp.toInt()} %", minp, 0f..100f, editable) {
                minp = it.roundToInt().toFloat()
                max = maxOf(max, minp)
                curveDirty = true
            }
            ParamSlider("达到 MAX 温度", "${f1(full)} ℃", full, 1f..150f, editable) {
                full = (it * 10).roundToInt() / 10f
                start = minOf(start, full - 1f).coerceIn(0f, 120f)
                curveDirty = true
            }
            ParamSlider("最大占空比 MAX", "${max.toInt()} %", max, 0f..100f, editable) {
                max = it.roundToInt().toFloat()
                minp = minOf(minp, max)
                curveDirty = true
            }
            ParamSlider("过温强制线", "${f1(floor)} ℃", floor, 45f..90f, editable) {
                floor = (it * 10).roundToInt() / 10f
                curveDirty = true
            }
            if (max < 100) Text("此草稿将过温强制占空比限制为 ${max.toInt()}%，可能降低散热能力。", color = t.warn, style = MaterialTheme.typography.bodySmall)
            if (!curveValid) Text("参数超出范围：起转温度需为 0–120℃，MAX 温度至少高 1℃。", color = t.danger, style = MaterialTheme.typography.bodySmall)
            if (curveDirty) Text("草稿尚未获设备一致回读；失败时保留，可再次保存。", color = t.muted, style = MaterialTheme.typography.labelSmall)
            PrimaryButton("保存曲线", {
                if (editable && curveValid) {
                    if (max.toInt() < fan.max) confirmation = FanConfirmation.LOWER_MAX else saveCurve()
                }
            }, Modifier.fillMaxWidth().padding(top = 8.dp), enabled = editable && curveDirty && curveValid)
        }
        Text("达到「过温强制线」时，固件忽略模式并使用配置的 MAX，而非固定 100%。上图为自动模式草稿；黄色线为强制线。App 不修改固件保护逻辑。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp, start = 4.dp, end = 4.dp))
    }

    confirmation?.let { action ->
        AlertDialog(
            onDismissRequest = { confirmation = null },
            title = { Text(if (action == FanConfirmation.LOWER_MAX) "降低最大占空比？" else "关闭常规风扇输出？") },
            text = {
                Text(when (action) {
                    FanConfirmation.LOWER_MAX -> "MAX 将从 ${fan.max}% 降为 ${max.toInt()}%。过温强制同样只到 ${max.toInt()}%，可能降低散热能力。"
                    FanConfirmation.OFF -> "强制线以下风扇将关闭；达到强制线时也只使用当前 MAX ${fan.max}%，并非固定 100%。"
                    FanConfirmation.MANUAL_OFF -> "手动占空比将设为 0%。达到强制线时才使用当前 MAX ${fan.max}%。"
                })
            },
            confirmButton = {
                TextButton(enabled = canWrite, onClick = {
                    if (vm.online.value && !vm.busy.value) {
                        when (action) {
                            FanConfirmation.OFF -> vm.setFan(mode = 2, label = "风扇：关闭")
                            FanConfirmation.LOWER_MAX -> saveCurve()
                            FanConfirmation.MANUAL_OFF -> saveManual()
                        }
                        confirmation = null
                    }
                }) { Text("确认应用") }
            },
            dismissButton = { TextButton(onClick = { confirmation = null }) { Text("取消") } }
        )
    }
}

@Composable
private fun FanSlider(value: Float, onChange: (Float) -> Unit, range: ClosedFloatingPointRange<Float>, enabled: Boolean, onFinished: (() -> Unit)? = null) {
    val t = LocalTheme.current
    Slider(
        value = value.coerceIn(range), onValueChange = { if (enabled) onChange(it) },
        valueRange = range, enabled = enabled, onValueChangeFinished = onFinished,
        colors = SliderDefaults.colors(thumbColor = Color.White, activeTrackColor = t.accent, inactiveTrackColor = t.track)
    )
}

@Composable
private fun ParamSlider(label: String, value: String, v: Float, range: ClosedFloatingPointRange<Float>, enabled: Boolean, onChange: (Float) -> Unit) {
    val t = LocalTheme.current
    Row(Modifier.padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Text(value, color = t.ink, style = MaterialTheme.typography.labelLarge)
    }
    FanSlider(v, onChange, range, enabled)
}

@Composable
private fun CurvePreview(start: Float, full: Float, minp: Float, max: Float, floor: Float, temp: Float, modifier: Modifier) {
    val t = LocalTheme.current
    Canvas(modifier) {
        val pad = 8.dp.toPx()
        val w = size.width - pad * 2
        val h = size.height - pad * 2
        val end = maxOf(100f, full + 10f, floor + 10f)
        fun x(tc: Float) = pad + w * (tc / end).coerceIn(0f, 1f)
        fun y(pc: Float) = pad + h * (1f - pc.coerceIn(0f, 100f) / 100f)
        fun automatic(tc: Float): Float = when {
            tc < start -> 0f
            tc >= full -> max
            else -> minp + (max - minp) * ((tc - start) / (full - start).coerceAtLeast(1f))
        }
        for (i in 0..4) drawLine(t.muted2.copy(alpha = 0.2f), Offset(pad + w * i / 4, pad), Offset(pad + w * i / 4, pad + h), 1f)
        val path = Path().apply {
            moveTo(x(0f), y(0f))
            // Stop the normal ramp at floor, even when floor is below start or full.
            if (start < floor) {
                lineTo(x(start), y(0f))
                lineTo(x(start), y(minp))
                if (full < floor) lineTo(x(full), y(max))
            }
            lineTo(x(floor), y(if (floor <= start) 0f else automatic(floor)))
            lineTo(x(floor), y(max))
            lineTo(x(end), y(max))
        }
        drawPath(path, Brush.horizontalGradient(t.accentGradient), style = Stroke(3.dp.toPx(), cap = StrokeCap.Round))
        drawLine(t.warn, Offset(x(floor), pad), Offset(x(floor), pad + h), 1.5f)
        if (temp.isFinite()) {
            drawLine(Color.White.copy(alpha = 0.5f), Offset(x(temp), pad), Offset(x(temp), pad + h), 1.5f)
            drawCircle(t.accent, 5.dp.toPx(), Offset(x(temp), pad + h))
        }
    }
}
