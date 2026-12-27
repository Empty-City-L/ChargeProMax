package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.CalEntry
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import kotlin.math.abs
import kotlin.math.roundToInt

@Composable
fun CalibrationScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val cal by vm.cal.collectAsStateWithLifecycle()
    val meas by vm.meas.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val tick by vm.measTick.collectAsStateWithLifecycle()
    var ch by remember { mutableIntStateOf(0) }
    val e = cal[ch]
    var vg by remember(ch, e) { mutableStateOf(e.vg.toString()) }
    var vo by remember(ch, e) { mutableStateOf(e.vo.toString()) }
    var ig by remember(ch, e) { mutableStateOf(e.ig.toString()) }
    var io by remember(ch, e) { mutableStateOf(e.io.toString()) }
    var trueV by remember(ch) { mutableStateOf("") }
    var trueI by remember(ch) { mutableStateOf("") }
    var confirmReset by remember { mutableStateOf(false) }
    val canWrite = online && !busy
    val editable = canWrite && !confirmReset
    val hasReading = tick > 0L
    val pc = meas.ports[ch + 4]
    val pa = meas.ports[ch]
    val vgError = calibrationIntegerError(vg, 500..1500)
    val voError = calibrationIntegerError(vo, -5000..5000)
    val igError = calibrationIntegerError(ig, 500..1500)
    val ioError = calibrationIntegerError(io, -10000..10000)
    val entry = if (listOf(vgError, voError, igError, ioError).all { it == null }) {
        CalEntry(vg.toInt(), vo.toInt(), ig.toInt(), io.toInt())
    } else null
    val voltage = calibrationGain(trueV, if (hasReading) pc.v else Float.NaN, e.vg, e.vo, vo.toIntOrNull()?.takeIf { it in -5000..5000 }, 0.5)
    val current = calibrationGain(trueI, if (hasReading) pc.i else Float.NaN, e.ig, e.io, io.toIntOrNull()?.takeIf { it in -10000..10000 }, 0.05)
    val canConvert = editable && (voltage.gain != null || current.gain != null) && voltage.error == null && current.error == null

    PageColumn {
        ScreenHeader("电压电流校准", "v' = v × vg/1000 + vo/1000", onBack = { nav.pop() })
        if (!online || busy) Text(if (busy) "正在等待设备回读，所有校准操作已暂停" else "离线 · 读数可能已过期，暂不可修改", color = t.warn, style = MaterialTheme.typography.bodySmall)
        Row(Modifier.fillMaxWidth().padding(top = 6.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (index in 0 until 4) {
                Chip("通道 ${index + 1}", ch == index, { if (editable) ch = index }, Modifier.weight(1f), enabled = editable)
            }
        }

        GlassCard(Modifier.fillMaxWidth().padding(top = 12.dp)) {
            Text("当前读数（已套用设备保存的校准）", color = t.muted, style = MaterialTheme.typography.labelMedium)
            Row(Modifier.padding(top = 6.dp)) {
                Kv("${ch + 1}C", if (hasReading) "${f2(pc.v)} V · ${f3(pc.i)} A" else "暂无读数", Modifier.weight(1f))
                Kv("${ch + 1}A", if (hasReading) "${f2(pa.v)} V · ${f3(pa.i)} A" else "暂无读数", Modifier.weight(1f))
            }
        }

        GlassCard(Modifier.fillMaxWidth().padding(top = 12.dp)) {
            Text("系数与偏移", color = t.ink, style = MaterialTheme.typography.titleMedium)
            Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                CalibrationField(vg, { vg = it }, "电压系数 ‰ (500–1500)", editable, vgError, Modifier.weight(1f))
                CalibrationField(vo, { vo = it }, "电压偏移 mV (±5000)", editable, voError, Modifier.weight(1f), keyboardType = KeyboardType.Text)
            }
            Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                CalibrationField(ig, { ig = it }, "电流系数 ‰ (500–1500)", editable, igError, Modifier.weight(1f))
                CalibrationField(io, { io = it }, "电流偏移 mA (±10000)", editable, ioError, Modifier.weight(1f), keyboardType = KeyboardType.Text)
            }
            PrimaryButton("保存通道 ${ch + 1}", {
                if (editable && vm.online.value && !vm.busy.value && entry != null) vm.setCal(ch, entry)
            }, Modifier.fillMaxWidth().padding(top = 14.dp), enabled = editable && entry != null)
        }

        GlassCard(Modifier.fillMaxWidth().padding(top = 12.dp)) {
            Text("按真实读数折算", color = t.ink, style = MaterialTheme.typography.titleMedium)
            Text("用表笔量 ${ch + 1}C 口，可只填电压或电流。先用设备已保存的系数与偏移反推原始值，再计算新系数；使用上方草稿偏移，不改变偏移，也不累乘草稿系数。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
            Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                CalibrationField(trueV, { trueV = it }, "真实电压 V", editable, voltage.error, Modifier.weight(1f), if (hasReading) f2(pc.v) else "", KeyboardType.Decimal)
                CalibrationField(trueI, { trueI = it }, "真实电流 A", editable, current.error, Modifier.weight(1f), if (hasReading) f3(pc.i) else "", KeyboardType.Decimal)
            }
            SecondaryButton("折算并填入上方", {
                if (canConvert && vm.online.value && !vm.busy.value) {
                    voltage.gain?.let { vg = it.toString() }
                    current.gain?.let { ig = it.toString() }
                }
            }, Modifier.fillMaxWidth().padding(top = 12.dp), enabled = canConvert)
            Text("原始电压绝对值需大于 0.5 V，电流绝对值需大于 0.05 A；折算系数超出 500–1500‰ 时拒绝填写。", color = t.muted, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 8.dp))
        }

        Spacer(Modifier.height(16.dp))
        SecondaryButton("全部恢复默认", { if (editable) confirmReset = true }, Modifier.fillMaxWidth(), enabled = editable, danger = true)
    }

    if (confirmReset) AlertDialog(
        onDismissRequest = { confirmReset = false },
        title = { Text("恢复默认校准？") },
        text = { Text("四路系数回到 1000‰、偏移归零。") },
        confirmButton = {
            TextButton(enabled = canWrite, onClick = {
                if (vm.online.value && !vm.busy.value) {
                    confirmReset = false
                    vm.resetCal()
                }
            }) { Text("恢复默认") }
        },
        dismissButton = { TextButton(onClick = { confirmReset = false }) { Text("取消") } }
    )
}

@Composable
private fun CalibrationField(
    value: String, onChange: (String) -> Unit, label: String, enabled: Boolean, error: String?,
    modifier: Modifier = Modifier, placeholder: String = "", keyboardType: KeyboardType = KeyboardType.Number
) {
    val t = LocalTheme.current
    Column(modifier) {
        Text(label, color = t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(bottom = 6.dp))
        // Keep the input verbatim: stripping characters can turn invalid pasted values into valid writes.
        OutlinedTextField(
            value = value, onValueChange = { if (enabled) onChange(it) }, enabled = enabled,
            modifier = Modifier.fillMaxWidth(), singleLine = true, isError = error != null,
            textStyle = MaterialTheme.typography.bodyMedium.copy(color = t.ink),
            placeholder = { Text(placeholder, color = t.muted2) },
            keyboardOptions = KeyboardOptions(keyboardType = keyboardType)
        )
        if (error != null) Text(error, color = t.danger, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
    }
}

private fun calibrationIntegerError(text: String, range: IntRange): String? {
    val value = text.toIntOrNull() ?: return "请输入有效整数"
    return if (value in range) null else "范围 ${range.first}–${range.last}，不会自动截断"
}

private data class CalibrationGain(val gain: Int? = null, val error: String? = null)

private fun calibrationGain(
    targetText: String, reading: Float, oldGain: Int, oldOffset: Int, desiredOffset: Int?, minimumRaw: Double
): CalibrationGain {
    if (targetText.isBlank()) return CalibrationGain()
    val target = targetText.toDoubleOrNull()
    if (target == null || !target.isFinite() || target <= 0.0) return CalibrationGain(error = "请输入大于 0 的有限数值")
    if (!reading.isFinite()) return CalibrationGain(error = "暂无有效 C 口读数")
    if (oldGain !in 500..1500) return CalibrationGain(error = "设备保存的系数无效，请先重新读取")
    if (desiredOffset == null) return CalibrationGain(error = "请先修正上方草稿偏移")
    // reading = raw * savedGain / 1000 + savedOffset / 1000; never use the draft gain here.
    val raw = (reading.toDouble() - oldOffset / 1000.0) / (oldGain / 1000.0)
    if (!raw.isFinite() || abs(raw) <= minimumRaw) return CalibrationGain(error = "原始读数接近零，无法可靠折算")
    val gain = (target - desiredOffset / 1000.0) * 1000.0 / raw
    if (!gain.isFinite() || gain !in 500.0..1500.0) return CalibrationGain(error = "折算系数超出 500–1500‰，请核对真实值与偏移")
    return CalibrationGain(gain = gain.roundToInt())
}
