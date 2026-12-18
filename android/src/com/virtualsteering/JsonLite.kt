package com.virtualsteering

/**
 * A small JSON reader/writer with hard limits, for data we load from storage or the clipboard (dashboards, later recordings'
 * metadata and community presets). No Android classes, so the same code is unit-tested on a PC. Untrusted input: depth and length
 * are capped and every failure is a [JsonError], never a crash or an endless loop.
 * Values: Map<String, Any?> (object), List<Any?> (array), String, Double, Boolean, null.
 */
class JsonError(message: String) : Exception(message)

object JsonLite {
    const val MAX_DEPTH = 16
    const val MAX_LENGTH = 1 shl 20

    fun parse(text: String): Any? {
        if (text.length > MAX_LENGTH) throw JsonError("too large")
        val p = Parser(text)
        p.ws()
        val v = p.value(0)
        p.ws()
        if (p.i != text.length) throw JsonError("extra text at ${p.i}")
        return v
    }

    fun write(v: Any?): String = StringBuilder().also { put(it, v) }.toString()

    private fun put(sb: StringBuilder, v: Any?) {
        when (v) {
            null -> sb.append("null")
            is Boolean -> sb.append(v)
            is Int -> sb.append(v)
            is Long -> sb.append(v)
            is Float -> sb.append(num(v.toDouble()))
            is Double -> sb.append(num(v))
            is String -> str(sb, v)
            is Map<*, *> -> { sb.append('{'); var first = true; for ((k, x) in v) { if (!first) sb.append(','); first = false; str(sb, k.toString()); sb.append(':'); put(sb, x) }; sb.append('}') }
            is List<*> -> { sb.append('['); var first = true; for (x in v) { if (!first) sb.append(','); first = false; put(sb, x) }; sb.append(']') }
            else -> throw JsonError("cannot write ${v::class.simpleName}")
        }
    }

    private fun num(d: Double): String {
        if (d.isNaN() || d.isInfinite()) return "null"
        return if (d == Math.rint(d) && Math.abs(d) < 1e15) d.toLong().toString() else d.toString()
    }

    private fun str(sb: StringBuilder, s: String) {
        sb.append('"')
        for (c in s) when {
            c == '"' -> sb.append("\\\"")
            c == '\\' -> sb.append("\\\\")
            c == '\n' -> sb.append("\\n")
            c == '\r' -> sb.append("\\r")
            c == '\t' -> sb.append("\\t")
            c < ' ' -> sb.append("\\u%04x".format(c.code))
            else -> sb.append(c)
        }
        sb.append('"')
    }

    private class Parser(val s: String) {
        var i = 0
        fun ws() { while (i < s.length && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++ }
        fun value(depth: Int): Any? {
            if (depth > MAX_DEPTH) throw JsonError("nested too deeply")
            if (i >= s.length) throw JsonError("unexpected end")
            return when (val c = s[i]) {
                '{' -> obj(depth)
                '[' -> arr(depth)
                '"' -> string()
                't' -> lit("true", true)
                'f' -> lit("false", false)
                'n' -> lit("null", null)
                else -> if (c == '-' || c.isDigit()) number() else throw JsonError("unexpected '$c' at $i")
            }
        }
        fun lit(w: String, v: Any?): Any? { if (!s.startsWith(w, i)) throw JsonError("bad literal at $i"); i += w.length; return v }
        fun number(): Double {
            val st = i
            if (s[i] == '-') i++
            while (i < s.length && (s[i].isDigit() || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) i++
            return s.substring(st, i).toDoubleOrNull()?.takeIf { !it.isNaN() && !it.isInfinite() } ?: throw JsonError("bad number at $st")
        }
        fun string(): String {
            i++
            val sb = StringBuilder()
            while (true) {
                if (i >= s.length) throw JsonError("unterminated string")
                val c = s[i++]
                when {
                    c == '"' -> return sb.toString()
                    c == '\\' -> {
                        if (i >= s.length) throw JsonError("bad escape")
                        when (val e = s[i++]) {
                            '"', '\\', '/' -> sb.append(e)
                            'n' -> sb.append('\n'); 'r' -> sb.append('\r'); 't' -> sb.append('\t'); 'b' -> sb.append('\b'); 'f' -> sb.append('\u000c')
                            'u' -> { if (i + 4 > s.length) throw JsonError("bad \\u"); sb.append(s.substring(i, i + 4).toIntOrNull(16)?.toChar() ?: throw JsonError("bad \\u")); i += 4 }
                            else -> throw JsonError("bad escape")
                        }
                    }
                    c < ' ' -> throw JsonError("control character in string")
                    else -> sb.append(c)
                }
            }
        }
        fun arr(depth: Int): List<Any?> {
            i++; val out = ArrayList<Any?>(); ws()
            if (i < s.length && s[i] == ']') { i++; return out }
            while (true) {
                ws(); out += value(depth + 1); ws()
                if (i >= s.length) throw JsonError("unterminated array")
                if (s[i] == ',') { i++; continue }
                if (s[i] == ']') { i++; return out }
                throw JsonError("expected , or ] at $i")
            }
        }
        fun obj(depth: Int): Map<String, Any?> {
            i++; val out = LinkedHashMap<String, Any?>(); ws()
            if (i < s.length && s[i] == '}') { i++; return out }
            while (true) {
                ws()
                if (i >= s.length || s[i] != '"') throw JsonError("expected a key at $i")
                val k = string(); ws()
                if (i >= s.length || s[i] != ':') throw JsonError("expected : at $i")
                i++; ws(); out[k] = value(depth + 1); ws()
                if (i >= s.length) throw JsonError("unterminated object")
                if (s[i] == ',') { i++; continue }
                if (s[i] == '}') { i++; return out }
                throw JsonError("expected , or } at $i")
            }
        }
    }
}
