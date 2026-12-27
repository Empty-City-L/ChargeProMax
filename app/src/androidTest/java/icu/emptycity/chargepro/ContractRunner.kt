package icu.emptycity.chargepro

import android.app.Instrumentation
import android.os.Bundle
import icu.emptycity.chargepro.data.CalEntry
import icu.emptycity.chargepro.data.CardCfg
import icu.emptycity.chargepro.data.DeviceApi
import icu.emptycity.chargepro.data.DeviceException
import icu.emptycity.chargepro.data.ProtoBits
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Collections
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import kotlin.math.abs

/**
 * No AndroidX/JUnit runner or UI dependencies. Uses the target application's real DeviceApi.
 * Set defaultConfig.testInstrumentationRunner = "icu.emptycity.chargepro.ContractRunner".
 * Start tools/device_simulator.py manually, then adb reverse tcp:8765 tcp:8765.
 * Run adb shell am instrument -w <test-application-id>/icu.emptycity.chargepro.ContractRunner.
 * /__test routes occur only in this androidTest source set, never in the application.
 */
class ContractRunner : Instrumentation() {
    private val api = DeviceApi("127.0.0.1:8765")
    private val summary = StringBuilder()
    private var passed = 0
    private var failed = 0

    override fun onCreate(arguments: Bundle?) {
        super.onCreate(arguments)
        start()
    }

    override fun onStart() {
        super.onStart()
        // Instrumentation.start() invokes onStart on its worker thread, not the UI thread.
        try {
            runBlocking { suite() }
        } catch (error: Throwable) {
            failed++
            summary.append("FAIL runner: ${error.javaClass.simpleName}\n")
        } finally {
            summary.append("ContractRunner: $passed passed, $failed failed\n")
            finish(if (failed == 0) -1 else 0, Bundle().apply {
                putString("stream", "\n$summary")
                putInt("passed", passed)
                putInt("failed", failed)
            })
        }
    }

    private suspend fun case(name: String, block: suspend () -> Unit) {
        try {
            withTimeout(180_000) {
                check(control("/__test/reset").getBoolean("ok")) { "fixture reset" }
                block()
            }
            passed++
            summary.append("PASS $name\n")
        } catch (error: Throwable) {
            failed++
            // Test-owned labels and SDK errors only; no request bodies or credentials.
            val reason = error.message?.replace('\n', ' ')?.take(200) ?: "no details"
            summary.append("FAIL $name: ${error.javaClass.simpleName}: $reason\n")
        }
    }

    private suspend fun suite() {
        case("all GET models and coherent channel measurements") {
            val status = api.status()
            check(status.ap == "CPM-A1B2C3" && status.timeOk && status.src == "ntp") { "status identity/time" }
            check(status.wifi == "CONNECTED" && status.ssid == "ChargePro-Lab") { "status WiFi" }
            check(status.ip == "192.168.1.88" && status.tzMin == 480 && status.ntp) { "status network/time fields" }
            check(status.bl == 80 && status.rssi == -48 && status.upS >= 3600) { "status telemetry" }
            check(status.heapInt > 0 && status.heapPs > 0 && status.stoTotal > status.stoUsed) { "status memory/storage" }
            check(status.ann == "2024-05-20" && status.msg == "今天也要一起吃饭") { "status couple" }
            check(Regex("2026-11-08 \\d{2}:\\d{2}:\\d{2}").matches(status.time)) { "formatted device time" }

            val m = api.meas()
            check(m.inaOk && m.tmpOk && m.ports.size == 8) { "measurement sensors/ports" }
            near(m.vin, 24f, "input voltage")
            near(m.iin, 3.6f, "input current")
            near(m.pin, m.vin * m.iin, "input power")
            near(m.temp, 46.5f, "temperature")
            check(m.totalOut > 0 && m.totalOut < m.pin) { "measured output/input balance" }
            val proto = api.proto()
            check(proto.ch.size == 4) { "channel count" }
            for (ch in 0..3) {
                val a = m.ports[ch]
                val c = m.ports[ch + 4]
                near(a.v, c.v, "shared channel voltage")
                check(a.proto == c.proto && a.proto == proto.ch[ch].neg) { "shared channel protocol" }
                check(a.pallow == c.pallow && a.pallow == proto.ch[ch].allow) { "protocol permission" }
                near(m.channelPower(ch), a.p + c.p, "channel measured power")
                check(proto.ch[ch].cfg == 0xFFFFFF && proto.ch[ch].chip == 0xFFFFFF) { "24-bit mask decoding" }
                check(proto.ch[ch].ok && proto.ch[ch].synced && proto.ch[ch].err.isEmpty() && proto.ch[ch].viol == 0) { "protocol state" }
            }
            for (port in m.ports) {
                near(port.p, port.v * port.i, "port measured power", 0.11f)
                check(port.present && port.on == (port.i > 0.03f)) { "port activity/presence" }
            }
            check(api.cal() == List(4) { CalEntry() }) { "calibration defaults" }
            val fan = api.fan()
            check(fan.mode == 0 && fan.manual == 60 && fan.minp == 30 && fan.max == 100) { "fan configuration" }
            check(fan.tmpOk && !fan.forced && fan.applied in 1..100) { "fan live fields" }
            near(fan.start, 40f, "fan start")
            near(fan.full, 65f, "fan full")
            near(fan.floor, 70f, "fan protection threshold")
            near(fan.temp, m.temp, "fan board temperature")
            check(api.refreshMs() == 1000 && api.bcStyle() == 0) { "display defaults" }
            check(api.pageOrder() == listOf(0, 1, 2, 3, 4)) { "page order" }
            val cards = api.cards()
            check(cards.c1 == CardCfg(0) && cards.mg == CardCfg(2) && !cards.rot && cards.iv == 60) { "card defaults" }
            check(cards.pvC1.kind == "days" && cards.pvC1.num.toInt() > 0 && cards.pvC1.note.isNotEmpty()) { "days preview" }
            check(cards.pvMg.kind == "msg" && cards.pvMg.text == status.msg && cards.pvMg.meta.contains("12:34")) { "message preview" }
            val weather = api.weather()
            check(weather.keySet && weather.ok && weather.hasData && !weather.busy && weather.err.isEmpty()) { "weather flags" }
            check(weather.city == "邵阳" && weather.temp == "23" && weather.text == "晴") { "weather conditions" }
            check(weather.high == "26" && weather.low == "18" && weather.hum == "56" && weather.wind == "8") { "weather numbers" }
            check(weather.upd == "12:30" && weather.interval == 30) { "weather update fields" }
            val files = api.files()
            check(files.ok && files.ready && files.files.isEmpty()) { "storage model" }
            check(files.total == status.stoTotal && files.used == status.stoUsed) { "storage/status coherence" }
            check(api.wifiScanResult() == null) { "scan not started" }
            check(api.wifiScanStart()) { "scan start" }
            check(scanResult().size == 3) { "scan model" }
        }

        case("all 24 protocol bits on every channel, masks and presets") {
            val bits = ProtoBits.all.map { it.bit }.sorted()
            check(bits == (0..23).toList()) { "all current firmware bits represented" }
            for (ch in 0..3) {
                for (bit in bits) {
                    val changed = api.setProtoBit(ch, bit, false)
                    check(!changed.ch[ch].has(bit)) { "POST bit-off readback ch=$ch bit=$bit" }
                    val off = api.proto()
                    check(!off.ch[ch].has(bit) && off.ch[ch].synced) { "GET bit-off readback ch=$ch bit=$bit" }
                    check(off.ch.indices.filter { it != ch }.all { off.ch[it].cfg == 0xFFFFFF }) { "channel isolation" }
                    if (ch == 3 && bit in listOf(13, 18)) {
                        val m = api.meas()
                        check(!off.ch[ch].allow && !m.ports[ch].pallow && !m.ports[ch + 4].pallow) { "PPS historical protocol filtering" }
                    }
                    check(api.setProtoBit(ch, bit, true).ch[ch].has(bit)) { "POST bit-on readback" }
                    check(api.proto().ch[ch].let { it.cfg == 0xFFFFFF && it.synced }) { "GET bit-on readback" }
                }
            }
            check(api.setProtoBit(-1, 18, false).ch.all { !it.has(18) }) { "broadcast bit" }
            check(api.protoPreset("pps_on").ch.all { it.has(18) }) { "PPS on preset" }
            check(api.protoPreset("pps_off").ch.all { !it.has(18) }) { "PPS off preset" }
            check(api.protoPreset("all_on").ch.all { it.cfg == 0xFFFFFF }) { "all-on preset" }
            check(api.setProtoMask(-1, 0).ch.all { it.cfg == 0 }) { "broadcast zero mask" }
            check(api.proto().ch.all { it.synced && it.chip == 0 }) { "zero mask applied" }
            check(api.setProtoMask(2, 0xA55AA5).ch[2].cfg == 0xA55AA5) { "nontrivial mask" }
            val maskRead = api.proto()
            check(maskRead.ch[2].synced && maskRead.ch[0].cfg == 0) { "mask channel isolation" }
            api.protoPreset("all_on")
            check(api.proto().ch.all { it.cfg == 0xFFFFFF && it.synced }) { "protocol restore" }
        }

        case("fan full-state POST, curve parameters and overtemperature protection") {
            val post = api.setFan(mode = 1, manual = 63, start = 38.5f, minp = 22, full = 62.5f, max = 91, floor = 74.5f)
            check(post.mode == 1 && post.manual == 63 && post.minp == 22 && post.max == 91) { "fan POST full config" }
            near(post.start, 38.5f, "fan start POST")
            near(post.full, 62.5f, "fan full POST")
            near(post.floor, 74.5f, "fan floor POST")
            check(post.tmpOk && post.applied == 63 && !post.forced && post.temp > 0) { "fan POST live state" }
            check(api.fan() == post) { "fan GET equals POST state" }
            check(api.setFan(mode = 2).applied == 0) { "fan off" }
            val forced = api.setFan(floor = 45f)
            check(forced.mode == 2 && forced.forced && forced.applied == 91) { "thermal override while off" }
            val auto = api.setFan(mode = 0, floor = 74.5f)
            check(auto.applied in 22..91 && !auto.forced) { "automatic curve" }
            check(api.fan() == auto) { "automatic readback" }
        }

        case("calibration updates and reset all channels") {
            for (ch in 0..3) {
                val entry = CalEntry(990 + ch, -20 + ch, 1010 + ch, 10 + ch)
                api.setCal(ch, entry)
                check(api.cal()[ch] == entry) { "calibration readback ch=$ch" }
            }
            api.resetCal()
            check(api.cal() == List(4) { CalEntry() }) { "calibration reset" }
        }

        case("backlight quantization, refresh, clock style and page permutations") {
            for (bl in listOf(5, 37, 73, 100)) {
                api.setBacklight(bl)
                check(abs(api.status().bl - bl) <= 1) { "8-bit backlight quantization" }
            }
            for (ms in listOf(100, 500, 1000)) {
                api.setRefreshMs(ms)
                check(api.refreshMs() == ms) { "refresh readback" }
            }
            for (style in listOf(1, 0)) {
                api.setBcStyle(style)
                check(api.bcStyle() == style) { "style readback" }
            }
            for (order in listOf(listOf(4, 2, 0, 3, 1), listOf(0, 1, 2, 3, 4))) {
                api.setPageOrder(order)
                check(api.pageOrder() == order) { "page permutation readback" }
            }
        }

        case("manual time, Unicode/quotes couple text and complete card previews") {
            val epoch = 1_794_112_440_000L
            api.setTime(epoch)
            val s = api.status()
            check(s.timeOk && s.src == "manual") { "manual time flags" }
            val format = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).apply { timeZone = TimeZone.getTimeZone("GMT+08:00") }
            check(abs((format.parse(s.time)?.time ?: 0) - epoch) < 5000) { "64-bit millisecond time readback" }
            val message = "今天一起吃饭，\"约定\"与\\星光"
            api.setCouple(message, "2024-06-01")
            check(api.status().let { it.msg == message && it.ann == "2024-06-01" }) { "UTF-8 couple roundtrip" }
            val c1 = CardCfg(1, "2027-01-01", "生日\"约定\"")
            val mg = CardCfg(2, "", "我们的留言")
            val cards = api.setCards(c1, mg, false, 45)
            check(cards.c1 == c1 && cards.mg == mg && !cards.rot && cards.iv == 45) { "cards POST full configuration" }
            check(cards.pvC1.kind == "days" && cards.pvC1.title == c1.ti && cards.pvC1.num.toInt() > 0 && cards.pvC1.note.contains("还有")) { "custom-date preview" }
            check(cards.pvMg.kind == "msg" && cards.pvMg.title == mg.ti && cards.pvMg.text == message) { "message preview roundtrip" }
            val hhmm = SimpleDateFormat("HH:mm", Locale.US).apply { timeZone = TimeZone.getTimeZone("GMT+08:00") }.format(Date(epoch))
            check(cards.pvMg.meta == "来自手机 · $hhmm") { "message timestamp preview" }
            check(api.cards() == cards) { "cards GET equals full POST" }
            check(api.setCards(c1, mg, true, 15).let { it.rot && it.iv == 15 }) { "rotation config" }
            // Exercise escaped Unicode from non-Kotlin JSON producers, as firmware jstr supports it.
            val escaped = wire("POST", "/api/couple", "{\"msg\":\"\\u4e00\\u8d77 \\\"yes\\\"\",\"ann\":\"2024-06-01\"}")
            check(escaped.code == 200 && escaped.json().getBoolean("ok")) { "escaped Unicode POST" }
            check(api.status().msg == "一起 \"yes\"") { "escaped Unicode readback" }
        }

        case("asynchronous WiFi scan, settings and sanitized operation history") {
            check(api.wifiScanStart()) { "WiFi scan start" }
            check(api.wifiScanResult() == null) { "scan pending response" }
            val aps = scanResult()
            check(aps.any { it.ssid == "客厅 \"WiFi\"" && it.lock && it.rssi == -62 }) { "WiFi Unicode/quotes model" }
            check(aps.any { !it.lock }) { "open WiFi model" }
            check(api.wifiScanResult()?.isEmpty() == true) { "scan results consumed" }
            val secret = "contract-only-wifi-secret"
            api.setWifi("实验室网络", secret, 330)
            val state = api.status()
            check(state.ssid == "实验室网络" && state.wifi == "CONNECTED" && state.tzMin == 330) { "WiFi settings readback" }
            val test = control("/__test/state")
            check(!test.toString().contains(secret)) { "WiFi secret absent from test state/logs" }
            val ops = test.getJSONArray("operations")
            check((0 until ops.length()).map { ops.getJSONObject(it) }.any { it.getString("path") == "/api/settings" && it.getString("method") == "POST" }) { "settings operation recorded" }
        }

        case("weather ok-only POST followed by GET, preserve and clear key") {
            val secret = "contract-only-weather-secret"
            val before = count("GET /api/weather")
            val weather = api.setWeather(secret, "杭州", 45)
            check(weather.keySet && weather.city == "杭州" && weather.interval == 45) { "weather POST then GET state" }
            check(count("GET /api/weather") == before + 1) { "setWeather must GET state after ok-only POST" }
            check(api.weather() == weather) { "weather persisted config" }
            check(api.setWeather("", "上海", 60).let { it.keySet && it.city == "上海" && it.interval == 60 }) { "empty key preserves configuration" }
            val cleared = api.clearWeatherKey("上海")
            check(!cleared.keySet && !cleared.hasData && !cleared.ok && cleared.err.isNotEmpty()) { "clear weather key" }
            val raw = wire("POST", "/api/weather", "{\"city\":\"北京\",\"interval\":30}")
            check(raw.code == 200 && raw.json().length() == 1 && raw.json().getBoolean("ok")) { "firmware weather POST envelope" }
            check(api.weather().city == "北京") { "weather GET after raw POST" }
            check(!control("/__test/state").toString().contains(secret)) { "weather secret absent from state/logs" }
        }

        case("raw binary upload, progress, SHA256, metadata, overwrite and delete") {
            val bytes = ByteArray(131_329) { ((it * 37 + it / 251) and 255).toByte() }
            val progress = Collections.synchronizedList(mutableListOf<Int>())
            val name = "contract_payload.BIN"
            val used = api.files().used
            api.upload(name, bytes) { progress.add(it) }
            val observed = synchronized(progress) { progress.toList() }
            check(observed.isNotEmpty() && observed.last() == 100) { "upload completes progress" }
            check(observed.all { it in 0..100 } && observed.zipWithNext().all { (a, b) -> a <= b }) { "upload monotonic progress" }
            check(observed.dropLast(1).all { it < 100 }) { "completion only after successful receipt" }
            val files = api.files()
            check(files.files.single().let { it.name == name && it.size == bytes.size.toLong() }) { "file metadata" }
            check(files.used > used && api.status().stoUsed == files.used) { "storage accounting" }
            val stored = control("/__test/state").getJSONObject("files").getJSONObject(name)
            check(stored.getLong("size") == bytes.size.toLong() && stored.getString("sha256") == sha256(bytes)) { "uploaded raw bytes SHA256" }
            val replacement = byteArrayOf(0, -1, 13, 10, 0, 127)
            api.upload(name, replacement)
            check(api.files().files.single().size == replacement.size.toLong()) { "atomic overwrite metadata" }
            check(control("/__test/state").getJSONObject("files").getJSONObject(name).getString("sha256") == sha256(replacement)) { "overwrite SHA256" }
            api.deleteFile(name)
            check(api.files().files.isEmpty() && !control("/__test/state").getJSONObject("files").has(name)) { "file deleted" }
            expectDeviceError("deleting absent file") { api.deleteFile(name) }
            val maxName = "a".repeat(27) + ".bin"
            api.upload(maxName, byteArrayOf(1))
            check(api.files().files.single().name == maxName) { "31-character filename accepted" }
            api.deleteFile(maxName)
        }

        case("invalid filenames, upload sizes and HTTP body rejection") {
            val invalid = listOf("a.b", ".png", "../a.png", "bad name.png", "中文.png", "a.exe", "a".repeat(28) + ".bin", "folder/a.bin")
            for (name in invalid) {
                check(!DeviceApi.validFilename(name)) { "filename validation" }
                expectRejected("invalid upload name") { api.upload(name, byteArrayOf(1)) }
                val response = wireBytes("POST", "/api/files?name=${encode(name)}", byteArrayOf(1))
                check(response.code == 200 && !response.json().getBoolean("ok")) { "firmware invalid-name rejection" }
            }
            val before = count("POST /api/files")
            expectRejected("empty upload") { api.upload("empty.bin", byteArrayOf()) }
            expectRejected("oversize upload") { api.upload("large.bin", ByteArray(8 * 1024 * 1024 + 1)) }
            check(count("POST /api/files") == before) { "invalid upload size rejected before network" }
            val empty = wireBytes("POST", "/api/files?name=empty.bin", byteArrayOf())
            check(empty.code == 200 && !empty.json().getBoolean("ok")) { "firmware empty upload rejection" }
            expectDeviceError("invalid protocol bit") { api.setProtoBit(0, 24, true) }
            expectRejected("invalid calibration gain") { api.setCal(0, CalEntry(vg = 499)) }
            check(wire("POST", "/api/cal", "{\"ch\":0,\"vg\":499}").code == 400) { "firmware rejects out-of-range gain" }
            expectDeviceError("invalid fan mode") { api.setFan(mode = 3) }
            expectDeviceError("invalid fan curve") { api.setFan(start = 70f, full = 60f) }
            expectDeviceError("invalid refresh") { api.setRefreshMs(250) }
            expectDeviceError("invalid style") { api.setBcStyle(2) }
            expectDeviceError("duplicate page") { api.setPageOrder(listOf(0, 1, 1, 3, 4)) }
            expectDeviceError("invalid card type") { api.setCards(CardCfg(3), CardCfg(2), false, 60) }
            for ((path, body) in listOf(
                "/api/proto" to "{\"ch\":0,\"sw\":18}",
                "/api/cal" to "{}",
                "/api/fan" to "{}",
                "/api/cards" to "{\"iv\":4}",
                "/api/page_order" to "{\"p0\":0,\"p1\":1,\"p2\":2,\"p3\":3}",
                "/api/backlight" to "{\"bl\":101}",
                "/api/bcstyle" to "{\"other\":0,\"style\":1}",
                "/api/time" to "{\"epoch_ms\":0}",
                "/api/weather" to "",
                "/api/settings" to "",
                "/api/couple" to "x".repeat(512),
                "/api/bcstyle" to "x".repeat(48)
            )) {
                check(wire("POST", path, body).code == 400) { "invalid body must return HTTP 400: $path" }
            }
            check(api.files().files.isEmpty() && api.bcStyle() == 0) { "rejections do not mutate state" }
        }

        case("one-shot HTTP 500 surfaces through DeviceApi, no retry, recovery") {
            val before = count("POST /api/bcstyle")
            check(control("/__test/fail?path=/api/bcstyle").getBoolean("ok")) { "arm HTTP failure" }
            try {
                api.setBcStyle(1)
                error("HTTP 500 was silently accepted")
            } catch (error: DeviceException) {
                check(error.message?.contains("HTTP 500") == true) { "HTTP status retained in error" }
            }
            check(count("POST /api/bcstyle") == before + 1) { "no automatic retry of failed mutation" }
            check(api.bcStyle() == 0) { "failed mutation preserves state" }
            api.setBcStyle(1)
            check(api.bcStyle() == 1 && count("POST /api/bcstyle") == before + 2) { "one-shot failure recovery" }
            val state = control("/__test/state")
            check(state.getJSONArray("pending_failures").length() == 0) { "failure consumed" }
            check(state.getInt("request_count") > 0) { "request count exposed" }
        }
    }

    private suspend fun scanResult(): List<icu.emptycity.chargepro.data.WifiAp> {
        repeat(10) {
            api.wifiScanResult()?.let { return it }
            delay(100)
        }
        error("WiFi scan never completed")
    }

    private fun near(actual: Float, expected: Float, label: String, tolerance: Float = 0.02f) {
        check(abs(actual - expected) <= tolerance) { label }
    }

    private suspend fun expectDeviceError(label: String, block: suspend () -> Unit) {
        try {
            block()
        } catch (_: DeviceException) {
            return
        }
        error("expected DeviceException: $label")
    }

    private suspend fun expectRejected(label: String, block: suspend () -> Unit) {
        try {
            block()
        } catch (_: IllegalArgumentException) {
            return
        } catch (_: DeviceException) {
            return
        }
        error("expected rejection: $label")
    }

    private fun sha256(bytes: ByteArray): String = MessageDigest.getInstance("SHA-256")
        .digest(bytes).joinToString("") { "%02x".format(it.toInt() and 255) }

    private fun encode(value: String): String = URLEncoder.encode(value, "UTF-8")

    private data class Reply(val code: Int, val body: String) {
        fun json(): JSONObject = JSONObject(body)
    }

    private fun count(operation: String): Int = control("/__test/state")
        .getJSONObject("requests").optInt(operation, 0)

    private fun control(path: String): JSONObject {
        val result = wire("GET", path)
        check(result.code == 200) { "simulator control HTTP ${result.code}; check adb reverse and manually started simulator" }
        return result.json()
    }

    private fun wire(method: String, path: String, body: String? = null): Reply =
        wireBytes(method, path, body?.toByteArray(Charsets.UTF_8))

    private fun wireBytes(method: String, path: String, body: ByteArray? = null): Reply {
        val connection = URL("http://127.0.0.1:8765$path").openConnection() as HttpURLConnection
        try {
            connection.requestMethod = method
            connection.connectTimeout = 5000
            connection.readTimeout = 10000
            connection.instanceFollowRedirects = false
            connection.setRequestProperty("Connection", "close")
            if (body != null) {
                connection.doOutput = true
                connection.setRequestProperty("Content-Type", if (path.startsWith("/api/files?")) "application/octet-stream" else "application/json; charset=utf-8")
                connection.setFixedLengthStreamingMode(body.size)
                connection.outputStream.use { it.write(body) }
            }
            val code = connection.responseCode
            check(connection.getHeaderField("Connection").equals("close", ignoreCase = true)) { "response must close its connection" }
            val stream = if (code >= 400) connection.errorStream else connection.inputStream
            return Reply(code, stream?.bufferedReader(Charsets.UTF_8)?.use { it.readText() } ?: "")
        } finally {
            connection.disconnect()
        }
    }
}
