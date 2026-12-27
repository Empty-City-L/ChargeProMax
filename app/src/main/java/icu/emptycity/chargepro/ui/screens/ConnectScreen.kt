package icu.emptycity.chargepro.ui.screens

import android.content.ActivityNotFoundException
import android.content.Intent
import android.provider.Settings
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.AppTextField
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import icu.emptycity.chargepro.ui.theme.SectionTitle

@Composable
fun ConnectScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val context = LocalContext.current
    val host by vm.host.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val lastError by vm.lastError.collectAsStateWithLifecycle()
    val discovering by vm.discovering.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    var address by remember { mutableStateOf(host) }
    var dirty by remember { mutableStateOf(false) }
    var settingsError by remember { mutableStateOf<String?>(null) }
    val addressError = deviceAddressError(address)
    val blocked = busy || discovering

    LaunchedEffect(host) {
        if (!dirty) address = host
    }

    PageColumn {
        ScreenHeader("连接设备", "让手机与充电器处于同一网络", onBack = { nav.pop() })
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Pill(
                if (discovering) "正在查找设备" else if (online) "设备在线" else "设备未连接",
                if (online) t.success else t.warn
            )
            Spacer(Modifier.height(14.dp))
            Text("当前设备地址", color = t.muted, style = MaterialTheme.typography.labelMedium)
            Text(host.ifBlank { "尚未设置" }, color = t.ink, style = MaterialTheme.typography.headlineMedium)
            if (lastError.isNotBlank()) {
                Text("最近连接错误：$lastError", color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
            }
        }

        SectionTitle("手动连接")
        GlassCard(Modifier.fillMaxWidth()) {
            AppTextField(
                value = address,
                onValueChange = { address = it; dirty = true },
                label = "设备 IPv4 地址，可附加端口",
                placeholder = "192.168.4.1 或 192.168.4.1:80",
                keyboardType = KeyboardType.Uri
            )
            if (dirty && addressError != null) {
                Text(addressError, color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
            Text("请输入设备显示或路由器分配的地址，不包含 http:// 或路径。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            Spacer(Modifier.height(14.dp))
            PrimaryButton(
                "连接此地址",
                onClick = {
                    if (!vm.busy.value && !vm.discovering.value && deviceAddressError(address) == null) {
                        dirty = false
                        address = address.trim()
                        vm.setHost(address)
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                enabled = !blocked && addressError == null
            )
            if (busy) Text("正在处理设备请求，请稍候。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        }

        SectionTitle("自动扫描局域网")
        GlassCard(Modifier.fillMaxWidth()) {
            Text("先试已保存地址与设备热点，再扫描手机所在网段（/24）自动找到充电器，无需手动输 IP。启动时也会自动扫描一次。", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(14.dp))
            PrimaryButton(
                "自动查找",
                onClick = { if (!vm.busy.value && !vm.discovering.value) vm.autoDiscover() },
                modifier = Modifier.fillMaxWidth(),
                enabled = !blocked,
                loading = discovering
            )
            if (discovering) Text("正在扫描局域网…", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        }

        SectionTitle("先连接 Wi-Fi")
        GlassCard(Modifier.fillMaxWidth()) {
            Text("可连接设备热点，或让手机与设备连接同一 Wi-Fi。热点模式下通常使用 192.168.4.1；实际地址以设备为准。", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(14.dp))
            SecondaryButton("打开系统 Wi-Fi 设置", onClick = {
                settingsError = null
                try {
                    context.startActivity(Intent(Settings.ACTION_WIFI_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                } catch (_: ActivityNotFoundException) {
                    settingsError = "无法打开系统 Wi-Fi 设置，请从手机设置中手动进入。"
                } catch (_: SecurityException) {
                    settingsError = "系统不允许打开此设置，请从手机设置中手动进入。"
                }
            }, modifier = Modifier.fillMaxWidth())
            settingsError?.let {
                Text(it, color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

private fun deviceAddressError(value: String): String? {
    val address = value.trim()
    if (address.isEmpty()) return "请输入设备地址。"
    val parts = address.split(':')
    if (parts.size !in 1..2) return "地址格式应为 IPv4 或 IPv4:端口。"
    val octets = parts[0].split('.')
    if (octets.size != 4 || octets.any {
            it.isEmpty() || it.length > 3 || it.any { c -> c !in '0'..'9' } ||
                (it.length > 1 && it.startsWith('0')) || (it.toIntOrNull() ?: -1) !in 0..255
        }) return "IPv4 需包含四段 0–255 的数字，且不能有多余的前导零。"
    if (parts.size == 2) {
        val port = parts[1]
        if (port.isEmpty() || port.length > 5 || port.any { it !in '0'..'9' } ||
            (port.toIntOrNull() ?: 0) !in 1..65535) return "端口必须是 1–65535 的整数。"
    }
    if (!icu.emptycity.chargepro.data.DeviceApi.validHost(address)) return "仅支持局域网 IPv4 地址。"
    return null
}
