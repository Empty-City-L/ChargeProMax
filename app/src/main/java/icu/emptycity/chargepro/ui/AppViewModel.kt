package icu.emptycity.chargepro.ui

import android.app.Application
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.net.Uri
import android.os.Build
import androidx.core.app.NotificationCompat
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import icu.emptycity.chargepro.MainActivity
import icu.emptycity.chargepro.data.*
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.time.LocalDate
import java.util.UUID
import kotlin.math.abs

enum class Screen {
    MONITOR, BIG, PROTO, DISPLAY, MORE,
    PORT, FAN, CAL, NETWORK, TIME, WEATHER, COUPLE, FILES, HISTORY, CONNECT
}

class AppViewModel(app: Application) : AndroidViewModel(app) {
    val prefs = Prefs(app)
    val api = DeviceApi(prefs.host)
    val history = PowerHistory(app)
    private val _theme = MutableStateFlow(prefs.theme)
    val theme: StateFlow<AppThemeId> = _theme.asStateFlow()
    private val _motion = MutableStateFlow(prefs.motion)
    val motion: StateFlow<Boolean> = _motion.asStateFlow()
    private val _online = MutableStateFlow(false)
    val online: StateFlow<Boolean> = _online.asStateFlow()
    private val _lastError = MutableStateFlow("")
    val lastError: StateFlow<String> = _lastError.asStateFlow()
    private val _host = MutableStateFlow(prefs.host)
    val host: StateFlow<String> = _host.asStateFlow()
    private val _discovering = MutableStateFlow(false)
    val discovering: StateFlow<Boolean> = _discovering.asStateFlow()
    val status = MutableStateFlow(DeviceStatus())
    val meas = MutableStateFlow(Meas())
    val proto = MutableStateFlow(ProtoState())
    val fan = MutableStateFlow(FanState())
    val cal = MutableStateFlow(List(4) { CalEntry() })
    val cards = MutableStateFlow(CardsState())
    val weather = MutableStateFlow(WeatherState())
    val files = MutableStateFlow(FilesState())
    val refreshMs = MutableStateFlow(500)
    val bcStyle = MutableStateFlow(0)
    val pageOrder = MutableStateFlow(listOf(0, 1, 2, 3, 4))
    val wifiAps = MutableStateFlow<List<WifiAp>>(emptyList())
    val scanning = MutableStateFlow(false)
    val uploadProgress = MutableStateFlow(-1)
    val busy = MutableStateFlow(false)
    val measTick = MutableStateFlow(0L)
    private val _toast = MutableSharedFlow<String>(extraBufferCapacity = 8)
    val toast = _toast.asSharedFlow()
    var foreground = false
        set(value) {
            field = value
            if (value) startPolling() else {
                pollJob?.cancel()
                _online.value = false
                viewModelScope.launch(Dispatchers.IO) { history.flush() }
            }
        }
    var screen: Screen = Screen.MONITOR
    private var pollJob: Job? = null
    private var settingsLoaded = false
    private var lastAlertAt = 0L

    private fun startPolling() {
        if (!foreground || busy.value || _discovering.value || pollJob?.isActive == true) return
        pollJob = viewModelScope.launch {
            var round = 0
            while (isActive && foreground) {
                try {
                    onStatus(api.status())
                    val reading = api.meas()
                    onMeas(reading)
                    _online.value = true
                    _lastError.value = ""
                    if (!settingsLoaded) { loadOnce(); settingsLoaded = true }
                    if (round % 3 == 0) { proto.value = api.proto(); fan.value = api.fan() }
                    if (round % 3 == 0 && screen == Screen.WEATHER) weather.value = api.weather()
                    if (round % 30 == 0) withContext(Dispatchers.IO) { history.flush() }
                    round++
                    delay(2000)
                } catch (e: CancellationException) { throw e }
                catch (e: Exception) {
                    _online.value = false
                    settingsLoaded = false
                    _lastError.value = e.message ?: "设备连接失败"
                    delay(3000)
                }
            }
        }
    }

    private suspend fun loadOnce() {
        refreshMs.value = api.refreshMs()
        bcStyle.value = api.bcStyle()
        pageOrder.value = api.pageOrder()
        cards.value = api.cards()
        cal.value = api.cal()
        proto.value = api.proto()
        fan.value = api.fan()
    }

    fun reloadSettings() { settingsLoaded = false }
    private fun onStatus(s: DeviceStatus) {
        status.value = s
        if (s.wifi == "CONNECTED" && DeviceApi.validHost(s.ip)) prefs.lastStaIp = s.ip
    }
    private fun onMeas(m: Meas) {
        meas.value = m
        measTick.value = System.currentTimeMillis()
        history.add(m.totalOut, FloatArray(4) { m.channelPower(it) })
        checkAlert(m.totalOut)
    }

    fun setHost(h: String) {
        if (busy.value || _discovering.value) { _toast.tryEmit("请等待当前操作完成"); return }
        val value = h.trim().removePrefix("http://").trimEnd('/')
        if (!DeviceApi.validHost(value)) { _toast.tryEmit("请输入局域网 IPv4 地址，可附加端口"); return }
        pollJob?.cancel(); pollJob = null
        prefs.host = value; api.host = value; _host.value = value
        _online.value = false; _lastError.value = ""; settingsLoaded = false
        status.value = DeviceStatus(); meas.value = Meas(); measTick.value = 0
        proto.value = ProtoState(); fan.value = FanState(); cards.value = CardsState()
        files.value = FilesState(); weather.value = WeatherState(); wifiAps.value = emptyList()
        startPolling()
    }

    fun autoDiscover() {
        if (_discovering.value || busy.value) return
        _discovering.value = true
        pollJob?.cancel(); pollJob = null
        viewModelScope.launch {
            try {
                val found = withContext(Dispatchers.IO) { discover() }
                _discovering.value = false
                if (found != null) { setHost(found.first); _toast.tryEmit("已找到 ${found.second} @ ${found.first}") }
                else _toast.tryEmit("局域网内未发现设备，请确认已连热点或同一 Wi-Fi")
            } finally { _discovering.value = false; startPolling() }
        }
    }

    private suspend fun discover(): Pair<String, String>? {
        val known = linkedSetOf(prefs.host, "192.168.4.1", prefs.lastStaIp).filter { DeviceApi.validHost(it) }
        for (h in known) DeviceApi.probe(h)?.let { return h to it }
        val prefix = localSubnetPrefix() ?: return null
        val gate = kotlinx.coroutines.sync.Semaphore(48)
        return coroutineScope {
            (1..254).map { i ->
                async {
                    gate.withPermit {
                        val h = "$prefix.$i"
                        if (h in known) null else DeviceApi.probe(h)?.let { h to it }
                    }
                }
            }.awaitAll().firstOrNull { it != null }
        }
    }

    private fun localSubnetPrefix(): String? {
        val ctx = getApplication<Application>()
        val cm = ctx.getSystemService(Context.CONNECTIVITY_SERVICE) as? android.net.ConnectivityManager
        val lp = cm?.activeNetwork?.let { cm.getLinkProperties(it) }
        val fromLink = lp?.linkAddresses?.firstOrNull { it.address is java.net.Inet4Address && it.address.isSiteLocalAddress }?.address?.hostAddress
        val ip = fromLink ?: runCatching {
            java.net.NetworkInterface.getNetworkInterfaces().toList().filter { it.isUp && !it.isLoopback }
                .flatMap { it.inetAddresses.toList() }
                .firstOrNull { it is java.net.Inet4Address && it.isSiteLocalAddress }?.hostAddress
        }.getOrNull()
        return ip?.substringBeforeLast('.', "")?.takeIf { it.split('.').size == 3 }
    }

    fun setTheme(t: AppThemeId) { prefs.theme = t; _theme.value = t }
    fun setMotion(on: Boolean) { prefs.motion = on; _motion.value = on }

    private fun act(label: String = "", block: suspend () -> Unit) {
        if (busy.value || _discovering.value) { _toast.tryEmit("请等待当前操作完成"); return }
        if (!_online.value) { _toast.tryEmit("请先连接设备，离线时不会下发指令"); return }
        busy.value = true
        pollJob?.cancel(); pollJob = null
        viewModelScope.launch {
            try {
                block()
                _lastError.value = ""
                if (label.isNotBlank()) _toast.tryEmit(label)
            } catch (e: CancellationException) { throw e }
            catch (e: Exception) {
                _lastError.value = e.message ?: "操作失败"
                _toast.tryEmit("操作未确认：${_lastError.value}")
                settingsLoaded = false
            } finally {
                busy.value = false
                uploadProgress.value = -1
                scanning.value = false
                startPolling()
            }
        }
    }

    private fun applyBacklight(bl: Int) = act {
        require(bl in 5..100) { "亮度范围为 5–100%" }
        api.setBacklight(bl)
        onStatus(api.status())
        check(abs(status.value.bl - bl) <= 1) { "背光回读不一致" }
    }
    fun setBacklight(bl: Int) {
        prefs.nightOn = false
        if (bl in 5..100) prefs.dayBacklight = bl
        applyBacklight(bl)
    }
    val nightMode: Boolean get() = prefs.nightOn
    fun toggleNight() {
        if (prefs.nightOn) {
            prefs.nightOn = false
            applyBacklight(prefs.preNightBl.coerceIn(5, 100))
        } else {
            prefs.preNightBl = if (status.value.bl in 5..100) status.value.bl else prefs.dayBacklight
            prefs.nightOn = true
            applyBacklight(40)
        }
    }
    val lineSlopeOn: Boolean get() = proto.value.ch.all { it.has(23) }
    fun toggleLineSlope() { setProtoBit(-1, 23, !lineSlopeOn) }
    fun setRefreshMs(ms: Int) = act {
        api.setRefreshMs(ms); refreshMs.value = api.refreshMs()
        check(refreshMs.value == ms) { "刷新频率回读不一致" }
    }
    fun setBcStyle(s: Int) = act {
        api.setBcStyle(s); bcStyle.value = api.bcStyle()
        check(bcStyle.value == s) { "样式回读不一致" }
    }
    fun setPageOrder(order: List<Int>) = act {
        require(order.sorted() == listOf(0, 1, 2, 3, 4)) { "页面顺序非法" }
        api.setPageOrder(order); pageOrder.value = api.pageOrder()
        check(pageOrder.value == order) { "页面顺序回读不一致" }
    }

    private suspend fun confirmProto(written: ProtoState, channels: List<Int>) {
        proto.value = written
        val expected = written.ch.map { it.cfg }
        repeat(8) {
            delay(700)
            proto.value = api.proto()
            if (channels.all { i -> proto.value.ch[i].synced && proto.value.ch[i].cfg == expected[i] }) return
        }
        error("芯片尚未确认目标开关，请检查通道回读；不会显示成功")
    }
    fun setProtoBit(ch: Int, bit: Int, on: Boolean) = act("协议已回读确认") {
        confirmProto(api.setProtoBit(ch, bit, on), if (ch == -1) (0..3).toList() else listOf(ch))
    }
    fun protoPreset(preset: String, label: String) = act(label) {
        confirmProto(api.protoPreset(preset), (0..3).toList())
    }
    val ppsAllOn: Boolean get() = proto.value.ch.all { it.has(ProtoBits.PPS) }
    val lineCompAllOn: Boolean get() = proto.value.ch.all { it.has(ProtoBits.LINE_COMP) }
    val pdOnly: Boolean get() = proto.value.ch.all { it.cfg and ProtoBits.MASK_NON_PD == 0 }
    fun togglePps() { protoPreset(if (ppsAllOn) "pps_off" else "pps_on", "四路 PPS 已回读确认") }
    fun toggleLineComp() { setProtoBit(-1, ProtoBits.LINE_COMP, !lineCompAllOn) }
    fun togglePdOnly() = act("仅 PD 组合已回读确认") {
        val current = api.proto()
        require(current.ch.all { it.ok }) { "请先确认四路芯片在线" }
        val allPd = current.ch.all { it.cfg and ProtoBits.MASK_NON_PD == 0 }
        val saved = prefs.pdRestoreMasks
        if (allPd && saved == null) error("没有切换前的配置，请到协议页手动选择")
        if (!allPd) prefs.pdRestoreMasks = current.ch.map { it.cfg }
        val targets = if (allPd) saved!! else current.ch.map {
            (it.cfg and ProtoBits.MASK_NON_PD.inv()) or (1 shl ProtoBits.PD)
        }
        for (i in 0..3) api.setProtoMask(i, targets[i])
        confirmProto(ProtoState(current.ch.mapIndexed { i, c -> c.copy(cfg = targets[i]) }), (0..3).toList())
        if (allPd) prefs.pdRestoreMasks = null
    }
    fun setFan(mode: Int? = null, manual: Int? = null, start: Float? = null, minp: Int? = null,
               full: Float? = null, max: Int? = null, floor: Float? = null, label: String = "") = act(label) {
        fan.value = api.setFan(mode, manual, start, minp, full, max, floor)
        fan.value = api.fan()
        check(mode == null || fan.value.mode == mode) { "风扇模式回读不一致" }
        check(manual == null || fan.value.manual == manual) { "手动转速回读不一致" }
    }
    fun cycleFanMode() {
        val next = if (fan.value.mode == 0) 1 else 0
        setFan(mode = next, label = if (next == 0) "风扇已切自动" else "风扇已切手动")
    }
    fun setCal(ch: Int, e: CalEntry) = act("通道 ${ch + 1} 校准已保存") {
        api.setCal(ch, e); cal.value = api.cal()
        check(cal.value[ch] == e) { "校准回读不一致" }
    }
    fun resetCal() = act("校准已恢复默认") { api.resetCal(); cal.value = api.cal() }
    fun setCards(c1: CardCfg, mg: CardCfg, rot: Boolean, iv: Int) = act("卡片已更新") {
        cards.value = api.setCards(c1, mg, rot, iv)
        check(cards.value.c1 == c1 && cards.value.mg == mg && cards.value.rot == rot && cards.value.iv == iv) { "卡片回读不一致" }
    }
    fun setCouple(msg: String, ann: String) = act("留言与纪念日已回读确认") {
        require(msg.toByteArray().size <= 127 && '\u0000' !in msg) { "留言最多 127 字节" }
        require(LocalDate.parse(ann).isAfter(LocalDate.of(1970, 1, 1))) { "纪念日需晚于 1970-01-01" }
        if (msg.isEmpty() && status.value.msg.isNotEmpty()) error("当前固件不支持清空留言，请输入新留言")
        api.setCouple(msg, ann); onStatus(api.status())
        check(status.value.msg == msg && status.value.ann == ann) { "留言或日期回读不一致" }
        cards.value = api.cards()
    }
    fun syncPhoneTime() = act("已用手机时间校时") { api.setTime(System.currentTimeMillis()); onStatus(api.status()) }
    fun saveWifi(ssid: String, pass: String) = act("已保存联网请求，请查看设备连接状态") {
        api.setWifi(ssid, pass, 480)
    }
    fun scanWifi() = act {
        scanning.value = true
        check(api.wifiScanStart()) { "设备拒绝开始扫描" }
        repeat(12) {
            delay(1000)
            api.wifiScanResult()?.let { wifiAps.value = it.sortedByDescending { a -> a.rssi }; return@act }
        }
        error("Wi-Fi 扫描超时")
    }
    fun loadWeather() = act { weather.value = api.weather() }
    fun saveWeather(key: String, city: String, interval: Int) = act("天气配置已保存") {
        weather.value = api.setWeather(key, city, interval)
    }
    fun clearWeatherKey(city: String) = act("已清除天气私钥") { weather.value = api.clearWeatherKey(city) }
    fun loadFiles() = act { files.value = api.files() }
    fun deleteFile(name: String) = act("已删除 $name") {
        api.deleteFile(name); files.value = api.files()
        check(files.value.files.none { it.name.equals(name, true) }) { "删除后文件仍存在" }
    }

    private suspend fun readBytes(uri: Uri, limit: Int): ByteArray = withContext(Dispatchers.IO) {
        getApplication<Application>().contentResolver.openInputStream(uri)?.use { input ->
            val out = ByteArrayOutputStream()
            val buf = ByteArray(16384)
            while (true) {
                val n = input.read(buf)
                if (n == -1) break
                require(out.size().toLong() + n <= limit) { "所选文件超过 ${limit / 1048576} MB" }
                out.write(buf, 0, n)
            }
            out.toByteArray()
        } ?: error("无法读取所选文件")
    }
    private suspend fun transfer(name: String, bytes: ByteArray) {
        files.value = api.files()
        require(files.value.ready) { "设备存储未就绪" }
        require(files.value.files.size < 40) { "设备最多展示 40 个文件，请先整理文件" }
        require(files.value.files.none { it.name.equals(name, true) }) { "已有同名文件，请换一个文件名" }
        require(files.value.total - files.value.used >= bytes.size + 8192) { "设备剩余空间不足" }
        api.upload(name, bytes) { uploadProgress.value = it }
        files.value = api.files()
        check(files.value.files.any { it.name.equals(name, true) && it.size == bytes.size.toLong() }) { "上传后列表校验失败" }
        _toast.tryEmit("已上传 $name（文件长度已核对）")
    }
    fun uploadFile(uri: Uri, name: String) = act {
        require(DeviceApi.validFilename(name)) { "文件名或扩展名不符合设备规则" }
        uploadProgress.value = 0
        transfer(name, readBytes(uri, DeviceApi.MAX_UPLOAD))
    }
    fun uploadImage(uri: Uri, fitScreen: Boolean) = act {
        uploadProgress.value = 0
        val source = readBytes(uri, if (fitScreen) 32 * 1024 * 1024 else DeviceApi.MAX_UPLOAD)
        val bytes = if (fitScreen) withContext(Dispatchers.IO) { toScreenJpeg(source) } else source
        val ext = if (fitScreen) "jpg" else when {
            bytes.size > 4 && bytes[0] == 0x89.toByte() && bytes[1] == 'P'.code.toByte() -> "png"
            bytes.size > 2 && bytes[0] == 0xFF.toByte() && bytes[1] == 0xD8.toByte() -> "jpg"
            bytes.size > 2 && bytes[0] == 'B'.code.toByte() && bytes[1] == 'M'.code.toByte() -> "bmp"
            else -> error("原图仅支持 PNG、JPEG、BMP；其他格式请选适配屏幕")
        }
        transfer("img_${UUID.randomUUID().toString().take(12)}.$ext", bytes)
    }
    private fun toScreenJpeg(src: ByteArray): ByteArray {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(src, 0, src.size, bounds)
        require(bounds.outWidth > 0 && bounds.outHeight > 0) { "图片解码失败" }
        var sample = 1
        while (bounds.outWidth / sample > 2048 || bounds.outHeight / sample > 2048) sample *= 2
        var bitmap = BitmapFactory.decodeByteArray(src, 0, src.size, BitmapFactory.Options().apply { inSampleSize = sample }) ?: error("图片解码失败")
        val orientation = runCatching {
            android.media.ExifInterface(java.io.ByteArrayInputStream(src)).getAttributeInt(android.media.ExifInterface.TAG_ORIENTATION, 1)
        }.getOrDefault(1)
        val matrix = android.graphics.Matrix().apply {
            when (orientation) {
                2 -> setScale(-1f, 1f)
                3 -> setRotate(180f)
                4 -> setScale(1f, -1f)
                5 -> { setRotate(90f); postScale(-1f, 1f) }
                6 -> setRotate(90f)
                7 -> { setRotate(-90f); postScale(-1f, 1f) }
                8 -> setRotate(-90f)
            }
        }
        if (!matrix.isIdentity) {
            val rotated = Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, matrix, true)
            if (rotated !== bitmap) bitmap.recycle()
            bitmap = rotated
        }
        val target = Bitmap.createBitmap(960, 376, Bitmap.Config.ARGB_8888)
        try {
            val scale = maxOf(960f / bitmap.width, 376f / bitmap.height)
            val w = (960 / scale).toInt().coerceIn(1, bitmap.width)
            val h = (376 / scale).toInt().coerceIn(1, bitmap.height)
            val x = (bitmap.width - w) / 2; val y = (bitmap.height - h) / 2
            Canvas(target).drawBitmap(bitmap, Rect(x, y, x + w, y + h), Rect(0, 0, 960, 376), Paint(Paint.FILTER_BITMAP_FLAG))
            return ByteArrayOutputStream().use { out ->
                check(target.compress(Bitmap.CompressFormat.JPEG, 85, out)) { "图片转换失败" }
                out.toByteArray()
            }
        } finally { bitmap.recycle(); target.recycle() }
    }

    fun setAlert(enabled: Boolean, watt: Int) {
        if (watt !in 1..2000) { _toast.tryEmit("提醒阈值范围为 1–2000W"); return }
        prefs.alertEnabled = enabled; prefs.alertWatt = watt
    }
    private fun checkAlert(total: Float) {
        if (!foreground || !prefs.alertEnabled || total < prefs.alertWatt) return
        val now = System.currentTimeMillis()
        if (now - lastAlertAt < 300_000) return
        val ctx = getApplication<Application>()
        if (Build.VERSION.SDK_INT >= 33 && ctx.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return
        lastAlertAt = now
        val nm = ctx.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        nm.createNotificationChannel(NotificationChannel("power", "功率提醒", NotificationManager.IMPORTANCE_DEFAULT))
        val pi = PendingIntent.getActivity(ctx, 0, Intent(ctx, MainActivity::class.java), PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
        nm.notify(1, NotificationCompat.Builder(ctx, "power").setSmallIcon(android.R.drawable.ic_dialog_info)
            .setContentTitle("总输出 ${String.format(java.util.Locale.US, "%.0f", total)} W")
            .setContentText("超过了你设的 ${prefs.alertWatt} W 提醒线")
            .setContentIntent(pi).setAutoCancel(true).build())
    }
}
