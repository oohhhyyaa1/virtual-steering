// Telemetry plugin for Euro Truck Simulator 2 and American Truck Simulator, built on SCS Software's Telemetry SDK.
// Copy VirtualSteeringScs.dll into <game>\bin\win_x64\plugins. It only copies a few values into a small shared-memory
// block (telemetry/ScsShared.h) once per frame; it never blocks the game or talks to the network.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>

#include "scssdk_telemetry.h"
#include "eurotrucks2/scssdk_eut2.h"
#include "eurotrucks2/scssdk_telemetry_eut2.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"

#include "telemetry/ScsShared.h"

namespace {

HANDLE g_map = nullptr;
vs::scs::Shared* g_mem = nullptr;
vs::scs::Shared g_cur{};    // filled by channel callbacks, published at frame end
scs_log_t g_log = nullptr;

void say(scs_log_type_t t, const char* s) { if (g_log) g_log(t, s); }

SCSAPI_VOID storeFloat(const scs_string_t, const scs_u32_t, const scs_value_t* v, const scs_context_t ctx) {
    *static_cast<float*>(ctx) = v ? v->value_float.value : 0.f;
}
SCSAPI_VOID storeS32(const scs_string_t, const scs_u32_t, const scs_value_t* v, const scs_context_t ctx) {
    *static_cast<int32_t*>(ctx) = v ? v->value_s32.value : 0;
}
SCSAPI_VOID storeBool(const scs_string_t, const scs_u32_t, const scs_value_t* v, const scs_context_t ctx) {
    *static_cast<uint32_t*>(ctx) = v && v->value_bool.value ? 1u : 0u;
}
SCSAPI_VOID storeVec(const scs_string_t, const scs_u32_t, const scs_value_t* v, const scs_context_t ctx) {
    float* f = static_cast<float*>(ctx);
    f[0] = v ? v->value_fvector.x : 0.f; f[1] = v ? v->value_fvector.y : 0.f; f[2] = v ? v->value_fvector.z : 0.f;
}

SCSAPI_VOID onFrameEnd(const scs_event_t, const void*, const scs_context_t) {
    if (!g_mem) return;
    uint32_t s = g_mem->seq + 1;               // odd: writing
    g_mem->seq = s;
    MemoryBarrier();
    g_cur.seq = s;
    std::memcpy(g_mem, &g_cur, sizeof g_cur);
    MemoryBarrier();
    g_mem->seq = s + 1;                        // even: consistent
}
SCSAPI_VOID onPause(const scs_event_t e, const void*, const scs_context_t) {
    g_cur.running = e == SCS_TELEMETRY_EVENT_started ? 1u : 0u;
    onFrameEnd(e, nullptr, nullptr);
}
SCSAPI_VOID onConfig(const scs_event_t, const void* info, const scs_context_t) {
    auto* c = static_cast<const scs_telemetry_configuration_t*>(info);
    if (std::strcmp(c->id, SCS_TELEMETRY_CONFIG_truck) != 0) return;
    g_cur.rpmLimit = 0; g_cur.fuelCapL = 0;
    for (const scs_named_value_t* a = c->attributes; a->name; ++a) {
        if (a->value.type != SCS_VALUE_TYPE_float) continue;
        if (std::strcmp(a->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_rpm_limit) == 0) g_cur.rpmLimit = a->value.value_float.value;
        else if (std::strcmp(a->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity) == 0) g_cur.fuelCapL = a->value.value_float.value;
    }
}

void closeMap() {
    if (g_mem) { g_mem->running = 0; UnmapViewOfFile(g_mem); g_mem = nullptr; }
    if (g_map) { CloseHandle(g_map); g_map = nullptr; }
}

} // namespace

SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
    if (version != SCS_TELEMETRY_VERSION_1_00) return SCS_RESULT_unsupported;
    auto* p = static_cast<const scs_telemetry_init_params_v100_t*>(params);
    g_log = p->common.log;

    g_cur = {};
    g_cur.magic = vs::scs::kMagic;
    g_cur.version = vs::scs::kVersion;
    g_cur.game = std::strcmp(p->common.game_id, SCS_GAME_ID_ATS) == 0 ? 2u : 1u;

    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(vs::scs::Shared), vs::scs::kMapName);
    if (!g_map) { say(SCS_LOG_TYPE_error, "Virtual Steering: could not create shared memory"); g_log = nullptr; return SCS_RESULT_generic_error; }
    g_mem = static_cast<vs::scs::Shared*>(MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(vs::scs::Shared)));
    if (!g_mem) { closeMap(); g_log = nullptr; return SCS_RESULT_generic_error; }
    std::memcpy(g_mem, &g_cur, sizeof g_cur);

    bool ok = p->register_for_event(SCS_TELEMETRY_EVENT_frame_end, onFrameEnd, nullptr) == SCS_RESULT_ok &&
              p->register_for_event(SCS_TELEMETRY_EVENT_paused, onPause, nullptr) == SCS_RESULT_ok &&
              p->register_for_event(SCS_TELEMETRY_EVENT_started, onPause, nullptr) == SCS_RESULT_ok &&
              p->register_for_event(SCS_TELEMETRY_EVENT_configuration, onConfig, nullptr) == SCS_RESULT_ok;
    if (!ok) { closeMap(); say(SCS_LOG_TYPE_error, "Virtual Steering: could not register events"); g_log = nullptr; return SCS_RESULT_generic_error; }

    // Missing channels (older game versions) are simply left at zero.
    auto ch = [&](const char* name, scs_value_type_t t, scs_telemetry_channel_callback_t cb, void* field) {
        p->register_for_channel(name, SCS_U32_NIL, t, SCS_TELEMETRY_CHANNEL_FLAG_no_value, cb, field);
    };
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_speed, SCS_VALUE_TYPE_float, storeFloat, &g_cur.speedMps);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_engine_rpm, SCS_VALUE_TYPE_float, storeFloat, &g_cur.rpm);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_displayed_gear, SCS_VALUE_TYPE_s32, storeS32, &g_cur.gear);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_fuel, SCS_VALUE_TYPE_float, storeFloat, &g_cur.fuelL);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_water_temperature, SCS_VALUE_TYPE_float, storeFloat, &g_cur.waterTempC);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_oil_temperature, SCS_VALUE_TYPE_float, storeFloat, &g_cur.oilTempC);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_effective_throttle, SCS_VALUE_TYPE_float, storeFloat, &g_cur.throttle);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_effective_brake, SCS_VALUE_TYPE_float, storeFloat, &g_cur.brake);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_effective_steering, SCS_VALUE_TYPE_float, storeFloat, &g_cur.steer);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_local_linear_acceleration, SCS_VALUE_TYPE_fvector, storeVec, g_cur.accel);
    ch(SCS_TELEMETRY_TRUCK_CHANNEL_parking_brake, SCS_VALUE_TYPE_bool, storeBool, &g_cur.parkingBrake);

    say(SCS_LOG_TYPE_message, "Virtual Steering telemetry plugin loaded");
    return SCS_RESULT_ok;
}

SCSAPI_VOID scs_telemetry_shutdown(void) {
    closeMap();
    g_log = nullptr;
}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID) { return TRUE; }
