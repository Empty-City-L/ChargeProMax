package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import icu.emptycity.chargepro.ui.theme.SectionTitle
import icu.emptycity.chargepro.ui.theme.Segmented
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private val historyWindows = listOf(600_000L, 3_600_000L, 86_400_000L, 604_800_000L)
private val historyWindowLabels = listOf("10 分钟", "1 小时", "24 小时", "7 天")

@Composable
fun HistoryScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val tick by vm.measTick.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    var selected by rememberSaveable { mutableIntStateOf(0) }
    var localRefresh by remember { mutableIntStateOf(0) }
    val windowMs = historyWindows[selected]
    // Read the actual local history on measurement ticks, never generate chart samples.
    val samples = remember(vm, tick, online, windowMs, localRefresh) { vm.history.samplesSince(windowMs) }
    val peak = remember(vm, tick, online, windowMs, localRefresh) { vm.history.peak(windowMs) }
    val energy = remember(vm, tick, online, windowMs, localRefresh) { vm.history.energyWh(windowMs) }
    val first = samples.firstOrNull()
    val last = samples.lastOrNull()

    PageColumn {
        ScreenHeader("功率记录", "本机采样 · 总输出功率", onBack = { nav.pop() })
        Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Pill(if (online) "前台连接采样" else "离线 · 查看已有记录", if (online) t.success else t.warn)
            Pill("${samples.size} 个采样点")
        }
        Segmented(historyWindowLabels, selected, { selected = it }, Modifier.padding(top = 16.dp))

        SectionTitle("所选时段", "最近 ${historyWindowLabels[selected]}")
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            GlassCard(Modifier.weight(1f)) {
                Text("峰值输出", color = t.muted, style = MaterialTheme.typography.labelMedium)
                Text(peak?.let { "${f1(it.total)} W" } ?: "—", color = t.accent, style = MaterialTheme.typography.headlineMedium, modifier = Modifier.padding(top = 8.dp))
                Text(peak?.let { historyTime(it.t) } ?: "尚无采样", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
            GlassCard(Modifier.weight(1f)) {
                Text("近似输出电量", color = t.muted, style = MaterialTheme.typography.labelMedium)
                Text(if (samples.size >= 2) "≈ ${f2(energy)} Wh" else "—", color = t.accent, style = MaterialTheme.typography.headlineMedium, modifier = Modifier.padding(top = 8.dp))
                Text(if (samples.size >= 2) "仅采样覆盖的时段" else "至少需要两个采样点", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
        }

        SectionTitle("总输出曲线", "W · 相邻采样连线")
        GlassCard {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("末次采样", color = t.muted, style = MaterialTheme.typography.labelMedium)
                    Text(last?.let { "${f1(it.total)} W" } ?: "—", color = t.ink, style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(top = 4.dp))
                }
                Text(last?.let { historyTime(it.t) } ?: "尚无记录", color = t.muted, style = MaterialTheme.typography.bodySmall)
            }
            PowerCurve(samples, Modifier.fillMaxWidth().height(220.dp).padding(top = 16.dp), windowMs = windowMs)
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.SpaceBetween) {
                Text("${historyWindowLabels[selected]}前", color = t.muted, style = MaterialTheme.typography.labelSmall)
                Text("现在", color = t.muted, style = MaterialTheme.typography.labelSmall)
            }
            if (samples.size < 2) {
                Text(if (samples.isEmpty()) "这段时间还没有采样记录。保持应用在前台并连接设备后，记录会随测量更新。" else "目前只有一个采样点，获得更多记录后显示曲线与近似电量。", color = t.muted, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 12.dp))
            } else {
                Text("采样范围：${historyTime(first!!.t)} 至 ${historyTime(last!!.t)}", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 12.dp))
            }
            // Local reads remain useful offline; this button does not request device data.
            SecondaryButton("刷新本机记录", { localRefresh++ }, Modifier.fillMaxWidth().padding(top = 14.dp))
        }

        GlassCard(Modifier.fillMaxWidth().padding(top = 14.dp)) {
            Text("关于这份记录", color = t.ink, style = MaterialTheme.typography.titleMedium)
            Text("电量是应用在前台且连接设备期间，根据实际功率采样积分得到的近似值；不是充电器累计电量，也不是插座侧耗电量。", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 8.dp))
            Text("后台、退出应用或断开连接时，不保证采样与记录。缺失时段不会补录；曲线连接相邻采样点，不表示其间始终有数据或持续供电。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            Text("时间窗口只筛选已有记录，选择 24 小时或 7 天不代表已经完整记录该时段。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        }
    }
}

private fun historyTime(time: Long): String = SimpleDateFormat("MM-dd HH:mm:ss", Locale.getDefault()).format(Date(time))
