// Checks the Kotlin protocol code against protocol/vectors.txt (the C++ test reads the same file).
// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\V2Wire.kt android\src\com\virtualsteering\Protocol.kt android\test\ProtocolVectorsTest.kt -include-runtime -d vec.jar && java -jar vec.jar protocol\vectors.txt
import com.virtualsteering.ControlState
import com.virtualsteering.PacketEncoder
import com.virtualsteering.V2
import java.io.File

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun unhex(h: String): ByteArray = if (h == "-") ByteArray(0) else ByteArray(h.length / 2) { h.substring(it * 2, it * 2 + 2).toInt(16).toByte() }
fun hex(b: ByteArray): String = if (b.isEmpty()) "-" else b.joinToString("") { "%02x".format(it) }

fun main(args: Array<String>) {
    val f = File(args.getOrNull(0) ?: "protocol/vectors.txt")
    check(f.exists(), "vectors file ${f.path} exists")
    var crcN = 0; var frameN = 0; var parseN = 0; var encN = 0
    for (raw in f.readLines()) {
        val line = raw.trim()
        if (line.isEmpty() || line.startsWith("#")) continue
        val t = line.split(Regex("\\s+"))
        when (t[0]) {
            "crc" -> { val d = unhex(t[2]); check(V2.crc16(d, 0, d.size) == t[3].toInt(16), "crc ${t[1]}"); crcN++ }
            "frame" -> {
                val type = t[2].toInt(16); val flags = t[3].toInt(16); val seq = t[4].toInt(16); val payload = unhex(t[5]); val want = unhex(t[6])
                check(hex(V2.frameWithSeq(type, seq, payload, flags)) == hex(want), "frame ${t[1]}")
                val p = V2.parse(want, 0, want.size)
                check(p.status == V2.ParseStatus.OK && p.used == want.size && p.type == type && p.flags == flags && p.seq == seq && p.length == payload.size, "parse of frame ${t[1]}")
                check(hex(want.copyOfRange(p.payloadOff, p.payloadOff + p.length)) == hex(payload), "payload of ${t[1]}")
                frameN++
            }
            "parse" -> {
                val v = unhex(t[4]); val p = V2.parse(v, 0, v.size)
                val ok = when (t[2]) { "OK" -> p.status == V2.ParseStatus.OK && p.used == t[3].toInt(); "NEED_MORE" -> p.status == V2.ParseStatus.NEED_MORE; else -> p.status == V2.ParseStatus.BAD }
                check(ok, "parse ${t[1]}: got ${p.status}"); parseN++
            }
            "enc" -> {
                val s = ControlState(); s.mode = t[2].toInt(); s.steer = t[3].toFloat(); s.pitch = t[4].toFloat(); s.rudder = t[5].toFloat()
                s.throttle = t[6].toFloat(); s.brake = t[7].toFloat(); s.buttons = t[8].toInt(); s.aimY = t[9].toFloat()
                check(hex(PacketEncoder().encode(s)) == t[10], "enc ${t[1]}: got ${hex(PacketEncoder().encode(s))}"); encN++
            }
            "v1", "v1bad" -> {}   // decoding input is the PC's job; the C++ test covers it
            else -> check(false, "unknown vector kind ${t[0]}")
        }
    }
    check(crcN >= 5 && frameN >= 7 && parseN >= 20 && encN >= 6, "the file really contains the vectors ($crcN/$frameN/$parseN/$encN)")
    println("shared vectors: $crcN crc, $frameN frame, $parseN parse, $encN encode")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
