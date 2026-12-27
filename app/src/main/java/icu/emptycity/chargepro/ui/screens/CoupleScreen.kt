package icu.emptycity.chargepro.ui.screens

import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.data.CardCfg
import icu.emptycity.chargepro.data.CardPreview
import icu.emptycity.chargepro.ui.AppViewModel
import icu.emptycity.chargepro.ui.Nav
import icu.emptycity.chargepro.ui.theme.AppSwitch
import icu.emptycity.chargepro.ui.theme.AppTextField
import icu.emptycity.chargepro.ui.theme.Chip
import icu.emptycity.chargepro.ui.theme.GlassCard
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.PageColumn
import icu.emptycity.chargepro.ui.theme.Pill
import icu.emptycity.chargepro.ui.theme.PrimaryButton
import icu.emptycity.chargepro.ui.theme.ScreenHeader
import icu.emptycity.chargepro.ui.theme.SecondaryButton
import icu.emptycity.chargepro.ui.theme.SectionTitle
import java.time.LocalDate

private val coupleCardSaver = listSaver<CardCfg, Any>(
    save = { listOf(it.ty, it.d, it.ti) },
    restore = { CardCfg(it[0] as Int, it[1] as String, it[2] as String) }
)

@Composable
fun CoupleScreen(vm: AppViewModel, nav: Nav) {
    val t = LocalTheme.current
    val status by vm.status.collectAsStateWithLifecycle()
    val cards by vm.cards.collectAsStateWithLifecycle()
    val online by vm.online.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val uploadProgress by vm.uploadProgress.collectAsStateWithLifecycle()
    val host by vm.host.collectAsStateWithLifecycle()
    val canSend = online && !busy && uploadProgress < 0

    var msg by rememberSaveable(host) { mutableStateOf(status.msg) }
    var ann by rememberSaveable(host) { mutableStateOf(status.ann) }
    var coupleEdited by rememberSaveable(host) { mutableStateOf(false) }
    var c1 by rememberSaveable(host, stateSaver = coupleCardSaver) { mutableStateOf(cards.c1) }
    var mg by rememberSaveable(host, stateSaver = coupleCardSaver) { mutableStateOf(cards.mg) }
    var rot by rememberSaveable(host) { mutableStateOf(cards.rot) }
    var interval by rememberSaveable(host) { mutableStateOf(cards.iv.toString()) }
    var cardsEdited by rememberSaveable(host) { mutableStateOf(false) }

    // Polls may update previews, but never replace an unacknowledged local draft.
    LaunchedEffect(host, status.msg, status.ann, msg, ann, coupleEdited) {
        if (!coupleEdited) {
            msg = status.msg
            ann = status.ann
        } else if (msg == status.msg && ann == status.ann) {
            coupleEdited = false
        }
    }
    LaunchedEffect(host, cards.c1, cards.mg, cards.rot, cards.iv, c1, mg, rot, interval, cardsEdited) {
        if (!cardsEdited) {
            c1 = cards.c1
            mg = cards.mg
            rot = cards.rot
            interval = cards.iv.toString()
        } else if (c1 == cards.c1 && mg == cards.mg && rot == cards.rot && interval.toIntOrNull() == cards.iv) {
            cardsEdited = false
        }
    }

    val messageBytes = msg.toByteArray(Charsets.UTF_8).size
    val annDate = coupleIsoDate(ann)
    val annError = when {
        annDate == null -> "请输入有效的 ISO 日期：YYYY-MM-DD"
        !annDate.isAfter(LocalDate.of(1970, 1, 1)) -> "日期需要晚于 1970-01-01"
        else -> null
    }
    val seconds = interval.toIntOrNull()
    val intervalValid = seconds != null && seconds in 5..3600
    val coupleValid = messageBytes <= 127 && annError == null
    val cardsValid = coupleCardValid(c1) && coupleCardValid(mg) && intervalValid

    PageColumn {
        ScreenHeader("留言与纪念日", "把想说的话，留在充电器上", onBack = { nav.pop() })
        Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Pill(if (online) "设备在线" else "设备离线", if (online) t.success else t.danger)
            if (coupleEdited || cardsEdited) Pill("本地草稿")
        }
        if (!canSend) {
            CoupleHint(if (!online) "离线时可编辑草稿，连接设备后才能发送。" else "设备正在处理操作，请稍后发送。")
        }

        SectionTitle("屏上留言", "UTF-8 · 最多 127 字节")
        GlassCard {
            AppTextField(msg, { msg = it; coupleEdited = true }, label = "留言", placeholder = "写一句想说的话", singleLine = false)
            CoupleHint("$messageBytes / 127 字节${if (messageBytes > 127) "，请缩短留言" else "；汉字通常占 3 字节"}", error = messageBytes > 127)
            AppTextField(ann, { ann = it; coupleEdited = true }, Modifier.padding(top = 14.dp), label = "纪念日", placeholder = "YYYY-MM-DD", keyboardType = KeyboardType.Ascii)
            CoupleHint(annError ?: "有效日期；与现有界面使用相同的 ISO 日期解析方式。", error = annError != null)
            PrimaryButton(
                "发送留言与纪念日",
                { vm.setCouple(msg, ann) },
                Modifier.fillMaxWidth().padding(top = 16.dp),
                enabled = canSend && coupleValid && coupleEdited
            )
            if (coupleEdited) {
                SecondaryButton("放弃草稿，采用设备值", {
                    msg = status.msg
                    ann = status.ann
                    coupleEdited = false
                }, Modifier.fillMaxWidth().padding(top = 8.dp), enabled = !busy && uploadProgress < 0)
            }
        }

        SectionTitle("卡片内容", "两张卡片一起保存")
        CoupleCardEditor("时间页卡片 · C1", c1) { c1 = it; cardsEdited = true }
        Spacer(Modifier.height(12.dp))
        CoupleCardEditor("大屏时间卡片 · MG", mg) { mg = it; cardsEdited = true }
        GlassCard(Modifier.fillMaxWidth().padding(top = 12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("卡片轮播", color = t.ink, style = MaterialTheme.typography.titleMedium)
                    Text("按设备的轮播设置切换内容", color = t.muted, style = MaterialTheme.typography.bodySmall)
                }
                AppSwitch(rot, { rot = it; cardsEdited = true })
            }
            AppTextField(interval, { interval = it; cardsEdited = true }, Modifier.padding(top = 12.dp), label = "轮播间隔（秒）", keyboardType = KeyboardType.Number)
            CoupleHint(if (intervalValid) "5–3600 秒；关闭轮播时也会保存此间隔。" else "请输入 5–3600 之间的整数秒数。", error = !intervalValid)
            PrimaryButton(
                "保存两张卡片",
                { seconds?.let { vm.setCards(c1, mg, rot, it) } },
                Modifier.fillMaxWidth().padding(top = 16.dp),
                enabled = canSend && cardsValid && cardsEdited
            )
            if (cardsEdited) {
                SecondaryButton("放弃卡片草稿，采用设备值", {
                    c1 = cards.c1
                    mg = cards.mg
                    rot = cards.rot
                    interval = cards.iv.toString()
                    cardsEdited = false
                }, Modifier.fillMaxWidth().padding(top = 8.dp), enabled = !busy && uploadProgress < 0)
            }
        }

        SectionTitle("设备预览", "设备返回的实际内容")
        CouplePreview("时间页 · C1", cards.pvC1)
        Spacer(Modifier.height(12.dp))
        CouplePreview("大屏时间 · MG", cards.pvMg)
        CoupleHint("预览来自设备，不会随未发送的草稿改变；保存成功后以设备返回内容为准。")
    }
}

@Composable
private fun CoupleCardEditor(title: String, card: CardCfg, onChange: (CardCfg) -> Unit) {
    val t = LocalTheme.current
    val titleCount = card.ti.codePointCount(0, card.ti.length)
    val dateCount = card.d.codePointCount(0, card.d.length)
    GlassCard {
        Text(title, color = t.ink, style = MaterialTheme.typography.titleMedium)
        Row(Modifier.padding(top = 12.dp).horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf("纪念日", "自定义日期", "留言").forEachIndexed { type, label ->
                Chip(label, card.ty == type, { onChange(card.copy(ty = type)) })
            }
        }
        if (card.ty !in 0..2) CoupleHint("设备返回了未知类型，请重新选择。", error = true)
        CoupleHint(when (card.ty) {
            0 -> "使用上方已保存的纪念日。"
            1 -> "使用本卡片的独立日期，可选择未来日期。"
            2 -> "使用上方已保存的屏上留言。"
            else -> ""
        })
        AppTextField(card.ti, { onChange(card.copy(ti = it)) }, Modifier.padding(top = 12.dp), label = "卡片标题（可留空）")
        CoupleHint("$titleCount / 10 个 Unicode 字符${if (titleCount > 10) "，请缩短标题" else ""}", error = titleCount > 10)
        if (card.ty == 1 || card.d.isNotEmpty()) {
            AppTextField(card.d, { onChange(card.copy(d = it)) }, Modifier.padding(top = 12.dp), label = if (card.ty == 1) "自定义日期" else "保留的自定义日期（当前类型不使用）", placeholder = "YYYY-MM-DD", keyboardType = KeyboardType.Ascii)
            val invalidDate = card.ty == 1 && coupleIsoDate(card.d) == null
            CoupleHint(when {
                dateCount > 10 -> "$dateCount / 10 个 Unicode 字符，请缩短日期字段。"
                invalidDate -> "请输入真实存在的 ISO 日期：YYYY-MM-DD"
                else -> "$dateCount / 10 个 Unicode 字符"
            }, error = dateCount > 10 || invalidDate)
        }
    }
}

@Composable
private fun CouplePreview(label: String, preview: CardPreview) {
    val t = LocalTheme.current
    GlassCard {
        Text(label, color = t.muted, style = MaterialTheme.typography.labelMedium)
        val hasContent = listOf(preview.kind, preview.title, preview.num, preview.note, preview.text, preview.meta).any { it.isNotBlank() }
        if (!hasContent) {
            Text("设备尚未返回预览", color = t.muted, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 10.dp))
        } else {
            if (preview.kind.isNotBlank()) Text(preview.kind, color = t.muted, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 6.dp))
            if (preview.title.isNotBlank()) Text(preview.title, color = t.ink, style = MaterialTheme.typography.titleLarge.copy(fontFamily = t.titleFamily), modifier = Modifier.padding(top = 8.dp))
            if (preview.num.isNotBlank()) Text(preview.num, color = t.accent, style = MaterialTheme.typography.displayMedium, modifier = Modifier.padding(top = 8.dp))
            if (preview.note.isNotBlank()) Text(preview.note, color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 6.dp))
            if (preview.text.isNotBlank()) Text(preview.text, color = t.ink, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.padding(top = 10.dp))
            if (preview.meta.isNotBlank()) Text(preview.meta, color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        }
    }
}

@Composable
private fun CoupleHint(text: String, error: Boolean = false) {
    Text(text, color = if (error) LocalTheme.current.danger else LocalTheme.current.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
}

private fun coupleIsoDate(value: String): LocalDate? {
    if (!Regex("[0-9]{4}-[0-9]{2}-[0-9]{2}").matches(value)) return null
    return runCatching { LocalDate.parse(value).takeIf { it.year in 1..9999 } }.getOrNull()
}

private fun coupleCardValid(card: CardCfg): Boolean =
    card.ty in 0..2 && card.ti.codePointCount(0, card.ti.length) <= 10 &&
        card.d.codePointCount(0, card.d.length) <= 10 && (card.ty != 1 || coupleIsoDate(card.d) != null)
