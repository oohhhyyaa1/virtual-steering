#include "net/Servers.h"
#include "net/Session.h"

#include <winsock2.h>
#include <ws2bth.h>

namespace vs {

namespace {
// Serial Port Profile UUID 00001101-0000-1000-8000-00805F9B34FB, what the phone connects to.
GUID kSpp = {0x00001101, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}};
wchar_t kServiceName[] = L"Virtual Steering";
} // namespace

void BtServer::run() {
    SOCKET ls = socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM);
    if (ls == INVALID_SOCKET) {
        setStatus("No Bluetooth adapter (or Bluetooth is off)", false);
        return;
    }
    SOCKADDR_BTH sa{};
    sa.addressFamily = AF_BTH;
    sa.port = BT_PORT_ANY;
    int saLen = sizeof sa;
    if (bind(ls, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr*>(&sa), &saLen) != 0 || listen(ls, 1) != 0) {
        setStatus("Bluetooth is off", false);
        closesocket(ls);
        return;
    }

    CSADDR_INFO csa{};
    csa.LocalAddr.lpSockaddr = reinterpret_cast<sockaddr*>(&sa);
    csa.LocalAddr.iSockaddrLength = sizeof sa;
    csa.iSocketType = SOCK_STREAM;
    csa.iProtocol = BTHPROTO_RFCOMM;
    WSAQUERYSETW qs{};
    qs.dwSize = sizeof qs;
    qs.lpszServiceInstanceName = kServiceName;
    qs.lpServiceClassId = &kSpp;
    qs.dwNameSpace = NS_BTH;
    qs.dwNumberOfCsAddrs = 1;
    qs.lpcsaBuffer = &csa;
    if (WSASetServiceW(&qs, RNRSERVICE_REGISTER, 0) != 0) {
        setStatus("Could not advertise Bluetooth service", false);
        closesocket(ls);
        return;
    }

    while (running()) {
        setStatus("Waiting for paired phone", true);
        if (waitReadable(ls, 200) <= 0) continue;
        SOCKET c = accept(ls, nullptr, nullptr);
        if (c == INVALID_SOCKET) continue;
        setNonBlocking(c);
        setStatus("Phone connected over Bluetooth", true);
        FrameSplitter dec;
        Session session(*hub_, *state_, Source::Bluetooth);
        std::vector<std::vector<uint8_t>> out;
        uint8_t buf[1024];
        bool dead = false;
        while (running() && !dead) {
            // A new connection waiting means the phone app restarted and this one is dead: switch to the new one.
            if (waitReadable(ls, 0) > 0) break;
            int r = waitReadable(c, 20);
            if (r < 0) break;
            if (r == 0) continue;
            int n = recv(c, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n <= 0) break;  // phone closed the link
            bool gotPacket = false;
            dec.feed(buf, n,
                [&](const Packet& p) { state_->submit(p, Source::Bluetooth, "Bluetooth"); gotPacket = true; },
                [&](const v2::Message& m) { session.onMessage(m); });
            if (!gotPacket) continue;
            // Reply right after a packet arrives, so the echoed seq is fresh and the phone can time the round trip.
            out.clear();
            session.outgoing(out);
            if (out.empty()) continue;
            // One write per round: each write is a separate RFCOMM frame on the radio.
            std::vector<uint8_t> all;
            for (auto& f : out) all.insert(all.end(), f.begin(), f.end());
            if (!trySend(c, all.data(), static_cast<int>(all.size()))) dead = true;
        }
        session.reset();
        closesocket(c);
    }
    WSASetServiceW(&qs, RNRSERVICE_DELETE, 0);
    closesocket(ls);
}

} // namespace vs
