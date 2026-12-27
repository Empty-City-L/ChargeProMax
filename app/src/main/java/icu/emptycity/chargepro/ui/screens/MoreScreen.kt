package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.BuildConfig
import icu.emptycity.chargepro.data.AppThemeId
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.Screen
import icu.emptycity.chargepro.ui.theme.AppSwitch
import icu.emptycity.chargepro.ui.theme.AppTextField
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassDialog
import icu.emptycity.chargepro.ui.theme.GlassSurface
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.ProgressRing
import icu.emptycity.chargepro.ui.theme.RowDivider
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle
import icu.emptycity.chargepro.ui.theme.SettingRow
import java.time.LocalDate
import java.time.ZoneId
import java.time.temporal.ChronoUnit

fun daysSince(date: String): Long? = runCatching { ChronoUnit.DAYS.between(LocalDate.parse(date), LocalDate.now(ZoneId.of("Asia/Shanghai"))) }.getOrNull()

fun upTime(s: Long): String {
    val d = s / 86400; val h = s % 86400 / 3600; val m = s % 3600 / 60
    return if (d > 0) "${d}d ${h}h" else if (h > 0) "${h}h ${m}m" else "${m}m"
}

@Composable
fun MoreScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val status by vm.status.collectAsStateWithLifecycle()
    val fan by vm.fan.collectAsStateWithLifecycle()
    val weather by vm.weather.collectAsStateWithLifecycle()
    val theme by vm.theme.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    var alertOn by remember { mutableStateOf(vm.prefs.alertEnabled) }
    var alertW by remember { mutableStateOf(vm.prefs.alertWatt.toString()) }
    var editAlert by remember { mutableStateOf(false) }
    val context = androidx.compose.ui.platform.LocalContext.current
    val permission = androidx.activity.compose.rememberLauncherForActivityResult(androidx.activity.result.contract.ActivityResultContracts.RequestPermission()) { granted ->
        alertOn = granted
        vm.setAlert(granted, alertW.toIntOrNull() ?: 120)
    }
    val toggleAlert: (Boolean) -> Unit = { enabled ->
        if (enabled && android.os.Build.VERSION.SDK_INT >= 33 && context.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED) {
            permission.launch(android.Manifest.permission.POST_NOTIFICATIONS)
        } else { alertOn = enabled; vm.setAlert(enabled, alertW.toIntOrNull() ?: 120) }
    }

    PageColumn {
        ScreenHeader("更多", "设备 · 情侣 · 主题")

        // 情侣卡
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp), onClick = { nav.push(Screen.COUPLE) }) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.size(58.dp).clip(CircleShape).background(Brush.linearGradient(t.accentGradient)), contentAlignment = Alignment.Center) { Text("💗", fontSize = 26.sp) }
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text("我们在一起", color = t.ink, style = MaterialTheme.typography.titleMedium.copy(fontFamily = t.titleFamily))
                    Text(if (status.msg.isNotBlank()) "屏上留言「${status.msg}」" else "还没有留言，点这里写一句", color = t.muted, style = MaterialTheme.typography.bodySmall, maxLines = 2)
                }
                val days = daysSince(status.ann)
                if (days != null) Row(verticalAlignment = Alignment.Bottom) {
                    GradientText("$days", MaterialTheme.typography.headlineMedium)
                    Text(" 天", color = t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(bottom = 3.dp))
                }
            }
        }

        // 风扇
        GlassCard(Modifier.fillMaxWidth().padding(top = 12.dp), onClick = { nav.push(Screen.FAN) }) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                ProgressRing(fan.applied / 100f, Modifier.size(56.dp), stroke = 6.dp) {
                    Text("${fan.applied}%", color = t.ink, style = MaterialTheme.typography.labelLarge)
                }
                Spacer(Modifier.width(14.dp))
                Column(Modifier.weight(1f)) {
                    Text("风扇 · ${listOf("自动", "手动", "关闭").getOrElse(fan.mode) { "自动" }}${if (fan.forced) " · 过温强制" else ""}", color = t.ink, style = MaterialTheme.typography.titleMedium)
                    Text("${f1(fan.temp)}℃ → ${f1(fan.start)}℃ 起 / ${f1(fan.full)}℃ 满速 / ${f1(fan.floor)}℃ 强制", color = t.muted, style = MaterialTheme.typography.bodySmall)
                }
                Text("›", color = t.muted2, fontSize = 22.sp)
            }
        }

        Spacer(Modifier.height(12.dp))
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Tile("🎯", "校准", "4 路 V/I 增益偏移", Modifier.weight(1f)) { nav.push(Screen.CAL) }
                Tile("📶", "网络", if (status.wifi == "CONNECTED") "${status.ssid} · ${status.ip}" else "热点 ${status.ap.ifBlank { "-" }}", Modifier.weight(1f)) { nav.push(Screen.NETWORK) }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Tile("🕒", "时间", if (status.timeOk) "${status.src.uppercase()} · ${status.time.takeLast(8)}" else "未校时", Modifier.weight(1f)) { nav.push(Screen.TIME) }
                Tile("🌤", "天气", if (weather.hasData) "${weather.city} ${weather.temp}℃ ${weather.text}" else if (weather.keySet) "已配置" else "未配置私钥", Modifier.weight(1f)) { nav.push(Screen.WEATHER) }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Tile("🃏", "两张卡片", "纪念日 / 留言轮播", Modifier.weight(1f)) { nav.push(Screen.COUPLE) }
                Tile("📈", "功率记录", "本机留存 7 天", Modifier.weight(1f)) { nav.push(Screen.HISTORY) }
            }
        }

        SectionTitle("App 主题")
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            ThemeSwatch(AppThemeId.TECH, theme == AppThemeId.TECH, Brush.linearGradient(listOf(Color(0xFF1B111C), Color(0xFFFF5F8F), Color(0xFFB85CFF))), Modifier.weight(1f)) { vm.setTheme(AppThemeId.TECH) }
            ThemeSwatch(AppThemeId.LOVE, theme == AppThemeId.LOVE, Brush.linearGradient(listOf(Color(0xFFFFE3EF), Color(0xFFFF9CC4), Color(0xFFC9A8FF))), Modifier.weight(1f)) { vm.setTheme(AppThemeId.LOVE) }
            ThemeSwatch(AppThemeId.SKY, theme == AppThemeId.SKY, Brush.linearGradient(listOf(Color(0xFFE2F4FF), Color(0xFF8FD3FF), Color(0xFFA9B8FF))), Modifier.weight(1f)) { vm.setTheme(AppThemeId.SKY) }
        }
        Row(Modifier.padding(top = 6.dp).fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("背景动效", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f).padding(start = 6.dp))
            val motion by vm.motion.collectAsStateWithLifecycle()
            AppSwitch(motion, { vm.setMotion(it) })
        }

        SectionTitle("设备")
        GlassCard(Modifier.fillMaxWidth(), contentPadding = PaddingValues(0.dp)) {
            SettingRow("连接地址", status.ap.ifBlank { "点击设置 / 自动发现" }, value = host, onClick = { nav.push(Screen.CONNECT) })
            RowDivider()
            SettingRow("API 兼容", "兼容 V98 API，非实测固件版本。运行 ${upTime(status.upS)} · 内存 ${status.heapInt / 1024}K / PSRAM ${status.heapPs / 1024}K", value = "V98")
            RowDivider()
            SettingRow("功率阈值提醒", "仅在 App 前台打开且设备已连接时，读取总输出超过 ${alertW} W 才可通知（需通知权限）；不提供后台监测。阈值不是设备额定功率。", onClick = { editAlert = true }, trailing = { AppSwitch(alertOn, toggleAlert) })
            RowDivider()
            SettingRow("ChargePro App", "v${BuildConfig.VERSION_NAME} · 对接固件 /api/*", value = "")
        }
    }

    if (editAlert) GlassDialog(onDismiss = { editAlert = false }, title = "提醒阈值", onConfirm = { editAlert = false; vm.setAlert(alertOn, alertW.toIntOrNull() ?: 120) }) {
        AppTextField(alertW, { alertW = it.filter { c -> c.isDigit() } }, label = "总输出超过多少瓦提醒", keyboardType = androidx.compose.ui.text.input.KeyboardType.Number)
    }
}

@Composable
fun Tile(emoji: String, title: String, sub: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val t = LocalTheme.current
    GlassSurface(modifier, RoundedCornerShape(22.dp), onClick = onClick) {
        Column(Modifier.padding(14.dp)) {
            Text(emoji, fontSize = 24.sp)
            Text(title, color = t.ink, style = MaterialTheme.typography.titleMedium, modifier = Modifier.padding(top = 8.dp))
            Text(sub, color = t.muted, style = MaterialTheme.typography.bodySmall, maxLines = 1)
        }
    }
}

@Composable
private fun ThemeSwatch(id: AppThemeId, on: Boolean, brush: Brush, modifier: Modifier, onClick: () -> Unit) {
    val t = LocalTheme.current
    val shape = RoundedCornerShape(16.dp)
    Box(modifier.height(56.dp).clip(shape).background(brush).border(2.dp, if (on) t.accent else Color.Transparent, shape).clickable(onClick = onClick).padding(8.dp)) {
        Text(id.label, color = Color.White, style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Bold), modifier = Modifier.align(Alignment.BottomStart))
        if (on) Text("✓", color = Color.White, fontWeight = FontWeight.Black, modifier = Modifier.align(Alignment.TopEnd))
    }
}
