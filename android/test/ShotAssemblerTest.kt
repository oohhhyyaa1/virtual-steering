// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\ShotAssembler.kt android\test\ShotAssemblerTest.kt -include-runtime -d shot.jar && java -jar shot.jar
import com.virtualsteering.ShotAssembler

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun jpeg(size: Int): ByteArray = ByteArray(size) { (it * 7 + 3).toByte() }.also { it[0] = 0xFF.toByte(); it[1] = 0xD8.toByte(); it[size - 2] = 0xFF.toByte(); it[size - 1] = 0xD9.toByte() }
fun chunk(img: ByteArray, i: Int) = img.copyOfRange(i * 1000, minOf(img.size, (i + 1) * 1000))

fun main() {
    val img = jpeg(5321)   // 6 chunks, the last one 321 bytes
    // announced numbers must fit together
    check(ShotAssembler.begin(5321, 6) != null, "valid begin")
    check(ShotAssembler.begin(5321, 5) == null && ShotAssembler.begin(5321, 7) == null, "chunk count must match size")
    check(ShotAssembler.begin(0, 0) == null && ShotAssembler.begin(-5, 1) == null, "empty / negative size")
    check(ShotAssembler.begin(ShotAssembler.MAX_BYTES + 1, 20001) == null, "over the limit")
    check(ShotAssembler.begin(ShotAssembler.MAX_BYTES, 20000) != null, "at the limit")

    // out of order, duplicated and lost chunks
    val a = ShotAssembler.begin(img.size, 6)!!
    for (i in listOf(3, 0, 5, 3, 1)) a.onChunk(i, chunk(img, i))
    check(a.received == 4 && !a.complete, "4 distinct chunks (duplicate ignored)")
    check(a.missing(10) == listOf(2, 4), "missing list ${a.missing(10)}")
    check(a.missing(1) == listOf(2), "missing limit")
    check(Math.abs(a.progress - 4f / 6f) < 1e-6f, "progress")
    check(a.onChunk(2, chunk(img, 2)) && a.onChunk(4, chunk(img, 4)) && a.complete, "complete")
    check(a.bytes.contentEquals(img) && a.looksLikeJpeg(), "image intact")

    // bad chunks are rejected and never overwrite anything
    val b = ShotAssembler.begin(img.size, 6)!!
    check(!b.onChunk(6, ByteArray(1000)) && !b.onChunk(-1, ByteArray(1000)), "index out of range")
    check(!b.onChunk(0, ByteArray(999)) && !b.onChunk(0, ByteArray(1001)), "wrong length")
    check(!b.onChunk(5, ByteArray(1000)) && b.onChunk(5, chunk(img, 5)), "last chunk has its own length")
    check(b.received == 1, "only valid chunks counted")

    // a finished download that is not a JPEG is refused
    val c = ShotAssembler.begin(3000, 3)!!
    for (i in 0..2) c.onChunk(i, ByteArray(1000) { 1 })
    check(c.complete && !c.looksLikeJpeg(), "garbage is not a jpeg")
    val d = ShotAssembler.begin(img.size, 6)!!
    for (i in 0..5) d.onChunk(i, chunk(img, i).also { if (i == 5) it[it.size - 1] = 0 })   // truncated end marker
    check(d.complete && !d.looksLikeJpeg(), "missing end marker")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
