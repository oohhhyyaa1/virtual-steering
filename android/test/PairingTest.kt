// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\Pairing.kt android\test\PairingTest.kt -include-runtime -d pairing.jar && java -jar pairing.jar
import com.virtualsteering.Pairing

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun hex(b: ByteArray) = b.joinToString("") { "%02x".format(it) }

fun main() {
    // the same key the PC derives (value shared with pc/tools/protocol_test.cpp, computed with Java's PBKDF2WithHmacSHA256)
    val salt = ByteArray(8) { it.toByte() }
    val k = Pairing.deriveFromCode("123456", salt, 1000)
    check(hex(k.id) == "00010203", "key id is the first 4 bytes of the salt: ${hex(k.id)}")
    check(hex(k.secret) == "0408eb937562bade78cf9e5b0c3f51a0", "secret ${hex(k.secret)}")
    // a different code or salt gives a different key
    check(hex(Pairing.deriveFromCode("123457", salt, 1000).secret) != hex(k.secret), "other code")
    check(hex(Pairing.deriveFromCode("123456", ByteArray(8) { 9 }, 1000).secret) != hex(k.secret), "other salt")
    // the real cost is acceptable on a desktop JVM (the phone is slower, but the same order)
    val t0 = System.nanoTime(); Pairing.deriveFromCode("123456", salt); val ms = (System.nanoTime() - t0) / 1_000_000
    check(ms < 3000, "100k iterations took $ms ms")
    // what the user types
    check(Pairing.shortCode("123456") == "123456" && Pairing.shortCode("123 456") == "123456" && Pairing.shortCode("123-456") == "123456", "accepted forms")
    check(Pairing.shortCode("12345") == null && Pairing.shortCode("1234567") == null && Pairing.shortCode("12345a") == null && Pairing.shortCode("") == null, "rejected forms")
    // storing and reading a key
    check(Pairing.fromHex(Pairing.toHex(k))?.let { hex(it.id) + hex(it.secret) } == hex(k.id) + hex(k.secret), "hex round trip")
    check(Pairing.fromHex("zz") == null && Pairing.fromHex("00".repeat(19)) == null && Pairing.fromHex("zz".repeat(20)) == null, "bad stored key")
    // the older 32-letter code still parses
    check(Pairing.parse("SQ4C7YESMV76KKIKBSHE2UHTYY62ZTIC")?.let { it.id.size == 4 && it.secret.size == 16 } == true, "legacy long code")
    check(Pairing.parse("123456") == null, "6 digits are not a long code")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
