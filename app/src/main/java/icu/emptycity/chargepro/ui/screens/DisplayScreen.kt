package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.PageIds
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.Screen
import icu.emptycity.chargepro.ui.theme.AppSlider
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle
import icu.emptycity.chargepro.ui.theme.Segmented
import icu.emptycity.chargepro.ui.theme.SettingRow

@Composable
fun DisplayScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val status by vm.status.collectAsStateWithLifecycle()
    val refresh by vm.refreshMs.collectAsStateWithLifecycle()
    val style by vm.bcStyle.collectAsStateWithLifecycle()
    val order by vm.pageOrder.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val enabled = online && !busy
    var bl by remember { mutableFloatStateOf(status.bl.toFloat()) }
    var dragging by remember { mutableStateOf(false) }
    LaunchedEffect(status.bl, busy, online) { if (!dragging && !busy) bl = status.bl.toFloat() }

    PageColumn {
        ScreenHeader("显示", "960 × 376 桌面屏")

        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Row(verticalAlignment = Alignment.Bottom) {
                Text("屏幕亮度", color = t.ink, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                GradientText("${bl.toInt()}%", MaterialTheme.typography.headlineMedium)
            }
            AppSlider(bl, { bl = it; dragging = true }, 5f..100f, Modifier.padding(top = 4.dp), onFinished = { dragging = false; vm.setBacklight(bl.toInt()) }, enabled = enabled)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                listOf(14, 40, 69, 100).forEach { v ->
                    Box(Modifier.weight(1f).clip(RoundedCornerShape(12.dp)).background(t.chipOff).border(1.dp, t.chipOffBorder, RoundedCornerShape(12.dp)).clickable(enabled = enabled) { vm.setBacklight(v) }.padding(vertical = 8.dp), contentAlignment = Alignment.Center) {
                        Text("$v%", color = t.inkSoft, style = MaterialTheme.typography.labelMedium)
                    }
                }
            }
        }

        SectionTitle("大屏时间样式")
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StyleCard("经典粉底", style == 0, Brush.linearGradient(listOf(Color(0xFFFFD1E0), Color(0xFFFFB6CF))), Color(0xFF5A2A45), Modifier.weight(1f)) { vm.setBcStyle(0) }
            StyleCard("蓝白卡片", style == 1, Brush.linearGradient(listOf(Color(0xFFE4F0FF), Color.White)), Color(0xFF2B4A7A), Modifier.weight(1f)) { vm.setBcStyle(1) }
        }

        SectionTitle("页面顺序", "点箭头上下移")
        GlassCard(Modifier.fillMaxWidth(), contentPadding = androidx.compose.foundation.layout.PaddingValues(6.dp)) {
            order.forEachIndexed { i, id ->
                Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("${i + 1}", color = t.muted2, style = MaterialTheme.typography.labelLarge, modifier = Modifier.width(22.dp))
                    Text(PageIds.names.getOrElse(id) { "页 $id" }, color = t.ink, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.weight(1f))
                    ArrowBtn("↑", i > 0) { vm.setPageOrder(order.toMutableList().apply { add(i - 1, removeAt(i)) }) }
                    Spacer(Modifier.width(6.dp))
                    ArrowBtn("↓", i < order.lastIndex) { vm.setPageOrder(order.toMutableList().apply { add(i + 1, removeAt(i)) }) }
                }
            }
        }

        SectionTitle("数据刷新")
        Segmented(listOf("100 ms", "500 ms", "1 s"), listOf(100, 500, 1000).indexOf(refresh).coerceAtLeast(0), { vm.setRefreshMs(listOf(100, 500, 1000)[it]) })
        Text("100ms 最跟手但屏幕会更忙；留言/时间页不受影响。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp, start = 4.dp))

        SectionTitle("图片与文件")
        GlassCard(Modifier.fillMaxWidth(), contentPadding = androidx.compose.foundation.layout.PaddingValues(0.dp)) {
            SettingRow("设备存储", "${mb(status.stoUsed)} / ${mb(status.stoTotal)} 已用", onClick = { nav.push(Screen.FILES) })
        }
    }
}

fun mb(b: Long): String = if (b >= 1024 * 1024) String.format(java.util.Locale.US, "%.1f MB", b / 1048576.0) else String.format(java.util.Locale.US, "%.0f KB", b / 1024.0)

@Composable
private fun ArrowBtn(glyph: String, enabled: Boolean, onClick: () -> Unit) {
    val t = LocalTheme.current
    Box(
        Modifier.width(36.dp).height(32.dp).clip(RoundedCornerShape(10.dp)).background(if (enabled) t.chipOff else Color.Transparent)
            .border(1.dp, if (enabled) t.chipOffBorder else Color.Transparent, RoundedCornerShape(10.dp)).clickable(enabled = enabled, onClick = onClick),
        contentAlignment = Alignment.Center
    ) { Text(glyph, color = if (enabled) t.ink else t.muted2, fontSize = 16.sp, fontWeight = FontWeight.Bold) }
}

@Composable
private fun StyleCard(name: String, on: Boolean, bg: Brush, fg: Color, modifier: Modifier, onClick: () -> Unit) {
    val t = LocalTheme.current
    val shape = RoundedCornerShape(18.dp)
    Box(
        modifier.height(84.dp).clip(shape).background(bg).border(2.dp, if (on) t.accent else Color.Transparent, shape).clickable(onClick = onClick).padding(12.dp)
    ) {
        Text("14:20", color = fg, fontSize = 26.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Serif)
        Text(name, color = fg.copy(alpha = 0.8f), style = MaterialTheme.typography.labelMedium, modifier = Modifier.align(Alignment.BottomEnd))
        if (on) Text("✓", color = t.accent, fontWeight = FontWeight.Black, modifier = Modifier.align(Alignment.TopEnd))
    }
}
