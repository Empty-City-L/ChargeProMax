package icu.emptycity.chargepro.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import icu.emptycity.chargepro.ui.screens.BigPowerScreen
import icu.emptycity.chargepro.ui.screens.CalibrationScreen
import icu.emptycity.chargepro.ui.screens.ConnectScreen
import icu.emptycity.chargepro.ui.screens.CoupleScreen
import icu.emptycity.chargepro.ui.screens.DisplayScreen
import icu.emptycity.chargepro.ui.screens.FanScreen
import icu.emptycity.chargepro.ui.screens.FilesScreen
import icu.emptycity.chargepro.ui.screens.HistoryScreen
import icu.emptycity.chargepro.ui.screens.MonitorScreen
import icu.emptycity.chargepro.ui.screens.MoreScreen
import icu.emptycity.chargepro.ui.screens.NetworkScreen
import icu.emptycity.chargepro.ui.screens.PortDetailScreen
import icu.emptycity.chargepro.ui.screens.ProtocolScreen
import icu.emptycity.chargepro.ui.screens.TimeScreen
import icu.emptycity.chargepro.ui.screens.WeatherScreen
import icu.emptycity.chargepro.ui.theme.ChargeProTheme
import icu.emptycity.chargepro.ui.theme.GlassBottomBar
import icu.emptycity.chargepro.ui.theme.GlassSurface
import icu.emptycity.chargepro.ui.theme.Glyph
import icu.emptycity.chargepro.ui.theme.LiquidBackground
import icu.emptycity.chargepro.ui.theme.LocalTheme
import icu.emptycity.chargepro.ui.theme.Tab
import kotlinx.coroutines.delay

data class Route(val screen: Screen, val arg: Int = 0)

class Nav(initialTab: Screen) {
    var tab by mutableStateOf(initialTab)
    val stack = mutableStateListOf<Route>()
    val current: Screen get() = stack.lastOrNull()?.screen ?: tab
    fun push(s: Screen, arg: Int = 0) { stack.add(Route(s, arg)) }
    fun pop() { if (stack.isNotEmpty()) stack.removeAt(stack.lastIndex) }
}

private val tabs = listOf(
    Tab("MONITOR", "监控", Glyph.MONITOR),
    Tab("BIG", "大屏", Glyph.BIG),
    Tab("PROTO", "协议", Glyph.PROTO),
    Tab("DISPLAY", "显示", Glyph.DISPLAY),
    Tab("MORE", "更多", Glyph.MORE)
)

@Composable
fun AppRoot(vm: AppViewModel) {
    val themeId by vm.theme.collectAsStateWithLifecycle()
    val motion by vm.motion.collectAsStateWithLifecycle()
    val savedTab = rememberSaveable { mutableStateOf(Screen.MONITOR.name) }
    val nav = remember { Nav(Screen.valueOf(savedTab.value)) }
    LaunchedEffect(nav.tab) { savedTab.value = nav.tab.name }
    LaunchedEffect(nav.current) { vm.screen = nav.current }
    LaunchedEffect(Unit) { if (!vm.online.value) vm.autoDiscover() }

    BackHandler(enabled = nav.stack.isNotEmpty() || nav.tab != Screen.MONITOR) {
        if (nav.stack.isNotEmpty()) nav.pop() else nav.tab = Screen.MONITOR
    }

    ChargeProTheme(themeId, motion) {
        val view = androidx.compose.ui.platform.LocalView.current
        val dark = LocalTheme.current.isDark
        androidx.compose.runtime.SideEffect {
            (view.context as? android.app.Activity)?.window?.let { window ->
                androidx.core.view.WindowCompat.getInsetsController(window, view).apply {
                    isAppearanceLightStatusBars = !dark
                    isAppearanceLightNavigationBars = !dark
                }
            }
        }
        Box(Modifier.fillMaxSize()) {
            LiquidBackground()
            val route = nav.stack.lastOrNull()
            AnimatedContent(
                targetState = route ?: Route(nav.tab),
                transitionSpec = { fadeIn(tween(220)) togetherWith fadeOut(tween(160)) },
                label = "screen"
            ) { r ->
                when (r.screen) {
                    Screen.MONITOR -> MonitorScreen(vm, nav)
                    Screen.BIG -> BigPowerScreen(vm, nav)
                    Screen.PROTO -> ProtocolScreen(vm, nav)
                    Screen.DISPLAY -> DisplayScreen(vm, nav)
                    Screen.MORE -> MoreScreen(vm, nav)
                    Screen.PORT -> PortDetailScreen(vm, nav, r.arg)
                    Screen.FAN -> FanScreen(vm, nav)
                    Screen.CAL -> CalibrationScreen(vm, nav)
                    Screen.NETWORK -> NetworkScreen(vm, nav)
                    Screen.TIME -> TimeScreen(vm, nav)
                    Screen.WEATHER -> WeatherScreen(vm, nav)
                    Screen.COUPLE -> CoupleScreen(vm, nav)
                    Screen.FILES -> FilesScreen(vm, nav)
                    Screen.HISTORY -> HistoryScreen(vm, nav)
                    Screen.CONNECT -> ConnectScreen(vm, nav)
                }
            }
            if (nav.stack.isEmpty() && nav.tab != Screen.BIG) {
                GlassBottomBar(tabs, nav.tab.name, { nav.tab = Screen.valueOf(it) }, Modifier.align(Alignment.BottomCenter))
            }
            ToastHost(vm)
        }
    }
}

@Composable
private fun ToastHost(vm: AppViewModel) {
    val t = LocalTheme.current
    var msg by remember { mutableStateOf("") }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        vm.toast.collect { m ->
            msg = m; visible = true
            delay(2200)
            visible = false
        }
    }
    Box(Modifier.fillMaxSize().statusBarsPadding().padding(top = 10.dp), contentAlignment = Alignment.TopCenter) {
        AnimatedVisibility(visible, enter = slideInVertically { -it } + fadeIn(), exit = slideOutVertically { -it } + fadeOut()) {
            GlassSurface(shape = MaterialTheme.shapes.extraLarge, nav = true) {
                Text(msg, color = t.ink, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(horizontal = 18.dp, vertical = 11.dp))
            }
        }
    }
}
