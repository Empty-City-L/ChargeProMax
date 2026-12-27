package icu.emptycity.chargepro.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import okhttp3.Call
import okhttp3.Callback
import okhttp3.Response
import okhttp3.RequestBody
import okio.BufferedSink
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.util.concurrent.TimeUnit

class DeviceException(message: String) : IOException(message)

class DeviceApi(@Volatile var host: String) {

    private val client = OkHttpClient.Builder()
        .connectTimeout(3, TimeUnit.SECONDS)
        .readTimeout(10, TimeUnit.SECONDS)
        .writeTimeout(10, TimeUnit.SECONDS)
        .callTimeout(12, TimeUnit.SECONDS)
        .followRedirects(false)
        .followSslRedirects(false)
        .retryOnConnectionFailure(false)
        .build()

    private val uploadClient = client.newBuilder()
        .readTimeout(150, TimeUnit.SECONDS)
        .writeTimeout(150, TimeUnit.SECONDS)
        .callTimeout(180, TimeUnit.SECONDS)
        .build()

    // 固件 httpd 单工作线程、最多 6 个 socket，所有请求必须串行
    private val lock = Mutex()
    private val json = "application/json".toMediaType()
    private val octet = "application/octet-stream".toMediaType()

    private fun url(path: String): String {
        require(validHost(host)) { "请输入有效的局域网 IPv4 地址，可附加端口" }
        return "http://$host$path"
    }

    private suspend fun execute(req: Request, http: OkHttpClient = client): String = suspendCancellableCoroutine { cont ->
        val call = http.newCall(req)
        cont.invokeOnCancellation { call.cancel() }
        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) { if (cont.isActive) cont.resumeWithException(e) }
            override fun onResponse(call: Call, response: Response) {
                try {
                    val body = response.use {
                        if (!it.isSuccessful) throw DeviceException("HTTP ${it.code} ${req.url.encodedPath}")
                        val source = it.body?.source() ?: throw DeviceException("设备返回空响应")
                        if (source.request(131073)) throw DeviceException("设备响应过大")
                        source.readUtf8()
                    }
                    if (cont.isActive) cont.resume(body)
                } catch (e: Exception) { if (cont.isActive) cont.resumeWithException(e) }
            }
        })
    }

    private suspend fun get(path: String): String = lock.withLock {
        execute(Request.Builder().url(url(path)).header("Connection", "close").get().build())
    }

    private suspend fun post(path: String, body: String): String = lock.withLock {
        val cap = when (path) {
            "/api/cards", "/api/fan" -> 256
            "/api/couple" -> 512
            "/api/weather" -> 320
            else -> 1024
        }
        require(body.toByteArray(Charsets.UTF_8).size < cap) { "内容超出固件接收长度" }
        execute(Request.Builder().url(url(path)).header("Connection", "close").post(body.toRequestBody(json)).build())
    }

    private fun obj(s: String): JSONObject = try {
        JSONObject(s)
    } catch (e: Exception) {
        throw DeviceException("设备返回了无法解析的内容")
    }

    private fun JSONObject.okOrThrow(): JSONObject {
        if (has("ok") && !optBoolean("ok", false)) throw DeviceException(optString("err", "设备拒绝了请求"))
        return this
    }

    private fun q(s: String): String = JSONObject.quote(s)

    // ---------------------------------------------------------------- 读

    suspend fun status(): DeviceStatus {
        val o = obj(get("/api/status"))
        if (!o.optString("ap").startsWith("CPM-") || !o.has("bl") || !o.has("time_ok")) throw DeviceException("该地址不是 ChargePro 设备")
        return DeviceStatus(
            time = o.optString("time", "--:--:--"),
            timeOk = o.optBoolean("time_ok"),
            src = o.optString("src", "-"),
            wifi = o.optString("wifi", "OFF"),
            ssid = o.optString("ssid"),
            ip = o.optString("ip", "-"),
            ap = o.optString("ap"),
            tzMin = o.optInt("tz_min", 480),
            ntp = o.optBoolean("ntp"),
            bl = o.optInt("bl"),
            rssi = o.optInt("rssi"),
            upS = o.optLong("up_s"),
            heapInt = o.optLong("heap_int"),
            heapPs = o.optLong("heap_ps"),
            stoTotal = o.optLong("sto_total"),
            stoUsed = o.optLong("sto_used"),
            ann = o.optString("ann"),
            msg = o.optString("msg")
        )
    }

    suspend fun meas(): Meas {
        val o = obj(get("/api/meas"))
        val arr = o.optJSONArray("ports") ?: throw DeviceException("缺少端口数据")
        if (arr.length() != 8) throw DeviceException("端口数量与当前固件不符")
        val ports = List(8) { i ->
            val p = arr.optJSONObject(i) ?: JSONObject()
            PortMeas(
                v = p.optDouble("v", 0.0).toFloat(),
                i = p.optDouble("i", 0.0).toFloat(),
                p = p.optDouble("p", 0.0).toFloat(),
                on = p.optBoolean("on"),
                present = p.optBoolean("present"),
                proto = p.optInt("proto"),
                pallow = p.optBoolean("pallow", true)
            )
        }
        return Meas(
            inaOk = o.optBoolean("ina_ok"),
            tmpOk = o.optBoolean("tmp_ok"),
            vin = o.optDouble("vin", 0.0).toFloat(),
            iin = o.optDouble("iin", 0.0).toFloat(),
            pin = o.optDouble("pin", 0.0).toFloat(),
            temp = o.optDouble("temp", 0.0).toFloat(),
            ports = ports
        )
    }

    private fun parseProto(o: JSONObject): ProtoState {
        val arr = o.optJSONArray("ch") ?: throw DeviceException("缺少协议状态")
        if (arr.length() != 4) throw DeviceException("协议通道数量异常")
        return ProtoState(List(4) { i ->
            val c = arr.optJSONObject(i) ?: JSONObject()
            ChannelProto(
                cfg = c.optString("cfg", "FFFFFF").toLongOrNull(16)?.toInt() ?: 0xFFFFFF,
                chip = c.optString("chip", "FFFFFF").toLongOrNull(16)?.toInt() ?: 0xFFFFFF,
                ok = c.optBoolean("ok"),
                pend = c.optBoolean("pend"),
                neg = c.optInt("neg"),
                allow = c.optBoolean("allow", true),
                viol = c.optInt("viol"),
                err = c.optString("err")
            )
        })
    }

    suspend fun proto(): ProtoState = parseProto(obj(get("/api/proto")))

    suspend fun setProtoBit(ch: Int, bit: Int, on: Boolean): ProtoState =
        parseProto(obj(post("/api/proto", "{\"ch\":$ch,\"sw\":$bit,\"on\":$on}")).okOrThrow())

    suspend fun setProtoMask(ch: Int, mask: Int): ProtoState =
        parseProto(obj(post("/api/proto", "{\"ch\":$ch,\"mask\":${mask and 0xFFFFFF}}")).okOrThrow())

    suspend fun protoPreset(preset: String): ProtoState =
        parseProto(obj(post("/api/proto", "{\"ch\":-1,\"preset\":\"$preset\"}")).okOrThrow())

    suspend fun cal(): List<CalEntry> {
        val arr = obj(get("/api/cal")).optJSONArray("cal") ?: throw DeviceException("缺少校准状态")
        if (arr.length() != 4) throw DeviceException("校准通道数量异常")
        return List(4) { i ->
            val c = arr.optJSONObject(i) ?: JSONObject()
            CalEntry(c.optInt("vg", 1000), c.optInt("vo", 0), c.optInt("ig", 1000), c.optInt("io", 0))
        }
    }

    suspend fun setCal(ch: Int, e: CalEntry) {
        require(ch in 0..3 && e.vg in 500..1500 && e.ig in 500..1500 && e.vo in -5000..5000 && e.io in -10000..10000) { "校准参数超出设备范围" }
        obj(post("/api/cal", "{\"ch\":$ch,\"vg\":${e.vg},\"vo\":${e.vo},\"ig\":${e.ig},\"io\":${e.io}}")).okOrThrow()
    }

    suspend fun resetCal() {
        obj(post("/api/cal", "{\"reset\":1}")).okOrThrow()
    }

    private fun parseFan(o: JSONObject) = FanState(
        mode = o.optInt("mode"),
        manual = o.optInt("manual"),
        start = o.optDouble("start", 40.0).toFloat(),
        minp = o.optInt("minp"),
        full = o.optDouble("full", 60.0).toFloat(),
        max = o.optInt("max", 100),
        floor = o.optDouble("floor", 70.0).toFloat(),
        temp = o.optDouble("temp", 0.0).toFloat(),
        tmpOk = o.optBoolean("tmp_ok"),
        applied = o.optInt("applied"),
        forced = o.optBoolean("forced")
    )

    suspend fun fan(): FanState = parseFan(obj(get("/api/fan")))

    suspend fun setFan(
        mode: Int? = null, manual: Int? = null, start: Float? = null, minp: Int? = null,
        full: Float? = null, max: Int? = null, floor: Float? = null
    ): FanState {
        val parts = mutableListOf<String>()
        mode?.let { parts += "\"mode\":$it" }
        manual?.let { parts += "\"manual\":$it" }
        start?.let { parts += "\"start\":${fmt(it)}" }
        minp?.let { parts += "\"minp\":$it" }
        full?.let { parts += "\"full\":${fmt(it)}" }
        max?.let { parts += "\"max\":$it" }
        floor?.let { parts += "\"floor\":${fmt(it)}" }
        return parseFan(obj(post("/api/fan", "{${parts.joinToString(",")}}")).okOrThrow())
    }

    private fun fmt(f: Float): String = String.format(java.util.Locale.US, "%.1f", f)

    // 这几个接口固件用 sscanf 取首键，键必须第一个且无空格
    suspend fun setBacklight(bl: Int) { obj(post("/api/backlight", "{\"bl\":${bl.coerceIn(5, 100)}}")).okOrThrow() }

    suspend fun refreshMs(): Int = obj(get("/api/refresh")).optInt("ms", 500)
    suspend fun setRefreshMs(ms: Int) { obj(post("/api/refresh", "{\"ms\":$ms}")).okOrThrow() }

    suspend fun bcStyle(): Int = obj(get("/api/bcstyle")).optInt("style", 0)
    suspend fun setBcStyle(style: Int) { obj(post("/api/bcstyle", "{\"style\":$style}")).okOrThrow() }

    suspend fun pageOrder(): List<Int> {
        val arr = obj(get("/api/page_order")).optJSONArray("order") ?: JSONArray()
        return if (arr.length() == 5) List(5) { arr.optInt(it) } else listOf(0, 1, 2, 3, 4)
    }

    suspend fun setPageOrder(order: List<Int>) {
        val body = order.mapIndexed { i, v -> "\"p$i\":$v" }.joinToString(",", "{", "}")
        obj(post("/api/page_order", body)).okOrThrow()
    }

    private fun parseCards(o: JSONObject): CardsState {
        fun cfg(k: String): CardCfg {
            val c = o.optJSONObject(k) ?: JSONObject()
            return CardCfg(c.optInt("ty"), c.optString("d"), c.optString("ti"))
        }
        fun pv(k: String): CardPreview {
            val c = o.optJSONObject("pv")?.optJSONObject(k) ?: JSONObject()
            return CardPreview(
                kind = c.optString("kind"), title = c.optString("title"), num = c.optString("num"),
                note = c.optString("note"), text = c.optString("text"), meta = c.optString("meta")
            )
        }
        return CardsState(cfg("c1"), cfg("mg"), o.optBoolean("rot"), o.optInt("iv", 30), pv("c1"), pv("mg"))
    }

    suspend fun cards(): CardsState = parseCards(obj(get("/api/cards")))

    suspend fun setCards(c1: CardCfg, mg: CardCfg, rot: Boolean, iv: Int): CardsState {
        val body = "{\"c1ty\":${c1.ty},\"c1d\":${q(c1.d)},\"c1ti\":${q(c1.ti)}," +
            "\"mgty\":${mg.ty},\"mgd\":${q(mg.d)},\"mgti\":${q(mg.ti)}," +
            "\"rot\":${if (rot) 1 else 0},\"iv\":${iv.coerceIn(5, 3600)}}"
        return parseCards(obj(post("/api/cards", body)).okOrThrow())
    }

    suspend fun setCouple(msg: String, ann: String) {
        obj(post("/api/couple", "{\"msg\":${q(msg)},\"ann\":${q(ann)}}")).okOrThrow()
    }

    suspend fun setTime(epochMs: Long) { obj(post("/api/time", "{\"epoch_ms\":$epochMs}")).okOrThrow() }

    suspend fun setWifi(ssid: String, pass: String, tzMin: Int = 480) {
        obj(post("/api/settings", "{\"ssid\":${q(ssid)},\"pass\":${q(pass)},\"tz_min\":$tzMin}")).okOrThrow()
    }

    suspend fun wifiScanStart(): Boolean = obj(get("/api/wifiscan")).optBoolean("ok")

    suspend fun wifiScanResult(): List<WifiAp>? {
        val o = obj(get("/api/wifiscan/result"))
        if (!o.optBoolean("done")) return null
        val arr = o.optJSONArray("aps") ?: JSONArray()
        return List(arr.length()) { i ->
            val a = arr.getJSONObject(i)
            WifiAp(a.optString("ssid"), a.optInt("rssi"), a.optBoolean("lock"))
        }
    }

    private fun parseWeather(o: JSONObject) = WeatherState(
        keySet = o.optBoolean("key_set"), busy = o.optBoolean("busy"), ok = o.optBoolean("ok"),
        hasData = o.optBoolean("has_data"), err = o.optString("err"), city = o.optString("city"),
        temp = o.optString("temp"), text = o.optString("text"), high = o.optString("high"),
        low = o.optString("low"), hum = o.optString("hum"), wind = o.optString("wind"),
        upd = o.optString("upd"), interval = o.optInt("interval", 30)
    )

    suspend fun weather(): WeatherState = parseWeather(obj(get("/api/weather")))

    suspend fun setWeather(key: String, city: String, interval: Int): WeatherState {
        require(key.toByteArray().size <= 47 && city.toByteArray().size <= 31 && interval in 5..720) { "天气配置超出设备限制" }
        obj(post("/api/weather", "{\"key\":${q(key)},\"city\":${q(city)},\"interval\":$interval}")).okOrThrow()
        return weather()
    }

    suspend fun clearWeatherKey(city: String): WeatherState {
        obj(post("/api/weather", "{\"clear\":true,\"city\":${q(city)}}")).okOrThrow()
        return weather()
    }

    suspend fun files(): FilesState {
        val o = obj(get("/api/files"))
        val arr = o.optJSONArray("files") ?: JSONArray()
        return FilesState(
            ok = o.optBoolean("ok"), ready = o.optBoolean("ready"),
            total = o.optLong("total"), used = o.optLong("used"),
            files = List(arr.length()) { i ->
                val f = arr.getJSONObject(i)
                FileEntry(f.optString("n"), f.optLong("s"))
            }
        )
    }

    suspend fun upload(name: String, bytes: ByteArray, onProgress: (Int) -> Unit = {}) {
        require(validFilename(name)) { "文件名必须为 4–31 位英文、数字、._-，并使用支持的扩展名" }
        require(bytes.isNotEmpty() && bytes.size <= MAX_UPLOAD) { "文件大小必须介于 1 字节和 8 MB" }
        val body = object : RequestBody() {
            override fun contentType() = octet
            override fun contentLength() = bytes.size.toLong()
            override fun writeTo(sink: BufferedSink) {
                var offset = 0
                while (offset < bytes.size) {
                    val n = minOf(16384, bytes.size - offset)
                    sink.write(bytes, offset, n)
                    sink.flush()
                    offset += n
                    onProgress((offset * 100L / bytes.size).toInt().coerceAtMost(99))
                }
            }
        }
        lock.withLock {
            val reply = obj(execute(Request.Builder().url(url("/api/files?name=$name")).header("Connection", "close").post(body).build(), uploadClient)).okOrThrow()
            if (reply.optString("name") != name || reply.optInt("size", -1) != bytes.size) throw DeviceException("上传回执文件名或长度不一致")
        }
        onProgress(100)
    }

    suspend fun deleteFile(name: String) {
        require(validFilename(name)) { "非法文件名" }
        obj(post("/api/files/del", "{\"name\":${q(name)}}")).okOrThrow()
    }

    companion object {
        const val MAX_UPLOAD = 8 * 1024 * 1024
        fun validFilename(name: String): Boolean = name.length in 4..31 &&
            Regex("[A-Za-z0-9_-][A-Za-z0-9._-]*").matches(name) &&
            name.substringAfterLast('.', "").lowercase() in listOf("png", "jpg", "jpeg", "bmp", "rgb565", "bin")

        fun validHost(value: String): Boolean {
            val parts = value.split(':')
            if (parts.size !in 1..2) return false
            if (parts.size == 2 && (parts[1].toIntOrNull() ?: 0) !in 1..65535) return false
            val octets = parts[0].split('.')
            if (octets.size != 4 || octets.any { it.isEmpty() || !it.all(Char::isDigit) || (it.toIntOrNull() ?: -1) !in 0..255 }) return false
            return octets[0].toInt() in listOf(10, 127) ||
                (octets[0].toInt() == 192 && octets[1].toInt() == 168) ||
                (octets[0].toInt() == 172 && octets[1].toInt() in 16..31) ||
                (octets[0].toInt() == 169 && octets[1].toInt() == 254)
        }

        // 只探测用户保存的地址与设备默认热点，不扫描整个网段。
        val probeClient: OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(400, TimeUnit.MILLISECONDS)
            .readTimeout(800, TimeUnit.MILLISECONDS)
            .build()

        fun probe(host: String): String? = try {
            val req = Request.Builder().url("http://$host/api/status").header("Connection", "close").build()
            probeClient.newCall(req).execute().use { r ->
                val body = r.body?.string() ?: ""
                if (r.isSuccessful && body.contains("\"ap\":")) JSONObject(body).optString("ap") else null
            }
        } catch (_: Exception) { null }
    }
}
