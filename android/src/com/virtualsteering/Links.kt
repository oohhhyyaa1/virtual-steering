package com.virtualsteering

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import java.io.OutputStream
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.Socket
import java.net.SocketTimeoutException
import java.util.UUID

/** A connection to the PC. connect() and send() run on background threads. */
interface Link {
    val label: String
    fun connect()
    fun send(packet: ByteArray)
    /** Reads bytes the PC sent back (rumble + lag echo). Blocks; returns 0 if nothing came for a while. Throws if the link died. */
    fun read(buf: ByteArray): Int
    fun close()
}

/** Wi-Fi: one UDP datagram per packet. A weak network may fail for a moment; only [GIVE_UP_MS] of it ends the link. */
class UdpLink(private val host: String) : Link {
    override val label = "Wi-Fi ($host)"
    @Volatile private var socket: DatagramSocket? = null
    @Volatile private var address: InetAddress? = null
    private var failingSince = 0L

    override fun connect() {
        address = InetAddress.getByName(host)
        socket = DatagramSocket().apply {
            soTimeout = 500
            // "Expedited" traffic: Wi-Fi sends it ahead of downloads and video. Networks that don't care ignore it.
            try { trafficClass = 0xB8 } catch (_: Exception) {}
        }
    }

    /** The PC got a new address (router restart, other network): keep playing there. */
    fun retarget(ip: String) { address = InetAddress.getByName(ip) }

    override fun send(packet: ByteArray) {
        val s = socket ?: return
        try {
            s.send(DatagramPacket(packet, packet.size, address ?: return, Protocol.DATA_PORT))
            failingSince = 0L
        } catch (e: java.io.IOException) {   // Wi-Fi roaming or reconnecting: the next packets may get through again
            if (s.isClosed) throw e
            val now = System.currentTimeMillis()
            if (failingSince == 0L) failingSince = now
            if (now - failingSince > GIVE_UP_MS) throw e
        }
    }

    override fun read(buf: ByteArray): Int {
        val s = socket ?: return 0
        return try {
            val p = DatagramPacket(buf, buf.size)
            s.receive(p)
            p.length
        } catch (_: SocketTimeoutException) { 0 }
        catch (e: java.io.IOException) { if (s.isClosed) throw e; Thread.sleep(50); 0 }
    }

    private companion object { const val GIVE_UP_MS = 10_000L }

    override fun close() { socket?.close() }
}

/** Stream links (USB through adb reverse, Bluetooth RFCOMM) write packets back-to-back. */
abstract class StreamLink : Link {
    protected var out: OutputStream? = null
    protected var input: java.io.InputStream? = null
    override fun read(buf: ByteArray): Int {
        val n = input?.read(buf) ?: throw java.io.IOException("not connected")
        if (n < 0) throw java.io.IOException("PC closed the link")
        return n
    }
    override fun send(packet: ByteArray) {
        out?.write(packet) ?: throw java.io.IOException("not connected")
    }
}

/** USB cable: the PC runs `adb reverse tcp:28777 tcp:28777`, so localhost reaches the PC. */
class UsbLink : StreamLink() {
    override val label = "USB cable"
    private var socket: Socket? = null

    override fun connect() {
        val s = Socket()
        try {
            s.connect(InetSocketAddress("127.0.0.1", Protocol.DATA_PORT), 2000)
        } catch (e: Exception) {
            s.close()
            throw java.io.IOException("PC not reachable over USB. Is the cable plugged in, USB debugging on and the PC app running?")
        }
        s.tcpNoDelay = true
        socket = s
        out = s.getOutputStream()
        input = s.getInputStream()
    }

    override fun close() { socket?.close() }
}

class BluetoothLink(private val device: BluetoothDevice, name: String) : StreamLink() {
    override val label = "Bluetooth ($name)"
    private var socket: BluetoothSocket? = null

    @SuppressLint("MissingPermission")  // checked by MainActivity before creating this link
    override fun connect() {
        val s = device.createRfcommSocketToServiceRecord(UUID.fromString(Protocol.SPP_UUID))
        try {
            s.connect()
        } catch (e: Exception) {
            s.close()
            throw java.io.IOException("Bluetooth connect failed. Is the PC app running and the phone paired with the PC?")
        }
        socket = s
        out = s.outputStream
        input = s.inputStream
    }

    override fun close() { socket?.close() }
}

/** Finds PCs running the app on the local network. Returns (ip, hostname) pairs. */
object Discovery {
    /**
     * Many home routers drop broadcasts to 255.255.255.255, so besides that we also send to the network's own
     * broadcast address (e.g. 192.168.0.255) and ask every address on the local /24 directly. 254 tiny packets
     * take a few milliseconds and work even where broadcasts are filtered.
     */
    private fun targets(): List<InetAddress> {
        val out = mutableListOf(InetAddress.getByName("255.255.255.255"))
        try {
            for (nif in java.net.NetworkInterface.getNetworkInterfaces()) {
                if (!nif.isUp || nif.isLoopback) continue
                for (ia in nif.interfaceAddresses) {
                    val a = ia.address as? java.net.Inet4Address ?: continue
                    ia.broadcast?.let { out += it }
                    if (ia.networkPrefixLength in 24..30) {
                        val b = a.address
                        for (host in 1..254) {
                            val ip = byteArrayOf(b[0], b[1], b[2], host.toByte())
                            if (!ip.contentEquals(b)) out += InetAddress.getByAddress(ip)
                        }
                    }
                }
            }
        } catch (_: Exception) {
        }
        return out.distinct()
    }

    fun search(timeoutMs: Int = 1500): List<Pair<String, String>> {
        val found = LinkedHashMap<String, String>()
        val to = targets()
        DatagramSocket().use { s ->
            s.broadcast = true
            s.soTimeout = 300
            val msg = "VS_DISCOVER".toByteArray()
            val deadline = System.currentTimeMillis() + timeoutMs
            var nextSend = 0L
            val buf = ByteArray(256)
            while (System.currentTimeMillis() < deadline) {
                if (System.currentTimeMillis() >= nextSend) {
                    for (t in to) try { s.send(DatagramPacket(msg, msg.size, t, Protocol.DISCOVERY_PORT)) } catch (_: Exception) {}
                    nextSend = System.currentTimeMillis() + 700
                }
                try {
                    val p = DatagramPacket(buf, buf.size)
                    s.receive(p)
                    val text = String(p.data, 0, p.length)
                    if (text.startsWith("VS_HERE|")) found[p.address.hostAddress ?: continue] = text.substringAfter('|')
                } catch (_: SocketTimeoutException) {
                }
            }
        }
        return found.map { it.key to it.value }
    }
}
