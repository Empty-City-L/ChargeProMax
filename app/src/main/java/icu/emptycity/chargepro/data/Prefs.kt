package icu.emptycity.chargepro.data

import android.content.Context
import android.content.SharedPreferences

enum class AppThemeId(val label: String) { TECH("科技粉"), LOVE("情侣空间"), SKY("浅蓝") }

class Prefs(context: Context) {
    private val sp: SharedPreferences = context.getSharedPreferences("chargepro", Context.MODE_PRIVATE)

    var host: String
        get() = sp.getString("host", "192.168.4.1") ?: "192.168.4.1"
        set(v) = sp.edit().putString("host", v.trim()).apply()

    var lastStaIp: String
        get() = sp.getString("sta_ip", "") ?: ""
        set(v) = sp.edit().putString("sta_ip", v).apply()

    var theme: AppThemeId
        get() = runCatching { AppThemeId.valueOf(sp.getString("theme", "TECH")!!) }.getOrDefault(AppThemeId.TECH)
        set(v) = sp.edit().putString("theme", v.name).apply()

    var dayBacklight: Int
        get() = sp.getInt("day_bl", 72)
        set(v) = sp.edit().putInt("day_bl", v).apply()

    var nightOn: Boolean
        get() = sp.getBoolean("night_on", false)
        set(v) = sp.edit().putBoolean("night_on", v).apply()

    var preNightBl: Int
        get() = sp.getInt("pre_night_bl", 72)
        set(v) = sp.edit().putInt("pre_night_bl", v).apply()

    var alertEnabled: Boolean
        get() = sp.getBoolean("alert_on", false)
        set(v) = sp.edit().putBoolean("alert_on", v).apply()

    var alertWatt: Int
        get() = sp.getInt("alert_w", 120)
        set(v) = sp.edit().putInt("alert_w", v).apply()

    var motion: Boolean
        get() = sp.getBoolean("motion", true)
        set(v) = sp.edit().putBoolean("motion", v).apply()

    var pdRestoreMasks: List<Int>?
        get() = sp.getString("pd_restore_${host}", null)?.split(',')?.mapNotNull { it.toIntOrNull() }?.takeIf { it.size == 4 }
        set(v) { sp.edit().putString("pd_restore_${host}", v?.joinToString(",")).apply() }

    var bigMode: Int
        get() = sp.getInt("big_mode", 0)
        set(v) = sp.edit().putInt("big_mode", v).apply()
}
