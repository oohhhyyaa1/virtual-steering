package com.virtualsteering

import java.security.SecureRandom
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * Phone pairing (SPEC-v2.md §2.10). The PC shows a 6-digit code. The phone asks the PC for the pairing's public random salt and
 * stretches the code with PBKDF2 into the key id (first 4 bytes of the salt) and a 16-byte secret; the PC derived the same. The
 * code itself never crosses the network. (Older PCs showed a 32-letter code that is the key itself: [parse] still reads it.) Each connection then derives a fresh session
 * key from both sides' random nonces, and Wi-Fi input is sent as SIGNED_INPUT (the 24-byte packet + an 8-byte MAC).
 * Uses the platform's HmacSHA256; nothing home-made.
 */
object Pairing {
    class Key(val id: ByteArray, val secret: ByteArray)

    /** What the settings dialog shows: where pairing stands for the current connection. */
    @Volatile var status = ""

    const val ITERATIONS = 100_000
    const val SALT_LEN = 8

    /** Six digits, as the PC shows them (spaces and dashes ignored). Null if it is anything else. */
    fun shortCode(text: String): String? = text.filter { it != ' ' && it != '-' }.takeIf { it.length == 6 && it.all { c -> c in '0'..'9' } }

    /** The key a short code and the PC's salt give. Same as TrustStore's deriveFromCode in pc/src/net/Trust.cpp. */
    fun deriveFromCode(code: String, salt: ByteArray, iterations: Int = ITERATIONS): Key {
        val f = javax.crypto.SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256")
        val k = f.generateSecret(javax.crypto.spec.PBEKeySpec(code.toCharArray(), salt, iterations, 256)).encoded
        return Key(salt.copyOfRange(0, 4), k.copyOfRange(0, 16))
    }

    fun toHex(k: Key): String = (k.id + k.secret).joinToString("") { "%02x".format(it) }
    fun fromHex(h: String): Key? = if (h.length != 40) null else try {
        val b = ByteArray(20) { h.substring(it * 2, it * 2 + 2).toInt(16).toByte() }
        Key(b.copyOfRange(0, 4), b.copyOfRange(4, 20))
    } catch (_: NumberFormatException) { null }

    private const val ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"

    /** The code typed by the user (any case, with or without dashes/spaces), or null if it is not a valid code. */
    fun parse(code: String): Key? {
        var acc = 0; var bits = 0
        val out = java.io.ByteArrayOutputStream()
        for (ch in code.uppercase()) {
            if (ch == ' ' || ch == '-') continue
            val v = ALPHABET.indexOf(ch)
            if (v < 0) return null
            acc = (acc shl 5) or v; bits += 5
            if (bits >= 8) { out.write((acc shr (bits - 8)) and 0xFF); bits -= 8 }
        }
        val b = out.toByteArray()
        if (b.size != 20) return null
        return Key(b.copyOfRange(0, 4), b.copyOfRange(4, 20))
    }

    fun hmac(key: ByteArray, vararg parts: ByteArray): ByteArray {
        val m = Mac.getInstance("HmacSHA256")
        m.init(SecretKeySpec(key, "HmacSHA256"))
        for (p in parts) m.update(p)
        return m.doFinal()
    }

    fun sessionKey(secret: ByteArray, phoneNonce: ByteArray, pcNonce: ByteArray) =
        hmac(secret, "vs-session-1".toByteArray(), phoneNonce, pcNonce)

    fun inputMac(sessionKey: ByteArray, packet: ByteArray) = hmac(sessionKey, "vs-input-1".toByteArray(), packet).copyOf(8)

    fun newNonce(): ByteArray = ByteArray(16).also { SecureRandom().nextBytes(it) }
}
