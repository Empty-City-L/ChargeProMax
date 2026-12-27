package icu.emptycity.chargepro.ui.screens

import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.PortMeas
import icu.emptycity.chargepro.data.Ports
import icu.emptycity.chargepro.data.ProtoId
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.Screen
import icu.emptycity.chargepro.ui.theme.AccentBox
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassSurface
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle
import kotlinx.coroutines.delay
import java.util.Locale

fun f1(v: Float) = String.format(Locale.US, "%.1f", v)
fun f2(v: Float) = String.format(Locale.US, "%.2f", v)
fun f3(v: Float) = String.format(Locale.US, "%.3f", v)

@Composable
internal fun isMeasurementStale(tick: Long, online: Boolean): Boolean {
    // Three missed 2-second measurement intervals; other endpoints may still be online.
    val stale by produceState(!online || tick <= 0L || System.currentTimeMillis() - tick >= 6_000L, tick, online) {
        value = !online || tick <= 0L || System.currentTimeMillis() - tick >= 6_000L
        while (!value) {
            delay(1_000L)
            value = System.currentTimeMillis() - tick >= 6_000L
        }
    }
    return !online || tick <= 0L || stale
}

@Composable
fun MonitorScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val meas by vm.meas.collectAsStateWithLifecycle()
    val status by vm.status.collectAsStateWithLifecycle()
    val proto by vm.proto.collectAsStateWithLifecycle()
    val fan by vm.fan.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val tick by vm.measTick.collectAsStateWithLifecycle()
    val measured = tick > 0L
    val stale = isMeasurementStale(tick, online)
    val enabled = online && !busy

    PageColumn {
        ScreenHeader(
            title = "ChargePro",
            subtitle = if (online) "${status.ap.ifBlank { host }} · ${if (status.wifi == "CONNECTED") status.ip else "热点直连"}"
            else "未连接 · $host",
            trailing = {
                Box(Modifier.clip(CircleShape).semantics { contentDescription = "连接设置，${if (online) "在线" else "离线"}" }.clickable(role = Role.Button) { nav.push(Screen.CONNECT) }) {
                    Pill(if (online) "在线" else "离线", if (!online) t.danger else if (stale) t.warn else t.success)
                }
            }
        )

        if (!online) {
            GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp), onClick = { nav.push(Screen.CONNECT) }) {
                Text("还没连上充电器", color = t.ink, style = MaterialTheme.typography.titleMedium)
                Text("连接设备热点 CPM-xxxxxx，或把手机和充电器放在同一 Wi-Fi 下，然后点这里设置地址 / 自动发现。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
            }
        }

        // 总览只展示读数，不以未经验证的额定功率计算百分比。
        GlassCard(Modifier.fillMaxWidth().padding(top = 10.dp), contentPadding = androidx.compose.foundation.layout.PaddingValues(18.dp)) {
            if (!measured) {
                Text("-- W", color = t.muted, style = MaterialTheme.typography.displayMedium)
                Text("等待首次读数", color = t.ink, style = MaterialTheme.typography.titleMedium)
                Text("尚无测量数据，连接后显示输入、温度和各口输出。", color = t.muted, style = MaterialTheme.typography.bodySmall)
            } else {
                Text(if (stale) "上次读数 · 非实时" else "实时读数", color = if (stale) t.warn else t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(bottom = 8.dp))
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(124.dp).clip(CircleShape).background(t.track), contentAlignment = Alignment.Center) {
                        Column(horizontalAlignment = Alignment.CenterHorizontally) {
                            val powerStyle = MaterialTheme.typography.displayMedium.copy(fontSize = 34.sp)
                            if (stale) Text(f1(meas.totalOut), color = t.muted, style = powerStyle)
                            else GradientText(f1(meas.totalOut), powerStyle)
                            Text("W 总输出", color = t.muted, style = MaterialTheme.typography.labelSmall)
                        }
                    }
                    Spacer(Modifier.width(16.dp))
                    Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Row { Kv("输入电压", if (meas.inaOk) "${f2(meas.vin)} V" else "--", Modifier.weight(1f)); Kv("输入电流", if (meas.inaOk) "${f2(meas.iin)} A" else "--", Modifier.weight(1f)) }
                        Row { Kv("输入功率", if (meas.inaOk) "${f1(meas.pin)} W" else "--", Modifier.weight(1f)); Kv("机身温度", if (meas.tmpOk) "${f1(meas.temp)} ℃" else "--", Modifier.weight(1f)) }
                        Row { Kv("风扇", "${fan.applied}%${if (fan.forced) " 强制" else ""}", Modifier.weight(1f)); Kv("背光", if (status.bl > 0) "${status.bl}%" else "--", Modifier.weight(1f)) }
                    }
                }
            }
        }

        SectionTitle("便捷开关", if (!online) "未连接 · 不可操作" else if (busy) "操作中…" else "协议开关作用于四路")
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            val protoValid = online && proto.ch.all { it.ok }
            val ppsOn = proto.ch.all { it.has(18) }
            val lineSlope = proto.ch.all { it.has(23) }
            val pdOnly = proto.ch.all { it.cfg and 0x1FFC == 0 }
            val unavailable = if (!online) "未连接" else "读取失败"
            val ppsLabel = if (ppsOn) "四路 · 开" else if (proto.ch.none { it.has(18) }) "四路 · 关" else "部分开启"
            val lineLabel = when {
                lineSlope -> "100mV/A"
                proto.ch.none { it.has(23) } -> "65mV/A"
                else -> "档位不同"
            }
            QuickTile("P", "PPS", if (protoValid) ppsLabel else unavailable, protoValid && ppsOn, enabled = enabled) { vm.togglePps() }
            QuickTile("补", "线补", if (protoValid) lineLabel else unavailable, protoValid && lineSlope, enabled = enabled) { vm.toggleLineSlope() }
            QuickTile("夜", "夜间", if (!online) "未连接" else if (!measured) "待读取" else if (vm.nightMode) "背光 40%" else "背光 ${status.bl}%", online && measured && vm.nightMode, enabled = enabled) { vm.toggleNight() }
            QuickTile("风", "风扇", if (!online) "未连接" else if (!measured) "待读取" else listOf("自动", "手动 ${fan.manual}%", "关闭").getOrElse(fan.mode) { "未知" }, online && measured && fan.mode != 2, enabled = enabled) { vm.cycleFanMode() }
            QuickTile("PD", "仅 PD", if (!protoValid) unavailable else if (pdOnly) "QC/SCP 已关" else "非仅 PD", protoValid && pdOnly, enabled = enabled) { vm.togglePdOnly() }
            Spacer(Modifier.width(4.dp))
        }

        SectionTitle("八口读数", if (!measured) "等待首次读数" else if (stale) "上次读数" else "约 2 秒刷新")
        Text("同通道 A/C 共用电压与协议；功率条仅作参考。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(bottom = 8.dp))
        if (!measured) {
            GlassCard(Modifier.fillMaxWidth()) {
                Text("-- · 尚无端口读数", color = t.muted, style = MaterialTheme.typography.titleMedium)
            }
        } else {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Ports.displayOrder.chunked(2).forEach { pair ->
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        pair.forEach { idx ->
                            PortCard(idx, meas.ports[idx], Modifier.weight(1f), stale = stale) { nav.push(Screen.PORT, idx) }
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun Kv(label: String, value: String, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Column(modifier) {
        Text(label, color = t.muted, style = MaterialTheme.typography.labelSmall)
        Text(value, color = t.ink, style = MaterialTheme.typography.titleMedium, maxLines = 1)
    }
}

@Composable
private fun QuickTile(glyph: String, title: String, sub: String, on: Boolean, enabled: Boolean, onClick: () -> Unit) {
    val t = LocalTheme.current
    val shape = RoundedCornerShape(20.dp)
    val modifier = Modifier.width(92.dp).alpha(if (enabled) 1f else 0.5f).clip(shape)
        .semantics(mergeDescendants = true) { contentDescription = "$title，$sub" }
        .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
    if (on && enabled) {
        AccentBox(modifier, shape) {
            Column(Modifier.padding(12.dp)) {
                Text(glyph, color = Color.White, fontSize = 22.sp)
                Text(title, color = Color.White, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(top = 6.dp))
                Text(sub, color = Color.White.copy(alpha = 0.85f), style = MaterialTheme.typography.labelSmall, maxLines = 1)
            }
        }
    } else {
        GlassSurface(modifier, shape) {
            Column(Modifier.padding(12.dp)) {
                Text(glyph, color = t.ink, fontSize = 22.sp, modifier = Modifier.alpha(0.7f))
                Text(title, color = t.ink, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(top = 6.dp))
                Text(sub, color = t.muted, style = MaterialTheme.typography.labelSmall, maxLines = 1)
            }
        }
    }
}

@Composable
fun ProtoTag(port: PortMeas, stale: Boolean = false) {
    val t = LocalTheme.current
    val name = if (port.proto == 0) "5V" else ProtoId.name(port.proto)
    val active = !stale && port.present && port.on && port.pallow && port.proto != 0
    val label = when {
        !port.present -> "无负载${if (!port.pallow) " · 已禁" else ""}"
        !port.pallow -> "$name 已禁"
        !port.on -> "空闲"
        else -> name
    }
    val bg = when {
        active && ProtoId.isPd(port.proto) -> Brush.linearGradient(t.accentGradient)
        active && ProtoId.isQc(port.proto) -> Brush.linearGradient(listOf(Color(0xFFFFB347), Color(0xFFFF8C42)))
        active -> Brush.linearGradient(listOf(t.success, t.success))
        else -> Brush.linearGradient(listOf(t.chipOff, t.chipOff))
    }
    Box(Modifier.clip(CircleShape).background(bg).padding(horizontal = 8.dp, vertical = 3.dp)) {
        Text(label, color = if (active) Color.White else t.muted, fontSize = 9.5.sp, fontWeight = FontWeight.Bold, maxLines = 1)
    }
}

@Composable
fun PortCard(index: Int, port: PortMeas, modifier: Modifier = Modifier, stale: Boolean = false, onClick: () -> Unit) {
    val t = LocalTheme.current
    val idle = !port.present || !port.on || port.p < 0.05f
    val referenceWatt = if (Ports.isC(index)) 140f else 30f
    GlassSurface(modifier.alpha(if (idle || stale) 0.8f else 1f), RoundedCornerShape(22.dp), onClick = onClick) {
        Column(Modifier.padding(14.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(Ports.name(index), color = t.ink, style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Black, letterSpacing = 0.5.sp), modifier = Modifier.weight(1f))
                ProtoTag(port, stale = stale)
            }
            if (stale) Text("上次读数", color = t.muted, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
            Row(verticalAlignment = Alignment.Bottom, modifier = Modifier.padding(top = 10.dp)) {
                if (idle || stale) Text(f1(port.p), color = t.muted2, style = MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Black))
                else GradientText(f1(port.p), MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Black))
                Text("W", color = t.muted, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(start = 3.dp, bottom = 4.dp))
            }
            Row(Modifier.padding(top = 2.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("${f2(port.v)} V", color = t.muted, style = MaterialTheme.typography.bodySmall)
                Text("${f3(port.i)} A", color = t.muted, style = MaterialTheme.typography.bodySmall)
            }
            PowerBar(if (idle || stale) 0f else port.p / referenceWatt, Modifier.padding(top = 10.dp))
            Text("参考 0–${referenceWatt.toInt()} W · 非额定", color = t.muted, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
        }
    }
}

@Composable
fun PowerBar(fraction: Float, modifier: Modifier = Modifier, height: androidx.compose.ui.unit.Dp = 4.dp) {
    val t = LocalTheme.current
    val f by animateFloatAsState(fraction.coerceIn(0f, 1f), tween(500), label = "bar")
    val tr = rememberInfiniteTransition(label = "breath")
    val breath by tr.animateFloat(0.8f, 1f, infiniteRepeatable(tween(1200), RepeatMode.Reverse), label = "b")
    Box(modifier.fillMaxWidth().height(height).clip(CircleShape).background(t.track)) {
        if (f > 0f) Box(Modifier.fillMaxWidth(f).fillMaxHeight().alpha(if (t.motion) breath else 1f).clip(CircleShape).background(Brush.horizontalGradient(t.accentGradient)))
    }
}
