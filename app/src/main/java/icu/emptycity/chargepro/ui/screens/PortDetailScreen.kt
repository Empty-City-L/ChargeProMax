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
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.Ports
import icu.emptycity.chargepro.data.ProtoBits
import icu.emptycity.chargepro.data.ProtoId
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun PortDetailScreen(vm: AppViewModel, nav: Nav, index: Int) {
    val t = LocalTheme.current
    val meas by vm.meas.collectAsStateWithLifecycle()
    val proto by vm.proto.collectAsStateWithLifecycle()
    val tick by vm.measTick.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val measured = tick > 0L
    val stale = isMeasurementStale(tick, online)
    val enabled = online && !busy
    val port = meas.ports[index]
    val ch = Ports.channel(index)
    val c = proto.ch[ch]
    val referenceWatt = if (Ports.isC(index)) 140f else 30f
    val protocolName = if (port.proto == 0) "5V" else ProtoId.name(port.proto)
    val syncLabel = when {
        !online -> "未连接"
        !c.ok -> "读取失败"
        c.err.isNotBlank() -> c.err.take(12)
        c.pend -> "下发中…"
        c.synced -> "已同步"
        else -> "回读不一致"
    }

    PageColumn {
        ScreenHeader("${Ports.name(index)} 口", "通道 ${ch + 1} · ${if (Ports.isC(index)) "Type-C" else "USB-A"} · A/C 共用电压与协议", onBack = { nav.pop() })

        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Text(if (!measured) "等待首次读数" else if (stale) "上次读数 · 非实时" else "实时读数", color = if (measured && stale) t.warn else t.muted, style = MaterialTheme.typography.labelMedium)
            Row(verticalAlignment = Alignment.Bottom) {
                val powerStyle = MaterialTheme.typography.displayLarge.copy(fontSize = 64.sp, lineHeight = 70.sp)
                if (!measured || stale) Text(if (measured) f1(port.p) else "--", color = t.muted, style = powerStyle)
                else GradientText(f1(port.p), powerStyle)
                Text(" W", color = t.muted, style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(bottom = 10.dp))
                Spacer(Modifier.weight(1f))
                if (measured) ProtoTag(port, stale = stale)
            }
            if (measured) {
                PowerBar(if (stale) 0f else port.p / referenceWatt, Modifier.padding(top = 6.dp), height = 8.dp)
                Text("功率条参考范围 0–${referenceWatt.toInt()} W · 非额定功率", color = t.muted, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
            }
            Row(Modifier.padding(top = 14.dp)) {
                Kv("共用电压", if (measured) "${f2(port.v)} V" else "--", Modifier.weight(1f))
                Kv("本口电流", if (measured) "${f3(port.i)} A" else "--", Modifier.weight(1f))
            }
            Row(Modifier.padding(top = 10.dp)) {
                Kv("共用协议", if (!measured) "--" else "$protocolName${if (!port.pallow) " 已禁" else ""}", Modifier.weight(1f))
                Kv("通道芯片", if (!online) "未连接" else if (c.ok) "读取正常" else "读取失败", Modifier.weight(1f))
            }
        }

        SectionTitle("最近 10 分钟 · 通道 ${ch + 1}")
        val samples = remember(tick, ch) { vm.history.liveSamples().filter { System.currentTimeMillis() - it.t < 600_000 }.map { it.copy(total = it.ch.getOrElse(ch) { 0f }) } }
        PowerCurve(samples, Modifier.fillMaxWidth().height(170.dp))

        SectionTitle("本通道协议开关", syncLabel)
        GlassCard(Modifier.fillMaxWidth()) {
            Text("A/C 两口共用电压、协议及同一颗 SW3538，开关对 ${ch + 1}A 和 ${ch + 1}C 同时生效。无负载仅表示本口电流未超过 20mA，不代表芯片缺失。", color = t.muted, style = MaterialTheme.typography.bodySmall)
            if (c.viol > 0) Text("历史累计禁用协议指示 ×${c.viol}，不代表设置被拒绝。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            listOf("PD" to ProtoBits.pd, "QC / 私有协议" to ProtoBits.qc, "识别 / 线补" to ProtoBits.misc).forEach { (title, bits) ->
                Text(title, color = t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(top = 12.dp, bottom = 6.dp))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    bits.forEach { b -> Chip(b.label, c.has(b.bit), { vm.setProtoBit(ch, b.bit, !c.has(b.bit)) }, enabled = enabled) }
                }
            }
        }
        Spacer(Modifier.width(1.dp))
    }
}
