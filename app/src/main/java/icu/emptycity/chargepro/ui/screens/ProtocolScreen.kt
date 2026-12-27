package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.ChannelProto
import icu.emptycity.chargepro.data.ProtoBit
import icu.emptycity.chargepro.data.ProtoBits
import icu.emptycity.chargepro.data.ProtoId
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassDialog
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton

@Composable
fun ProtocolScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val proto by vm.proto.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val enabled = online && !busy
    var confirmAllOn by remember { mutableStateOf(false) }
    LaunchedEffect(enabled) { if (!enabled) confirmAllOn = false }

    PageColumn {
        ScreenHeader("快充协议", "四通道独立 · 同通道 A/C 共用电压与协议")
        Row(Modifier.padding(top = 6.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            val ppsOn = proto.ch.all { it.has(ProtoBits.PPS) }
            if (ppsOn) SecondaryButton("四路关 PPS", { vm.protoPreset("pps_off", "四路 PPS 已关") }, Modifier.weight(1f), enabled = enabled)
            else PrimaryButton("四路开 PPS", { vm.protoPreset("pps_on", "四路 PPS 已开") }, Modifier.weight(1f), enabled = enabled)
            SecondaryButton("全部开启", { confirmAllOn = true }, Modifier.weight(1f), enabled = enabled)
        }
        Spacer(Modifier.height(14.dp))
        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            proto.ch.forEachIndexed { i, c ->
                val name = if (c.neg == 0) "5V" else ProtoId.name(c.neg)
                ChannelCard(i, c, "$name${if (!c.allow) " 已禁" else ""}", online = online, enabled = enabled) { bit, on -> vm.setProtoBit(i, bit, on) }
            }
        }
        Text("仅连接正常、芯片读取成功、无待下发且回读与期望一致时显示「已同步」。禁用协议指示计数为历史累计，表示曾检测到已禁用的协议，不代表设置被拒绝，也不代表当前仍有异常。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 14.dp, start = 4.dp, end = 4.dp))
    }

    if (confirmAllOn && enabled) GlassDialog(
        onDismiss = { confirmAllOn = false }, title = "开启全部协议？", message = "四路所有开关（含线补）都会打开，并更改当前的协议限制。",
        onConfirm = { confirmAllOn = false; if (enabled) vm.protoPreset("all_on", "已开启全部协议") }
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ChannelCard(index: Int, c: ChannelProto, negotiating: String, online: Boolean = true, enabled: Boolean = true, onToggle: (Int, Boolean) -> Unit) {
    val t = LocalTheme.current
    var expanded by remember { mutableStateOf(index == 0) }
    GlassCard(Modifier.fillMaxWidth(), onClick = { expanded = !expanded }) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Row(verticalAlignment = Alignment.Bottom) {
                    Text("通道 ${index + 1}", color = t.ink, style = MaterialTheme.typography.titleLarge.copy(fontFamily = t.titleFamily))
                    Spacer(Modifier.width(8.dp))
                    Text("${index + 1}C · ${index + 1}A", color = t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(bottom = 3.dp))
                }
                Text("共用协议：${if (!online) "未连接" else if (!c.ok) "读取失败" else negotiating}", color = t.muted, style = MaterialTheme.typography.bodySmall)
            }
            when {
                !online -> Pill("未连接", t.muted)
                !c.ok -> Pill("读取失败", t.danger)
                c.err.isNotBlank() -> Pill(c.err.take(12), t.danger)
                c.pend -> Pill("下发中…", t.warn)
                c.synced -> Pill("已同步", t.success)
                else -> Pill("回读不一致", t.warn)
            }
        }
        if (c.viol > 0) Text("历史累计禁用协议指示 ×${c.viol}", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (expanded) {
            Group("PD", ProtoBits.pd, c, enabled, onToggle)
            Group("QC / 私有协议", ProtoBits.qc, c, enabled, onToggle)
            Group("识别 / 线补", ProtoBits.misc, c, enabled, onToggle)
        } else {
            val on = ProtoBits.all.count { c.has(it.bit) }
            FlowRow(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf(13, 18, 9, 21).forEach { b -> val p = ProtoBits.all.first { it.bit == b }; Chip(p.label, c.has(b), { onToggle(b, !c.has(b)) }, enabled = enabled) }
                Chip("展开 $on/24", false, { expanded = true })
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun Group(title: String, bits: List<ProtoBit>, c: ChannelProto, enabled: Boolean, onToggle: (Int, Boolean) -> Unit) {
    val t = LocalTheme.current
    Text(title, color = t.muted, style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold), modifier = Modifier.padding(top = 12.dp, bottom = 6.dp))
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        bits.forEach { b -> Chip(b.label, c.has(b.bit), { onToggle(b.bit, !c.has(b.bit)) }, enabled = enabled) }
    }
}
