// SmartBodyguard.asi — GTA V iOS Port (5* Port / Glue 5, ScriptHookV x64 ABI)
// Auto-spawns 2 bodyguards, infinite health/ammo, attacks player's enemies,
// never hits player, follows on foot, enters player's car as passenger.

#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cctype>
#include <type_traits>

struct Vec3 { float x, y, z; };

typedef void (*scriptRegister_t)(HMODULE, void(*)());
typedef void (*scriptWait_t)(DWORD);
typedef void (*nativeInit_t)(uint64_t);
typedef void (*nativePush64_t)(uint64_t);
typedef uint64_t* (*nativeCall_t)();
typedef int (*worldGetAllPeds_t)(int*, int);

static scriptRegister_t   g_scriptRegister  = nullptr;
static scriptWait_t       g_scriptWait      = nullptr;
static nativeInit_t       g_nativeInit      = nullptr;
static nativePush64_t     g_nativePush64    = nullptr;
static nativeCall_t       g_nativeCall      = nullptr;
static worldGetAllPeds_t  g_worldGetAllPeds = nullptr;
static HMODULE            g_module          = nullptr;

static uint64_t joaat(const char* s) {
    uint32_t h = 0;
    while (*s) {
        uint8_t c = (uint8_t)tolower((unsigned char)*s++);
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

template <typename T>
static inline void pushArg(T v) {
    uint64_t slot = 0;
    std::memcpy(&slot, &v, sizeof(T));
    g_nativePush64(slot);
}

template <typename R, typename... Args>
static R invoke(uint64_t hash, Args... args) {
    g_nativeInit(hash);
    (pushArg(args), ...);
    uint64_t* res = g_nativeCall();
    if (!res) return R{};
    if constexpr (std::is_same_v<R, void>) {
        return;
    } else if constexpr (std::is_same_v<R, bool>) {
        return (*(uint32_t*)&res[0]) != 0;
    } else if constexpr (std::is_same_v<R, float>) {
        return *(float*)&res[0];
    } else if constexpr (std::is_same_v<R, Vec3>) {
        return Vec3{ *(float*)&res[0], *(float*)&res[1], *(float*)&res[2] };
    } else {
        return (R)res[0];
    }
}

static bool initHook() {
    g_module = GetModuleHandleA("ScriptHookV.dll");
    if (!g_module) g_module = GetModuleHandleA(nullptr);

    g_scriptRegister  = (scriptRegister_t)GetProcAddress(g_module, "scriptRegister");
    g_scriptWait      = (scriptWait_t)GetProcAddress(g_module, "scriptWait");
    g_nativeInit      = (nativeInit_t)GetProcAddress(g_module, "nativeInit");
    g_nativePush64    = (nativePush64_t)GetProcAddress(g_module, "nativePush64");
    g_nativeCall      = (nativeCall_t)GetProcAddress(g_module, "nativeCall");
    g_worldGetAllPeds = (worldGetAllPeds_t)GetProcAddress(g_module, "worldGetAllPeds");

    return g_scriptRegister && g_scriptWait && g_nativeInit && g_nativePush64 && g_nativeCall;
}

static float dist3(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx*dx + dy*dy + dz*dz);
}

static const int MAX_GUARDS = 2;
static int g_guards[MAX_GUARDS] = {0, 0};
static uint64_t g_modelHash = 0;
static int g_lastSlowTick = 0;
static int g_lastSpawnTick = 0;

static bool isGuard(int ped) {
    for (int i = 0; i < MAX_GUARDS; ++i)
        if (g_guards[i] == ped && ped != 0) return true;
    return false;
}

static int findFreeSeat(int veh) {
    const int seats[3] = {0, 1, 2}; // front passenger, rear left, rear right
    for (int s : seats) {
        if (invoke<bool>(joaat("IS_VEHICLE_SEAT_FREE"), veh, s, false))
            return s;
    }
    return -1;
}

static void setupGuard(int bg, int player) {
    invoke<void>(joaat("SET_PED_MAX_HEALTH"), bg, 10000);
    invoke<void>(joaat("SET_ENTITY_HEALTH"), bg, 10000, 0);
    invoke<void>(joaat("SET_PED_ARMOUR"), bg, 500);
    invoke<void>(joaat("SET_ENTITY_INVINCIBLE"), bg, true);
    invoke<void>(joaat("SET_ENTITY_PROOFS"), bg, true, true, true, false, true, true, true, true);

    // Never attack player or fellow bodyguards
    invoke<void>(joaat("SET_CAN_ATTACK_FRIENDLY"), bg, false, false);
    uint64_t playerRel = invoke<uint64_t>(joaat("GET_PED_RELATIONSHIP_GROUP_HASH"), player);
    if (playerRel != 0)
        invoke<void>(joaat("SET_PED_RELATIONSHIP_GROUP_HASH"), bg, playerRel);

    // Follow player in group
    int group = invoke<int>(joaat("GET_PLAYER_GROUP"), 0);
    invoke<void>(joaat("SET_PED_AS_GROUP_MEMBER"), bg, group);
    invoke<void>(joaat("SET_PED_NEVER_LEAVES_GROUP"), bg, true);
    invoke<void>(joaat("SET_GROUP_SEPARATION_RANGE"), group, 500.0f);

    // Combat brain
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 46, true); // AlwaysFight
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 5, true);  // Armed when unarmed
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 1, true);  // CanUseVehicles
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 2, true);  // Drive-by
    invoke<void>(joaat("SET_PED_COMBAT_ABILITY"), bg, 2);           // Professional
    invoke<void>(joaat("SET_PED_ACCURACY"), bg, 100);
    invoke<void>(joaat("SET_PED_FLEE_ATTRIBUTES"), bg, 0, false);
    invoke<void>(joaat("SET_PED_SUFFERS_CRITICAL_HITS"), bg, false);
    invoke<void>(joaat("SET_PED_DIES_WHEN_INJURED"), bg, false);
    invoke<void>(joaat("SET_PED_STAY_IN_VEHICLE_WHEN_JACKED"), bg, true);
    invoke<void>(joaat("SET_PED_CAN_BE_DRAGGED_OUT"), bg, false);
    invoke<void>(joaat("SET_BLOCKING_OF_NON_TEMPORARY_EVENTS"), bg, false);

    // Weapons + infinite ammo
    invoke<void>(joaat("GIVE_WEAPON_TO_PED"), bg, joaat("WEAPON_CARBINE_RIFLE"), 9999, false, true);
    invoke<void>(joaat("GIVE_WEAPON_TO_PED"), bg, joaat("WEAPON_PISTOL"), 9999, false, false);
    invoke<void>(joaat("SET_PED_INFINITE_AMMO_CLIP"), bg, true);
    invoke<void>(joaat("SET_PED_INFINITE_AMMO"), bg, true);
}

static int spawnGuard(int player, int slot) {
    int veh = invoke<int>(joaat("GET_VEHICLE_PED_IS_IN"), player, false);
    int bg = 0;

    if (veh != 0) {
        int seat = findFreeSeat(veh);
        if (seat != -1) {
            bg = invoke<int>(joaat("CREATE_PED_INSIDE_VEHICLE"), veh, 4, g_modelHash, seat, false, true);
        }
    }

    if (bg == 0) {
        Vec3 pos = invoke<Vec3>(joaat("GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS"),
            player, (slot == 0 ? 1.5f : -1.5f), -1.5f, 0.0f);
        float heading = invoke<float>(joaat("GET_ENTITY_HEADING"), player);
        bg = invoke<int>(joaat("CREATE_PED"), 4, g_modelHash, pos.x, pos.y, pos.z, heading, false, true);
    }

    if (bg != 0) {
        setupGuard(bg, player);
        g_guards[slot] = bg;
    }
    return bg;
}

static void ScriptLoop() {
    g_modelHash = joaat("s_m_y_blackops_01");
    invoke<void>(joaat("REQUEST_MODEL"), g_modelHash);
    for (int i = 0; i < 100 && !invoke<bool>(joaat("HAS_MODEL_LOADED"), g_modelHash); ++i)
        g_scriptWait(10);

    int player = 0;
    while (true) {
        player = invoke<int>(joaat("PLAYER_PED_ID"));
        if (player != 0 && invoke<bool>(joaat("DOES_ENTITY_EXIST"), player)) break;
        g_scriptWait(100);
    }

    bool prevF9 = false, prevF10 = false;

    while (true) {
        int now = invoke<int>(joaat("GET_GAME_TIMER"));

        // Optional keyboard toggle (not required on touch screen)
        bool f9  = (GetAsyncKeyState(VK_F9)  & 0x8000) != 0;
        bool f10 = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
        if (f9 && !prevF9) {
            for (int i = 0; i < MAX_GUARDS; ++i) {
                if (!invoke<bool>(joaat("DOES_ENTITY_EXIST"), g_guards[i]))
                    spawnGuard(player, i);
            }
        }
        if (f10 && !prevF10) {
            for (int i = 0; i < MAX_GUARDS; ++i) {
                int bg = g_guards[i];
                if (bg != 0 && invoke<bool>(joaat("DOES_ENTITY_EXIST"), bg)) {
                    invoke<void>(joaat("SET_ENTITY_AS_MISSION_ENTITY"), bg, true, true);
                    invoke<void>(joaat("DELETE_PED"), &bg);
                }
                g_guards[i] = 0;
            }
        }
        prevF9 = f9; prevF10 = f10;

        if (now - g_lastSlowTick >= 250) {
            g_lastSlowTick = now;
            bool playerInVeh = invoke<bool>(joaat("IS_PED_IN_ANY_VEHICLE"), player, false);
            int pVeh = invoke<int>(joaat("GET_VEHICLE_PED_IS_IN"), player, false);
            Vec3 pPos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), player, true);
            int group = invoke<int>(joaat("GET_PLAYER_GROUP"), 0);

            // Auto-spawn / respawn guards
            for (int i = 0; i < MAX_GUARDS; ++i) {
                int bg = g_guards[i];
                bool alive = bg != 0
                    && invoke<bool>(joaat("DOES_ENTITY_EXIST"), bg)
                    && !invoke<bool>(joaat("IS_PED_DEAD_OR_DYING"), bg, true);

                if (!alive) {
                    if (now - g_lastSpawnTick >= 2000) {
                        g_lastSpawnTick = now;
                        spawnGuard(player, i);
                    }
                    continue;
                }

                // Infinite health / invincibility refresh
                invoke<void>(joaat("SET_ENTITY_HEALTH"), bg, 10000, 0);
                invoke<void>(joaat("SET_ENTITY_INVINCIBLE"), bg, true);

                Vec3 bPos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), bg, true);
                float dPlayer = dist3(bPos, pPos);

                // Follow group
                invoke<void>(joaat("SET_PED_AS_GROUP_MEMBER"), bg, group);

                // Car riding logic
                if (playerInVeh && pVeh != 0) {
                    bool bgInVeh = invoke<bool>(joaat("IS_PED_IN_ANY_VEHICLE"), bg, false);
                    if (!bgInVeh) {
                        if (dPlayer < 90.0f) {
                            // seat -2 = any passenger seat
                            invoke<void>(joaat("TASK_ENTER_VEHICLE"), bg, pVeh, -1, -2, 2.0f, 1, 0);
                        }
                    } else {
                        invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 3, false);
                    }
                } else {
                    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 3, true);
                    bool bgInVeh = invoke<bool>(joaat("IS_PED_IN_ANY_VEHICLE"), bg, false);
                    if (bgInVeh && dPlayer > 25.0f) {
                        int bVeh = invoke<int>(joaat("GET_VEHICLE_PED_IS_IN"), bg, false);
                        if (bVeh != 0)
                            invoke<void>(joaat("TASK_LEAVE_VEHICLE"), bg, bVeh, 0);
                    }
                }

                // Attack enemies only (never player / other guards)
                if (g_worldGetAllPeds) {
                    int peds[128];
                    int count = g_worldGetAllPeds(peds, 128);
                    for (int k = 0; k < count; ++k) {
                        int p = peds[k];
                        if (p == 0 || p == player || p == bg || isGuard(p)) continue;
                        if (invoke<bool>(joaat("IS_PED_DEAD_OR_DYING"), p, true)) continue;

                        Vec3 ePos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), p, true);
                        if (dist3(ePos, pPos) > 60.0f) continue;

                        int rel = invoke<int>(joaat("GET_RELATIONSHIP_BETWEEN_PEDS"), p, player);
                        bool hostile =
                            rel >= 4 ||
                            invoke<bool>(joaat("IS_PED_IN_COMBAT"), p, player) ||
                            invoke<bool>(joaat("IS_PED_IN_COMBAT"), p, bg) ||
                            invoke<bool>(joaat("HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY"), player, p, true);

                        if (hostile && !invoke<bool>(joaat("IS_PED_IN_COMBAT"), bg, p)) {
                            invoke<void>(joaat("TASK_COMBAT_PED"), bg, p, 0, 16);
                        }
                    }
                }
            }
        }

        g_scriptWait(0);
    }
}

extern "C" __declspec(dllexport) void ScriptMain() {
    if (!initHook()) return;
    g_scriptRegister(g_module, ScriptLoop);
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}
