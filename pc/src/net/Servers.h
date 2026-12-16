#pragma once
// Background listeners. Each run() loop polls running() every ~200 ms, so stop() needs no extra wake-up.
#include "net/Net.h"

namespace vs {

// Wi-Fi: one packet per UDP datagram on port 28777.
class UdpServer : public Worker { protected: void run() override; };

// USB: TCP on 127.0.0.1:28777, reached from the phone through `adb reverse`.
class TcpServer : public Worker { protected: void run() override; };

// Bluetooth: RFCOMM server advertised as Serial Port Profile.
class BtServer : public Worker { protected: void run() override; };

// Answers "VS_DISCOVER" broadcasts on port 28778 so the phone can find this PC.
class Discovery : public Worker { protected: void run() override; };

// Keeps `adb reverse tcp:28777 tcp:28777` set up for every USB-connected phone.
class AdbBridge : public Worker { protected: void run() override; };

} // namespace vs
