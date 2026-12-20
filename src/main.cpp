// SmartBodyguard.asi — GTA V iOS Port (5★ Port / Glue 5, ScriptHookV x64 ABI)
// Corrected control IDs: Y = 192 (INPUT_FRONTEND_RUP) and 204 (INPUT_FRONTEND_Y).
// D-Pad Up = 188, Down = 187, A = 191/201, B = 194/202.
// Controller Y opens/closes menu. Auto-spawns 2 bodyguards, infinite health/ammo,
// attacks hostile enemies only, follows player + rides as passenger in player's car.

#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <type_traits>

struct Vec3 { float x, y, z; };

typedef void (*scriptRegister_t)(HMODULE, void(*)());
typedef void (*scriptWait_t)(DWORD);
typedef void (*nativeInit_t)(uint64_t);
typedef void (*nativePush64_t)(uint64_t);
typedef uint64_t* (*nativeCall_t)();
typedef int (*worldGetAllPeds_t)(int*, int);

static HMODULE            g_self            = nullptr;
static bool               g_registered      = false;
static scriptRegister_t   g_scriptRegister  = nullptr;
static scriptWait_t       g_scriptWait      = nullptr;
static nativeInit_t       g_nativeInit      = nullptr;
static nativePush64_t     g_nativePush64    = nullptr;
static nativeCall_t       g_nativeCall      = nullptr;
static worldGetAllPeds_t  g_worldGetAllPeds = nullptr;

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

static inline void pushArg(uint64_t v) { g_nativePush64(v); }
static inline void pushArg(int32_t v)  { pushArg((uint64_t)(uint32_t)v); }
static inline void pushArg(uint32_t v) { pushArg((uint64_t)v); }
static inline void pushArg(bool v)     { pushArg((uint64_t)(v ? 1 : 0)); }
static inline void pushArg(float v) {
    uint64_t slot = 0;
    std::memcpy(&slot, &v, sizeof(float));
    pushArg(slot);
}
static inline void pushArg(const char* v) {
    pushArg((uint64_t)(uintptr_t)v);
}
static inline void pushArg(int* v) {
    pushArg((uint64_t)(uintptr_t)v);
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

static void notify(const char* msg) {
    invoke<void>(joaat("BEGIN_TEXT_COMMAND_THEFEED_POST"), "STRING");
    invoke<void>(joaat("ADD_TEXT_COMPONENT_SUBSTRING_PLAYER_NAME"), msg);
    invoke<int>(joaat("END_TEXT_COMMAND_THEFEED_POST_TICKER"), false, true);
}

typedef BOOL (WINAPI *EnumProcessModules_t)(HANDLE, HMODULE*, DWORD, LPDWORD);

static HMODULE findHookModule() {
    const char* names[] = {
        "ScriptHookV.dll", "scripthookv.dll", "ScriptHookV",
        "ScriptHookV.asi", "ScriptHookVDotNet.asi"
    };
    for (const char* n : names) {
        HMODULE m = GetModuleHandleA(n);
        if (m && GetProcAddress(m, "scriptRegister")) return m;
    }
    HMODULE mainMod = GetModuleHandleA(nullptr);
    if (mainMod && GetProcAddress(mainMod, "scriptRegister")) return mainMod;

    HMODULE psapi = LoadLibraryA("psapi.dll");
    if (psapi) {
        auto enumMods = (EnumProcessModules_t)GetProcAddress(psapi, "EnumProcessModules");
        if (enumMods) {
            HMODULE mods[512];
            DWORD needed = 0;
            if (enumMods(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
                DWORD count = needed / sizeof(HMODULE);
                if (count > 512) count = 512;
                for (DWORD i = 0; i < count; ++i) {
                    if (mods[i] && GetProcAddress(mods[i], "scriptRegister"))
                        return mods[i];
                }
            }
        }
    }
    return nullptr;
}

static bool initHook() {
    if (g_scriptRegister && g_nativeCall) return true;
    HMODULE hook = findHookModule();
    if (!hook) return false;

    g_scriptRegister  = (scriptRegister_t)GetProcAddress(hook, "scriptRegister");
    g_scriptWait      = (scriptWait_t)GetProcAddress(hook, "scriptWait");
    g_nativeInit      = (nativeInit_t)GetProcAddress(hook, "nativeInit");
    g_nativePush64    = (nativePush64_t)GetProcAddress(hook, "nativePush64");
    g_nativeCall      = (nativeCall_t)GetProcAddress(hook, "nativeCall");
    g_worldGetAllPeds = (worldGetAllPeds_t)GetProcAddress(hook, "worldGetAllPeds");

    return g_scriptRegister && g_scriptWait && g_nativeInit && g_nativePush64 && g_nativeCall;
}

static float dist3(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx*dx + dy*dy + dz*dz);
}

// Correct GTA V control IDs from authoritative list.
static const int CTRL_FRONTEND_RUP     = 192; // Xbox Y
static const int CTRL_FRONTEND_Y       = 204; // Frontend Y
static const int CTRL_FRONTEND_UP      = 188; // D-Pad Up
static const int CTRL_FRONTEND_DOWN    = 187; // D-Pad Down
static const int CTRL_FRONTEND_RDOWN   = 191; // A
static const int CTRL_FRONTEND_ACCEPT  = 201; // A (frontend)
static const int CTRL_FRONTEND_RRIGHT  = 194; // B
static const int CTRL_FRONTEND_CANCEL  = 202; // B (frontend)

static bool isControlJustPressed(int control) {
    // Check both player (0) and frontend (2) control groups, plus disabled variant.
    return invoke<bool>(joaat("IS_CONTROL_JUST_PRESSED"), 0, control)
        || invoke<bool>(joaat("IS_CONTROL_JUST_PRESSED"), 2, control)
        || invoke<bool>(joaat("IS_DISABLED_CONTROL_JUST_PRESSED"), 0, control)
        || invoke<bool>(joaat("IS_DISABLED_CONTROL_JUST_PRESSED"), 2, control);
}

static bool isYJustPressed() {
    return isControlJustPressed(CTRL_FRONTEND_RUP)
        || isControlJustPressed(CTRL_FRONTEND_Y);
}

static bool isDpadUpJustPressed() {
    return isControlJustPressed(CTRL_FRONTEND_UP);
}
static bool isDpadDownJustPressed() {
    return isControlJustPressed(CTRL_FRONTEND_DOWN);
}
static bool isAJustPressed() {
    return isControlJustPressed(CTRL_FRONTEND_RDOWN)
        || isControlJustPressed(CTRL_FRONTEND_ACCEPT);
}
static bool isBJustPressed() {
    return isControlJustPressed(CTRL_FRONTEND_RRIGHT)
        || isControlJustPressed(CTRL_FRONTEND_CANCEL);
}

static const int MAX_GUARDS = 2;
static int g_guards[MAX_GUARDS] = {0, 0};
static uint64_t g_modelHash = 0;
static int g_lastSlowTick = 0;
static int g_lastSpawnTick = 0;

static bool g_menuOpen = false;
static int  g_menuIndex = 0;
static bool g_autoRespawn = true;
static bool g_carPassenger = true;
static bool g_guardsInvincible = true;
static bool g_debugY = false;

static bool isGuard(int ped) {
    for (int i = 0; i < MAX_GUARDS; ++i)
        if (g_guards[i] == ped && ped != 0) return true;
    return false;
}

static int findFreeSeat(int veh) {
    const int seats[3] = {0, 1, 2};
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
    if (g_guardsInvincible) {
        invoke<void>(joaat("SET_ENTITY_INVINCIBLE"), bg, true);
        invoke<void>(joaat("SET_ENTITY_PROOFS"), bg, true, true, true, false, true, true, true, true);
    }

    invoke<void>(joaat("SET_CAN_ATTACK_FRIENDLY"), bg, false, false);
    uint64_t playerRel = invoke<uint64_t>(joaat("GET_PED_RELATIONSHIP_GROUP_HASH"), player);
    if (playerRel != 0)
        invoke<void>(joaat("SET_PED_RELATIONSHIP_GROUP_HASH"), bg, playerRel);

    int group = invoke<int>(joaat("GET_PLAYER_GROUP"), 0);
    invoke<void>(joaat("SET_PED_AS_GROUP_MEMBER"), bg, group);
    invoke<void>(joaat("SET_PED_NEVER_LEAVES_GROUP"), bg, true);
    invoke<void>(joaat("SET_GROUP_SEPARATION_RANGE"), group, 500.0f);

    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 46, true);
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 5, true);
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 1, true);
    invoke<void>(joaat("SET_PED_COMBAT_ATTRIBUTES"), bg, 2, true);
    invoke<void>(joaat("SET_PED_COMBAT_ABILITY"), bg, 2);
    invoke<void>(joaat("SET_PED_COMBAT_MOVEMENT"), bg, 2);
    invoke<void>(joaat("SET_PED_COMBAT_RANGE"), bg, 2);
    invoke<void>(joaat("SET_PED_SEEING_RANGE"), bg, 100.0f);
    invoke<void>(joaat("SET_PED_HEARING_RANGE"), bg, 100.0f);
    invoke<void>(joaat("SET_PED_ACCURACY"), bg, 100);
    invoke<void>(joaat("SET_PED_FLEE_ATTRIBUTES"), bg, 0, false);
    invoke<void>(joaat("SET_PED_SUFFERS_CRITICAL_HITS"), bg, false);
    invoke<void>(joaat("SET_PED_DIES_WHEN_INJURED"), bg, false);
    invoke<void>(joaat("SET_PED_STAY_IN_VEHICLE_WHEN_JACKED"), bg, true);
    invoke<void>(joaat("SET_PED_CAN_BE_DRAGGED_OUT"), bg, false);
    invoke<void>(joaat("SET_BLOCKING_OF_NON_TEMPORARY_EVENTS"), bg, false);

    uint64_t rifle = joaat("WEAPON_CARBINE_RIFLE");
    uint64_t pistol = joaat("WEAPON_PISTOL");
    invoke<void>(joaat("GIVE_WEAPON_TO_PED"), bg, rifle, 9999, false, true);
    invoke<void>(joaat("GIVE_WEAPON_TO_PED"), bg, pistol, 9999, false, false);
    invoke<void>(joaat("SET_PED_INFINITE_AMMO_CLIP"), bg, true);
    invoke<void>(joaat("SET_PED_INFINITE_AMMO"), bg, true, rifle);
    invoke<void>(joaat("SET_PED_INFINITE_AMMO"), bg, true, pistol);
    invoke<void>(joaat("SET_CURRENT_PED_WEAPON"), bg, rifle, true);
}

static int spawnGuard(int player, int slot) {
    int veh = invoke<int>(joaat("GET_VEHICLE_PED_IS_IN"), player, false);
    int bg = 0;

    if (veh != 0) {
        int seat = findFreeSeat(veh);
        if (seat != -1)
            bg = invoke<int>(joaat("CREATE_PED_INSIDE_VEHICLE"), veh, 4, g_modelHash, seat, false, true);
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

static void clearGuards() {
    for (int i = 0; i < MAX_GUARDS; ++i) {
        int bg = g_guards[i];
        if (bg != 0 && invoke<bool>(joaat("DOES_ENTITY_EXIST"), bg)) {
            invoke<void>(joaat("SET_ENTITY_AS_MISSION_ENTITY"), bg, true, true);
            invoke<void>(joaat("DELETE_PED"), &bg);
        }
        g_guards[i] = 0;
    }
}

static void drawText(const char* text, float x, float y, float scale,
                     int r, int g, int b, int a, bool center) {
    invoke<void>(joaat("SET_TEXT_FONT"), 0);
    invoke<void>(joaat("SET_TEXT_SCALE"), scale, scale);
    invoke<void>(joaat("SET_TEXT_COLOUR"), r, g, b, a);
    invoke<void>(joaat("SET_TEXT_DROP_SHADOW"));
    invoke<void>(joaat("SET_TEXT_CENTRE"), center);
    invoke<void>(joaat("BEGIN_TEXT_COMMAND_DISPLAY_TEXT"), "STRING");
    invoke<void>(joaat("ADD_TEXT_COMPONENT_SUBSTRING_PLAYER_NAME"), text);
    invoke<void>(joaat("END_TEXT_COMMAND_DISPLAY_TEXT"), x, y, 0);
}

static void drawMenu() {
    const float x = 0.82f;
    const float w = 0.28f;

    invoke<void>(joaat("DRAW_RECT"), x, 0.42f, w, 0.38f, 0, 0, 0, 180, false);
    invoke<void>(joaat("DRAW_RECT"), x, 0.25f, w, 0.05f, 20, 80, 160, 230, false);
    drawText("SMART BODYGUARD", x, 0.24f, 0.42f, 255, 255, 255, 255, true);

    char buf2[64], buf3[64], buf4[64];
    const char* labels[6];
    labels[0] = "Spawn Bodyguards";
    labels[1] = "Clear Bodyguards";
    std::snprintf(buf2, sizeof(buf2), "Auto-Respawn: %s", g_autoRespawn ? "ON" : "OFF");
    labels[2] = buf2;
    std::snprintf(buf3, sizeof(buf3), "Car Passenger: %s", g_carPassenger ? "ON" : "OFF");
    labels[3] = buf3;
    std::snprintf(buf4, sizeof(buf4), "Invincible: %s", g_guardsInvincible ? "ON" : "OFF");
    labels[4] = buf4;
    labels[5] = "Close Menu";

    for (int i = 0; i < 6; ++i) {
        float iy = 0.29f + i * 0.04f;
        if (i == g_menuIndex) {
            invoke<void>(joaat("DRAW_RECT"), x, iy + 0.015f, w - 0.02f, 0.035f, 255, 200, 0, 220, false);
            drawText(labels[i], x, iy, 0.34f, 0, 0, 0, 255, true);
        } else {
            drawText(labels[i], x, iy, 0.34f, 255, 255, 255, 255, true);
        }
    }

    drawText("Y: Close | A: Select | D-Pad: Move", x, 0.585f, 0.24f, 200, 200, 200, 255, true);
}

static void handleMenuInput(int player) {
    if (isDpadUpJustPressed()) {
        g_menuIndex = (g_menuIndex + 5) % 6;
    }
    if (isDpadDownJustPressed()) {
        g_menuIndex = (g_menuIndex + 1) % 6;
    }
    if (isBJustPressed()) {
        g_menuOpen = false;
        return;
    }
    if (isAJustPressed()) {
        switch (g_menuIndex) {
            case 0: {
                for (int i = 0; i < MAX_GUARDS; ++i) {
                    int bg = g_guards[i];
                    bool alive = bg != 0 &&
                        invoke<bool>(joaat("DOES_ENTITY_EXIST"), bg) &&
                        !invoke<bool>(joaat("IS_PED_DEAD_OR_DYING"), bg, true);
                    if (!alive) spawnGuard(player, i);
                }
                notify("Bodyguards Spawned");
                break;
            }
            case 1:
                clearGuards();
                g_autoRespawn = false;
                notify("Bodyguards Cleared");
                break;
            case 2:
                g_autoRespawn = !g_autoRespawn;
                break;
            case 3:
                g_carPassenger = !g_carPassenger;
                break;
            case 4:
                g_guardsInvincible = !g_guardsInvincible;
                break;
            case 5:
                g_menuOpen = false;
                break;
        }
    }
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

    notify("Smart Bodyguard Loaded (Y = Menu)");

    while (true) {
        int now = invoke<int>(joaat("GET_GAME_TIMER"));

        // Y toggle detection with debug flash
        if (isYJustPressed()) {
            g_menuOpen = !g_menuOpen;
            g_menuIndex = 0;
            g_debugY = true;
        } else {
            g_debugY = false;
        }

        // When menu is open, freeze player controls and draw every frame
        if (g_menuOpen) {
            invoke<void>(joaat("DISABLE_ALL_CONTROL_ACTIONS"), 0);
            handleMenuInput(player);
            drawMenu();
        }

        // Debug indicator for Y press (shows for one frame when detected)
        if (g_debugY) {
            drawText("Y PRESSED", 0.5f, 0.05f, 0.5f, 255, 255, 0, 255, true);
        }

        // Slow bodyguard logic every 250ms
        if (now - g_lastSlowTick >= 250) {
            g_lastSlowTick = now;
            bool playerInVeh = invoke<bool>(joaat("IS_PED_IN_ANY_VEHICLE"), player, false);
            int pVeh = invoke<int>(joaat("GET_VEHICLE_PED_IS_IN"), player, false);
            Vec3 pPos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), player, true);
            int group = invoke<int>(joaat("GET_PLAYER_GROUP"), 0);

            for (int i = 0; i < MAX_GUARDS; ++i) {
                int bg = g_guards[i];
                bool alive = bg != 0
                    && invoke<bool>(joaat("DOES_ENTITY_EXIST"), bg)
                    && !invoke<bool>(joaat("IS_PED_DEAD_OR_DYING"), bg, true);

                if (!alive) {
                    if (g_autoRespawn && now - g_lastSpawnTick >= 2000) {
                        g_lastSpawnTick = now;
                        spawnGuard(player, i);
                    }
                    continue;
                }

                if (g_guardsInvincible) {
                    invoke<void>(joaat("SET_ENTITY_HEALTH"), bg, 10000, 0);
                    invoke<void>(joaat("SET_ENTITY_INVINCIBLE"), bg, true);
                }

                Vec3 bPos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), bg, true);
                float dPlayer = dist3(bPos, pPos);

                invoke<void>(joaat("SET_PED_AS_GROUP_MEMBER"), bg, group);

                if (g_carPassenger && playerInVeh && pVeh != 0) {
                    bool bgInVeh = invoke<bool>(joaat("IS_PED_IN_ANY_VEHICLE"), bg, false);
                    if (!bgInVeh) {
                        if (dPlayer <= 25.0f) {
                            invoke<void>(joaat("TASK_ENTER_VEHICLE"), bg, pVeh, -1, -2, 2.0f, 1, 0);
                        } else if (dPlayer < 100.0f) {
                            int seat = findFreeSeat(pVeh);
                            if (seat != -1)
                                invoke<void>(joaat("SET_PED_INTO_VEHICLE"), bg, pVeh, seat);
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

                if (g_worldGetAllPeds) {
                    int peds[128];
                    int count = g_worldGetAllPeds(peds, 128);
                    for (int k = 0; k < count; ++k) {
                        int p = peds[k];
                        if (p == 0 || p == player || p == bg || isGuard(p)) continue;
                        if (invoke<bool>(joaat("IS_PED_DEAD_OR_DYING"), p, true)) continue;

                        Vec3 ePos = invoke<Vec3>(joaat("GET_ENTITY_COORDS"), p, true);
                        float dEnemy = dist3(ePos, pPos);
                        if (dEnemy > 60.0f) continue;

                        int rel = invoke<int>(joaat("GET_RELATIONSHIP_BETWEEN_PEDS"), p, player);
                        bool hostile =
                            rel >= 4 ||
                            invoke<bool>(joaat("IS_PED_IN_COMBAT"), p, player) ||
                            invoke<bool>(joaat("IS_PED_IN_COMBAT"), p, bg) ||
                            (invoke<bool>(joaat("IS_PED_SHOOTING"), p) && dEnemy < 40.0f) ||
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
    if (!g_registered && initHook() && g_self) {
        g_registered = true;
        g_scriptRegister(g_self, ScriptLoop);
    }
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        g_self = hinst;
        if (!g_registered && initHook()) {
            g_registered = true;
            g_scriptRegister(hinst, ScriptLoop);
        }
    }
    return TRUE;
}
