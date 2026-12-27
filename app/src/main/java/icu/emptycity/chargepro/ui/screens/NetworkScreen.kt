package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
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
import icu.emptycity.chargepro.ui.theme.SectionTitle
import java.util.Locale

@Composable
fun NetworkScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val status by vm.status.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val scanning by vm.scanning.collectAsStateWithLifecycle()
    val wifiAps by vm.wifiAps.collectAsStateWithLifecycle()
    var ssid by remember(host) { mutableStateOf(status.ssid) }
    // Credentials stay in this composition, not saved instance state or logs.
    var password by remember(host) { mutableStateOf("") }
    var showPassword by remember(host) { mutableStateOf(false) }
    var dirty by remember(host) { mutableStateOf(false) }
    var passwordEdited by remember(host) { mutableStateOf(false) }
    var selectedLocked by remember(host) { mutableStateOf<Boolean?>(null) }
    val blocked = busy || scanning
    val ssidError = wifiSsidError(ssid)
    val passwordError = wifiPasswordError(password, selectedLocked)

    LaunchedEffect(host, status.ssid) {
        if (!dirty) ssid = status.ssid
    }

    PageColumn {
        ScreenHeader("网络设置", "为设备配置 Wi-Fi", onBack = { nav.pop() })
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Pill(networkStatusLabel(status.wifi), if (online && status.wifi == "CONNECTED") t.success else t.warn)
            Spacer(Modifier.height(12.dp))
            Text(status.ssid.ifBlank { "尚未配置网络" }, color = t.ink, style = MaterialTheme.typography.headlineMedium)
            Text("设备 IP：${status.ip.ifBlank { "未知" }}", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 6.dp))
            if (status.wifi == "CONNECTED") {
                Text("信号强度：${status.rssi} dBm", color = t.muted, style = MaterialTheme.typography.bodySmall)
            }
            if (status.ap.isNotBlank()) {
                Text("设备热点：${status.ap}", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
            }
            if (!online) Text("设备离线，以上为最近收到的状态。连接设备后才能扫描或保存。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
        }

        SectionTitle("连接信息")
        GlassCard(Modifier.fillMaxWidth()) {
            AppTextField(
                value = ssid,
                onValueChange = {
                    if (!blocked) {
                        ssid = it
                        dirty = true
                        selectedLocked = null
                    }
                },
                label = "Wi-Fi 名称（SSID）",
                placeholder = "输入名称或从扫描结果选择"
            )
            Text(
                if (dirty && ssidError != null) ssidError else "${ssid.toByteArray(Charsets.UTF_8).size} / 32 字节（UTF-8）",
                color = if (dirty && ssidError != null) t.danger else t.muted,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp)
            )
            Spacer(Modifier.height(14.dp))
            AppTextField(
                value = password,
                onValueChange = { if (!blocked) { password = it; dirty = true; passwordEdited = true } },
                label = "Wi-Fi 密码",
                placeholder = "开放网络可留空",
                password = !showPassword,
                keyboardType = KeyboardType.Password,
                trailing = {
                    TextButton(onClick = { showPassword = !showPassword }, enabled = !blocked) {
                        Text(if (showPassword) "隐藏" else "显示", color = t.accent)
                    }
                }
            )
            if ((passwordEdited || selectedLocked != null) && passwordError != null) {
                Text(passwordError, color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
            Text("WPA2 密码需为 8–63 个 UTF-8 字节。空密码仅用于开放网络，不会保留设备原密码。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            Spacer(Modifier.height(14.dp))
            PrimaryButton(
                "保存并连接 Wi-Fi",
                onClick = {
                    if (vm.online.value && !vm.busy.value && !vm.scanning.value &&
                        wifiSsidError(ssid) == null && wifiPasswordError(password, selectedLocked) == null) {
                        vm.saveWifi(ssid, password)
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                enabled = online && !blocked && ssidError == null && passwordError == null,
                loading = busy
            )
            if (busy) Text("正在提交设备请求，请稍候。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            Text("保存后设备可能切换网络，当前连接会中断。请让手机连接同一 Wi-Fi，并按设备的新 IP 修改连接地址。操作结果以设备响应及重新连接后的状态为准。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 12.dp))
        }

        SectionTitle("设备附近的 Wi-Fi", "由设备扫描")
        PrimaryButton(
            "扫描 Wi-Fi",
            onClick = { if (vm.online.value && !vm.busy.value && !vm.scanning.value) vm.scanWifi() },
            modifier = Modifier.fillMaxWidth(),
            enabled = online && !blocked,
            loading = scanning
        )
        if (scanning) {
            Text("正在等待设备扫描结果…", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp, start = 4.dp))
        }
        if (wifiAps.isEmpty()) {
            GlassCard(Modifier.fillMaxWidth().padding(top = 10.dp)) {
                Text("暂无扫描结果。可手动输入网络名称，或连接设备后发起扫描。", color = t.muted, style = MaterialTheme.typography.bodyMedium)
            }
        } else {
            Text("点击网络可填入名称；切换网络会清空本页密码。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp, start = 4.dp))
            wifiAps.forEach { ap ->
                val canSelect = online && !blocked && ap.ssid.isNotBlank()
                GlassCard(
                    modifier = Modifier.fillMaxWidth().padding(top = 8.dp),
                    onClick = if (canSelect) ({
                        if (!vm.busy.value && !vm.scanning.value) {
                            if (ssid != ap.ssid || !ap.lock) {
                                password = ""
                                passwordEdited = false
                                showPassword = false
                            }
                            ssid = ap.ssid
                            selectedLocked = ap.lock
                            dirty = true
                        }
                    }) else null
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(ap.ssid.ifBlank { "隐藏网络（请手动输入名称）" }, color = t.ink, style = MaterialTheme.typography.titleMedium)
                            Text("${if (ap.lock) "加密网络" else "开放网络"} · ${ap.rssi} dBm", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                        }
                        if (ap.ssid.isNotBlank() && ssid == ap.ssid) Pill("已选")
                    }
                }
            }
        }
    }
}

private fun wifiSsidError(ssid: String): String? = when {
    ssid.isBlank() -> "请输入非空的 Wi-Fi 名称。"
    ssid.toByteArray(Charsets.UTF_8).size > 32 -> "Wi-Fi 名称不能超过 32 个 UTF-8 字节。"
    else -> null
}

private fun wifiPasswordError(password: String, locked: Boolean?): String? = when {
    locked == true && password.isEmpty() -> "此网络已加密，请输入 8–63 字节的密码。"
    locked == false && password.isNotEmpty() -> "已选择开放网络，请将密码留空。"
    password.isNotEmpty() && password.toByteArray(Charsets.UTF_8).size !in 8..63 -> "密码长度需为 8–63 个 UTF-8 字节。"
    else -> null
}

private fun networkStatusLabel(value: String): String = when (value.uppercase(Locale.ROOT)) {
    "CONNECTED" -> "Wi-Fi 已连接"
    "CONNECTING" -> "Wi-Fi 连接中"
    "DISCONNECTED" -> "Wi-Fi 已断开"
    "OFF" -> "Wi-Fi 未连接"
    "FAILED" -> "Wi-Fi 连接失败"
    else -> "Wi-Fi 状态：${value.ifBlank { "未知" }}"
}
