package icu.emptycity.chargepro.ui.screens

import android.net.Uri
import android.provider.OpenableColumns
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.AppTextField
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.GlassDialog
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.RowDivider
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import icu.emptycity.chargepro.ui.theme.SectionTitle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.util.Locale

private val deviceFileNamePattern = Regex("[A-Za-z0-9][A-Za-z0-9._-]{0,30}")
private val deviceFileSuffixes = setOf("png", "jpg", "jpeg", "bmp", "rgb565", "bin")

@Composable
fun FilesScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val context = LocalContext.current
    val files by vm.files.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val progress by vm.uploadProgress.collectAsStateWithLifecycle()
    val lastError by vm.lastError.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    val uploading = progress >= 0
    val canRequest = online && !busy && !uploading
    val canWrite = canRequest && files.ok && files.ready

    var imageUri by rememberSaveable(host) { mutableStateOf<String?>(null) }
    var fitScreen by rememberSaveable(host) { mutableStateOf(false) }
    var rawUri by rememberSaveable(host) { mutableStateOf<String?>(null) }
    var rawName by rememberSaveable(host) { mutableStateOf("") }
    var rawNameLoaded by rememberSaveable(host) { mutableStateOf(false) }
    var rawNameError by rememberSaveable(host) { mutableStateOf<String?>(null) }
    var deleteName by rememberSaveable(host) { mutableStateOf<String?>(null) }

    val imagePicker = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri != null) {
            imageUri = uri.toString()
            fitScreen = false
        }
    }
    val filePicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            rawUri = uri.toString()
            rawName = ""
            rawNameLoaded = false
            rawNameError = null
        }
    }

    LaunchedEffect(vm, host) { vm.loadFiles() }
    LaunchedEffect(rawUri, rawNameLoaded) {
        val selected = rawUri ?: return@LaunchedEffect
        if (rawNameLoaded) return@LaunchedEffect
        val name = withContext(Dispatchers.IO) {
            runCatching {
                context.contentResolver.query(Uri.parse(selected), arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
                    val index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                    if (index >= 0 && cursor.moveToFirst()) cursor.getString(index) else null
                }
            }.getOrNull()
        }
        // A dismissed/replaced selection must not overwrite the next file's name.
        if (rawUri == selected) {
            rawName = name.orEmpty()
            rawNameError = if (name.isNullOrBlank()) "无法读取源文件名，请输入设备上的文件名。" else null
            rawNameLoaded = true
        }
    }

    val sortedFiles = remember(files.files) { files.files.sortedBy { it.name.lowercase(Locale.ROOT) } }
    PageColumn {
        ScreenHeader("设备文件", "只管理设备存储，不会自动设置壁纸", onBack = { nav.pop() })
        GlassCard(Modifier.fillMaxWidth().padding(top = 10.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Column(Modifier.weight(1f)) {
                    Text("存储空间", color = t.ink, style = MaterialTheme.typography.titleMedium)
                    Text(if (online) "设备 $host" else "离线 · 显示上次读取结果", color = t.muted, style = MaterialTheme.typography.bodySmall)
                }
                Pill(when {
                    !files.ok -> "未获取"
                    files.ready -> "存储就绪"
                    else -> "存储未就绪"
                }, if (files.ok && files.ready) t.success else t.warn)
            }
            Row(Modifier.fillMaxWidth().padding(top = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                FileStat("已使用", if (files.ok) fileBytes(files.used) else "—", Modifier.weight(1f))
                FileStat("总容量", if (files.ok) fileBytes(files.total) else "—", Modifier.weight(1f))
                FileStat("文件", if (files.ok) files.files.size.toString() else "—", Modifier.weight(1f))
            }
            if (files.ok && files.total > 0) {
                LinearProgressIndicator(
                    progress = { (files.used.toDouble() / files.total).toFloat().coerceIn(0f, 1f) },
                    modifier = Modifier.fillMaxWidth().padding(top = 14.dp), color = t.accent, trackColor = t.track
                )
                FileHint("可用 ${fileBytes((files.total - files.used).coerceAtLeast(0))}")
            }
            if (!online || (!files.ok && lastError.isNotBlank())) {
                FileHint(lastError.ifBlank { "设备未连接，请连接后刷新文件列表。" }, error = true)
            } else if (files.ok && !files.ready) {
                FileHint("设备存储尚未就绪，暂不能上传或删除。", error = true)
            }
            SecondaryButton("刷新设备文件", { vm.loadFiles() }, Modifier.fillMaxWidth().padding(top = 14.dp), enabled = canRequest)
        }

        SectionTitle("上传到设备", "不会自动应用图片")
        GlassCard {
            Text("图片与原始资源", color = t.ink, style = MaterialTheme.typography.titleMedium)
            Text("上传仅保存文件。图片不会自动成为设备壁纸，也不会改变当前屏幕。", color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 6.dp))
            PrimaryButton("选择图片", { imagePicker.launch("image/*") }, Modifier.fillMaxWidth().padding(top = 16.dp), enabled = canWrite)
            FileHint("选择后确认：保留原图，或居中裁切为 960 × 376。")
            SecondaryButton("选择原始文件", { filePicker.launch(arrayOf("*/*")) }, Modifier.fillMaxWidth().padding(top = 14.dp), enabled = canWrite)
            FileHint("支持 png / jpg / jpeg / bmp / rgb565 / bin；原始文件不会转换。")
            if (uploading) {
                val percent = progress.coerceIn(0, 100)
                Text(when (percent) {
                    0 -> "准备上传 · 0%"
                    100 -> "数据已发送 · 等待设备确认"
                    else -> "上传进度 · $percent%"
                }, color = t.ink, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(top = 18.dp))
                // Render only the viewmodel's measured progress; no timers or simulated steps.
                LinearProgressIndicator(
                    progress = { percent / 100f }, modifier = Modifier.fillMaxWidth().padding(top = 8.dp),
                    color = t.accent, trackColor = t.track
                )
                FileHint("请保持应用在前台并保持设备连接；以设备确认结果为准。")
            } else if (busy) {
                FileHint("设备正在处理操作，请稍后再上传。")
            }
        }

        SectionTitle("文件列表", if (files.ok) "${files.files.size} 个文件" else "等待读取")
        GlassCard {
            if (!files.ok) {
                Text("尚未取得设备文件列表", color = t.muted, style = MaterialTheme.typography.bodyMedium)
            } else if (sortedFiles.isEmpty()) {
                Text(if (files.ready) "设备存储中还没有文件" else "存储未就绪，暂无文件可显示", color = t.muted, style = MaterialTheme.typography.bodyMedium)
            } else {
                sortedFiles.forEachIndexed { index, file ->
                    if (index > 0) RowDivider()
                    Row(Modifier.fillMaxWidth().padding(vertical = 10.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        Column(Modifier.weight(1f)) {
                            Text(file.name, color = t.ink, style = MaterialTheme.typography.bodyLarge)
                            Text(fileBytes(file.size), color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 3.dp))
                        }
                        SecondaryButton("删除", { deleteName = file.name }, enabled = canWrite, danger = true)
                    }
                }
            }
        }
        FileHint("设备列表仅提供文件名和大小，不提供文件日期或下载功能。")
    }

    imageUri?.let { selected ->
        GlassDialog(
            onDismiss = { imageUri = null }, title = "确认图片上传",
            message = "只保存到设备存储，不会自动设置为壁纸。",
            content = {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Chip("保留原图", !fitScreen, { fitScreen = false })
                    Chip("居中裁切", fitScreen, { fitScreen = true })
                }
                FileHint(if (fitScreen) "从图片中心按屏幕比例裁切，缩放为 960 × 376 并转换为 JPEG；边缘内容会被裁掉。" else "保持源文件内容与尺寸。不支持的原图格式可改用居中裁切转换。")
                FileHint("上传文件名由应用生成。")
                if (!canWrite) FileHint("请等待设备在线、存储就绪且当前操作完成。", error = true)
                PrimaryButton("确认上传图片", {
                    vm.uploadImage(Uri.parse(selected), fitScreen)
                    imageUri = null
                }, Modifier.fillMaxWidth().padding(top = 16.dp), enabled = canWrite)
            }
        )
    }

    rawUri?.let { selected ->
        val validation = fileNameError(rawName)
        val willReplace = files.files.any { it.name.equals(rawName, true) }
        GlassDialog(
            onDismiss = { rawUri = null }, title = "确认原始文件上传",
            message = "文件按原始字节保存，不转换格式，也不会自动应用为壁纸。",
            content = {
                if (!rawNameLoaded) {
                    Text("正在读取文件名…", color = t.muted, style = MaterialTheme.typography.bodyMedium)
                } else {
                    AppTextField(rawName, { rawName = it }, label = "设备上的文件名（包含后缀）", keyboardType = KeyboardType.Ascii)
                    rawNameError?.let { FileHint(it) }
                    FileHint(validation ?: "文件名有效 · ${rawName.length} / 31 字符", error = validation != null)
                    FileHint("以英文字母或数字开头，仅含字母、数字、点、下划线、连字符；总长最多 31 字符。")
                    FileHint("后缀：png / jpg / jpeg / bmp / rgb565 / bin。改名不会转换文件内容。")
                    if (willReplace) FileHint("设备上已有同名文件，请更换文件名；不会覆盖已有文件。", error = true)
                }
                if (!canWrite) FileHint("请等待设备在线、存储就绪且当前操作完成。", error = true)
                PrimaryButton(if (willReplace) "确认上传同名文件" else "确认上传文件", {
                    vm.uploadFile(Uri.parse(selected), rawName)
                    rawUri = null
                }, Modifier.fillMaxWidth().padding(top = 16.dp), enabled = canWrite && rawNameLoaded && validation == null && !willReplace)
            }
        )
    }

    deleteName?.let { name ->
        val entry = files.files.firstOrNull { it.name == name }
        GlassDialog(
            onDismiss = { deleteName = null }, title = "删除设备文件？", danger = true,
            message = "将从充电器存储中删除下列文件，此操作无法撤销。",
            content = {
                Text(name, color = t.ink, style = MaterialTheme.typography.titleMedium)
                if (entry != null) FileHint(fileBytes(entry.size))
                else FileHint("文件已不在当前列表中，请取消并刷新。", error = true)
                if (!canWrite) FileHint("设备离线、存储未就绪或正忙，暂不能删除。", error = true)
                PrimaryButton("确认永久删除", {
                    vm.deleteFile(name)
                    deleteName = null
                }, Modifier.fillMaxWidth().padding(top = 16.dp), enabled = canWrite && entry != null)
            }
        )
    }
}

@Composable
private fun FileStat(label: String, value: String, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Column(modifier) {
        Text(label, color = t.muted, style = MaterialTheme.typography.labelSmall)
        Text(value, color = t.ink, style = MaterialTheme.typography.titleMedium, modifier = Modifier.padding(top = 3.dp))
    }
}

@Composable
private fun FileHint(text: String, error: Boolean = false) {
    Text(text, color = if (error) LocalTheme.current.danger else LocalTheme.current.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
}

private fun fileNameError(name: String): String? = when {
    name.isEmpty() -> "请输入文件名。"
    !deviceFileNamePattern.matches(name) -> "文件名格式无效：需以字母或数字开头，限 1–31 个允许字符。"
    name.substringAfterLast('.', "").lowercase(Locale.ROOT) !in deviceFileSuffixes -> "不支持此后缀，请选择 png、jpg、jpeg、bmp、rgb565 或 bin 文件。"
    else -> null
}

private fun fileBytes(value: Long): String = when {
    value >= 1024L * 1024 * 1024 -> String.format(Locale.US, "%.2f GiB", value / (1024.0 * 1024 * 1024))
    value >= 1024L * 1024 -> String.format(Locale.US, "%.2f MiB", value / (1024.0 * 1024))
    value >= 1024L -> String.format(Locale.US, "%.1f KiB", value / 1024.0)
    else -> "$value B"
}
