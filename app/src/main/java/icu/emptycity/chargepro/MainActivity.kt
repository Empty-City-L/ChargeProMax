package icu.emptycity.chargepro

import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.core.view.WindowCompat
import icu.emptycity.chargepro.ui.AppRoot
import icu.emptycity.chargepro.ui.AppViewModel

class MainActivity : ComponentActivity() {
    private val vm: AppViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        WindowCompat.setDecorFitsSystemWindows(window, false)
        setContent { AppRoot(vm) }
    }

    override fun onResume() { super.onResume(); vm.foreground = true }
    override fun onPause() { super.onPause(); vm.foreground = false }
}
