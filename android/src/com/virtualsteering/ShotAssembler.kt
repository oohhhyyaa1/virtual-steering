package com.virtualsteering

/**
 * Collects the chunks of one screenshot and decides when it can be trusted. Pure Kotlin (tests: android/test/ShotAssemblerTest.kt).
 *  - The announced size and chunk count must agree (chunks of exactly [CHUNK] bytes, the last one shorter), so a corrupt or
 *    hostile SHOT_INFO cannot make us allocate a wrong buffer.
 *  - Every chunk must have exactly the expected length, so a short or long one can never overwrite its neighbour.
 *  - A finished image must look like a JPEG (start and end markers) before it is saved to the gallery.
 */
class ShotAssembler private constructor(val size: Int, val chunks: Int) {
    private val buf = ByteArray(size)
    private val got = java.util.BitSet(chunks)
    var received = 0; private set
    val complete get() = received >= chunks
    val progress get() = received.toFloat() / chunks
    val bytes: ByteArray get() = buf

    /** False for a chunk that is out of range, the wrong length, or already stored. */
    fun onChunk(idx: Int, data: ByteArray): Boolean {
        if (idx < 0 || idx >= chunks) return false
        val expected = if (idx == chunks - 1) size - idx * CHUNK else CHUNK
        if (data.size != expected) return false
        if (got.get(idx)) return false
        System.arraycopy(data, 0, buf, idx * CHUNK, expected)
        got.set(idx)
        received++
        return true
    }

    /** Indexes still missing, at most [limit]. */
    fun missing(limit: Int): List<Int> {
        val out = ArrayList<Int>()
        var i = got.nextClearBit(0)
        while (i < chunks && out.size < limit) { out += i; i = got.nextClearBit(i + 1) }
        return out
    }

    fun looksLikeJpeg(): Boolean =
        size >= 4 && buf[0] == 0xFF.toByte() && buf[1] == 0xD8.toByte() && buf[size - 2] == 0xFF.toByte() && buf[size - 1] == 0xD9.toByte()

    companion object {
        const val CHUNK = 1000
        const val MAX_BYTES = 20_000_000

        /** null if the announced numbers do not fit together. */
        fun begin(size: Int, chunks: Int): ShotAssembler? {
            if (size <= 0 || size > MAX_BYTES || chunks <= 0 || chunks > 65000) return null
            if (chunks != (size + CHUNK - 1) / CHUNK) return null
            return ShotAssembler(size, chunks)
        }
    }
}
