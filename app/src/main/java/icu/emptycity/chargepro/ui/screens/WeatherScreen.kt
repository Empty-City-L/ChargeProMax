package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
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
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.AppTextField
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassDialog
import icu.emptycity.chargepro.ui.theme.GradientText
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import icu.emptycity.chargepro.ui.theme.SectionTitle

@Composable
fun WeatherScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val weather by vm.weather.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    var city by remember(host) { mutableStateOf(weather.city) }
    var interval by remember(host) { mutableStateOf(weather.interval.toString()) }
    // Never persist the private key in saved instance state or populate it from polling.
    var key by remember(host) { mutableStateOf("") }
    var dirty by remember(host) { mutableStateOf(false) }
    var showClearConfirmation by remember(host) { mutableStateOf(false) }
    val blocked = busy || weather.busy
    val cityError = if (city.isBlank()) "请输入城市名称或城市代码。" else null
    val intervalValue = interval.trim().toIntOrNull()
    val intervalError = if (intervalValue == null || intervalValue !in 5..720) "刷新间隔需为 5–720 分钟的整数。" else null
    val keyError = if (key.isNotEmpty() && key.isBlank()) "密钥不能只含空格；留空可保留原密钥。" else null
    val valid = cityError == null && intervalError == null && keyError == null
    // err is a string in the model; firmware may supply numeric error codes.
    val reportedError = weather.err.toString().trim().takeUnless { it.isEmpty() || it == "0" }

    LaunchedEffect(vm, host) { vm.loadWeather() }
    LaunchedEffect(host, weather.city, weather.interval) {
        // Once edited, the form remains a draft even after failed writes or polling.
        if (!dirty) {
            city = weather.city
            interval = weather.interval.toString()
        }
    }

    PageColumn {
        ScreenHeader("天气", "把城市天气带到桌面", onBack = { nav.pop() })
        GlassCard(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            Pill(
                when {
                    weather.busy -> "设备正在更新天气"
                    weather.hasData && weather.ok -> "设备天气数据"
                    weather.hasData -> "上次天气数据"
                    else -> "暂无天气数据"
                },
                if (online && weather.ok && weather.hasData) t.success else t.warn
            )
            Spacer(Modifier.height(14.dp))
            Text(weather.city.ifBlank { "尚未设置城市" }, color = t.ink, style = MaterialTheme.typography.headlineMedium)
            if (weather.hasData) {
                GradientText(
                    weatherValueWithUnit(weather.temp, "°C"),
                    MaterialTheme.typography.displayMedium,
                    modifier = Modifier.padding(top = 8.dp)
                )
                Text(weather.text.ifBlank { "暂无天气描述" }, color = t.inkSoft, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.padding(top = 4.dp))
                Text(
                    "最低 ${weatherValueWithUnit(weather.low, "°C")}  /  最高 ${weatherValueWithUnit(weather.high, "°C")}",
                    color = t.inkSoft,
                    style = MaterialTheme.typography.bodyMedium,
                    modifier = Modifier.padding(top = 10.dp)
                )
                Text("湿度 ${weatherValueWithUnit(weather.hum, "%")} · 风况 ${weather.wind.ifBlank { "暂无" }}", color = t.muted, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 4.dp))
                Text("设备更新时间：${weather.upd.ifBlank { "暂无记录" }}", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            } else {
                Text("天气数据由设备获取。请确认设备可访问网络，并已配置可用的天气密钥与城市。", color = t.muted, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 10.dp))
            }
            if (reportedError != null) {
                Text("设备天气错误：$reportedError", color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
            }
            if (!online) {
                Text("设备离线，以上可能是上次读取的天气。重新连接后才能保存配置。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
            }
        }

        SectionTitle("天气配置")
        GlassCard(Modifier.fillMaxWidth()) {
            AppTextField(
                value = city,
                onValueChange = { if (!blocked) { city = it; dirty = true } },
                label = "城市",
                placeholder = "天气服务支持的城市名称或代码"
            )
            if (dirty && cityError != null) {
                Text(cityError, color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
            Spacer(Modifier.height(14.dp))
            AppTextField(
                value = interval,
                onValueChange = { if (!blocked) { interval = it; dirty = true } },
                label = "刷新间隔（分钟）",
                placeholder = "5–720",
                keyboardType = KeyboardType.Number
            )
            Text(
                if (dirty && intervalError != null) intervalError else "设备每隔 5–720 分钟请求一次天气。",
                color = if (dirty && intervalError != null) t.danger else t.muted,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp)
            )
            Spacer(Modifier.height(14.dp))
            AppTextField(
                value = key,
                onValueChange = { if (!blocked) { key = it; dirty = true } },
                label = "天气服务密钥",
                placeholder = if (weather.keySet) "已设置；留空保留原密钥" else "输入天气服务密钥",
                password = true,
                keyboardType = KeyboardType.Password
            )
            if (keyError != null) {
                Text(keyError, color = t.danger, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
            Text(
                if (weather.keySet) "设备已保存密钥，出于安全考虑不会回显。留空保存不会清除密钥。"
                else "设备尚未报告已保存的密钥。留空不会新增密钥；天气更新需要可用密钥。",
                color = t.muted,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 8.dp)
            )
            Spacer(Modifier.height(16.dp))
            PrimaryButton(
                "保存天气配置",
                onClick = {
                    val minutes = interval.trim().toIntOrNull()
                    if (vm.online.value && !vm.busy.value && !vm.weather.value.busy &&
                        city.isNotBlank() && minutes != null && minutes in 5..720 &&
                        (key.isEmpty() || key.isNotBlank())) {
                        vm.saveWeather(key, city.trim(), minutes)
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                enabled = online && !blocked && valid,
                loading = busy
            )
            if (blocked) {
                Text(if (busy) "正在等待设备响应…" else "设备正在更新天气，请稍后再修改配置。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
            Text("正在编辑的内容不会被后台刷新覆盖。保存结果以设备响应为准，天气数据可能稍后才更新。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
        }

        SectionTitle("密钥管理")
        GlassCard(Modifier.fillMaxWidth()) {
            Text(if (weather.keySet) "设备已保存天气密钥" else "设备未报告已保存的密钥", color = t.ink, style = MaterialTheme.typography.titleMedium)
            Text("只有明确确认后才会清除设备密钥。此操作不提交本页未保存的城市和刷新间隔。", color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            Spacer(Modifier.height(14.dp))
            SecondaryButton(
                "清除设备密钥",
                onClick = { showClearConfirmation = true },
                modifier = Modifier.fillMaxWidth(),
                enabled = online && !blocked && weather.keySet,
                danger = true
            )
        }
    }

    if (showClearConfirmation) {
        GlassDialog(
            onDismiss = { showClearConfirmation = false },
            title = "清除天气密钥？",
            message = "清除后，设备需要重新配置可用密钥才能继续获取天气。本页未保存的输入不会被提交。",
            cancelText = null,
            danger = true,
            content = {
                if (!online || blocked) {
                    Text("请等待设备在线且空闲后再确认。", color = t.warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(bottom = 12.dp))
                }
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    SecondaryButton("取消", { showClearConfirmation = false }, Modifier.weight(1f))
                    PrimaryButton(
                        "确认清除",
                        onClick = {
                            if (vm.online.value && !vm.busy.value && !vm.weather.value.busy && vm.weather.value.keySet) {
                                showClearConfirmation = false
                                // Use the device's reported city, not the unsaved city draft.
                                vm.clearWeatherKey(vm.weather.value.city)
                            }
                        },
                        modifier = Modifier.weight(1f),
                        enabled = online && !blocked && weather.keySet
                    )
                }
            }
        )
    }
}

private fun weatherValueWithUnit(value: String, unit: String): String {
    if (value.isBlank()) return "--"
    return if (value.trim().toDoubleOrNull() != null) "${value.trim()}$unit" else value
}
