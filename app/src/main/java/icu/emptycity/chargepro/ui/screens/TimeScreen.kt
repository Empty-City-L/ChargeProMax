package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SectionTitle
import kotlinx.coroutines.delay
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

@Composable
fun TimeScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val status by vm.status.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    var phoneNow by remember { mutableStateOf(System.currentTimeMillis()) }
    val dateFormat = remember {
        SimpleDateFormat("yyyy 年 MM 月 dd 日", Locale.SIMPLIFIED_CHINESE).apply {
            timeZone = TimeZone.getTimeZone("Asia/Shanghai")
        }
    }
    val timeFormat = remember {
        SimpleDateFormat("HH:mm:ss", Locale.SIMPLIFIED_CHINESE).apply {
            timeZone = TimeZone.getTimeZone("Asia/Shanghai")
        }
    }
    LaunchedEffect(Unit) {
        while (true) {
            phoneNow = System.currentTimeMillis()
            delay(1000)
        }
    }

    PageColumn {
        ScreenHeader("时间同步", "校准桌面上的每一刻", onBack = { nav.pop() })
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Pill("北京时间 · UTC+08:00", t.accent)
            Spacer(Modifier.height(18.dp))
            Text("手机当前时间", color = t.muted, style = MaterialTheme.typography.labelMedium)
            GradientText(
                timeFormat.format(Date(phoneNow)),
                MaterialTheme.typography.displayMedium.copy(fontFamily = FontFamily.Monospace),
                modifier = Modifier.padding(top = 6.dp)
            )
            Text(dateFormat.format(Date(phoneNow)), color = t.inkSoft, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.padding(top = 8.dp))
            Text("本页固定使用北京时间（Asia/Shanghai），不跟随手机所在时区。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 12.dp))
        }

        SectionTitle("设备时钟")
        GlassCard(Modifier.fillMaxWidth()) {
            Pill(if (status.timeOk) "设备已校时" else "设备尚未校时", if (online && status.timeOk) t.success else t.warn)
            Spacer(Modifier.height(14.dp))
            Text("设备报告时间", color = t.muted, style = MaterialTheme.typography.labelMedium)
            Text(status.time.ifBlank { "--:--:--" }, color = t.ink, style = MaterialTheme.typography.headlineMedium, modifier = Modifier.padding(top = 4.dp))
            Text("时间来源：${timeSourceLabel(status.src)}", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 10.dp))
            Text("设备时区：${deviceTimeZoneLabel(status.tzMin)}", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
            if (status.tzMin != 480) {
                Text("设备报告的时区不是北京时间；上方手机时间与设备时间可能显示不同。校时仅发送当前时间，不修改设备时区。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
            }
            if (!online) {
                Text("设备离线，以上为最近收到的状态，并非实时读数。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
            }
        }

        SectionTitle("用手机校时")
        GlassCard(Modifier.fillMaxWidth()) {
            Text("将点击时的手机时间发送给设备。请先确认手机日期与时间准确；设备返回的新状态将显示在上方。", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(16.dp))
            PrimaryButton(
                "同步手机时间",
                onClick = { if (vm.online.value && !vm.busy.value) vm.syncPhoneTime() },
                modifier = Modifier.fillMaxWidth(),
                enabled = online && !busy,
                loading = busy
            )
            if (busy) {
                Text("正在等待设备响应…", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            } else if (!online) {
                Text("请先连接设备，再进行时间同步。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

private fun timeSourceLabel(source: String): String = when (source.lowercase(Locale.ROOT)) {
    "ntp", "sntp" -> "网络时间（NTP）"
    "phone", "web", "manual", "app" -> "手动校时"
    "rtc" -> "设备时钟（RTC）"
    "", "-", "none" -> "尚未获得时间来源"
    else -> source
}

private fun deviceTimeZoneLabel(minutes: Int): String {
    if (minutes == 480) return "北京时间（UTC+08:00）"
    val absolute = kotlin.math.abs(minutes.toLong())
    return String.format(Locale.ROOT, "UTC%s%02d:%02d", if (minutes >= 0) "+" else "-", absolute / 60, absolute % 60)
}
