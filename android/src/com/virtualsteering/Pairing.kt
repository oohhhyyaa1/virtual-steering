package com.virtualsteering

import java.security.SecureRandom
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * Phone pairing (SPEC-v2.md §2.10). The PC shows a 32-letter code = key id (4 bytes) + secret (16 bytes). Typing it in
 * gives phone and PC the same secret without it ever crossing the network. Each connection then derives a fresh session
 * key from both sides' random nonces, and Wi-Fi input is sent as SIGNED_INPUT (the 24-byte packet + an 8-byte MAC).
 * Uses the platform's HmacSHA256; nothing home-made.
 */
object Pairing {
    class Key(val id: ByteArray, val secret: ByteArray)

    /** What the settings dialog shows: where pairing stands for the current connection. */
    @Volatile var status = ""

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
