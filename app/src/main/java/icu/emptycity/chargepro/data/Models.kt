package icu.emptycity.chargepro.data

data class DeviceStatus(
    val time: String = "--:--:--",
    val timeOk: Boolean = false,
    val src: String = "-",
    val wifi: String = "OFF",
    val ssid: String = "",
    val ip: String = "-",
    val ap: String = "",
    val tzMin: Int = 480,
    val ntp: Boolean = false,
    val bl: Int = 0,
    val rssi: Int = 0,
    val upS: Long = 0,
    val heapInt: Long = 0,
    val heapPs: Long = 0,
    val stoTotal: Long = 0,
    val stoUsed: Long = 0,
    val ann: String = "",
    val msg: String = ""
)

data class PortMeas(
    val v: Float = 0f,
    val i: Float = 0f,
    val p: Float = 0f,
    val on: Boolean = false,
    val present: Boolean = false,
    val proto: Int = 0,
    val pallow: Boolean = true
)

data class Meas(
    val inaOk: Boolean = false,
    val tmpOk: Boolean = false,
    val vin: Float = 0f,
    val iin: Float = 0f,
    val pin: Float = 0f,
    val temp: Float = 0f,
    val ports: List<PortMeas> = List(8) { PortMeas() }
) {
    val totalOut: Float get() = ports.sumOf { it.p.toDouble() }.toFloat()
    fun channelPower(ch: Int): Float = ports[ch].p + ports[ch + 4].p
}

object Ports {
    // 固件索引：0–3 = 1A..4A，4–7 = 1C..4C
    fun name(index: Int): String = if (index < 4) "${index + 1}A" else "${index - 3}C"
    fun isC(index: Int): Boolean = index >= 4
    fun channel(index: Int): Int = index % 4
    fun maxWatt(index: Int): Float = if (isC(index)) 140f else 30f
    // 显示顺序：1C 1A 2C 2A 3C 3A 4C 4A
    val displayOrder: List<Int> = listOf(4, 0, 5, 1, 6, 2, 7, 3)
}

object ProtoId {
    private val names = arrayOf(
        "-", "QC2.0", "QC3.0", "QC3+", "FCP", "SCP", "PD", "PPS",
        "PE1.1", "PE2.0", "VOOC", "VOOC4", "-", "SFCP", "AFC", "TFCP"
    )
    fun name(id: Int): String = names.getOrElse(id) { "-" }
    fun isPd(id: Int): Boolean = id == 6 || id == 7
    fun isQc(id: Int): Boolean = id in 1..3
}

data class ChannelProto(
    val cfg: Int = 0xFFFFFF,
    val chip: Int = 0xFFFFFF,
    val ok: Boolean = false,
    val pend: Boolean = false,
    val neg: Int = 0,
    val allow: Boolean = true,
    val viol: Int = 0,
    val err: String = ""
) {
    val synced: Boolean get() = ok && !pend && cfg == chip
    fun has(bit: Int): Boolean = (cfg shr bit) and 1 == 1
}

data class ProtoState(val ch: List<ChannelProto> = List(4) { ChannelProto() })

data class ProtoBit(val bit: Int, val label: String, val note: String)

object ProtoBits {
    const val PD = 13
    const val PPS = 18
    const val LINE_COMP = 21
    const val MASK_ALL = 0xFFFFFF
    // bit2..bit12：FCP/SCP/PE/SFCP/AFC/QC/TFCP，即「仅 PD」模式要关掉的那一组
    const val MASK_NON_PD = 0x1FFC

    val pd = listOf(
        ProtoBit(13, "PD", "PD 总使能"),
        ProtoBit(14, "9V", "PD 9V 档"),
        ProtoBit(15, "12V", "PD 12V 档"),
        ProtoBit(16, "15V", "PD 15V 档"),
        ProtoBit(17, "20V", "PD 20V 档"),
        ProtoBit(18, "PPS", "可编程电源")
    )
    val qc = listOf(
        ProtoBit(8, "QC2", "高通 QC2.0"),
        ProtoBit(9, "QC3", "高通 QC3.0"),
        ProtoBit(10, "QC3+", "高通 QC3+"),
        ProtoBit(11, "QC4+", "高通 QC4+"),
        ProtoBit(2, "FCP", "华为 FCP"),
        ProtoBit(3, "SCP低压", "华为 SCP 低压"),
        ProtoBit(4, "SCP高压", "华为 SCP 高压"),
        ProtoBit(7, "AFC", "三星 AFC"),
        ProtoBit(6, "SFCP", "展讯 SFCP"),
        ProtoBit(5, "PE", "联发科 PE"),
        ProtoBit(12, "TFCP", "传音 TFCP")
    )
    val misc = listOf(
        ProtoBit(0, "苹果2.4A", "Apple 2.4A 识别"),
        ProtoBit(1, "三星1.2V", "Samsung 1.2V 识别"),
        ProtoBit(19, "C口快充", "通路1 快充"),
        ProtoBit(20, "A口快充", "通路2 快充"),
        ProtoBit(21, "线补", "线损补偿总开关"),
        ProtoBit(22, "快充下线补", "快充时也补偿"),
        ProtoBit(23, "100mV/A", "关=65mV/A")
    )
    val all: List<ProtoBit> = pd + qc + misc
}

data class CalEntry(val vg: Int = 1000, val vo: Int = 0, val ig: Int = 1000, val io: Int = 0)

data class FanState(
    val mode: Int = 0,
    val manual: Int = 0,
    val start: Float = 40f,
    val minp: Int = 20,
    val full: Float = 60f,
    val max: Int = 100,
    val floor: Float = 70f,
    val temp: Float = 0f,
    val tmpOk: Boolean = false,
    val applied: Int = 0,
    val forced: Boolean = false
)

data class CardCfg(val ty: Int = 0, val d: String = "", val ti: String = "")

data class CardPreview(val kind: String = "", val title: String = "", val num: String = "", val note: String = "", val text: String = "", val meta: String = "")

data class CardsState(
    val c1: CardCfg = CardCfg(),
    val mg: CardCfg = CardCfg(),
    val rot: Boolean = false,
    val iv: Int = 30,
    val pvC1: CardPreview = CardPreview(),
    val pvMg: CardPreview = CardPreview()
)

data class WeatherState(
    val keySet: Boolean = false,
    val busy: Boolean = false,
    val ok: Boolean = false,
    val hasData: Boolean = false,
    val err: String = "",
    val city: String = "",
    val temp: String = "",
    val text: String = "",
    val high: String = "",
    val low: String = "",
    val hum: String = "",
    val wind: String = "",
    val upd: String = "",
    val interval: Int = 30
)

data class FileEntry(val name: String, val size: Long)

data class FilesState(
    val ok: Boolean = false,
    val ready: Boolean = false,
    val total: Long = 0,
    val used: Long = 0,
    val files: List<FileEntry> = emptyList()
)

data class WifiAp(val ssid: String, val rssi: Int, val lock: Boolean)

object PageIds {
    val names = listOf("时间", "天气", "四路", "八口", "大屏时间")
}
