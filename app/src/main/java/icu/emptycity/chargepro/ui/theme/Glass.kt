package icu.emptycity.chargepro.ui.theme

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties

// ------------------------------------------------------------------ 背景

@Composable
fun LiquidBackground(modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    val tr = rememberInfiniteTransition(label = "bg")
    val a by tr.animateFloat(0f, 1f, infiniteRepeatable(tween(18000, easing = LinearEasing), RepeatMode.Reverse), label = "a")
    val b by tr.animateFloat(1f, 0f, infiniteRepeatable(tween(24000, easing = LinearEasing), RepeatMode.Reverse), label = "b")
    val m = if (t.motion) 1f else 0f
    val alpha = if (t.isDark) 0.38f else 0.55f
    Box(modifier.fillMaxSize().background(Brush.linearGradient(t.background))) {
        Blob(t.blobs[0], 320.dp, (-90 + 40 * a * m).dp, (0 + 30 * b * m).dp, alpha)
        Blob(t.blobs[1], 330.dp, (240 - 40 * b * m).dp, (140 + 30 * a * m).dp, alpha * 0.9f)
        Blob(t.blobs[2], 290.dp, (70 + 26 * b * m).dp, (560 - 30 * a * m).dp, alpha * 0.8f)
        Blob(t.blobs[3], 240.dp, (290 - 24 * a * m).dp, (640 + 24 * b * m).dp, alpha * 0.7f)
        Canvas(Modifier.fillMaxSize()) {
            val dots = listOf(0.13f to 0.19f, 0.82f to 0.14f, 0.24f to 0.43f, 0.68f to 0.48f, 0.91f to 0.62f, 0.08f to 0.74f, 0.46f to 0.86f, 0.76f to 0.92f)
            dots.forEachIndexed { i, (x, y) ->
                drawCircle(Color.White.copy(alpha = if (t.isDark) 0.09f else 0.18f), (1.4f + (i % 3) * 0.8f).dp.toPx(), Offset(size.width * x, size.height * y))
            }
            drawRect(Brush.radialGradient(listOf(Color.White.copy(alpha = if (t.isDark) 0.05f else 0.16f), Color.Transparent), Offset(size.width * 0.18f, size.height * 0.06f), size.width * 0.85f))
        }
    }
}

@Composable
private fun Blob(color: Color, size: Dp, x: Dp, y: Dp, alpha: Float) {
    Box(Modifier.offset(x, y).size(size).blur(40.dp).background(Brush.radialGradient(listOf(color.copy(alpha = alpha), Color.Transparent))))
}

// ------------------------------------------------------------------ 玻璃

@Composable
fun GlassSurface(
    modifier: Modifier = Modifier,
    shape: Shape? = null,
    nav: Boolean = false,
    onClick: (() -> Unit)? = null,
    content: @Composable BoxScope.() -> Unit
) {
    val t = LocalTheme.current
    val s = shape ?: MaterialTheme.shapes.medium
    val click = if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier
    Box(
        modifier
            .clip(s)
            .background(if (nav) t.navFill else t.glassFill)
            .border(1.dp, t.glassBorder, s)
            .then(click)
    ) {
        Box(Modifier.matchParentSize().drawBehind {
            drawRect(Brush.radialGradient(listOf(t.glassHighlight.copy(alpha = if (t.isDark) 0.10f else 0.28f), Color.Transparent), Offset(size.width * 0.18f, 0f), size.maxDimension * 0.86f))
            drawRect(Brush.linearGradient(listOf(Color.Transparent, Color.White.copy(alpha = if (t.isDark) 0.03f else 0.07f), Color.Transparent), Offset(size.width * 0.08f, 0f), Offset(size.width * 0.92f, size.height)))
            drawLine(Brush.horizontalGradient(listOf(Color.Transparent, t.glassHighlight, Color.Transparent)), Offset(size.width * 0.08f, 0.5f), Offset(size.width * 0.92f, 0.5f), 1.dp.toPx())
        })
        content()
    }
}

@Composable
fun GlassCard(
    modifier: Modifier = Modifier,
    shape: Shape? = null,
    contentPadding: PaddingValues = PaddingValues(16.dp),
    onClick: (() -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit
) {
    GlassSurface(modifier, shape, onClick = onClick) {
        Column(Modifier.fillMaxWidth().padding(contentPadding), content = content)
    }
}

@Composable
fun AccentBox(modifier: Modifier = Modifier, shape: Shape = MaterialTheme.shapes.medium, glow: Boolean = true, onClick: (() -> Unit)? = null, content: @Composable BoxScope.() -> Unit) {
    val t = LocalTheme.current
    val click = if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier
    Box(
        modifier
            .then(if (glow) Modifier.drawBehind {
                drawRoundRect(Brush.radialGradient(listOf(t.glow, Color.Transparent), Offset(size.width / 2, size.height), size.width), cornerRadius = CornerRadius(30f))
            } else Modifier)
            .clip(shape)
            .background(Brush.linearGradient(t.accentGradient))
            .border(1.dp, Color.White.copy(alpha = 0.25f), shape)
            .then(click)
    ) { content() }
}

// ------------------------------------------------------------------ 文本

@Composable
fun GradientText(text: String, style: TextStyle, modifier: Modifier = Modifier, maxLines: Int = 1) {
    val t = LocalTheme.current
    Text(text, modifier, style = style.copy(brush = Brush.linearGradient(t.accentGradient)), maxLines = maxLines, softWrap = false)
}

@Composable
fun ScreenHeader(title: String, subtitle: String? = null, onBack: (() -> Unit)? = null, trailing: (@Composable () -> Unit)? = null) {
    val t = LocalTheme.current
    Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        if (onBack != null) {
            GlassIconButton("‹", onBack)
            Spacer(Modifier.width(12.dp))
        }
        Column(Modifier.weight(1f)) {
            Text(title, color = t.ink, style = MaterialTheme.typography.headlineLarge.copy(fontFamily = t.titleFamily))
            if (subtitle != null) Text(subtitle, color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 2.dp))
        }
        if (trailing != null) trailing()
    }
}

@Composable
fun SectionTitle(title: String, hint: String? = null, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Row(modifier.fillMaxWidth().padding(start = 6.dp, end = 6.dp, top = 18.dp, bottom = 10.dp), verticalAlignment = Alignment.Bottom) {
        Text(title, color = t.inkSoft, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        if (hint != null) Text(hint, color = t.muted, style = MaterialTheme.typography.bodySmall)
    }
}

@Composable
fun Pill(text: String, dot: Color? = null, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Row(
        modifier.clip(CircleShape).background(t.chipOff).border(1.dp, t.chipOffBorder, CircleShape).padding(horizontal = 10.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (dot != null) {
            Box(Modifier.size(7.dp).drawBehind { drawCircle(dot.copy(alpha = 0.45f), radius = size.minDimension) }.clip(CircleShape).background(dot))
            Spacer(Modifier.width(6.dp))
        }
        Text(text, color = t.inkSoft, style = MaterialTheme.typography.labelMedium)
    }
}

// ------------------------------------------------------------------ 控件

@Composable
fun PrimaryButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, loading: Boolean = false) {
    val t = LocalTheme.current
    Box(
        modifier
            .defaultMinSize(minHeight = 46.dp)
            .alpha(if (enabled && !loading) 1f else 0.55f)
            .drawBehind { drawRoundRect(Brush.radialGradient(listOf(t.glow, Color.Transparent), Offset(size.width / 2, size.height * 0.9f), size.width * 0.7f), cornerRadius = CornerRadius(size.height)) }
            .clip(CircleShape)
            .background(Brush.linearGradient(t.accentGradient))
            .clickable(enabled = enabled && !loading, role = Role.Button, onClick = onClick)
            .padding(horizontal = 20.dp, vertical = 12.dp),
        contentAlignment = Alignment.Center
    ) {
        if (loading) CircularProgressIndicator(Modifier.size(16.dp), color = Color.White, strokeWidth = 2.dp)
        else Text(text, color = Color.White, style = MaterialTheme.typography.labelLarge, maxLines = 1)
    }
}

@Composable
fun SecondaryButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, danger: Boolean = false) {
    val t = LocalTheme.current
    Box(
        modifier
            .defaultMinSize(minHeight = 44.dp)
            .alpha(if (enabled) 1f else 0.5f)
            .clip(CircleShape)
            .background(t.glassFill)
            .border(1.dp, t.glassBorder, CircleShape)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
            .padding(horizontal = 16.dp, vertical = 11.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = if (danger) t.danger else t.ink, style = MaterialTheme.typography.labelLarge, maxLines = 1)
    }
}

@Composable
fun GlassIconButton(glyph: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Box(
        modifier.size(48.dp).semantics { contentDescription = if (glyph == "‹") "返回" else glyph }.clip(CircleShape).background(t.chipOff).border(1.dp, t.chipOffBorder, CircleShape).clickable(role = Role.Button, onClick = onClick),
        contentAlignment = Alignment.Center
    ) { Text(glyph, color = t.ink, fontSize = 22.sp, fontWeight = FontWeight.Bold, modifier = Modifier.offset(y = (-1).dp)) }
}

@Composable
fun Chip(text: String, on: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    val t = LocalTheme.current
    val bg by animateColorAsState(if (on) t.accent else t.chipOff, label = "chip")
    Box(
        modifier
            .defaultMinSize(minHeight = 30.dp)
            .semantics { stateDescription = if (on) "开启" else "关闭" }
            .alpha(if (enabled) 1f else 0.5f)
            .clip(CircleShape)
            .then(if (on) Modifier.background(Brush.linearGradient(t.accentGradient)) else Modifier.background(bg))
            .border(1.dp, if (on) Color.White.copy(alpha = 0.25f) else t.chipOffBorder, CircleShape)
            .clickable(enabled = enabled, role = Role.Switch, onClick = onClick)
            .padding(horizontal = 10.dp, vertical = 5.dp)
    ) {
        Text(text, color = if (on) Color.White else t.inkSoft, style = MaterialTheme.typography.labelMedium, maxLines = 1)
    }
}

@Composable
fun AppSwitch(checked: Boolean, onCheckedChange: (Boolean) -> Unit, enabled: Boolean = true) {
    val t = LocalTheme.current
    Switch(
        checked = checked, onCheckedChange = onCheckedChange, enabled = enabled,
        colors = SwitchDefaults.colors(
            checkedThumbColor = Color.White, checkedTrackColor = t.accent, checkedBorderColor = Color.Transparent,
            uncheckedThumbColor = Color.White, uncheckedTrackColor = t.muted2.copy(alpha = 0.35f), uncheckedBorderColor = Color.Transparent
        )
    )
}

@Composable
fun SettingRow(title: String, subtitle: String? = null, value: String? = null, onClick: (() -> Unit)? = null, trailing: (@Composable () -> Unit)? = null) {
    val t = LocalTheme.current
    Row(
        Modifier.fillMaxWidth().then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier).padding(horizontal = 16.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(Modifier.weight(1f)) {
            Text(title, color = t.ink, style = MaterialTheme.typography.bodyLarge)
            if (subtitle != null) Text(subtitle, color = t.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 2.dp))
        }
        if (value != null) Text(value, color = t.muted, style = MaterialTheme.typography.bodyMedium)
        if (trailing != null) trailing()
        else if (onClick != null) Text("›", color = t.muted2, fontSize = 22.sp, modifier = Modifier.padding(start = 8.dp))
    }
}

@Composable
fun RowDivider() {
    val t = LocalTheme.current
    Box(Modifier.fillMaxWidth().padding(horizontal = 16.dp).height(1.dp).background(t.muted2.copy(alpha = 0.18f)))
}

@Composable
fun AppSlider(value: Float, onValueChange: (Float) -> Unit, range: ClosedFloatingPointRange<Float>, modifier: Modifier = Modifier, steps: Int = 0, onFinished: (() -> Unit)? = null, enabled: Boolean = true) {
    val t = LocalTheme.current
    Slider(
        value = value, onValueChange = onValueChange, valueRange = range, steps = steps, modifier = modifier, onValueChangeFinished = onFinished, enabled = enabled,
        colors = SliderDefaults.colors(thumbColor = Color.White, activeTrackColor = t.accent, inactiveTrackColor = t.track, activeTickColor = Color.Transparent, inactiveTickColor = Color.Transparent)
    )
}

@Composable
fun Segmented(options: List<String>, selected: Int, onSelect: (Int) -> Unit, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    Row(modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(t.track).padding(3.dp)) {
        options.forEachIndexed { i, s ->
            val on = i == selected
            Box(
                Modifier.weight(1f).clip(RoundedCornerShape(11.dp))
                    .then(if (on) Modifier.background(t.navFill) else Modifier)
                    .clickable { onSelect(i) }.padding(vertical = 9.dp),
                contentAlignment = Alignment.Center
            ) { Text(s, color = if (on) t.ink else t.muted, style = MaterialTheme.typography.labelLarge.copy(fontWeight = if (on) FontWeight.Bold else FontWeight.Medium)) }
        }
    }
}

@Composable
fun AppTextField(
    value: String, onValueChange: (String) -> Unit, modifier: Modifier = Modifier, label: String? = null, placeholder: String = "",
    keyboardType: KeyboardType = KeyboardType.Text, password: Boolean = false, singleLine: Boolean = true, trailing: (@Composable () -> Unit)? = null
) {
    val t = LocalTheme.current
    val shape = RoundedCornerShape(15.dp)
    Column(modifier) {
        if (label != null) Text(label, color = t.muted, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(start = 3.dp, bottom = 6.dp))
        Row(
            Modifier.fillMaxWidth().clip(shape).background(if (t.isDark) Color(0xFF2A1F31) else Color.White.copy(alpha = 0.9f)).border(1.dp, t.chipOffBorder, shape).padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            BasicTextField(
                value = value, onValueChange = onValueChange, modifier = Modifier.weight(1f), singleLine = singleLine,
                textStyle = TextStyle(color = t.ink, fontSize = 14.sp, lineHeight = 20.sp),
                cursorBrush = SolidColor(t.accent),
                keyboardOptions = KeyboardOptions(keyboardType = keyboardType, imeAction = if (singleLine) ImeAction.Done else ImeAction.Default),
                visualTransformation = if (password) PasswordVisualTransformation() else VisualTransformation.None,
                decorationBox = { inner ->
                    Box(Modifier.fillMaxWidth()) {
                        if (value.isEmpty() && placeholder.isNotEmpty()) Text(placeholder, color = t.muted2, fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        inner()
                    }
                }
            )
            if (trailing != null) { Spacer(Modifier.width(8.dp)); trailing() }
        }
    }
}

@Composable
fun GlassDialog(
    onDismiss: () -> Unit, title: String, message: String? = null, confirmText: String = "确定", cancelText: String? = "取消",
    onConfirm: (() -> Unit)? = null, danger: Boolean = false, content: (@Composable ColumnScope.() -> Unit)? = null
) {
    val t = LocalTheme.current
    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Box(Modifier.fillMaxWidth().padding(26.dp), contentAlignment = Alignment.Center) {
            GlassSurface(Modifier.fillMaxWidth(), shape = RoundedCornerShape(30.dp), nav = true) {
                Column(Modifier.fillMaxWidth().padding(22.dp).verticalScroll(rememberScrollState())) {
                    Text(title, color = if (danger) t.danger else t.ink, style = MaterialTheme.typography.headlineMedium.copy(fontFamily = t.titleFamily))
                    if (message != null) Text(message, color = t.inkSoft, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 8.dp))
                    if (content != null) Column(Modifier.padding(top = 14.dp)) { content() }
                    Row(Modifier.fillMaxWidth().padding(top = 20.dp), horizontalArrangement = Arrangement.End, verticalAlignment = Alignment.CenterVertically) {
                        if (cancelText != null) { SecondaryButton(cancelText, onDismiss); Spacer(Modifier.width(8.dp)) }
                        if (onConfirm != null) PrimaryButton(confirmText, onConfirm)
                    }
                }
            }
        }
    }
}

@Composable
fun ProgressRing(percent: Float, modifier: Modifier = Modifier, stroke: Dp = 10.dp, content: @Composable BoxScope.() -> Unit) {
    val t = LocalTheme.current
    val p by animateFloatAsState(percent.coerceIn(0f, 1f), tween(600), label = "ring")
    Box(modifier, contentAlignment = Alignment.Center) {
        Canvas(Modifier.fillMaxSize()) {
            val sw = stroke.toPx()
            val inset = sw / 2
            val arcSize = Size(size.width - sw, size.height - sw)
            drawArc(t.track, -90f, 360f, false, Offset(inset, inset), arcSize, style = Stroke(sw, cap = StrokeCap.Round))
            drawArc(
                Brush.sweepGradient(listOf(t.accentGradient.first(), t.accentGradient.last(), t.accentGradient.first())),
                -90f, 360f * p, false, Offset(inset, inset), arcSize, style = Stroke(sw, cap = StrokeCap.Round)
            )
        }
        content()
    }
}

// ------------------------------------------------------------------ 底栏

enum class Glyph { MONITOR, BIG, PROTO, DISPLAY, MORE }

data class Tab(val id: String, val label: String, val glyph: Glyph)

@Composable
fun GlassBottomBar(tabs: List<Tab>, current: String, onSelect: (String) -> Unit, modifier: Modifier = Modifier) {
    val t = LocalTheme.current
    GlassSurface(modifier.fillMaxWidth().padding(horizontal = 16.dp).padding(bottom = 10.dp).navigationBarsPadding(), shape = RoundedCornerShape(30.dp), nav = true) {
        Row(Modifier.fillMaxWidth().padding(6.dp), horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.CenterVertically) {
            tabs.forEach { tab ->
                val active = tab.id == current
                val color by animateColorAsState(if (active) Color.White else t.muted, label = "tab")
                Column(
                    Modifier.weight(1f).clip(RoundedCornerShape(22.dp))
                        .then(if (active) Modifier.background(Brush.linearGradient(t.accentGradient)) else Modifier)
                        .clickable(role = Role.Tab) { onSelect(tab.id) }.padding(vertical = 7.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    NavGlyph(tab.glyph, color, Modifier.size(21.dp))
                    Spacer(Modifier.height(2.dp))
                    Text(tab.label, color = color, fontSize = 9.5.sp, fontWeight = if (active) FontWeight.Bold else FontWeight.Medium, maxLines = 1)
                }
            }
        }
    }
}

@Composable
fun NavGlyph(type: Glyph, color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier) {
        val w = size.width; val h = size.height
        val st = Stroke(w * 0.085f, cap = StrokeCap.Round, join = StrokeJoin.Round)
        when (type) {
            Glyph.MONITOR -> {
                drawArc(color, 150f, 240f, false, Offset(w * 0.12f, h * 0.12f), Size(w * 0.76f, h * 0.76f), style = st)
                drawLine(color, Offset(w * 0.5f, h * 0.5f), Offset(w * 0.68f, h * 0.32f), w * 0.085f, StrokeCap.Round)
                drawCircle(color, w * 0.06f, Offset(w * 0.5f, h * 0.5f))
            }
            Glyph.BIG -> {
                val p = Path().apply { moveTo(w * 0.56f, h * 0.1f); lineTo(w * 0.28f, h * 0.56f); lineTo(w * 0.48f, h * 0.56f); lineTo(w * 0.42f, h * 0.9f); lineTo(w * 0.72f, h * 0.42f); lineTo(w * 0.52f, h * 0.42f); close() }
                drawPath(p, color)
            }
            Glyph.PROTO -> {
                drawLine(color, Offset(w * 0.15f, h * 0.34f), Offset(w * 0.85f, h * 0.34f), w * 0.085f, StrokeCap.Round)
                drawLine(color, Offset(w * 0.68f, h * 0.18f), Offset(w * 0.85f, h * 0.34f), w * 0.085f, StrokeCap.Round)
                drawLine(color, Offset(w * 0.68f, h * 0.5f), Offset(w * 0.85f, h * 0.34f), w * 0.085f, StrokeCap.Round)
                drawLine(color, Offset(w * 0.85f, h * 0.68f), Offset(w * 0.15f, h * 0.68f), w * 0.085f, StrokeCap.Round)
                drawLine(color, Offset(w * 0.32f, h * 0.52f), Offset(w * 0.15f, h * 0.68f), w * 0.085f, StrokeCap.Round)
                drawLine(color, Offset(w * 0.32f, h * 0.84f), Offset(w * 0.15f, h * 0.68f), w * 0.085f, StrokeCap.Round)
            }
            Glyph.DISPLAY -> {
                drawRoundRect(color, Offset(w * 0.1f, h * 0.2f), Size(w * 0.8f, h * 0.52f), CornerRadius(w * 0.1f), style = st)
                drawLine(color, Offset(w * 0.35f, h * 0.86f), Offset(w * 0.65f, h * 0.86f), w * 0.085f, StrokeCap.Round)
            }
            Glyph.MORE -> {
                listOf(0.26f, 0.5f, 0.74f).forEach { y -> drawLine(color, Offset(w * 0.16f, h * y), Offset(w * 0.84f, h * y), w * 0.085f, StrokeCap.Round) }
            }
        }
    }
}

// ------------------------------------------------------------------ 页面骨架

@Composable
fun PageColumn(modifier: Modifier = Modifier, bottomSpace: Dp = 110.dp, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier.fillMaxSize().imePadding().verticalScroll(rememberScrollState()).statusBarsPadding().padding(horizontal = 16.dp).padding(top = 8.dp),
    ) {
        content()
        Spacer(Modifier.height(bottomSpace))
    }
}

@Composable
fun rememberNoRipple() = remember { MutableInteractionSource() }
