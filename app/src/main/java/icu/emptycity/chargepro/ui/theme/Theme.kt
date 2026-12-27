package icu.emptycity.chargepro.ui.theme

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import icu.emptycity.chargepro.data.AppThemeId

@Immutable
data class ThemeSpec(
    val id: AppThemeId,
    val isDark: Boolean,
    val background: List<Color>,
    val blobs: List<Color>,
    val accent: Color,
    val accentDeep: Color,
    val accentSoft: Color,
    val accentGradient: List<Color>,
    val ink: Color,
    val inkSoft: Color,
    val muted: Color,
    val muted2: Color,
    val glassFill: Brush,
    val glassBorder: Brush,
    val navFill: Brush,
    val glassHighlight: Color,
    val chipOff: Color,
    val chipOffBorder: Color,
    val track: Color,
    val danger: Color,
    val success: Color,
    val warn: Color,
    val glow: Color,
    val titleFamily: FontFamily,
    val motion: Boolean
)

val LocalTheme = staticCompositionLocalOf<ThemeSpec> { error("ThemeSpec 未提供") }

private fun tech(motion: Boolean) = ThemeSpec(
    id = AppThemeId.TECH, isDark = true,
    background = listOf(Color(0xFF160C16), Color(0xFF2A1426), Color(0xFF1A1430), Color(0xFF110C16)),
    blobs = listOf(Color(0xFFFF4F8B), Color(0xFF8E5CFF), Color(0xFFFF9A6A), Color(0xFF3F7DFF)),
    accent = Color(0xFFFF5F8F), accentDeep = Color(0xFFEF3D74), accentSoft = Color(0xFF4A2238),
    accentGradient = listOf(Color(0xFFFF5F8F), Color(0xFFB85CFF)),
    ink = Color(0xFFFFF2F7), inkSoft = Color(0xFFE9CBDA), muted = Color(0xFFB79AAB), muted2 = Color(0xFF7D6274),
    glassFill = Brush.linearGradient(listOf(Color(0xFF3A2642).copy(alpha = 0.58f), Color(0xFF22182A).copy(alpha = 0.48f))),
    glassBorder = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.30f), Color.White.copy(alpha = 0.06f), Color(0xFFFF5F8F).copy(alpha = 0.28f))),
    navFill = Brush.linearGradient(listOf(Color(0xFF2E1F36).copy(alpha = 0.97f), Color(0xFF221A2A).copy(alpha = 0.96f))),
    glassHighlight = Color.White.copy(alpha = 0.26f),
    chipOff = Color.White.copy(alpha = 0.06f), chipOffBorder = Color.White.copy(alpha = 0.11f),
    track = Color.White.copy(alpha = 0.14f),
    danger = Color(0xFFFF7096), success = Color(0xFF7FE0C3), warn = Color(0xFFFFC46B),
    glow = Color(0xFFFF5F8F).copy(alpha = 0.55f),
    titleFamily = FontFamily.SansSerif, motion = motion
)

private fun love(motion: Boolean) = ThemeSpec(
    id = AppThemeId.LOVE, isDark = false,
    background = listOf(Color(0xFFFFF1F6), Color(0xFFFFE3EF), Color(0xFFF3E8FF), Color(0xFFEAF1FF)),
    blobs = listOf(Color(0xFFFF9CC4), Color(0xFFC9A8FF), Color(0xFFFFC2A8), Color(0xFFA9D4FF)),
    accent = Color(0xFFFF5F8F), accentDeep = Color(0xFFEF3D74), accentSoft = Color(0xFFFFD3E2),
    accentGradient = listOf(Color(0xFFFF7FA8), Color(0xFFEF3D74), Color(0xFFB85CFF)),
    ink = Color(0xFF3F2337), inkSoft = Color(0xFF6D4359), muted = Color(0xFF9A7489), muted2 = Color(0xFFBD95A8),
    glassFill = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.66f), Color.White.copy(alpha = 0.44f))),
    glassBorder = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.95f), Color.White.copy(alpha = 0.25f), Color.White.copy(alpha = 0.75f))),
    navFill = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.95f), Color.White.copy(alpha = 0.88f))),
    glassHighlight = Color.White.copy(alpha = 0.85f),
    chipOff = Color.White.copy(alpha = 0.6f), chipOffBorder = Color.White.copy(alpha = 0.95f),
    track = Color(0xFF9A7489).copy(alpha = 0.16f),
    danger = Color(0xFFD33A63), success = Color(0xFF2FAE8B), warn = Color(0xFFE09A2C),
    glow = Color(0xFFFF5F8F).copy(alpha = 0.28f),
    titleFamily = FontFamily.Serif, motion = motion
)

private fun sky(motion: Boolean) = ThemeSpec(
    id = AppThemeId.SKY, isDark = false,
    background = listOf(Color(0xFFF3FBFF), Color(0xFFE2F4FF), Color(0xFFE7EAFF), Color(0xFFF6FBFF)),
    blobs = listOf(Color(0xFF8FD3FF), Color(0xFFA9B8FF), Color(0xFF9FE7D8), Color(0xFFFFC9E2)),
    accent = Color(0xFF4FA8FF), accentDeep = Color(0xFF3D86E8), accentSoft = Color(0xFFD6EAFF),
    accentGradient = listOf(Color(0xFF6FC0FF), Color(0xFF4FA8FF), Color(0xFF7C8CFF)),
    ink = Color(0xFF1F2F45), inkSoft = Color(0xFF3F5473), muted = Color(0xFF7A8EA8), muted2 = Color(0xFFA8B8CC),
    glassFill = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.70f), Color.White.copy(alpha = 0.46f))),
    glassBorder = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.95f), Color.White.copy(alpha = 0.25f), Color.White.copy(alpha = 0.75f))),
    navFill = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.95f), Color.White.copy(alpha = 0.88f))),
    glassHighlight = Color.White.copy(alpha = 0.85f),
    chipOff = Color.White.copy(alpha = 0.6f), chipOffBorder = Color.White.copy(alpha = 0.95f),
    track = Color(0xFF7A8EA8).copy(alpha = 0.16f),
    danger = Color(0xFFD33A63), success = Color(0xFF2FAE8B), warn = Color(0xFFE09A2C),
    glow = Color(0xFF4FA8FF).copy(alpha = 0.28f),
    titleFamily = FontFamily.SansSerif, motion = motion
)

fun themeSpec(id: AppThemeId, motion: Boolean): ThemeSpec = when (id) {
    AppThemeId.TECH -> tech(motion)
    AppThemeId.LOVE -> love(motion)
    AppThemeId.SKY -> sky(motion)
}

private val AppTypography = Typography(
    displayLarge = TextStyle(fontWeight = FontWeight.Black, fontSize = 96.sp, lineHeight = 100.sp, letterSpacing = (-4).sp),
    displayMedium = TextStyle(fontWeight = FontWeight.ExtraBold, fontSize = 40.sp, lineHeight = 44.sp, letterSpacing = (-1).sp),
    headlineLarge = TextStyle(fontWeight = FontWeight.Bold, fontSize = 28.sp, lineHeight = 34.sp),
    headlineMedium = TextStyle(fontWeight = FontWeight.Bold, fontSize = 22.sp, lineHeight = 28.sp),
    titleLarge = TextStyle(fontWeight = FontWeight.Bold, fontSize = 18.sp, lineHeight = 24.sp),
    titleMedium = TextStyle(fontWeight = FontWeight.SemiBold, fontSize = 15.sp, lineHeight = 21.sp),
    bodyLarge = TextStyle(fontSize = 15.sp, lineHeight = 22.sp),
    bodyMedium = TextStyle(fontSize = 13.sp, lineHeight = 20.sp),
    bodySmall = TextStyle(fontSize = 11.sp, lineHeight = 16.sp),
    labelLarge = TextStyle(fontWeight = FontWeight.SemiBold, fontSize = 13.sp, lineHeight = 18.sp),
    labelMedium = TextStyle(fontWeight = FontWeight.Medium, fontSize = 11.sp, lineHeight = 15.sp),
    labelSmall = TextStyle(fontWeight = FontWeight.Medium, fontSize = 9.5.sp, lineHeight = 13.sp)
)

private val AppShapes = Shapes(
    extraSmall = RoundedCornerShape(10.dp),
    small = RoundedCornerShape(14.dp),
    medium = RoundedCornerShape(22.dp),
    large = RoundedCornerShape(26.dp),
    extraLarge = RoundedCornerShape(34.dp)
)

@Composable
fun ChargeProTheme(id: AppThemeId, motion: Boolean, content: @Composable () -> Unit) {
    val spec = remember(id, motion) { themeSpec(id, motion) }
    val scheme = if (spec.isDark) darkColorScheme(
        primary = spec.accent, onPrimary = Color.White, secondary = spec.accentDeep,
        background = spec.background.first(), onBackground = spec.ink, surface = Color(0xFF2B2231), onSurface = spec.ink,
        surfaceVariant = Color(0xFF33283A), onSurfaceVariant = spec.inkSoft, outline = spec.muted, error = spec.danger
    ) else lightColorScheme(
        primary = spec.accent, onPrimary = Color.White, secondary = spec.accentDeep,
        background = spec.background.first(), onBackground = spec.ink, surface = Color.White, onSurface = spec.ink,
        surfaceVariant = Color(0xFFFFF8FB), onSurfaceVariant = spec.inkSoft, outline = spec.muted, error = spec.danger
    )
    CompositionLocalProvider(LocalTheme provides spec) {
        MaterialTheme(colorScheme = scheme, typography = AppTypography, shapes = AppShapes, content = content)
    }
}
