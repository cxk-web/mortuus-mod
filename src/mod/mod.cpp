// MortuusMod — external overlay window + IL2CPP feature set (stage 1 core).
// UI: dark glass, accent #7C5CFF, rounded corners, 132px sidebar, 6 tabs.
// INSERT toggles menu, END unloads and restores every touched static.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include <string>

#include "../probe/il2cpp_api.h"
#include "i18n_cards.h"

// ------------------------------------------------------------------ log
static CRITICAL_SECTION g_logcs;
static FILE* g_log = nullptr;
static char g_logPath[MAX_PATH];

static void LogInit(const char* path) {
    lstrcpynA(g_logPath, path, MAX_PATH);
    InitializeCriticalSection(&g_logcs);
    g_log = fopen(path, "w");
}
static void L(const char* fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logcs);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logcs);
}

// ------------------------------------------------------------------ il2cpp binding
Il2CppApi g_api{};
typedef uintptr_t(__cdecl* FnGcHandleNew)(Il2CppObject*, bool);
typedef Il2CppObject*(__cdecl* FnGcHandleGet)(uintptr_t);
typedef void(__cdecl* FnGcHandleFree)(uintptr_t);
static FnGcHandleNew  g_gcNew  = nullptr;
static FnGcHandleGet  g_gcGet  = nullptr;
static FnGcHandleFree g_gcFree = nullptr;
static int g_bindMissing = 0;
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)(void*)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("bind missing: il2cpp_" #n); g_bindMissing++; } } while (0)

bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(image_get_name); BIND(image_get_class_count); BIND(image_get_class);
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_get_parent);
    BIND(class_get_image); BIND(class_get_flags); BIND(class_instance_size);
    BIND(class_get_fields); BIND(class_get_methods);
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(class_is_valuetype); BIND(class_is_enum); BIND(class_from_name);
    BIND(object_get_class); BIND(field_get_offset); BIND(field_get_name);
    BIND(field_get_type); BIND(field_get_flags); BIND(method_get_name);
    BIND(method_get_param_count); BIND(method_get_param); BIND(method_get_return_type);
    BIND(method_get_flags); BIND(method_is_instance);
    BIND(type_get_name); BIND(type_get_type); BIND(class_from_il2cpp_type);
    BIND(thread_attach); BIND(object_new); BIND(runtime_class_init);
    BIND(runtime_invoke); BIND(string_new); BIND(string_length); BIND(string_chars);
    BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(field_get_value); BIND(field_set_value);
    BIND(array_length); BIND(class_get_type); BIND(type_get_object);
    BindFn(g_gcNew,  "il2cpp_gchandle_new");
    BindFn(g_gcGet,  "il2cpp_gchandle_get_target");
    BindFn(g_gcFree, "il2cpp_gchandle_free");
    return g_bindMissing == 0;
}

static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}
static FieldInfo* FindField(Il2CppClass* k, const char* name) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (FieldInfo* f = g_api.class_get_field_from_name(c, name)) return f;
    return nullptr;
}
static bool IsSubclassOf(Il2CppClass* c, Il2CppClass* base) {
    if (!c || !base || !g_api.class_get_parent) return false;
    for (int guard = 0; c && guard < 32; ++guard, c = g_api.class_get_parent(c)) {
        if (c == base) return true;
    }
    return false;
}
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}

// ------------------------------------------------------------------ math
struct V3 { float x, y, z; };
static V3 V3Sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static float V3Len(V3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static V3 V3Add(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 V3Mul(V3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }

// Main-thread guard: IL2CPP runtime_invoke / FindAll must only run on Unity's main thread.
// Before the first hooked Update, the id is 0 and early calls are allowed.
static volatile LONG g_gameMainThreadId = 0;
static bool IsGameMainThread() {
    LONG id = g_gameMainThreadId;
    return id == 0 || (LONG)GetCurrentThreadId() == id;
}

// ------------------------------------------------------------------ resolved game types
struct Game {
    Il2CppClass* cZombie = nullptr;   // bvz (base of every zombie)
    Il2CppClass* cStats = nullptr;    // Game.Shared.EnemyStats
    Il2CppClass* cCamera = nullptr;
    Il2CppClass* cWaves = nullptr;
    Il2CppClass* cRogue = nullptr;
    const MethodInfo* mRogueList = nullptr;       // DungeonRoguelike.uou() -> IReadOnlyList<bvb>
    const MethodInfo* mRoguePick = nullptr;       // DungeonRoguelike.uqd(int) -> void
    const MethodInfo* mRogueApplyStats = nullptr; // DungeonRoguelike.upi() -> void
    Il2CppClass* cDev = nullptr;      // Brutalist.Dungeon.DevCheats
    Il2CppClass* cGun = nullptr;      // Brutalist.Guns.GunDebug
    Il2CppClass* cScore = nullptr;    // scoring config (bnl)
    Il2CppClass* cPool = nullptr;     // bve: built-in roguelike card pool (static)
    Il2CppClass* cBmt = nullptr;      // buw: element status controller
    Il2CppClass* cBjw = nullptr;      // brz: weapon upgrades + element proc chance (ssu)
    Il2CppClass* cMeleeUpg = nullptr; // bsd: melee upgrades (static)
    Il2CppClass* cPerks = nullptr;    // btd: perk machines + player stat applicator (static)
    Il2CppClass* cOpticsCat = nullptr;   // xs: optic catalog (bkhd : xq[])
    Il2CppClass* cPlayerOptic = nullptr; // Brutalist.Guns.PlayerOptic
    Il2CppClass* cBoj = nullptr;      // bwl: elite enemy (vlz, RoundEnemyKind)
    Il2CppClass* cBni = nullptr;        // bni: heavy boss enemy
    Il2CppClass* cBvy = nullptr;        // bvy: Drone elite
    Il2CppClass* cBwk = nullptr;        // bwk: Ram elite
    Il2CppClass* cBwl = nullptr;        // bwl: Sentry elite
    Il2CppClass* cBwm = nullptr;        // bwm: elite subclass
    Il2CppClass* cBwn = nullptr;        // bwn: elite subclass
    Il2CppClass* cBwo = nullptr;        // bwo: elite subclass
    Il2CppClass* cBnh = nullptr;        // bnh: ammo pickup manager
    Il2CppClass* cBmq = nullptr;        // bmq: zombie buff/power-up drop manager
    Il2CppClass* cCq = nullptr;         // cq: demo round limit / end-of-demo controller
    Il2CppClass* cBz = nullptr;         // bz: player character motor controller
    Il2CppClass* cGate = nullptr;       // Brutalist.Dungeon.DungeonGate
    Il2CppClass* cFh = nullptr;         // xl: player gun inventory / equip manager
    Il2CppClass* cZk = nullptr;         // zk: custom/modded gun builder & bllx map
    Il2CppClass* cYt = nullptr;         // yt: custom/modded gun local catalog (All/kdn)
    Il2CppClass* cModSync = nullptr;    // Brutalist.Modding.ModdedSync (bfha)
    FieldInfo*   fZkMap = nullptr;      // zk.bllx : Dictionary<xx, string>
    FieldInfo*   fModSyncGuns = nullptr;// ModdedSync.bfha : List<CustomGun>
    const MethodInfo* mZkMount = nullptr; // zk.kij(xl, CustomGun, bool) -> xx
    const MethodInfo* mYtAll = nullptr;   // yt.All() -> List<CustomGun>
    const MethodInfo* mYtGet = nullptr;   // yt.kdn(string id) -> CustomGun
    Il2CppClass* cCamRig = nullptr;     // ProceduralGuns cbf: camera recoil rig
    Il2CppClass* cPhysics = nullptr;    // UnityEngine.Physics
    Il2CppClass* cCollider = nullptr;   // UnityEngine.Collider
    Il2CppClass* cRenderer = nullptr;   // UnityEngine.Renderer
    const MethodInfo* mColliderBounds = nullptr; // Collider.get_bounds() -> Bounds
    const MethodInfo* mRendererBounds = nullptr; // Renderer.get_bounds() -> Bounds
    const MethodInfo* mCardCanTake = nullptr;     // bve.uum(bvb) -> bool (true = eligible to take!)
    const MethodInfo* mCardFind = nullptr;        // bve.ush(string id) -> bvb
    const MethodInfo* mCardStacks = nullptr;      // bve.Stacks(string id) -> int
    const MethodInfo* mCardTotalOwned = nullptr;  // bve.uuw() -> int (total owned stacks)
    const MethodInfo* mCardUnlockElem = nullptr;  // bve.uuo(DungeonElement) -> void
    const MethodInfo* mCardAddCandy = nullptr;    // bve.uuy(CandyStat) -> void
    const MethodInfo* mCardAddBoost = nullptr;    // bve.uvc(BoostStat) -> void
    const MethodInfo* mCardGive = nullptr;        // bve.uuv(string id) -> void (official grant)
    const MethodInfo* mWpnUpgApply = nullptr;     // brz.ssz(string id, bool free) -> bool
    const MethodInfo* mWpnUpgCurIdx = nullptr;    // brz.ssn() -> int
    const MethodInfo* mWpnUpgStacks = nullptr;    // brz.Stacks(int idx, string id) -> int
    const MethodInfo* mMeleeUpgApply = nullptr;   // bsd.suk(string id, bool free) -> bool
    const MethodInfo* mPerkGive = nullptr;        // btd.tgm(int id) -> void
    const MethodInfo* mPerkHas = nullptr;         // btd.tgg(int id) -> bool
    const MethodInfo* mPerkName = nullptr;        // btd.tgl(int id) -> string
    const MethodInfo* mOpticEquip = nullptr;      // PlayerOptic.Equip(string id, bool announce, bool dropOld)
    Il2CppClass* cGunState = nullptr;   // ProceduralGuns.ccb: live magazine / reserve
    Il2CppClass* cObj = nullptr;      // UnityEngine.Object
    Il2CppClass* cComp = nullptr;     // UnityEngine.Component
    Il2CppClass* cGameObject = nullptr; // UnityEngine.GameObject
    Il2CppClass* cTr = nullptr;       // UnityEngine.Transform
    Il2CppClass* cBlb = nullptr;      // pooled normal zombie subclass of bvz
    Il2CppClass* cPlayer = nullptr;   // blq
    Il2CppClass* cBvv = nullptr;      // player damageable (Game.Logic: cdv)
    Il2CppClass* cPower = nullptr;    // bnm: map power state & OnPowerOn event
    Il2CppClass* cNetPower = nullptr; // bbx: multiplayer power-on RPC
    Il2CppClass* cDowned = nullptr;   // bsk: player LifeState (Up/Downed/BledOut)
    FieldInfo*   fDownedInst = nullptr; // bsk.buvr static instance
    Il2CppClass* cScreen = nullptr;   // UnityEngine.Screen
    Il2CppClass* cCursor = nullptr;   // UnityEngine.Cursor
    int scrW = 0, scrH = 0;
    int shotThroughMask = 0;
    const MethodInfo* mFindAllByType = nullptr;
    const MethodInfo* mObjGetName = nullptr;     // UnityEngine.Object.get_name()
    const MethodInfo* mCamMain = nullptr;
    const MethodInfo* mW2S = nullptr;
    const MethodInfo* mCamW2C = nullptr;
    const MethodInfo* mCamProj = nullptr;
    const MethodInfo* mPixelW = nullptr;
    const MethodInfo* mPixelH = nullptr;
    const MethodInfo* mCamTargetTex = nullptr;   // Camera.get_targetTexture()
    const MethodInfo* mSetLockState = nullptr;   // Cursor.set_lockState(int)
    const MethodInfo* mSetCursorVis = nullptr;   // Cursor.set_visible(bool)
    const MethodInfo* mScoreSet = nullptr;       // bfi.nqb(int pts, int earned)
    const MethodInfo* mScoreEie = nullptr;       // bfi.eie(a) local points award
    const MethodInfo* mScoreNqf = nullptr;       // bfi.nqf(a) local points award
    const MethodInfo* mCardPtsMul = nullptr;     // bnb.rlk() -> float
    const MethodInfo* mZombieEye = nullptr;   // vnq() -> Vector3
    const MethodInfo* mZombieMaxHp = nullptr; // vne() -> float
    const MethodInfo* mZombieDie = nullptr;   // bvz.vnu() -> void
    const MethodInfo* mBnhDrop = nullptr;     // bnh.rph(a) -> void
    const MethodInfo* mBmqDrop = nullptr;     // bmq.reo(a) -> void (PowerUp buff drop)
    const MethodInfo* mGunXvm = nullptr;      // ccb.xvm() -> void (Fire)
    const MethodInfo* mGunXvn = nullptr;      // ccb.xvn(origin, dir, out hit) -> bool
    const MethodInfo* mLinecast4 = nullptr;   // Physics.Linecast(start, end, mask, QueryTriggerInteraction)
    const MethodInfo* mLinecast2 = nullptr;   // Physics.Linecast(start, end)
    const MethodInfo* mElemPki = nullptr;     // bjw.pki(a,b,c) -> float
    const MethodInfo* mEliteSfj = nullptr;    // boj.sfj(a,b,c,d) -> int
    const MethodInfo* mWaveLcy = nullptr;     // DungeonWaves.odl(a,b) -> int (total zombies)
    const MethodInfo* mWaveLct = nullptr;     // DungeonWaves.odg(a) -> float
    const MethodInfo* mWaveHp = nullptr;      // DungeonWaves.odm(a) -> float (zombie HP formula)
    const MethodInfo* mWaveRate = nullptr;    // DungeonWaves.odv(a) -> float (spawn interval)
    const MethodInfo* mWaveKillAll = nullptr; // DungeonWaves.KillAll() -> void
    const MethodInfo* mWaveBeginRound = nullptr; // DungeonWaves.BeginRound(int r) -> void
    Il2CppClass* cBub = nullptr;              // bub: normal zombie swarm pool
    const MethodInfo* mBubSpawn = nullptr;    // bub.Spawn(10 args) -> int
    const MethodInfo* mBwlSpawnQ = nullptr;   // bwl.Spawn(7 args, Quaternion) -> bwl
    const MethodInfo* mBwlSpawnY = nullptr;   // bwl.Spawn(7 args, float yaw) -> bwl
    const MethodInfo* mBwlCourier = nullptr;  // bwl.vlg(waves, pos, yaw, round) -> bwl
    const MethodInfo* mBvlSpawn = nullptr;    // bvl.uyn(waves, pos, dir, round) -> bvl
    const MethodInfo* mBvlBossCnt = nullptr;  // bvl.uzn(round) -> int
    const MethodInfo* mBzSetSpeed = nullptr;  // bz.cxj(object key, float mul) -> void
    const MethodInfo* mCamGetFov = nullptr;   // Camera.get_fieldOfView()
    const MethodInfo* mCamSetFov = nullptr;   // Camera.set_fieldOfView(float)
    const MethodInfo* mTrGetRot = nullptr;    // Transform.get_rotation()
    const MethodInfo* mTrSetRot = nullptr;    // Transform.set_rotation(Quaternion)
    const MethodInfo* mTrGetFwd = nullptr;    // Transform.get_forward()
    Il2CppClass* cQuat = nullptr;             // UnityEngine.Quaternion
    const MethodInfo* mQuatEuler = nullptr;   // Quaternion.Euler(float, float, float)
    const MethodInfo* mRndSetEnabled = nullptr; // Renderer.set_enabled(bool)
    const MethodInfo* mRndForceOff = nullptr;   // Renderer.set_forceRenderingOff(bool)
    const MethodInfo* mObjDestroy = nullptr;    // UnityEngine.Object.Destroy(Object)
    const MethodInfo* mGoCtor = nullptr;        // UnityEngine.GameObject..ctor(string)
    const MethodInfo* mGoGetTr = nullptr;       // UnityEngine.GameObject.get_transform()
    const MethodInfo* mCompGetCh = nullptr;     // UnityEngine.Component.GetComponentsInChildren(Type, bool)
    // Local Third-Person 3D Character Avatar (bcy)
    Il2CppClass* cBcy = nullptr;                // bcy procedural articulated player avatar
    const MethodInfo* mBcyCreate = nullptr;     // bcy.Create(Transform, int slot, bcy.Look)
    const MethodInfo* mBcyDestroy = nullptr;    // bcy.Destroy()
    const MethodInfo* mBcySetGun = nullptr;     // bcy.msz(string weaponKey)
    const MethodInfo* mBcySetTag = nullptr;     // bcy.mud(string tag)
    const MethodInfo* mBcyAnimate = nullptr;    // bcy.Animate(vel, move, crouched, pitch, life, reviving, paused, dt)
    const MethodInfo* mNpCurGun = nullptr;      // NetPlayer.mmq() -> string
    // Multiplayer & Steam Lobby
    Il2CppClass* cNetPlayer = nullptr;        // Brutalist.Net.NetPlayer
    FieldInfo* fNetPlayerAll = nullptr;       // NetPlayer.All
    FieldInfo* fNetPlayerLocal = nullptr;     // NetPlayer.<bmnb>k__BackingField
    const MethodInfo* mNpSync = nullptr;      // NetPlayer.mmo() -> void (local network sync)
    const MethodInfo* mNpSetPitch = nullptr;  // NetPlayer.mnx(float) -> void
    const MethodInfo* mNpDamage = nullptr;    // NetPlayer.mns(float, Vector3) -> void
    const MethodInfo* mNpTeleport = nullptr;  // NetPlayer.mmw(Vector3, byte) -> void
    Il2CppClass* cBdn = nullptr;              // bdn: Steam Lobby manager
    const MethodInfo* mBdnLobby = nullptr;    // bdn.mzc() -> Nullable<Steamworks.Data.Lobby>
    Il2CppClass* cBdf = nullptr;              // bdf: session helper
    const MethodInfo* mBdfIsHost = nullptr;   // bdh.mww() -> NetworkServer||NetworkClient
    const MethodInfo* mBdfIsClient = nullptr; // bdh.mwz() -> NetworkClient && !NetworkServer (true ONLY for MP clients)
    Il2CppClass* cLobby = nullptr;            // Steamworks.Data.Lobby
    Il2CppClass* cFriend = nullptr;           // Steamworks.Friend
    const MethodInfo* mLobbyMembers = nullptr;
    const MethodInfo* mLobbyGetData = nullptr;
    const MethodInfo* mLobbySetData = nullptr;
    const MethodInfo* mLobbyGetMemData = nullptr;
    const MethodInfo* mLobbySetMemData = nullptr;
    const MethodInfo* mLobbyOwner = nullptr;
    const MethodInfo* mFriendIsMe = nullptr;
    const MethodInfo* mFriendName = nullptr;
    const MethodInfo* mCqCzl = nullptr;       // cq.dhd(int round) -> void
    const MethodInfo* mRogueRoll = nullptr;   // DungeonRoguelike.riq(int) -> void
    const MethodInfo* mCamRecoil = nullptr;   // cbf.xol(a,b,c) -> void
    const MethodInfo* mCamPunch = nullptr;    // cbf.xop(a,b,c) -> void
    const MethodInfo* mGetTransform = nullptr;
    const MethodInfo* mGetGameObject = nullptr;
    const MethodInfo* mActiveInHierarchy = nullptr;
    const MethodInfo* mGetPosition = nullptr;
    const MethodInfo* mSetPosition = nullptr;
    const MethodInfo* mSetEnabled = nullptr;   // UnityEngine.Behaviour.set_enabled
    const MethodInfo* mGetEnabled = nullptr;
    FieldInfo* fZombieAll = nullptr;           // bvz.All static List<bvz>
    const MethodInfo* mSetPoints = nullptr;
    const MethodInfo* mAddPoints = nullptr;
    const MethodInfo* mSetRound = nullptr;
    const MethodInfo* mKillAll = nullptr;
    const MethodInfo* mUnlockFull = nullptr;
    const MethodInfo* mGiveAllPerks = nullptr;
    const MethodInfo* mReviveAll = nullptr;
    const MethodInfo* mTurnPowerOn = nullptr;
    const MethodInfo* mPowerIsOn = nullptr;      // bnm.raf() -> bool
    const MethodInfo* mPowerTurnOn = nullptr;    // bnm.raj() -> void
    const MethodInfo* mNetPowerOn = nullptr;     // bbx.lqz() -> bool
    const MethodInfo* mDownedState = nullptr;    // bsk.svv() -> LifeState (byte)
    const MethodInfo* mDownedSet = nullptr;      // bsk.sww(LifeState) -> void
    const MethodInfo* mBvvReviveGrace = nullptr; // cdv.ynl(float) -> void
    const MethodInfo* mBvvRevive = nullptr;      // cdv.Revive() -> void
    const MethodInfo* mBvvHeal = nullptr;        // cdv.Heal(float) -> void
    const MethodInfo* mOpenAllDoors = nullptr;
    const MethodInfo* mRefillAmmo = nullptr;
    const MethodInfo* mGiveGun = nullptr;
    const MethodInfo* mGateOpen = nullptr;    // DungeonGate.Open() -> void
    const MethodInfo* mFhDya = nullptr;       // fh.dya() -> fh [static]
    const MethodInfo* mFhRefill = nullptr;    // xl.jkr() -> void (refill current gun + HUD)
    const MethodInfo* mFhMaxRes = nullptr;    // xl.jko(cjy) -> int (max reserve)
    const MethodInfo* mGunMaxMag = nullptr;   // cjy.batz() -> int (max mag)
    const MethodInfo* mGunSetAmmo = nullptr;  // cjy.bawn(int, int) -> void
    const MethodInfo* mBrzReapply = nullptr;  // brz.sta() -> void
    const MethodInfo* mGunGiveDzg = nullptr;  // fh.dzg(string name, bool) -> bool
    const MethodInfo* mGunGiveDza = nullptr;  // fh.dza(string name) -> bool
    const MethodInfo* mGunGiveDzv = nullptr;  // fh.dzv(int idx, bool) -> void
    // v3.6 World ESP, Safe Teleport, Barricade Repair, Boss Entry & Remote Interact
    Il2CppClass* cMysteryBox = nullptr;       // Brutalist.Dungeon.DungeonMysteryBox
    FieldInfo*   fMBoxSpots = nullptr;        // Spots (static List)
    FieldInfo*   fMBoxActive = nullptr;       // <brka>k__BackingField (static)
    Il2CppClass* cWallBuy = nullptr;          // Brutalist.Dungeon.DungeonWallBuy
    FieldInfo*   fWallBuyAll = nullptr;       // All (static List)
    Il2CppClass* cBarricade = nullptr;        // Brutalist.Dungeon.DungeonBarricade
    FieldInfo*   fBarricadeAll = nullptr;     // All (static List)
    const MethodInfo* mBarricadeTbg = nullptr;// tbg() solo/host sync repair
    const MethodInfo* mBarricadeTat = nullptr;// tat() client CmdRepairBarricade
    Il2CppClass* cPowerUpDrop = nullptr;      // but (active ground PowerUps)
    FieldInfo*   fPowerUpMap = nullptr;       // bxeq (static Dictionary<int, but>)
    Il2CppClass* cQuestPhone = nullptr;       // Brutalist.Dungeon.QuestPhone
    FieldInfo*   fQuestPhone = nullptr;       // <btkr>k__BackingField
    Il2CppClass* cQuestAltarMgr = nullptr;    // bqa
    FieldInfo*   fQuestAltar = nullptr;       // bszy (static QuestAltarCore)
    Il2CppClass* cQuestMgr = nullptr;         // bpy
    FieldInfo*   fQuestMgr = nullptr;         // <bsyh>k__BackingField -> +0xD0 List<QuestItem>
    Il2CppClass* cPerkMgr = nullptr;          // bxk
    FieldInfo*   fPerkMgr = nullptr;          // <bzvy>k__BackingField -> +0x38 DungeonPerkMachine[]
    Il2CppClass* cUpgradeAltar = nullptr;     // bom
    FieldInfo*   fUpgradeAltar = nullptr;     // <brwh>k__BackingField
    Il2CppClass* cPerkMachine = nullptr;      // Brutalist.Dungeon.DungeonPerkMachine
    Il2CppClass* cPowerSwitch = nullptr;      // Brutalist.Dungeon.DungeonPowerSwitch
    Il2CppClass* cVendingMachine = nullptr;   // Brutalist.Dungeon.DungeonVendingMachine
    Il2CppClass* cBossEntry = nullptr;        // Brutalist.Dungeon.QuestBossEntry
    FieldInfo*   fBossEntry = nullptr;        // btbc (static)
    const MethodInfo* mBossEntrySan = nullptr;// san(Target, bool)
    Il2CppClass* cInteractBase = nullptr;     // Brutalist.Interaction.InteractableBase
    const MethodInfo* mInteract = nullptr;    // Interact(Interactor)
    const MethodInfo* mInteractCan = nullptr; // dyb(Interactor) -> bool
    const MethodInfo* mInteractPrompt = nullptr; // dyc(Interactor) -> string
    const MethodInfo* mMotorSetPos = nullptr; // KinematicCharacterMotor.crh(Vector3, bool)
    Il2CppClass* cPlayerSafety = nullptr;     // Brutalist.Dungeon.PlayerSafety
    FieldInfo*   fPlayerSafetyInst = nullptr; // <bswh>k__BackingField
    Il2CppClass* cKccSys = nullptr;           // KinematicCharacterController.KinematicCharacterSystem
    FieldInfo*   fKccMotors = nullptr;        // CharacterMotors (static List<KinematicCharacterMotor>)
    // v3.6 Combat, Parkour, WonderWeapons, Melee, PowerUps & Ghost Invisibility
    Il2CppClass* cBu = nullptr;               // bu (player movement module hub on HamunoPlayer root)
    const MethodInfo* mBuCwa = nullptr;       // bu.cwa() -> br (Dash)
    const MethodInfo* mBuCwb = nullptr;       // bu.cwb() -> bs (DoubleJump)
    const MethodInfo* mBuCwf = nullptr;       // bu.cwf() -> cm (Stamina)
    Il2CppClass* cBr = nullptr;               // br (Hamuno Dash)
    const MethodInfo* mBrCvg = nullptr;       // br.cvg() -> snapshot base speed/gravity
    const MethodInfo* mBrStartDash = nullptr; // br.cvj() -> StartDash
    const MethodInfo* mBrEndDash = nullptr;   // br.cvk() -> EndDash
    Il2CppClass* cBs = nullptr;               // bs (DoubleJump)
    Il2CppClass* cCk = nullptr;               // ck (Slide)
    Il2CppClass* cCo = nullptr;               // co (WallRun)
    Il2CppClass* cCj = nullptr;               // cj (Slam)
    const MethodInfo* mTrGetRoot = nullptr;   // Transform.get_root()
    const MethodInfo* mGoAddComp = nullptr;   // GameObject.AddComponent(Type)
    const MethodInfo* mInputActionDisable = nullptr; // InputAction.Disable()
    const MethodInfo* mCompGetComp = nullptr; // Component.GetComponent(Type)
    Il2CppClass* cWonder = nullptr;           // Brutalist.Guns.WonderWeapons
    const MethodInfo* mWonderKbn = nullptr;   // WonderWeapons.kbn() -> GameObject[]
    const MethodInfo* mWonderKbp = nullptr;   // WonderWeapons.kbp(string) -> GameObject
    const MethodInfo* mWonderKbq = nullptr;   // WonderWeapons.kbq(xm) -> void
    const MethodInfo* mWonderTitle = nullptr; // WonderWeapons.Title(string) -> string
    Il2CppClass* cYe = nullptr;               // ye (Melee controller)
    const MethodInfo* mYeJuu = nullptr;       // ye.juu(MeleeKind) -> void
    const MethodInfo* mYeJtn = nullptr;       // ye.jtn() -> void (reset ability cd)
    FieldInfo*   fYeAbilitiesOn = nullptr;    // ye.AbilitiesOn (static bool)
    FieldInfo*   fYeBkoi = nullptr;           // ye.bkoi (static float ability cd expiry)
    FieldInfo*   fYeCooldown = nullptr;       // ye.Cooldown (static float swing cd)
    const MethodInfo* mBsfSvf = nullptr;      // bsf.svf(MeleeKind, MeleeAbility) -> void
    FieldInfo*   fBsfButn = nullptr;          // bsf.butn (static Dictionary<MeleeKind, State>)
    FieldInfo*   fBsfButo = nullptr;          // bsf.buto (static Action)
    const MethodInfo* mBuvDrop = nullptr;     // buv.Drop(buv.Kind, Vector3)
    const MethodInfo* mBuvUmy = nullptr;      // buv.umy(int id)
    Il2CppClass* cPowerUpFx = nullptr;        // Brutalist.Dungeon.PowerUpEffects
    const MethodInfo* mPowerUpUkj = nullptr;  // PowerUpEffects.ukj(buv.Kind, byte)
    const MethodInfo* mBudUfb = nullptr;      // bud.ufb(float dt, players, bool canTarget)
    const MethodInfo* mBudUfc = nullptr;      // bud.ufc() -> sync NativeArray<ZombieState> to btg transforms!
    const MethodInfo* mBvnVau = nullptr;      // bvn.vau() -> btu
    const MethodInfo* mBwnVna = nullptr;      // bwn.vna() -> btu
    FieldInfo*   fBwnLiving = nullptr;        // bwn.Living (static List<bwn>)
    FieldInfo*   fBvnJugs = nullptr;          // bvn.Juggernauts (static List<bvn>)
    const MethodInfo* mRaycast4 = nullptr;    // Physics.Raycast(Vector3, Vector3, out RaycastHit, float)
    // v3.7 Targeted Co-op, Avatar Look, Zombie Scale, Environment, Weather, Freecam & TimeScale
    const MethodInfo* mTrGetScale = nullptr;  // Transform.get_localScale()
    const MethodInfo* mTrSetScale = nullptr;  // Transform.set_localScale(Vector3)
    const MethodInfo* mNpNetId = nullptr;     // NetPlayer.mms() -> uint32
    const MethodInfo* mNpReviveCmd = nullptr; // NetPlayer.mof(uint32) -> void (CmdFinishRevive)
    const MethodInfo* mNpReviveRpc = nullptr; // NetPlayer.moc(uint32, bool) -> void
    const MethodInfo* mNpReviveTarget = nullptr; // NetPlayer.moe(conn, string, bool) -> void (TargetRpc)
    const MethodInfo* mNpDamage3 = nullptr;   // NetPlayer.mol(float, Vector3, GameObject) -> void (TargetRpc)
    const MethodInfo* mNpSetPoints = nullptr; // NetPlayer.mqb(int) -> void (SyncVar Points)
    const MethodInfo* mNpSetEarned = nullptr; // NetPlayer.mqn(int) -> void (SyncVar Earned)
    const MethodInfo* mNpSetLook = nullptr;   // NetPlayer.mno(string) -> void
    const MethodInfo* mBdaSetLookBwv = nullptr; // bda.dbj(bwv) -> void
    const MethodInfo* mBdaSetLookStr = nullptr; // bda.bfz(string) -> void
    Il2CppClass* cBwv = nullptr;              // bwv (avatar look model)
    const MethodInfo* mBwvCtor = nullptr;     // bwv..ctor()
    const MethodInfo* mBwvWear = nullptr;     // bwv.Wear(LookPiece, bool)
    const MethodInfo* mBwvToStr = nullptr;    // bwv.vwg() -> string
    const MethodInfo* mBwvFromStr = nullptr;  // bwv.vwh(string) -> bwv
    Il2CppClass* cBxb = nullptr;              // bxb (global local look customization profile)
    const MethodInfo* mBxbGetLook = nullptr;  // bxb.vxd() -> bwv
    const MethodInfo* mBxbSetLookStr = nullptr; // bxb.vxm(string) -> void
    FieldInfo*   fPowerUpTimers = nullptr;    // PowerUpEffects.bxcv (static float[])
    Il2CppClass* cWeather = nullptr;          // Brutalist.Dungeon.Weather
    const MethodInfo* mWeatherSnp = nullptr;  // Weather.snp(WeatherOp, WeatherKind, bool)
    const MethodInfo* mWeatherSnq = nullptr;  // Weather.snq(WeatherKind, bool)
    Il2CppClass* cLightingRig = nullptr;      // Brutalist.Dungeon.LightingRig
    const MethodInfo* mLightingRie = nullptr; // LightingRig.rie(ref LightingState)
    Il2CppClass* cCinemaPost = nullptr;       // Brutalist.Style.Cinema.CinemaPostFeature
    FieldInfo*   fCinemaFroxelFog = nullptr;  // FroxelFog (static bool)
    Il2CppClass* cBoe = nullptr;              // boe (LightingRig manager)
    FieldInfo*   fBoeInst = nullptr;          // <brtf>k__BackingField (static boe)
    FieldInfo*   fBoeBalance = nullptr;       // Balance (static bool)
    FieldInfo*   fBoeDarkLift = nullptr;      // DarkLift (static float)
    Il2CppClass* cRenderSettings = nullptr;   // UnityEngine.RenderSettings
    const MethodInfo* mRsGetFogDen = nullptr;
    const MethodInfo* mRsSetFogDen = nullptr;
    Il2CppClass* cTime = nullptr;             // UnityEngine.Time
    const MethodInfo* mTimeGetScale = nullptr;
    const MethodInfo* mTimeSetScale = nullptr;
    const MethodInfo* mTimeGetFixed = nullptr;
    const MethodInfo* mTimeSetFixed = nullptr;
    Il2CppClass* cInput = nullptr;            // UnityEngine.Input (legacy fallback)
    const MethodInfo* mInputAxisRaw = nullptr;// Input.GetAxisRaw(string)
    Il2CppClass* cMouse = nullptr;            // UnityEngine.InputSystem.Mouse
    const MethodInfo* mMouseCur = nullptr;    // Mouse.get_current()
    const MethodInfo* mMouseDelta = nullptr;  // Pointer.get_delta() -> Vector2Control
    const MethodInfo* mV2CtrlRead = nullptr;  // InputControl<Vector2>.ReadValue()

    Il2CppObject* cam = nullptr;
    Il2CppObject* camTr = nullptr;    // cached camera Transform
    Il2CppObject* bvv = nullptr;      // live player damageable instance
    Il2CppObject* bz = nullptr;       // live player movement controller (bz)
    Il2CppObject* waves = nullptr;
    Il2CppObject* rogue = nullptr;
    int pixW = 1920, pixH = 1080;
};
static Game G;

// field offsets (verified from dump/scan)
enum : size_t {
    OFF_ZOMBIE_EYEHEIGHT = 0x28,
    OFF_ZOMBIE_HP = 0x78,
    OFF_ZOMBIE_HP2 = 0x7C,
    OFF_ZOMBIE_DEAD = 0x88,
    OFF_ZOMBIE_STATS = 0x20,
    OFF_STATS_MOVESPEED = 0x3C,
    OFF_STATS_HEALTH = 0x1C,
    OFF_W_HARDCAP = 0x13C,
    OFF_W_CONCURRENT = 0x140,
    OFF_W_SPAWNRATE = 0x12C,
    OFF_W_REGEN_ON = 0x160,
    OFF_W_REGEN_DELAY = 0x164,
    OFF_W_REGEN_PER_SEC = 0x168,
    OFF_W_ROUND = 0x124,
    OFF_W_WALK = 0x14C,
    OFF_W_RUN = 0x150,
    OFF_W_SPRINT = 0x154,
    OFF_W_RUNWAVES = 0x120,
    OFF_W_PLAYERS = 0x128,
    OFF_W_PHASE = 0x174,
    OFF_W_CURROUND = 0x178,
    OFF_W_BNI_LEFT = 0x17C,
    OFF_W_BOJ_LEFT = 0x184,
    OFF_W_BLZ = 0x1E0,
    OFF_W_TOTAL_Z  = 0x1F0,
    OFF_W_INTERM = 0x200,
    OFF_W_BZ = 0x210,
    OFF_BLZ_SPEEDSCALE = 0x878,
    OFF_BZ_MOTOR = 0x20,
    OFF_BZ_GRAVITY = 0x90,
    OFF_MOTOR_GROUND_FOUND = 0x98,
    OFF_MOTOR_GROUND_STABLE = 0x99,
    OFF_MOTOR_VEL_X = 0x1F8,
    OFF_MOTOR_VEL_Y = 0x1FC,
    OFF_MOTOR_VEL_Z = 0x200,
    OFF_MOTOR_SOLVE_COLL = 0x230,
    OFF_MOTOR_SOLVE_GROUND = 0x231,
    OFF_BVV_MAXHP = 0x20,
    OFF_BVV_INVULN = 0x48,
    OFF_BVV_HP = 0x58,
    OFF_BVV_DEAD = 0x5C,
    OFF_BVV_HP2 = 0x80,
    OFF_BVV_HP3 = 0x84,
};

// ------------------------------------------------------------------ feature state
struct Config {
    // ESP
    bool esp = false, espBox = true, espBox3D = false, espName = true, espDist = true, espHpText = true, espHp = true, espHead = true;
    bool espVisColor = true;     // 掩体变色（可见绿 / 掩体后红）
    bool espRays = false;        // 灵动岛底部 -> 僵尸 的射线
    bool espIsland = false;      // 顶部小灵动岛（显示剩余僵尸数）
    // ESP customizable RGB colors (0xRRGGBB, all ESP elements except Dynamic Island)
    int colEspBox2D  = 0xFF4E68;
    int colEspBox3D  = 0x38BDF8;
    int colEspName   = 0xFFFFFF;
    int colEspDist   = 0x76EBFF;
    int colEspHpText = 0x82FFA5;
    int colEspHpBar  = 0x60FF92;
    int colEspHead   = 0xFF4E68;
    int colEspRays   = 0x8CEBFF;
    int colEspVis    = 0x48FF8A;
    int colEspHid    = 0xFF4E5C;
    bool pauseOverlay = false;   // 诊断用：完全停止叠层渲染，判断卡顿来源
    // Aimbot (Tab 1 - completely independent from Bullet Track)
    bool aim = false, aimVisOnly = true, aimTrigger = false, aimDrawFov = true, aimDrawLine = true, aim360 = false;
    int aimPriority = 0;         // 0 = 准星最近 (屏幕中心), 1 = 距离最近 (米数)
    int aimPart = 0;             // 0 = 头部, 1 = 胸部, 2 = 腿部
    float aimFov = 220.f;        // 20..1500 px
    float aimStrength = 6.0f;    // 0.0..10.0 (10.0 = instant lock)
    int aimTriggerMode = 0;      // 0 = 开火, 1 = 开镜, 2 = 开火/开镜同时, 3 = 任何, 4 = 指定按键
    int aimKey = VK_LMENU;       // default Left Alt
    // Bullet Track (Tab 2 - independent silent-aim hook on ccb.xvn)
    bool bt = false, btVisOnly = true, btDrawFov = true, btDrawLine = true, bt360 = false;
    int btPriority = 0;          // 0 = 准星最近 (屏幕中心), 1 = 距离最近 (米数)
    int btPart = 0;              // 0 = 头部, 1 = 胸部, 2 = 腿部
    float btFov = 260.f;         // 20..1500 px
    float btChancePct = 100.f;   // 0..100% probability (default 100%, full lock on hit)
    int btTriggerMode = 0;       // 0 = 开火, 1 = 开镜, 2 = 开火/开镜同时, 3 = 任何, 4 = 指定按键
    int btKey = VK_LSHIFT;       // default Left Shift
    // Weapon
    bool infMag = false, infReserve = false, noRecoil = false, noSpread = false;
    bool scoreBoost = false; float scoreHit = 10.f, scoreKill = 60.f, scoreHead = 100.f;
    float weaponDamage = 1.f;    // ccb+0x68 damageMultiplier
    float weaponFireRate = 1.f;  // ccb+0x80 fireRateMultiplier
    float weaponReload = 1.f;    // ccb+0x64 reloadSpeedMultiplier
    float fireRate = 1.f;
    bool elemOverride = false;
    float elemChancePct = 100.f; // 0..100 -> bjw.pki return value 0.0..1.0
    int refillKey = 0;           // custom hotkey for instant refill ammo (0 = unbound, works with UI closed)
    // Enemy
    float zombieHpMul = 1.f;      // per-zombie bvz+0x7C / +0x78
    float zombieSpeedMul = 1.f;   // DungeonWaves speeds + EnemyStats.MoveSpeed + blz ZombieState.Speed
    float enemyDmgMul = 1.f;      // 0.00..2.00 incoming damage scale via cdv.yni hook
    bool oneHitKill = false, killAll = false;
    bool autoClear = false;
    bool freezeZombies = false;     // freeze blz swarm + non-blb elites (reversible)
    bool freezeLockHard = false;   // OFF: writing Transform from a non-main thread crashes this game
    bool freezeHard = true;        // disable non-blb elite AI components on main thread
    bool buffDropOverride = false; // override bmq.reo PowerUp drop probability
    float buffDropPct = 100.f;     // 0..100%
    // Waves
    bool waveCapOn = false;
    float waveHardCap = 520.f, waveConcurrent = 0.85f, waveSpawnRate = 0.3f;
    float waveSpawnRateMul = 1.f;  // 0.20..10.00 spawn rate multiplier via DungeonWaves.odv hook
    bool waveCountOn = false; float waveZombieCount = 30.f;
    bool eliteCountOn = false; float eliteCount = 8.f;
    int eliteKindSel = 0;          // 0=Random, 1=Lope, 2=Skitter, 3=Bloater, 4=Boss(Juggernaut)
    bool regenOn = true;
    float regenPerSec = 30.f, regenDelay = 4.f;
    float jumpRound = 1.f;
    // Enemy Summon
    int summonCat = 0;             // 0=Normal, 1=Elite/Boss
    int summonType = 0;            // index within category
    float summonCount = 1.f;       // 1..50
    // Player
    bool god = false;
    bool customMaxHpOn = false;
    float customMaxHp = 100.f;
    float playerSpeedMul = 1.f;    // 1.00..20.00 via bz.cxj
    float selfPointsMul = 1.f;     // Points multiplier via bnn.Add hook
    bool wantPerks = false, wantRefill = false, wantRevive = false, wantPower = false, wantDoors = false;
    bool autoPickCards = false;  // take every draft offer as soon as it appears
    bool wantAllCards = false;   // one-shot: apply every card in the pool
    // Other
    bool loopMode = false;
    bool fly = false;
    bool noclip = false;
    float flySpeed = 12.f;
    // Multiplayer & Fun (联机功能: 玩家 + 整活)
    bool antiAim = false;
    float aaYawSpeed = 500.f;
    float aaBaseYaw = 0.f;
    float aaMaxYaw = 180.f;
    float aaMinYaw = -180.f;
    float aaPitch = -90.f;
    bool antiFly = false;          // Host protection: forbid non-host flying (default OFF)
    bool antiCrash = false;        // Host protection: forbid non-host summon + Image 2 enemy toggles (default OFF)
    bool thirdPerson = false;      // Third-person camera via ca + FOV
    float tpDist = 3.8f;           // 1.0..12.0 m
    float tpFov = 95.f;            // 45..120 deg
    int tpKey = 0;                 // 0 = unbound, global hotkey toggles third person
    // v3.6 Weapon & Melee Advanced
    bool forceFullAuto = false;    // Force WeaponFeelProfile.fireMode = Auto
    bool meleeNoCd = false;        // Zero melee attack & ability cooldowns
    int meleeWeaponSel = 0;        // 0=Knife, 1=Machete, 2=FireAxe, 3=Extinguisher
    int meleeAbilitySel = 0;       // 0=None, 1=GroundSlam, 2=WindSlash, 3=FreezeSpray
    // v3.6 Active Buff Spawner
    int buffSel = 0;               // 0..6 buv.Kind
    // v3.6 Black Hole Magnet & Ghost Invisibility
    bool magnetOn = false;         // Black hole zombie magnet (default OFF)
    int magnetMode = 0;            // 0=Player Front fixed dist, 1=Crosshair Raycast (max 30m)
    float magnetDist = 6.0f;       // 3.0..15.0 m
    bool magnetAutoFreeze = true;  // Auto-freeze zombies while pulling so they cannot bite
    int magnetKey = 0;             // 0=always active while magnetOn; >0=hold key to pull
    bool ghostInvis = false;       // Ghost Invisibility / No Aggro (default OFF)
    // v3.6 Parkour (机动强化)
    bool infAirDash = false;       // Infinite air dash / zero cooldown (native Hamuno br)
    int  dashKey = 0x56;           // Default 'V' key to trigger dash
    bool infDoubleJump = false;    // Infinite multi-jump (bs on HamunoPlayer root)
    bool unlockAllParkour = false; // Unlock Slide (ck) + WallRun (co) + Slam (cj) without cards
    float jumpMul = 1.0f;          // 0.5..5.0 jump height multiplier (1.0 = default)
    float gravityMul = 1.0f;       // 0.1..2.0 gravity multiplier (1.0 = default)
    // v3.6 World ESP (世界透视)
    bool wesp = false;             // Master World ESP toggle (default OFF; non-hosts always keep)
    bool wespMysteryBox = true;
    bool wespPower = true;
    bool wespPerk = true;
    bool wespUpgrade = true;
    bool wespPowerUp = true;
    bool wespQuest = true;
    bool wespWallBuy = false;      // Default OFF to avoid clutter
    bool wespVending = false;      // Default OFF to avoid clutter
    float wespMaxDist = 120.f;     // 20..300 m
    bool wespDist = true;
    // v3.7 Battlefield HUD, Radar, Off-Screen Arrows, Teammate ESP & Crosshair
    bool radarOn = false;          // 2D rotating minimap radar
    int  radarPos = 0;             // 0=TL, 1=TR, 2=BL, 3=BR
    float radarSize = 176.f;       // 120..260 px
    float radarRange = 55.f;       // 20..120 m
    bool offscreenArrows = false;  // Directional arrows for off-screen zombies
    float offscreenRange = 65.f;   // 15..120 m
    bool espTeammates = false;     // Teammate ESP with downed alert
    int  colTeammate = 0x38D9FF;   // Cyan teammate ESP color
    bool islandBuffs = true;       // Dynamic Island: active timed Buff countdowns
    bool islandFps = true;         // Dynamic Island: live game FPS
    bool crosshairOn = false;      // Standalone custom crosshair (ideal for 3rd person)
    int  crosshairStyle = 0;       // 0=Cross, 1=Dot, 2=Cross+Dot
    float crosshairSize = 10.f;    // 4..24 px
    float crosshairGap = 4.f;      // 0..14 px
    float crosshairThick = 2.f;    // 1..4 px
    int  colCrosshair = 0x4DFF9E;  // Bright mint crosshair color
    bool hitMarkerOn = false;      // Hit & headshot screen pulse feedback
    // v3.7 Enemy Size Scaling & Avatar Look
    float zombieScaleMul = 1.0f;   // 0.3..3.0 zombie model scale (antiCrash guarded)
    int  lookPreset = 0;           // 0..5 avatar color theme preset
    // v3.7 Environment, Weather, Freecam & Time Scale
    bool noFog = false;            // Disable scene fog & Froxel volumetric fog
    bool fullbright = false;       // High ambient fullbright night vision
    int  weatherSel = 0;           // 0=Auto, 1=Standard, 2=Cloudy, 3=Rain, 4=Storm, 5=Snow, 6=Blizzard
    bool freecamOn = false;        // Detached free camera (restores cleanly on OFF/END)
    float freecamSpeed = 14.f;     // 2..50 m/s
    int  freecamKey = 0;           // Global hotkey for Freecam toggle
    bool timeScaleOn = false;      // Solo/Host only slow-mo / speed-up
    float timeScale = 1.0f;        // 0.10..5.00x
    int  timeScaleKey = 0;         // Global hotkey for TimeScale toggle
    // UI Language: 0 = Simplified Chinese (default), 1 = Traditional Chinese, 2 = English
    int uiLang = 0;
};
static Config C;

static inline const wchar_t* T(const wchar_t* sc, const wchar_t* tc, const wchar_t* en) {
    return (C.uiLang == 1) ? tc : ((C.uiLang == 2) ? en : sc);
}

enum CfgStatusId {
    CFG_ST_DEFAULT = 0, CFG_ST_BACKUP_FAIL, CFG_ST_INVALID, CFG_ST_READ_FAIL, CFG_ST_SAVE_FAIL, CFG_ST_SAVED, CFG_ST_NOT_FOUND,
    CFG_ST_LOADED, CFG_ST_NONE_DEL, CFG_ST_DELETED, CFG_ST_DEL_FAIL, CFG_ST_RESET
};
static CfgStatusId g_cfgStatusId = CFG_ST_DEFAULT;
static inline const wchar_t* CfgStatusText() {
    switch (g_cfgStatusId) {
        case CFG_ST_SAVE_FAIL: return T(L"保存失败：无法写入配置文件", L"保存失敗：無法寫入設定檔", L"Save failed: unable to write config file");
        case CFG_ST_INVALID: return T(L"配置为空或内容无效，已保留当前设置", L"設定為空或內容無效，已保留目前設定", L"Empty or invalid config. Settings unchanged.");
        case CFG_ST_READ_FAIL: return T(L"无法读取配置文件", L"無法讀取設定檔", L"Cannot read config file");
        case CFG_ST_BACKUP_FAIL: return T(L"配置已保存，备份更新失败", L"設定已儲存，備份更新失敗", L"Saved, but backup update failed");
        case CFG_ST_SAVED:     return T(L"已保存当前配置到本地", L"已保存目前設定至本機", L"Saved current config to disk");
        case CFG_ST_NOT_FOUND: return T(L"未找到已保存的配置文件", L"找不到已保存的設定檔", L"No saved config file found");
        case CFG_ST_LOADED:    return T(L"已从本地读取配置", L"已從本機讀取設定", L"Loaded config from disk");
        case CFG_ST_NONE_DEL:  return T(L"本地没有配置文件可删除", L"本機沒有設定檔可刪除", L"No config file to delete");
        case CFG_ST_DELETED:   return T(L"已删除本地配置文件", L"已刪除本機設定檔", L"Deleted local config file");
        case CFG_ST_DEL_FAIL:  return T(L"删除失败：文件可能正被占用", L"刪除失敗：檔案可能正被佔用", L"Delete failed: file may be in use");
        case CFG_ST_RESET:     return T(L"已初始化全部配置 (全部开关与倍率已重置)", L"已初始化全部設定 (全部開關與倍率已重置)", L"Reset all settings to defaults");
        default:               return T(L"默认初始配置", L"預設初始設定", L"Default configuration");
    }
}

static bool g_cfgInit = false, g_cfgSave = false, g_cfgLoad = false, g_cfgDel = false;

static bool ConfigFilePath(char* out, size_t cap) {
    char base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 40) lstrcpynA(base, "C:\\Users\\Public", MAX_PATH);
    char dir[MAX_PATH]{};
    snprintf(dir, MAX_PATH, "%s\\MortuusMod", base);
    CreateDirectoryA(dir, nullptr);
    snprintf(out, cap, "%s\\config.ini", dir);
    return true;
}

static bool ConfigFileExists() {
    char path[MAX_PATH]{};
    ConfigFilePath(path, MAX_PATH);
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

enum CfgType { CF_BOOL, CF_INT, CF_FLOAT };
struct CfgField { const char* key; CfgType tp; void* ptr; float lo; float hi; };
static const CfgField kCfgFields[] = {
    { "esp",              CF_BOOL,  &C.esp,              0.f, 1.f },
    { "espBox",           CF_BOOL,  &C.espBox,           0.f, 1.f },
    { "espBox3D",         CF_BOOL,  &C.espBox3D,         0.f, 1.f },
    { "espName",          CF_BOOL,  &C.espName,          0.f, 1.f },
    { "espDist",          CF_BOOL,  &C.espDist,          0.f, 1.f },
    { "espHpText",        CF_BOOL,  &C.espHpText,        0.f, 1.f },
    { "espHp",            CF_BOOL,  &C.espHp,            0.f, 1.f },
    { "espHead",          CF_BOOL,  &C.espHead,          0.f, 1.f },
    { "espVisColor",      CF_BOOL,  &C.espVisColor,      0.f, 1.f },
    { "espRays",          CF_BOOL,  &C.espRays,          0.f, 1.f },
    { "espIsland",        CF_BOOL,  &C.espIsland,        0.f, 1.f },
    { "colEspBox2D",      CF_INT,   &C.colEspBox2D,      0.f, 16777215.f },
    { "colEspBox3D",      CF_INT,   &C.colEspBox3D,      0.f, 16777215.f },
    { "colEspName",       CF_INT,   &C.colEspName,       0.f, 16777215.f },
    { "colEspDist",       CF_INT,   &C.colEspDist,       0.f, 16777215.f },
    { "colEspHpText",     CF_INT,   &C.colEspHpText,     0.f, 16777215.f },
    { "colEspHpBar",      CF_INT,   &C.colEspHpBar,      0.f, 16777215.f },
    { "colEspHead",       CF_INT,   &C.colEspHead,       0.f, 16777215.f },
    { "colEspRays",       CF_INT,   &C.colEspRays,       0.f, 16777215.f },
    { "colEspVis",        CF_INT,   &C.colEspVis,        0.f, 16777215.f },
    { "colEspHid",        CF_INT,   &C.colEspHid,        0.f, 16777215.f },
    { "aim",              CF_BOOL,  &C.aim,              0.f, 1.f },
    { "aimVisOnly",       CF_BOOL,  &C.aimVisOnly,       0.f, 1.f },
    { "aimTrigger",       CF_BOOL,  &C.aimTrigger,       0.f, 1.f },
    { "aimDrawFov",       CF_BOOL,  &C.aimDrawFov,       0.f, 1.f },
    { "aimDrawLine",      CF_BOOL,  &C.aimDrawLine,      0.f, 1.f },
    { "aim360",           CF_BOOL,  &C.aim360,           0.f, 1.f },
    { "aimPriority",      CF_INT,   &C.aimPriority,      0.f, 1.f },
    { "aimPart",          CF_INT,   &C.aimPart,          0.f, 2.f },
    { "aimFov",           CF_FLOAT, &C.aimFov,          20.f, 1500.f },
    { "aimStrength",      CF_FLOAT, &C.aimStrength,      0.f, 10.f },
    { "aimTriggerMode",   CF_INT,   &C.aimTriggerMode,   0.f, 4.f },
    { "aimKey",           CF_INT,   &C.aimKey,           1.f, 254.f },
    { "bt",               CF_BOOL,  &C.bt,               0.f, 1.f },
    { "btVisOnly",        CF_BOOL,  &C.btVisOnly,        0.f, 1.f },
    { "btDrawFov",        CF_BOOL,  &C.btDrawFov,        0.f, 1.f },
    { "btDrawLine",       CF_BOOL,  &C.btDrawLine,       0.f, 1.f },
    { "bt360",            CF_BOOL,  &C.bt360,            0.f, 1.f },
    { "btPriority",       CF_INT,   &C.btPriority,       0.f, 1.f },
    { "btPart",           CF_INT,   &C.btPart,           0.f, 2.f },
    { "btFov",            CF_FLOAT, &C.btFov,           20.f, 1500.f },
    { "btChancePct",      CF_FLOAT, &C.btChancePct,      0.f, 100.f },
    { "btTriggerMode",    CF_INT,   &C.btTriggerMode,    0.f, 4.f },
    { "btKey",            CF_INT,   &C.btKey,            1.f, 254.f },
    { "infMag",           CF_BOOL,  &C.infMag,           0.f, 1.f },
    { "infReserve",       CF_BOOL,  &C.infReserve,       0.f, 1.f },
    { "noRecoil",         CF_BOOL,  &C.noRecoil,         0.f, 1.f },
    { "noSpread",         CF_BOOL,  &C.noSpread,         0.f, 1.f },
    { "scoreBoost",       CF_BOOL,  &C.scoreBoost,       0.f, 1.f },
    { "scoreHit",         CF_FLOAT, &C.scoreHit,         0.f, 100000.f },
    { "scoreKill",        CF_FLOAT, &C.scoreKill,        0.f, 1000000.f },
    { "scoreHead",        CF_FLOAT, &C.scoreHead,        0.f, 1000000.f },
    { "weaponDamage",     CF_FLOAT, &C.weaponDamage,     0.1f, 50.f },
    { "weaponFireRate",   CF_FLOAT, &C.weaponFireRate,   0.1f, 10.f },
    { "weaponReload",     CF_FLOAT, &C.weaponReload,     0.1f, 10.f },
    { "fireRate",         CF_FLOAT, &C.fireRate,         0.1f, 10.f },
    { "elemOverride",     CF_BOOL,  &C.elemOverride,     0.f, 1.f },
    { "elemChancePct",    CF_FLOAT, &C.elemChancePct,    0.f, 100.f },
    { "refillKey",        CF_INT,   &C.refillKey,        0.f, 254.f },
    { "zombieHpMul",      CF_FLOAT, &C.zombieHpMul,      0.1f, 9999999.f },
    { "zombieSpeedMul",   CF_FLOAT, &C.zombieSpeedMul,   0.1f, 5.f },
    { "enemyDmgMul",      CF_FLOAT, &C.enemyDmgMul,      0.f, 2.f },
    { "oneHitKill",       CF_BOOL,  &C.oneHitKill,       0.f, 1.f },
    { "autoClear",        CF_BOOL,  &C.autoClear,        0.f, 1.f },
    { "freezeZombies",    CF_BOOL,  &C.freezeZombies,    0.f, 1.f },
    { "buffDropOverride", CF_BOOL,  &C.buffDropOverride, 0.f, 1.f },
    { "buffDropPct",      CF_FLOAT, &C.buffDropPct,      0.f, 100.f },
    { "waveCapOn",        CF_BOOL,  &C.waveCapOn,        0.f, 1.f },
    { "waveHardCap",      CF_FLOAT, &C.waveHardCap,     10.f, 2000.f },
    { "waveConcurrent",   CF_FLOAT, &C.waveConcurrent,   0.05f, 3.f },
    { "waveSpawnRate",    CF_FLOAT, &C.waveSpawnRate,    0.05f, 3.f },
    { "waveSpawnRateMul", CF_FLOAT, &C.waveSpawnRateMul, 0.2f, 10.f },
    { "waveCountOn",      CF_BOOL,  &C.waveCountOn,      0.f, 1.f },
    { "waveZombieCount",  CF_FLOAT, &C.waveZombieCount,  1.f, 500.f },
    { "eliteCountOn",     CF_BOOL,  &C.eliteCountOn,     0.f, 1.f },
    { "eliteCount",       CF_FLOAT, &C.eliteCount,       0.f, 100.f },
    { "eliteKindSel",     CF_INT,   &C.eliteKindSel,     0.f, 4.f },
    { "regenOn",          CF_BOOL,  &C.regenOn,          0.f, 1.f },
    { "regenPerSec",      CF_FLOAT, &C.regenPerSec,      1.f, 500.f },
    { "regenDelay",       CF_FLOAT, &C.regenDelay,       0.f, 20.f },
    { "jumpRound",        CF_FLOAT, &C.jumpRound,        1.f, 200.f },
    { "god",              CF_BOOL,  &C.god,              0.f, 1.f },
    { "customMaxHpOn",    CF_BOOL,  &C.customMaxHpOn,    0.f, 1.f },
    { "customMaxHp",      CF_FLOAT, &C.customMaxHp,      10.f, 999999.f },
    { "playerSpeedMul",   CF_FLOAT, &C.playerSpeedMul,   1.f, 20.f },
    { "selfPointsMul",    CF_FLOAT, &C.selfPointsMul,    0.1f, 100.f },
    { "loopMode",         CF_BOOL,  &C.loopMode,         0.f, 1.f },
    { "fly",              CF_BOOL,  &C.fly,              0.f, 1.f },
    { "noclip",           CF_BOOL,  &C.noclip,           0.f, 1.f },
    { "flySpeed",         CF_FLOAT, &C.flySpeed,         2.f, 40.f },
    { "antiAim",          CF_BOOL,  &C.antiAim,          0.f, 1.f },
    { "aaYawSpeed",       CF_FLOAT, &C.aaYawSpeed,       0.f, 2000.f },
    { "aaBaseYaw",        CF_FLOAT, &C.aaBaseYaw,       -180.f, 180.f },
    { "aaMaxYaw",         CF_FLOAT, &C.aaMaxYaw,        -180.f, 180.f },
    { "aaMinYaw",         CF_FLOAT, &C.aaMinYaw,        -180.f, 180.f },
    { "aaPitch",          CF_FLOAT, &C.aaPitch,         -90.f, 90.f },
    { "antiFly",          CF_BOOL,  &C.antiFly,          0.f, 1.f },
    { "antiCrash",        CF_BOOL,  &C.antiCrash,        0.f, 1.f },
    { "thirdPerson",      CF_BOOL,  &C.thirdPerson,      0.f, 1.f },
    { "tpDist",           CF_FLOAT, &C.tpDist,           1.f, 12.f },
    { "tpFov",            CF_FLOAT, &C.tpFov,           45.f, 120.f },
    { "tpKey",            CF_INT,   &C.tpKey,            0.f, 254.f },
    { "forceFullAuto",    CF_BOOL,  &C.forceFullAuto,    0.f, 1.f },
    { "meleeNoCd",        CF_BOOL,  &C.meleeNoCd,        0.f, 1.f },
    { "meleeWeaponSel",   CF_INT,   &C.meleeWeaponSel,   0.f, 3.f },
    { "meleeAbilitySel",  CF_INT,   &C.meleeAbilitySel,  0.f, 3.f },
    { "buffSel",          CF_INT,   &C.buffSel,          0.f, 6.f },
    { "magnetOn",         CF_BOOL,  &C.magnetOn,         0.f, 1.f },
    { "magnetMode",       CF_INT,   &C.magnetMode,       0.f, 1.f },
    { "magnetDist",       CF_FLOAT, &C.magnetDist,       3.f, 15.f },
    { "magnetAutoFreeze", CF_BOOL,  &C.magnetAutoFreeze, 0.f, 1.f },
    { "magnetKey",        CF_INT,   &C.magnetKey,        0.f, 254.f },
    { "ghostInvis",       CF_BOOL,  &C.ghostInvis,       0.f, 1.f },
    { "infAirDash",       CF_BOOL,  &C.infAirDash,       0.f, 1.f },
    { "dashKey",          CF_INT,   &C.dashKey,          1.f, 254.f },
    { "infDoubleJump",    CF_BOOL,  &C.infDoubleJump,    0.f, 1.f },
    { "unlockAllParkour", CF_BOOL,  &C.unlockAllParkour, 0.f, 1.f },
    { "jumpMul",          CF_FLOAT, &C.jumpMul,          0.5f, 5.f },
    { "gravityMul",       CF_FLOAT, &C.gravityMul,       0.1f, 2.f },
    { "wesp",             CF_BOOL,  &C.wesp,             0.f, 1.f },
    { "wespMysteryBox",   CF_BOOL,  &C.wespMysteryBox,   0.f, 1.f },
    { "wespPower",        CF_BOOL,  &C.wespPower,        0.f, 1.f },
    { "wespPerk",         CF_BOOL,  &C.wespPerk,         0.f, 1.f },
    { "wespUpgrade",      CF_BOOL,  &C.wespUpgrade,      0.f, 1.f },
    { "wespPowerUp",      CF_BOOL,  &C.wespPowerUp,      0.f, 1.f },
    { "wespQuest",        CF_BOOL,  &C.wespQuest,        0.f, 1.f },
    { "wespWallBuy",      CF_BOOL,  &C.wespWallBuy,      0.f, 1.f },
    { "wespVending",      CF_BOOL,  &C.wespVending,      0.f, 1.f },
    { "wespMaxDist",      CF_FLOAT, &C.wespMaxDist,     20.f, 300.f },
    { "wespDist",         CF_BOOL,  &C.wespDist,         0.f, 1.f },
    { "radarOn",          CF_BOOL,  &C.radarOn,          0.f, 1.f },
    { "radarPos",         CF_INT,   &C.radarPos,         0.f, 3.f },
    { "radarSize",        CF_FLOAT, &C.radarSize,      120.f, 260.f },
    { "radarRange",       CF_FLOAT, &C.radarRange,      20.f, 120.f },
    { "offscreenArrows",  CF_BOOL,  &C.offscreenArrows,  0.f, 1.f },
    { "offscreenRange",   CF_FLOAT, &C.offscreenRange,  15.f, 120.f },
    { "espTeammates",     CF_BOOL,  &C.espTeammates,     0.f, 1.f },
    { "colTeammate",      CF_INT,   &C.colTeammate,      0.f, 16777215.f },
    { "islandBuffs",      CF_BOOL,  &C.islandBuffs,      0.f, 1.f },
    { "islandFps",        CF_BOOL,  &C.islandFps,        0.f, 1.f },
    { "crosshairOn",      CF_BOOL,  &C.crosshairOn,      0.f, 1.f },
    { "crosshairStyle",   CF_INT,   &C.crosshairStyle,   0.f, 2.f },
    { "crosshairSize",    CF_FLOAT, &C.crosshairSize,    4.f, 24.f },
    { "crosshairGap",     CF_FLOAT, &C.crosshairGap,     0.f, 14.f },
    { "crosshairThick",   CF_FLOAT, &C.crosshairThick,   1.f, 4.f },
    { "colCrosshair",     CF_INT,   &C.colCrosshair,     0.f, 16777215.f },
    { "hitMarkerOn",      CF_BOOL,  &C.hitMarkerOn,      0.f, 1.f },
    { "zombieScaleMul",   CF_FLOAT, &C.zombieScaleMul,   0.3f, 3.f },
    { "lookPreset",       CF_INT,   &C.lookPreset,       0.f, 5.f },
    { "noFog",            CF_BOOL,  &C.noFog,            0.f, 1.f },
    { "fullbright",       CF_BOOL,  &C.fullbright,       0.f, 1.f },
    { "weatherSel",       CF_INT,   &C.weatherSel,       0.f, 6.f },
    { "freecamOn",        CF_BOOL,  &C.freecamOn,        0.f, 1.f },
    { "freecamSpeed",     CF_FLOAT, &C.freecamSpeed,     2.f, 50.f },
    { "freecamKey",       CF_INT,   &C.freecamKey,       0.f, 254.f },
    { "timeScaleOn",      CF_BOOL,  &C.timeScaleOn,      0.f, 1.f },
    { "timeScale",        CF_FLOAT, &C.timeScale,        0.1f, 5.f },
    { "timeScaleKey",     CF_INT,   &C.timeScaleKey,     0.f, 254.f },
    { "uiLang",           CF_INT,   &C.uiLang,           0.f, 2.f },
};

static bool ReadConfigFile(const char* path, bool silent, bool validateOnly) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        if (!silent) g_cfgStatusId = errno == ENOENT ? CFG_ST_NOT_FOUND : CFG_ST_READ_FAIL;
        return false;
    }
    // Field pointers refer to live settings. Defer every assignment until EOF.
    struct Change { const CfgField* field; double value; };
    std::vector<Change> pending;
    bool valid = true;
    bool firstLine = true, marked = false, complete = false;
    std::vector<const void*> seen;
    char line[256];
    for (int ch = fgetc(f); valid && ch != EOF; ch = fgetc(f)) {
        size_t n = 0;
        while (ch != EOF && ch != '\n') {
            if (!ch || n == sizeof(line) - 1) { valid = false; break; }
            line[n++] = (char)ch;
            ch = fgetc(f);
        }
        if (!valid) break;
        line[n] = 0;
        char* key = line;
        if (firstLine && n >= 3 && !memcmp(line, "\xEF\xBB\xBF", 3)) key += 3;
        firstLine = false;
        while (n > (size_t)(key - line) && strchr(" \t\r", line[n-1])) line[--n] = 0;
        key += strspn(key, " \t\r");
        if (!*key) continue;
        if (!strcmp(key, ";format=1")) { marked = true; continue; }
        if (!strcmp(key, ";complete")) { complete = true; continue; }
        if (*key == ';' || *key == '#') continue;
        if (!strcmp(key, "[MortuusMod]")) continue;
        char* eq = strchr(key, '=');
        if (!eq || eq == key) { valid = false; break; }
        char* val = eq + 1;
        while (eq > key && (eq[-1] == ' ' || eq[-1] == '\t')) --eq;
        *eq = 0;
        for (const auto& e : kCfgFields) {
            if (strcmp(key, e.key)) continue; // tolerate newer keys
            char* tail = nullptr;
            errno = 0;
            double value = e.tp == CF_FLOAT ? strtof(val, &tail)
                                              : (double)strtol(val, &tail, 10);
            if (errno || tail == val || *tail || !std::isfinite(value) ||
                (e.tp == CF_BOOL && value != 0 && value != 1)) {
                valid = false;
                break;
            }
            if (std::find(seen.begin(), seen.end(), &e) == seen.end()) seen.push_back(&e);
            pending.push_back({&e, (std::max)((double)e.lo, (std::min)((double)e.hi, value))});
            break;
        }
    }
    bool readError = ferror(f) != 0;
    if (fclose(f) != 0) readError = true;
    if (readError || !valid || pending.empty() || (marked && !complete)) {
        if (!silent) g_cfgStatusId = readError ? CFG_ST_READ_FAIL : CFG_ST_INVALID;
        return false;
    }
    if (validateOnly) return seen.size() == sizeof(kCfgFields) / sizeof(kCfgFields[0]);
    for (const auto& change : pending) {
        const auto& e = *change.field;
        if (e.tp == CF_BOOL) *(bool*)e.ptr = change.value != 0;
        else if (e.tp == CF_FLOAT) *(float*)e.ptr = (float)change.value;
        else *(int*)e.ptr = (int)change.value;
    }
    g_cfgStatusId = CFG_ST_LOADED;
    return true;
}

static bool LoadConfigFile(bool silent) {
    char path[MAX_PATH]{};
    ConfigFilePath(path, MAX_PATH);
    return ReadConfigFile(path, silent, false);
}

static bool SaveConfigFile() {
    char path[MAX_PATH]{};
    ConfigFilePath(path, MAX_PATH);
    g_cfgStatusId = CFG_ST_SAVE_FAIL;
    std::string dest(path);
    // Keep the previous file intact until the new one has been flushed and closed.
    char temp[MAX_PATH]{};
    auto dir = dest.substr(0, dest.find_last_of('\\'));
    if (!GetTempFileNameA(dir.c_str(), "cfg", 0, temp)) return false;
    FILE* f = fopen(temp, "w");
    bool ok = f != nullptr;
    if (f) {
        ok = ok && fprintf(f, ";format=1\n[MortuusMod]\n") >= 0;
        for (const auto& cf : kCfgFields) {
            if (cf.tp == CF_BOOL) ok = ok && fprintf(f, "%s=%d\n", cf.key, *(bool*)cf.ptr ? 1 : 0) >= 0;
            else if (cf.tp == CF_INT) ok = ok && fprintf(f, "%s=%d\n", cf.key, *(int*)cf.ptr) >= 0;
            else ok = ok && fprintf(f, "%s=%.4f\n", cf.key, *(float*)cf.ptr) >= 0;
        }
        ok = ok && fprintf(f, ";complete\n") >= 0;
        if (fclose(f) != 0) ok = false;
    }
    // Only complete, parseable files may replace the recovery copy.
    const std::string backup = dest + ".bak";
    const std::string staged = std::string(temp) + ".bak";
    if (ok) ok = ReadConfigFile(temp, true, true);
    bool rotate = ok && ReadConfigFile(dest.c_str(), true, true);
    if (rotate) ok = CopyFileA(dest.c_str(), staged.c_str(), TRUE) != FALSE;
    if (!ok || !MoveFileExA(temp, dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temp);
        if (rotate && ok) DeleteFileA(staged.c_str());
        return false;
    }
    if (rotate && !MoveFileExA(staged.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // The primary file is already committed. Keep the previous backup intact.
        DeleteFileA(staged.c_str());
        g_cfgStatusId = CFG_ST_BACKUP_FAIL;
        return true;
    }
    g_cfgStatusId = CFG_ST_SAVED;
    return true;
}

static bool DeleteConfigFile() {
    char path[MAX_PATH]{};
    ConfigFilePath(path, MAX_PATH);
    if (!ConfigFileExists()) {
        g_cfgStatusId = CFG_ST_NONE_DEL;
        return false;
    }
    if (DeleteFileA(path)) {
        g_cfgStatusId = CFG_ST_DELETED;
        L("cfg: deleted %s", path);
        return true;
    }
    g_cfgStatusId = CFG_ST_DEL_FAIL;
    L("cfg: delete failed err=%lu (%s)", GetLastError(), path);
    return false;
}

static bool g_godPatched = false;
static bool g_menuOpen = false;
static bool g_running = true;
static HWND g_ov = nullptr, g_game = nullptr;
static HMODULE g_self = nullptr;
static int g_tab = 0;
static const wchar_t* TabLabel(int i) {
    static const wchar_t* kSC[11] = { L"视觉", L"自瞄", L"子弹追踪", L"武器", L"敌人", L"波次", L"玩家", L"卡牌", L"枪械", L"配置", L"其它" };
    static const wchar_t* kTC[11] = { L"視覺", L"自瞄", L"子彈追蹤", L"武器", L"敵人", L"波次", L"玩家", L"卡牌", L"槍械", L"設定", L"其它" };
    static const wchar_t* kEN[11] = { L"Visuals", L"Aimbot", L"Bullet Track", L"Weapon", L"Enemy", L"Waves", L"Player", L"Cards", L"Guns", L"Config", L"Misc" };
    if (i < 0 || i >= 11) return L"";
    return (C.uiLang == 1) ? kTC[i] : ((C.uiLang == 2) ? kEN[i] : kSC[i]);
}
static int g_gunPage = 0;
static bool g_gunFire[9] = {};
static int  g_gunSel = 0;
static bool g_gunTake = false;
static bool g_gunPrev = false, g_gunNext = false;
enum CardCategory { CARD_CAT_BUILTIN = 0, CARD_CAT_WPN_MELEE = 1, CARD_CAT_EXTRA = 2 };
enum ExtraCardKind { EX_NONE = 0, EX_WPN_UPG, EX_MELEE_UPG, EX_PERK_MACHINE, EX_CANDY, EX_BOOST, EX_OPTIC };
struct CardEntry {
    std::string id;
    std::string title;
    std::string desc;
    std::string prereq;
    int rarity = 0;       // 0=Common 1=Rare 2=Epic
    int maxStacks = 0;    // 0=infinite, >0=cap
    int stacks = 0;       // live stacks from game memory
    int minRound = 0;
    int elem = 0;         // 0=None 1=Lightning 2=Mechanical 3=Fire 4=Ice 5=Wind
    bool isAbility = false;
    bool canTake = true;
    ExtraCardKind exKind = EX_NONE;
    int exVal = 0;
};
struct CardSnapshot {
    std::vector<CardEntry> builtin;   // bve.bxrr (all built-in roguelike upgrade cards)
    std::vector<CardEntry> wpnMelee;  // brz.buqe (weapon) + bsd.busm (melee) upgrade cards
    std::vector<CardEntry> extra;     // btd perks + bve candy + bve permanent boosts + xs optics
    int ownedUnique = 0;              // bve.bxru.Count (official Scoreboard/Draft unique cards)
    int ownedTotal = 0;               // bve.uuw() (official total stacks)
    int draftOffers = 0;              // current DungeonRoguelike offers count
    bool inMatch = false;
    DWORD stamp = 0;
};
static CRITICAL_SECTION g_cardCs;
static bool g_cardCsInit = false;
static CardSnapshot g_cardSnap;
static volatile LONG g_cardSnapDirty = 1;
static void* volatile g_liveRogue = nullptr;
static DWORD g_lastMtCardMs = 0;

static int  g_cardCat = 0;
static int  g_cardPage = 0;
static int  g_cardSel = 0;
static bool g_cardCatBtn[3] = {};
static bool g_cardFire[9] = {};
static bool g_cardTake = false;
static std::vector<std::string> g_allQueue;
static int  g_allTotal = 0;
static DWORD g_allNext = 0;
static bool g_cardPrev = false, g_cardNext = false, g_cardRand = false;
static bool g_cardDraftTry = false;

// mouse & input state (latched per 4ms loop so fast taps never get lost between frames)
static int g_mx = 0, g_my = 0;
static bool g_mdown = false, g_mprev = false;
static bool g_clickLatch = false;
static int g_clickX = 0, g_clickY = 0;
static int g_dragRow = -1;
static bool g_keyLatch[256] = {};
static bool g_keyPrev[256] = {};
static bool g_jumpRoundFire = false;
static bool g_bindAimKey = false;
static bool g_bindBtKey = false;
static bool g_bindRefillKey = false;
static bool g_bindTpKey = false;
static bool g_bindMagnetKey = false;
static bool g_bindDashKey = false;
static bool g_summonFire = false;
static bool g_meleeWpnApply = false;
static bool g_meleeAbilApply = false;
static bool g_buffDropFire = false;
static bool g_buffInstantFire = false;
static bool g_buffMagnetFire = false;
static bool g_repairBarricadesFire = false;
static bool g_enterMotherBossFire = false;
static bool g_worldTpFire = false;
static bool g_worldInteractFire = false;
static bool g_worldRescanFire = false;
static int  g_worldCatFilter = 0; // 0=All, 1=Machines, 2=Quest/Boss, 3=Wall/Vend
static int  g_worldPage = 0;
static int  g_worldSel = 0;
static void* g_worldSelObj = nullptr;
static std::wstring g_worldToast;
static DWORD g_worldToastUntil = 0;
static CRITICAL_SECTION g_bmCs;
static bool g_bmCsInit = false;
static void SetWorldToast(const std::wstring& msg, DWORD ms = 4000) {
    if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
    g_worldToast = msg;
    g_worldToastUntil = GetTickCount() + ms;
    if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
}
static bool g_worldCatBtn[4] = {};
static bool g_worldListFire[8] = {};
static bool g_worldPrev = false, g_worldNext = false;
struct TpBookmark { bool valid = false; V3 pos{}; };
static TpBookmark g_bookmarks[3];
static bool g_bmSaveFire[3] = {};
static bool g_bmTpFire[3] = {};
static void* volatile g_liveInteractor = nullptr;
static bool g_hookedInteractor = false;
static bool g_mpTpAllFire = false;
static bool g_mpFreezeAllFire = false;
static bool g_mpUnfreezeAllFire = false;
static bool g_mpKillAllFire = false;
static bool g_resetLoopCyclesFire = false;
static volatile LONG g_inManualSummon = 0;
static volatile LONG g_mpIsHost = 1;           // 1 in solo or when host
static volatile LONG g_mpInLobby = 0;
static volatile LONG g_hostPolicyAntiFly = 0;  // enforced on non-host when host enables antiFly
static volatile LONG g_hostPolicyAntiCrash = 0;// enforced on non-host when host enables antiCrash
static volatile LONG g_hostPolicyFreeze = 0;   // enforced on non-host when host freezes all players
static volatile LONG g_mpFreezeAll = 0;        // host-side freeze toggle
static DWORD g_nonHostWarnUntil = 0;           // toast timer when non-host clicks Anti-Fly / Anti-Crash
static int   g_nonHostWarnKind = 0;            // 1 = Anti-Fly, 2 = Anti-Crash
static DWORD g_greyClickStartMs = 0;           // 10s rolling window start for clicking grey Anti-Crash buttons
static int   g_greyClickCount = 0;             // click count inside 10s window
static DWORD g_greyPenaltyToastUntil = 0;      // toast timer after -20 HP surprise triggers
struct MpPlayerInfo {
    std::string name;
    uint64_t steamId = 0;
    uint32_t netId = 0;
    int slot = -1;
    bool isMe = false;
    bool isHost = false;
    bool hasMod = false;
    bool alive = true;
    int lifeState = 0; // 0=Up, 1=Downed, 2=BledOut
    float hp = 100.f, maxHp = 100.f;
    int points = 0;
    V3 pos{};
    bool hasPos = false;
    bool frozen = false;
    void* npPtr = nullptr;
};
struct MpSnapshot {
    std::vector<MpPlayerInfo> players;
    bool inLobby = false;
    bool isHost = true;
    bool policyAntiFly = false;
    bool policyAntiCrash = false;
    bool policyFreeze = false;
};
static MpSnapshot g_mpSnap;
static CRITICAL_SECTION g_mpCs;
static bool g_mpCsInit = false;
static bool CopyMpSnapshot(MpSnapshot* out) {
    if (!out || !g_mpCsInit) return false;
    EnterCriticalSection(&g_mpCs);
    *out = g_mpSnap;
    LeaveCriticalSection(&g_mpCs);
    return true;
}
// v3.7 Live Teammate Fast Snapshot (60Hz for Teammate ESP & 2D Radar)
struct TeammateSnap {
    void* npPtr = nullptr;
    std::string name;
    V3 pos{};
    float hp = 100.f, maxHp = 100.f;
    int lifeState = 0; // 0=Up, 1=Downed, 2=BledOut
    bool alive = true;
};
static std::vector<TeammateSnap> g_mates;
static CRITICAL_SECTION g_mateCs;
static bool g_mateCsInit = false;
// v3.7 Targeted Single-Player Co-op State & Controls
static void* g_mpSelPtr = nullptr;
static uint64_t g_mpSelSteamId = 0;
static std::string g_mpSelName;
static bool g_mpSelHasMod = false;
static bool g_mpSelIsMe = false;
static int g_mpSelIdx = 0;
static bool g_mpSingleTpToFire = false;
static bool g_mpSinglePullFire = false;
static bool g_mpSingleReviveFire = false;
static bool g_mpSinglePtsFire = false;
static bool g_mpSingleFreezeFire = false;
static bool g_mpSingleKillFire = false;
static bool g_mpSingleSpecFire = false;
static std::map<void*, V3> g_mpSingleFrozen; // per-player freeze targets (main thread)
static uint64_t g_mySteamId = 0;
static uint32_t g_mpCmdSeq = 0;
static std::string g_pendingMpCmd;           // published on Steam Lobby "mm_cmd" (10Hz)
static bool g_remoteFrozenMe = false;        // set by incoming "frz" command
static V3 g_remoteFrozenPos{};
static void* volatile g_spectateNp = nullptr;
static std::string g_spectateName;
static void QueueMpLobbyCmd(const char* op, uint64_t dstSteamId, V3 pos = V3{}, int ival = 0) {
    char buf[160];
    uint32_t seq = ++g_mpCmdSeq;
    snprintf(buf, sizeof(buf), "s=%u;o=%s;d=%llu;x=%.2f;y=%.2f;z=%.2f;v=%d",
             seq, op ? op : "", (unsigned long long)dstSteamId, pos.x, pos.y, pos.z, ival);
    g_pendingMpCmd = buf;
}
// v3.7 HUD Telemetry (Dynamic Island Buffs/FPS + Hit/Headshot Marker)
static float g_activeBuffSec[7] = {};
static volatile LONG g_gameFps = 0;
static volatile DWORD g_hitMarkerUntil = 0;
static volatile LONG g_hitMarkerHead = 0;
// v3.7 Freecam, TimeScale, Environment & Avatar Look State
static bool g_bindFreecamKey = false;
static bool g_bindTimeKey = false;
static volatile LONG g_fcRawDx = 0, g_fcRawDy = 0;
static bool g_weatherApplyFire = false;
static bool g_lookPieces[7] = { true, true, true, true, true, true, true };
static bool g_lookApplyFire = false;
static bool g_lookResetFire = false;
static std::string g_appliedLookStr;
static bool g_hasAppliedLook = false;
static void* volatile g_liveTpAvatar = nullptr;
#define OFF_SCORE_INF   0x20
#define OFF_SCORE_HIT   0x30
#define OFF_SCORE_KILL  0x34
#define OFF_SCORE_HEAD  0x38
#define OFF_SCORE_PTS   0x40
#define OFF_SCORE_EARN  0x44
static void* g_scoreObj = nullptr;
static bool g_scoreSaved = false;
static unsigned char g_origScoreInf = 0;
static int g_origScoreHit = 10, g_origScoreKill = 100, g_origScoreHead = 150;
static std::wstring g_mpToast;
static DWORD g_mpToastUntil = 0;
static void SetMpToast(const std::wstring& msg, DWORD ms = 3500) {
    if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
    g_mpToast = msg;
    g_mpToastUntil = GetTickCount() + ms;
    if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
}
static int g_colorPickIdx = -1;
static float g_colorHue = 0.f, g_colorSat = 1.f, g_colorVal = 1.f;
static int g_colorDragMode = 0; // 0=none, 1=SV square, 2=Hue bar
static float g_menuX = -1.f, g_menuY = -1.f;
static bool g_menuDragging = false;
static float g_menuDragOffX = 0.f, g_menuDragOffY = 0.f;
static int g_mainCat = 0;
static int g_catSub[7] = { 0, 0, 0, 0, 0, 0, 0 };
static int g_gunCat = 0;       // 0=Vanilla, 1=Modded, 2=Wonder
static bool g_gunCatBtn[3] = {};
static void* FhInst();
static std::wstring g_tooltipText;
static float g_tooltipX = 0.f, g_tooltipY = 0.f;
static int g_hotkeyPrev[256] = { 0 };
static int g_waveRemain = 0;

// saved originals for restore
struct Saved {
    unsigned char devGod = 0, devOneHit = 0, devFree = 0;
    float devDmg = 1.f, devPts = 1.f, devSpd = 1.f;
    unsigned char gunMag = 0, gunRes = 0, gunRecoil = 0, gunSpread = 0;
    float gunRate = 1.f;
    bool haveDev = false, haveGun = false, haveWaves = false;
    int wHardCap = 520; float wConcurrent = 0.85f, wSpawn = 0.3f;
    unsigned char wRegen = 1; float wRegenDelay = 4.f, wRegenPerSec = 30.f;
    float wWalk = 1.7f, wRun = 3.9f, wSprint = 5.4f;
    bool haveBmt = false; unsigned char bmtV = 0, bmtW = 0, bmtX = 0;
    bool haveBaseMaxHp = false;
    float baseMaxHp = 100.f;
    bool haveBnbElem = false; unsigned char bnbElem[6]{};
    bool haveBz = false; V3 bzGravity{ 0.f, -30.f, 0.f };
    bool haveTpBase = false;
    float caDef = 0.f, caMin = 0.f, caMax = 0.f, caDistSharp = 10.f, caFrmX = 0.f, caFrmY = 0.f, camBaseFov = 90.f;
    int caObsMask = -1;
    unsigned char caBcko = 0;
};
static Saved S;
static volatile float g_aaVisYaw = 0.f;

// ------------------------------------------------------------------ small helpers
template <typename T> static T Rd(void* base, size_t off) { T v{}; if (base) memcpy(&v, (char*)base + off, sizeof(T)); return v; }
template <typename T> static void Wr(void* base, size_t off, T v) { if (base) memcpy((char*)base + off, &v, sizeof(T)); }

// Every UnityEngine.Object subclass holds its native C++ pointer (m_CachedPtr) at +0x10.
// Unity zeroes m_CachedPtr when Destroy() runs; checking it prevents background-thread UAF crashes.
static bool UnityAlive(void* obj) {
    if (!obj || IsBadReadPtr(obj, 0x20)) return false;
    void* cached = nullptr;
    memcpy(&cached, (char*)obj + 0x10, 8);
    return cached != nullptr && !IsBadReadPtr(cached, 0x10);
}

static std::string ClsName(void* o) {
    if (!o) return "null";
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    if (!k) return "?";
    const char* n = g_api.class_get_name(k);
    const char* ns = g_api.class_get_namespace(k);
    return (ns && *ns) ? std::string(ns) + "." + n : std::string(n);
}

static float StF(Il2CppClass* k, const char* name) {
    FieldInfo* f = FindField(k, name); if (!f) return 0.f;
    float v = 0; g_api.field_static_get_value(f, &v); return v;
}
static unsigned char StB(Il2CppClass* k, const char* name) {
    FieldInfo* f = FindField(k, name); if (!f) return 0;
    unsigned char v = 0; g_api.field_static_get_value(f, &v); return v;
}
static void SetStF(Il2CppClass* k, const char* name, float v) {
    FieldInfo* f = FindField(k, name); if (f) g_api.field_static_set_value(f, &v);
}
static void SetStB(Il2CppClass* k, const char* name, unsigned char v) {
    FieldInfo* f = FindField(k, name); if (f) g_api.field_static_set_value(f, &v);
}
static void SetStI(Il2CppClass* k, const char* name, int v) {
    FieldInfo* f = FindField(k, name); if (f) g_api.field_static_set_value(f, &v);
}

static Il2CppObject* InvokeObj(const MethodInfo* m, void* obj, void** argv, Il2CppObject** exc) {
    if (!m) return nullptr;
    if (!IsGameMainThread()) return nullptr;
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, obj, argv, &e);
    if (exc) *exc = e;
    return r;
}
static void InvokeVoid(const MethodInfo* m, void* obj, void** argv) { InvokeObj(m, obj, argv, nullptr); }

static bool GetV3(const MethodInfo* m, void* obj, V3* out) {
    if (!m || !obj) return false;
    Il2CppObject* r = InvokeObj(m, obj, nullptr, nullptr);
    if (!r) return false;
    memcpy(out, (char*)r + 0x10, 12);
    return true;
}
static bool GetF(const MethodInfo* m, void* obj, float* out) {
    if (!m || !obj) return false;
    Il2CppObject* r = InvokeObj(m, obj, nullptr, nullptr);
    if (!r) return false;
    memcpy(out, (char*)r + 0x10, 4);
    return true;
}

static std::vector<void*> FindAll(Il2CppClass* k) {
    std::vector<void*> out;
    if (!k || !G.mFindAllByType || !IsGameMainThread()) return out;
    Il2CppType* t = g_api.class_get_type(k);
    if (!t) return out;
    Il2CppObject* typeObj = g_api.type_get_object(t);
    if (!typeObj) return out;
    void* argv[1] = { typeObj };
    Il2CppObject* arr = InvokeObj(G.mFindAllByType, nullptr, argv, nullptr);
    if (!arr) return out;
    int32_t len = g_api.array_length(arr);
    out.reserve(len);
    for (int32_t i = 0; i < len; ++i) {
        void* it = nullptr; memcpy(&it, (char*)arr + 0x20 + (size_t)i * 8, 8);
        if (it) out.push_back(it);
    }
    return out;
}

// ------------------------------------------------------------------ resolution
static bool ResolveAll(bool firstTime) {
    G.cObj = FindClass("UnityEngine", "Object");
    G.cCamera = FindClass("UnityEngine", "Camera");
    G.cCursor = FindClass("UnityEngine", "Cursor");
    if (G.cCursor) {
        G.mSetLockState = FindMethod(G.cCursor, "set_lockState", 1);
        G.mSetCursorVis = FindMethod(G.cCursor, "set_visible", 1);
    }
    G.cComp = FindClass("UnityEngine", "Component");
    G.cGameObject = FindClass("UnityEngine", "GameObject");
    G.cTr = FindClass("UnityEngine", "Transform");
    G.cZombie = FindClass("", "ceb");
    G.cBlb = FindClass("", "btg");
    G.cStats = FindClass("", "EnemyStats");
    if (!G.cStats) G.cStats = FindClass("Game.Shared", "EnemyStats");
    G.cWaves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    G.cRogue = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    if (G.cRogue) {
        G.mRogueList = FindMethod(G.cRogue, "upl", 0);
        G.mRoguePick = FindMethod(G.cRogue, "uqu", 1);
        G.mRogueRoll = FindMethod(G.cRogue, "uqq", 1);
        G.mRogueApplyStats = FindMethod(G.cRogue, "upz", 0);
    }
    G.cDev = FindClass("Brutalist.Dungeon", "DevCheats");
    G.cGun = FindClass("Brutalist.Guns", "GunDebug");
    G.cScore = FindClass("", "bnn");
    if (G.cScore) {
        G.mScoreSet = FindMethod(G.cScore, "rao", 2);
        G.mScoreEie = FindMethod(G.cScore, "Add", 1);
        G.mScoreNqf = nullptr;
    }
    G.cPool = FindClass("", "bvg");
    if (G.cPool) {
        G.mCardCanTake    = FindMethod(G.cPool, "uvd", 1);    // bvg.uvd(bvd) -> bool (CanTake)
        G.mCardFind       = FindMethod(G.cPool, "usy", 1);    // bvg.usy(string) -> bvd
        G.mCardStacks     = FindMethod(G.cPool, "Stacks", 1); // bvg.Stacks(string) -> int
        G.mCardTotalOwned = FindMethod(G.cPool, "uvn", 0);    // bvg.uvn() -> int
        G.mCardUnlockElem = FindMethod(G.cPool, "uvf", 1);    // bvg.uvf(DungeonElement) -> void
        G.mCardAddCandy   = FindMethod(G.cPool, "uvp", 1);    // bvg.uvp(CandyStat) -> void
        G.mCardAddBoost   = FindMethod(G.cPool, "uvu", 1);    // bvg.uvu(BoostStat) -> void
        G.mCardGive       = FindMethod(G.cPool, "uvm", 1);    // bvg.uvm(string) -> void (official grant)
        G.mCardPtsMul     = FindMethod(G.cPool, "utl", 0);    // local points multiplier getter
        L("resolve card pool bvg=%p canTake=%p find=%p stacks=%p give=%p unlockElem=%p candy=%p boost=%p",
          (void*)G.cPool, (void*)G.mCardCanTake, (void*)G.mCardFind, (void*)G.mCardStacks,
          (void*)G.mCardGive, (void*)G.mCardUnlockElem, (void*)G.mCardAddCandy, (void*)G.mCardAddBoost);
    }
    G.cBmt = FindClass("", "buy");
    G.cBjw = FindClass("", "bsb");
    if (G.cBjw) {
        G.mWpnUpgApply  = FindMethod(G.cBjw, "stq", 2);
        G.mWpnUpgCurIdx = FindMethod(G.cBjw, "ste", 0);
        G.mWpnUpgStacks = FindMethod(G.cBjw, "Stacks", 2);
    }
    G.cMeleeUpg = FindClass("", "bsf");
    if (G.cMeleeUpg) {
        G.mMeleeUpgApply = FindMethod(G.cMeleeUpg, "svc", 2);
    }
    G.cPerks = FindClass("", "btf");
    if (G.cPerks) {
        G.mPerkGive = FindMethod(G.cPerks, "thd", 1);
        G.mPerkHas  = FindMethod(G.cPerks, "tgx", 1);
        G.mPerkName = FindMethod(G.cPerks, "thc", 1);
    }
    G.cOpticsCat = FindClass("", "xt");
    G.cPlayerOptic = FindClass("Brutalist.Guns", "PlayerOptic");
    if (G.cPlayerOptic) {
        G.mOpticEquip = FindMethod(G.cPlayerOptic, "Equip", 3);
    }
    L("resolve extra cards wpn=%p(%p) melee=%p(%p) perks=%p(%p) optics=%p(%p)",
      (void*)G.cBjw, (void*)G.mWpnUpgApply, (void*)G.cMeleeUpg, (void*)G.mMeleeUpgApply,
      (void*)G.cPerks, (void*)G.mPerkGive, (void*)G.cPlayerOptic, (void*)G.mOpticEquip);
    G.cBoj = FindClass("", "bwn");
    G.cBni = FindClass("", "bvn");
    G.cBvy = FindClass("", "cea");
    G.cBwk = FindClass("", "cem");
    G.cBwl = FindClass("", "cen");
    G.cBwm = FindClass("", "ceo");
    G.cBwn = FindClass("", "cep");
    G.cBwo = FindClass("", "ceq");
    G.cBnh = FindClass("", "bvm");
    G.cBmq = FindClass("", "buv");
    G.cCq = FindClass("", "cq");
    G.cBz = FindClass("", "bz");
    if (G.cBz) G.mBzSetSpeed = FindMethod(G.cBz, "cxl", 2);
    G.cBub = FindClass("", "bud");
    if (G.cBub) G.mBubSpawn = FindMethod(G.cBub, "Spawn", 10);
    G.cGate = FindClass("Brutalist.Dungeon", "DungeonGate");
    if (G.cGate) G.mGateOpen = FindMethod(G.cGate, "Open", 0);
    G.cFh = FindClass("", "xm");
    if (G.cFh) {
        G.mFhDya = FindMethod(G.cFh, "jjg", 0);
        G.mFhRefill = FindMethod(G.cFh, "jla", 0);
        G.mFhMaxRes = FindMethod(G.cFh, "jkx", 1);
        G.mGunGiveDzg = FindMethod(G.cFh, "jkn", 2);
        G.mGunGiveDza = FindMethod(G.cFh, "jkg", 1);
        G.mGunGiveDzv = FindMethod(G.cFh, "Equip", 2);
    }
    G.cZk = FindClass("", "zl");
    if (G.cZk) {
        G.fZkMap = FindField(G.cZk, "blmu");
        G.mZkMount = FindMethod(G.cZk, "kix", 3);
    }
    G.cYt = FindClass("", "yu");
    if (G.cYt) {
        G.mYtAll = FindMethod(G.cYt, "All", 0);
        G.mYtGet = FindMethod(G.cYt, "kdw", 1);
    }
    G.cModSync = FindClass("Brutalist.Modding", "ModdedSync");
    if (G.cModSync) {
        G.fModSyncGuns = FindField(G.cModSync, "bfhw");
    }
    if (firstTime) {
        L("resolve mod guns: zl=%p(blmu=%p,kix=%p) yu=%p(All=%p,kdw=%p) modSync=%p(bfhw=%p)",
          (void*)G.cZk, (void*)G.fZkMap, (void*)G.mZkMount,
          (void*)G.cYt, (void*)G.mYtAll, (void*)G.mYtGet,
          (void*)G.cModSync, (void*)G.fModSyncGuns);
    }
    if (G.cBjw) G.mBrzReapply = FindMethod(G.cBjw, "str", 0);
    G.cPhysics = FindClass("UnityEngine", "Physics");
    G.cCollider = FindClass("UnityEngine", "Collider");
    G.cRenderer = FindClass("UnityEngine", "Renderer");
    if (G.cCollider) G.mColliderBounds = FindMethod(G.cCollider, "get_bounds", 0);
    if (G.cRenderer) {
        G.mRendererBounds = FindMethod(G.cRenderer, "get_bounds", 0);
        G.mRndSetEnabled = FindMethod(G.cRenderer, "set_enabled", 1);
        G.mRndForceOff = FindMethod(G.cRenderer, "set_forceRenderingOff", 1);
    }
    if (G.cObj) G.mObjDestroy = FindMethod(G.cObj, "Destroy", 1);
    if (G.cGameObject) {
        G.mGoCtor = FindMethod(G.cGameObject, ".ctor", 1);
        G.mGoGetTr = FindMethod(G.cGameObject, "get_transform", 0);
    }
    if (G.cComp) G.mCompGetCh = FindMethod(G.cComp, "GetComponentsInChildren", 2);
    G.cBcy = FindClass("", "bda");
    if (G.cBcy) {
        G.mBcyCreate  = FindMethod(G.cBcy, "Create", 3);
        G.mBcyDestroy = FindMethod(G.cBcy, "Destroy", 0);
        G.mBcySetGun  = FindMethod(G.cBcy, "mto", 1);
        G.mBcySetTag  = FindMethod(G.cBcy, "mus", 1);
        G.mBcyAnimate = FindMethod(G.cBcy, "Animate", 8);
    }
    G.cQuat = FindClass("UnityEngine", "Quaternion");
    if (G.cQuat) G.mQuatEuler = FindMethod(G.cQuat, "Euler", 3);
    G.cGunState = FindClass("ProceduralGuns", "cka");
    if (!G.cGunState) G.cGunState = FindClass("", "cka");
    G.cCamRig = FindClass("ProceduralGuns", "cje");
    if (!G.cCamRig) G.cCamRig = FindClass("", "cje");
    L("resolve gun state cka=%p camRig=%p", (void*)G.cGunState, (void*)G.cCamRig);
    if (G.cWaves) {
        G.mWaveLcy = FindMethod(G.cWaves, "oea", 2);
        G.mWaveLct = FindMethod(G.cWaves, "odv", 1);
        G.mWaveHp  = FindMethod(G.cWaves, "oeb", 1);
        G.mWaveRate = FindMethod(G.cWaves, "oek", 1);
        G.mWaveKillAll = FindMethod(G.cWaves, "KillAll", 0);
        G.mWaveBeginRound = FindMethod(G.cWaves, "BeginRound", 1);
    }
    if (G.cCq) G.mCqCzl = FindMethod(G.cCq, "dhf", 1);
    if (G.cBjw) G.mElemPki = FindMethod(G.cBjw, "stl", 3);
    if (G.cBoj) {
        G.mEliteSfj = FindMethod(G.cBoj, "vmq", 4);
        G.mBwlCourier = FindMethod(G.cBoj, "vlv", 4);
        if (g_api.class_get_methods && g_api.method_get_param) {
            void* it = nullptr;
            while (const MethodInfo* m = g_api.class_get_methods(G.cBoj, &it)) {
                const char* mn = g_api.method_get_name(m);
                if (!mn || strcmp(mn, "Spawn") != 0 || g_api.method_get_param_count(m) != 7) continue;
                const Il2CppType* t3 = g_api.method_get_param(m, 3);
                const char* tn = (t3 && g_api.type_get_name) ? g_api.type_get_name(t3) : nullptr;
                if (tn && strstr(tn, "Quaternion")) G.mBwlSpawnQ = m;
                else if (tn && strstr(tn, "Single")) G.mBwlSpawnY = m;
            }
        }
    }
    if (G.cBni) {
        G.mBvlSpawn = FindMethod(G.cBni, "uzc", 4);
        G.mBvlBossCnt = FindMethod(G.cBni, "vac", 1);
    }
    if (G.cBnh) G.mBnhDrop = FindMethod(G.cBnh, "uxe", 1);
    if (G.cBmq) G.mBmqDrop = FindMethod(G.cBmq, "umt", 1);
    if (G.cGunState) {
        G.mGunXvm = FindMethod(G.cGunState, "baxw", 0);
        G.mGunXvn = FindMethod(G.cGunState, "baxx", 3);
        G.mGunMaxMag = FindMethod(G.cGunState, "bauq", 0);
        G.mGunSetAmmo = FindMethod(G.cGunState, "baxe", 2);
        FieldInfo* fm = FindField(G.cGunState, "ShotThroughLayers");
        if (fm) { int msk = 0; g_api.field_static_get_value(fm, &msk); G.shotThroughMask = msk; }
    }
    if (G.cPhysics && g_api.class_get_methods && g_api.method_get_param) {
        void* iter = nullptr;
        while (const MethodInfo* m = g_api.class_get_methods(G.cPhysics, &iter)) {
            const char* mn = g_api.method_get_name(m);
            if (!mn) continue;
            int pc = g_api.method_get_param_count(m);
            if (strcmp(mn, "Linecast") == 0) {
                if (pc == 2 && !G.mLinecast2) {
                    G.mLinecast2 = m;
                } else if (pc == 4 && !G.mLinecast4) {
                    const Il2CppType* t2 = g_api.method_get_param(m, 2);
                    const char* tn = (t2 && g_api.type_get_name) ? g_api.type_get_name(t2) : nullptr;
                    if (tn && strstr(tn, "Int32")) G.mLinecast4 = m;
                }
            } else if (strcmp(mn, "Raycast") == 0 && pc == 4 && !G.mRaycast4) {
                const Il2CppType* t0 = g_api.method_get_param(m, 0);
                const Il2CppType* t1 = g_api.method_get_param(m, 1);
                const Il2CppType* t2 = g_api.method_get_param(m, 2);
                const Il2CppType* t3 = g_api.method_get_param(m, 3);
                const char* n0 = (t0 && g_api.type_get_name) ? g_api.type_get_name(t0) : nullptr;
                const char* n1 = (t1 && g_api.type_get_name) ? g_api.type_get_name(t1) : nullptr;
                const char* n2 = (t2 && g_api.type_get_name) ? g_api.type_get_name(t2) : nullptr;
                const char* n3 = (t3 && g_api.type_get_name) ? g_api.type_get_name(t3) : nullptr;
                if (n0 && strstr(n0, "Vector3") && n1 && strstr(n1, "Vector3") &&
                    n2 && strstr(n2, "RaycastHit") && n3 && strstr(n3, "Single")) {
                    G.mRaycast4 = m;
                }
            }
        }
    }
    if (G.cCamRig) {
        G.mCamRecoil = FindMethod(G.cCamRig, "baqu", 3);
        G.mCamPunch = FindMethod(G.cCamRig, "Shake", 3);
    }
    // Multiplayer & Steam Lobby resolution
    G.cNetPlayer = FindClass("Brutalist.Net", "NetPlayer");
    if (G.cNetPlayer) {
        G.fNetPlayerAll = FindField(G.cNetPlayer, "All");
        G.fNetPlayerLocal = FindField(G.cNetPlayer, "<bmny>k__BackingField");
        G.mNpSync = FindMethod(G.cNetPlayer, "mnd", 0);
        G.mNpSetPitch = FindMethod(G.cNetPlayer, "mon", 1);
        G.mNpDamage = FindMethod(G.cNetPlayer, "moi", 2);
        G.mNpTeleport = FindMethod(G.cNetPlayer, "mnl", 2);
        G.mNpCurGun = FindMethod(G.cNetPlayer, "mnf", 0);
    }
    G.cBdn = FindClass("", "bdp");
    if (G.cBdn) G.mBdnLobby = FindMethod(G.cBdn, "mzr", 0);
    G.cBdf = FindClass("", "bdh");
    if (G.cBdf) {
        G.mBdfIsHost   = FindMethod(G.cBdf, "mww", 0);
        G.mBdfIsClient = FindMethod(G.cBdf, "mwz", 0);
    }
    G.cLobby = FindClass("Steamworks.Data", "Lobby");
    if (G.cLobby) {
        G.mLobbyMembers = FindMethod(G.cLobby, "get_Members", 0);
        G.mLobbyGetData = FindMethod(G.cLobby, "GetData", 1);
        G.mLobbySetData = FindMethod(G.cLobby, "SetData", 2);
        G.mLobbyGetMemData = FindMethod(G.cLobby, "GetMemberData", 2);
        G.mLobbySetMemData = FindMethod(G.cLobby, "SetMemberData", 2);
        G.mLobbyOwner = FindMethod(G.cLobby, "get_Owner", 0);
    }
    G.cFriend = FindClass("Steamworks", "Friend");
    if (G.cFriend) {
        G.mFriendIsMe = FindMethod(G.cFriend, "get_IsMe", 0);
        G.mFriendName = FindMethod(G.cFriend, "get_Name", 0);
    }
    // v3.6 World ESP, Teleport, Barricade Repair, Boss Entry & Remote Interact resolution
    G.cMysteryBox = FindClass("Brutalist.Dungeon", "DungeonMysteryBox");
    if (G.cMysteryBox) {
        G.fMBoxSpots  = FindField(G.cMysteryBox, "Spots");
        G.fMBoxActive = FindField(G.cMysteryBox, "<brka>k__BackingField");
    }
    G.cWallBuy = FindClass("Brutalist.Dungeon", "DungeonWallBuy");
    if (G.cWallBuy) G.fWallBuyAll = FindField(G.cWallBuy, "All");
    G.cBarricade = FindClass("Brutalist.Dungeon", "DungeonBarricade");
    if (G.cBarricade) {
        G.fBarricadeAll = FindField(G.cBarricade, "All");
        G.mBarricadeTbg = FindMethod(G.cBarricade, "tbg", 0);
        G.mBarricadeTat = FindMethod(G.cBarricade, "tat", 0);
    }
    G.cPowerUpDrop = FindClass("", "but");
    if (G.cPowerUpDrop) G.fPowerUpMap = FindField(G.cPowerUpDrop, "bxeq");
    G.cQuestPhone = FindClass("Brutalist.Dungeon", "QuestPhone");
    if (G.cQuestPhone) G.fQuestPhone = FindField(G.cQuestPhone, "<btkr>k__BackingField");
    G.cQuestAltarMgr = FindClass("", "bqa");
    if (G.cQuestAltarMgr) G.fQuestAltar = FindField(G.cQuestAltarMgr, "bszy");
    G.cQuestMgr = FindClass("", "bpy");
    if (G.cQuestMgr) G.fQuestMgr = FindField(G.cQuestMgr, "<bsyh>k__BackingField");
    G.cPerkMgr = FindClass("", "bxk");
    if (G.cPerkMgr) G.fPerkMgr = FindField(G.cPerkMgr, "<bzvy>k__BackingField");
    G.cUpgradeAltar = FindClass("", "bom");
    if (G.cUpgradeAltar) G.fUpgradeAltar = FindField(G.cUpgradeAltar, "<brwh>k__BackingField");
    G.cPerkMachine    = FindClass("Brutalist.Dungeon", "DungeonPerkMachine");
    G.cPowerSwitch    = FindClass("Brutalist.Dungeon", "DungeonPowerSwitch");
    G.cVendingMachine = FindClass("Brutalist.Dungeon", "DungeonVendingMachine");
    G.cBossEntry = FindClass("Brutalist.Dungeon", "QuestBossEntry");
    if (G.cBossEntry) {
        G.fBossEntry = FindField(G.cBossEntry, "btbc");
        G.mBossEntrySan = FindMethod(G.cBossEntry, "san", 2);
    }
    G.cInteractBase = FindClass("Brutalist.Interaction", "InteractableBase");
    if (G.cInteractBase) {
        G.mInteract       = FindMethod(G.cInteractBase, "Interact", 1);
        G.mInteractCan    = FindMethod(G.cInteractBase, "dyb", 1);
        G.mInteractPrompt = FindMethod(G.cInteractBase, "dyc", 1);
    }
    if (Il2CppClass* cMotor = FindClass("KinematicCharacterController", "KinematicCharacterMotor")) {
        G.mMotorSetPos = FindMethod(cMotor, "crh", 2);
    }
    G.cPlayerSafety = FindClass("Brutalist.Dungeon", "PlayerSafety");
    if (G.cPlayerSafety) G.fPlayerSafetyInst = FindField(G.cPlayerSafety, "<bswh>k__BackingField");
    G.cKccSys = FindClass("KinematicCharacterController", "KinematicCharacterSystem");
    if (G.cKccSys) G.fKccMotors = FindField(G.cKccSys, "CharacterMotors");
    // v3.6 Parkour, WonderWeapons, Melee, PowerUps & Ghost resolution
    G.cBu = FindClass("", "bu");
    if (G.cBu) {
        G.mBuCwa = FindMethod(G.cBu, "cwa", 0);
        G.mBuCwb = FindMethod(G.cBu, "cwb", 0);
        G.mBuCwf = FindMethod(G.cBu, "cwf", 0);
    }
    G.cBr = FindClass("", "br");
    if (G.cBr) {
        G.mBrCvg       = FindMethod(G.cBr, "cvg", 0);
        G.mBrStartDash = FindMethod(G.cBr, "cvj", 0);
        G.mBrEndDash   = FindMethod(G.cBr, "cvk", 0);
    }
    G.cBs = FindClass("", "bs");
    G.cCk = FindClass("", "ck");
    G.cCo = FindClass("", "co");
    G.cCj = FindClass("", "cj");
    if (G.cTr) G.mTrGetRoot = FindMethod(G.cTr, "get_root", 0);
    if (G.cGameObject && g_api.class_get_methods && g_api.method_get_param) {
        void* iter = nullptr;
        while (const MethodInfo* m = g_api.class_get_methods(G.cGameObject, &iter)) {
            const char* mn = g_api.method_get_name(m);
            if (!mn || strcmp(mn, "AddComponent") != 0 || g_api.method_get_param_count(m) != 1) continue;
            const Il2CppType* t0 = g_api.method_get_param(m, 0);
            const char* tn = (t0 && g_api.type_get_name) ? g_api.type_get_name(t0) : nullptr;
            if (tn && strstr(tn, "System.Type")) { G.mGoAddComp = m; break; }
        }
    }
    if (Il2CppClass* cIA = FindClass("UnityEngine.InputSystem", "InputAction")) {
        G.mInputActionDisable = FindMethod(cIA, "Disable", 0);
    }
    if (G.cComp && g_api.class_get_methods && g_api.method_get_param) {
        void* iter = nullptr;
        while (const MethodInfo* m = g_api.class_get_methods(G.cComp, &iter)) {
            const char* mn = g_api.method_get_name(m);
            if (!mn || strcmp(mn, "GetComponent") != 0 || g_api.method_get_param_count(m) != 1) continue;
            const Il2CppType* t0 = g_api.method_get_param(m, 0);
            const char* tn = (t0 && g_api.type_get_name) ? g_api.type_get_name(t0) : nullptr;
            if (tn && strstr(tn, "System.Type")) { G.mCompGetComp = m; break; }
        }
    }
    G.cWonder = FindClass("Brutalist.Guns", "WonderWeapons");
    if (G.cWonder) {
        G.mWonderKbn   = FindMethod(G.cWonder, "kbn", 0);
        G.mWonderKbp   = FindMethod(G.cWonder, "kbp", 1);
        G.mWonderKbq   = FindMethod(G.cWonder, "kbq", 1);
        G.mWonderTitle = FindMethod(G.cWonder, "Title", 1);
    }
    G.cYe = FindClass("", "ye");
    if (G.cYe) {
        G.mYeJuu         = FindMethod(G.cYe, "juu", 1);
        G.mYeJtn         = FindMethod(G.cYe, "jtn", 0);
        G.fYeAbilitiesOn = FindField(G.cYe, "AbilitiesOn");
        G.fYeBkoi        = FindField(G.cYe, "bkoi");
        G.fYeCooldown    = FindField(G.cYe, "Cooldown");
    }
    if (G.cMeleeUpg) {
        G.mBsfSvf  = FindMethod(G.cMeleeUpg, "svf", 2);
        G.fBsfButn = FindField(G.cMeleeUpg, "butn");
        G.fBsfButo = FindField(G.cMeleeUpg, "buto");
    }
    if (G.cBmq) {
        G.mBuvDrop = FindMethod(G.cBmq, "Drop", 2);
        G.mBuvUmy  = FindMethod(G.cBmq, "umy", 1);
    }
    G.cPowerUpFx = FindClass("Brutalist.Dungeon", "PowerUpEffects");
    if (!G.cPowerUpFx) G.cPowerUpFx = FindClass("", "PowerUpEffects");
    if (G.cPowerUpFx) {
        G.mPowerUpUkj = FindMethod(G.cPowerUpFx, "ukj", 2);
        G.fPowerUpTimers = FindField(G.cPowerUpFx, "bxcv");
    }
    // v3.7 Symbols: Targeted Co-op, Avatar Look, Environment, Weather, LightingRig, RenderSettings & Time
    if (G.cNetPlayer) {
        G.mNpNetId        = FindMethod(G.cNetPlayer, "mms", 0);
        G.mNpReviveCmd    = FindMethod(G.cNetPlayer, "mof", 1);
        G.mNpReviveRpc    = FindMethod(G.cNetPlayer, "moc", 2);
        G.mNpReviveTarget = FindMethod(G.cNetPlayer, "moe", 3);
        G.mNpDamage3      = FindMethod(G.cNetPlayer, "mol", 3);
        G.mNpSetPoints    = FindMethod(G.cNetPlayer, "mqb", 1);
        G.mNpSetEarned    = FindMethod(G.cNetPlayer, "mqn", 1);
        G.mNpSetLook      = FindMethod(G.cNetPlayer, "mno", 1);
    }
    if (G.cBcy) {
        G.mBdaSetLookBwv = FindMethod(G.cBcy, "dbj", 1);
        G.mBdaSetLookStr = FindMethod(G.cBcy, "bfz", 1);
    }
    G.cBwv = FindClass("", "bwv");
    if (G.cBwv) {
        G.mBwvCtor    = FindMethod(G.cBwv, ".ctor", 0);
        G.mBwvWear    = FindMethod(G.cBwv, "Wear", 2);
        G.mBwvToStr   = FindMethod(G.cBwv, "vwg", 0);
        G.mBwvFromStr = FindMethod(G.cBwv, "vwh", 1);
    }
    G.cBxb = FindClass("", "bxb");
    if (G.cBxb) {
        G.mBxbGetLook    = FindMethod(G.cBxb, "vxd", 0);
        G.mBxbSetLookStr = FindMethod(G.cBxb, "vxm", 1);
    }
    G.cWeather = FindClass("Brutalist.Dungeon", "Weather");
    if (G.cWeather) {
        G.mWeatherSnp = FindMethod(G.cWeather, "snp", 3);
        G.mWeatherSnq = FindMethod(G.cWeather, "snq", 2);
    }
    G.cLightingRig = FindClass("Brutalist.Dungeon", "LightingRig");
    if (G.cLightingRig) G.mLightingRie = FindMethod(G.cLightingRig, "rie", 1);
    G.cCinemaPost = FindClass("Brutalist.Style.Cinema", "CinemaPostFeature");
    if (G.cCinemaPost) G.fCinemaFroxelFog = FindField(G.cCinemaPost, "FroxelFog");
    G.cBoe = FindClass("", "boe");
    if (G.cBoe) {
        G.fBoeInst     = FindField(G.cBoe, "<brtf>k__BackingField");
        G.fBoeBalance  = FindField(G.cBoe, "Balance");
        G.fBoeDarkLift = FindField(G.cBoe, "DarkLift");
    }
    G.cRenderSettings = FindClass("UnityEngine", "RenderSettings");
    if (G.cRenderSettings) {
        G.mRsGetFogDen   = FindMethod(G.cRenderSettings, "get_fogDensity", 0);
        G.mRsSetFogDen   = FindMethod(G.cRenderSettings, "set_fogDensity", 1);
    }
    G.cTime = FindClass("UnityEngine", "Time");
    if (G.cTime) {
        G.mTimeGetScale = FindMethod(G.cTime, "get_timeScale", 0);
        G.mTimeSetScale = FindMethod(G.cTime, "set_timeScale", 1);
        G.mTimeGetFixed = FindMethod(G.cTime, "get_fixedDeltaTime", 0);
        G.mTimeSetFixed = FindMethod(G.cTime, "set_fixedDeltaTime", 1);
    }
    G.cInput = FindClass("UnityEngine", "Input");
    if (G.cInput) G.mInputAxisRaw = FindMethod(G.cInput, "GetAxisRaw", 1);
    G.cMouse = FindClass("UnityEngine.InputSystem", "Mouse");
    if (G.cMouse) {
        G.mMouseCur   = FindMethod(G.cMouse, "get_current", 0);
        G.mMouseDelta = FindMethod(G.cMouse, "get_delta", 0);
    }
    if (firstTime) {
        L("resolve v37: np(id=%p,rev=%p/%p,look=%p) bwv=%p(%p,%p) weather=%p(%p) lrig=%p(%p) post=%p rs=%p(%p) time=%p(%p)",
          (void*)G.mNpNetId, (void*)G.mNpReviveCmd, (void*)G.mNpReviveRpc, (void*)G.mNpSetLook,
          (void*)G.cBwv, (void*)G.mBwvWear, (void*)G.mBwvToStr,
          (void*)G.cWeather, (void*)G.mWeatherSnp, (void*)G.cLightingRig, (void*)G.mLightingRie,
          (void*)G.fCinemaFroxelFog, (void*)G.cRenderSettings, (void*)G.mRsSetFogDen,
          (void*)G.cTime, (void*)G.mTimeSetScale);
    }
    if (G.cBub) {
        G.mBudUfb = FindMethod(G.cBub, "ufb", 3);
        G.mBudUfc = FindMethod(G.cBub, "ufc", 0);
    }
    if (G.cBni) {
        G.mBvnVau  = FindMethod(G.cBni, "vau", 0);
        G.fBvnJugs = FindField(G.cBni, "Juggernauts");
    }
    if (G.cBoj) {
        G.mBwnVna    = FindMethod(G.cBoj, "vna", 0);
        G.fBwnLiving = FindField(G.cBoj, "Living");
    }
    if (firstTime) {
        L("resolve v36 combat: bu=%p(%p,%p,%p) wonder=%p(kbp=%p) ye=%p(juu=%p,jtn=%p,cd=%p) bsf=%p(svf=%p) buv(drop=%p) pfx=%p(ukj=%p) ghost(ufb=%p,vau=%p,vna=%p) rc4=%p",
          (void*)G.cBu, (void*)G.mBuCwa, (void*)G.mBuCwb, (void*)G.mBuCwf,
          (void*)G.cWonder, (void*)G.mWonderKbp,
          (void*)G.cYe, (void*)G.mYeJuu, (void*)G.mYeJtn, (void*)G.fYeCooldown,
          (void*)G.cMeleeUpg, (void*)G.mBsfSvf,
          (void*)G.mBuvDrop, (void*)G.cPowerUpFx, (void*)G.mPowerUpUkj,
          (void*)G.mBudUfb, (void*)G.mBvnVau, (void*)G.mBwnVna, (void*)G.mRaycast4);
    }
    if (firstTime) {
        L("resolve v36 world: mbox=%p wall=%p bar=%p(tbg=%p,tat=%p) but=%p phone=%p altar=%p qmgr=%p perk=%p pwr=%p vend=%p boss=%p(san=%p) ibase=%p(%p) motorCrh=%p",
          (void*)G.cMysteryBox, (void*)G.cWallBuy, (void*)G.cBarricade, (void*)G.mBarricadeTbg, (void*)G.mBarricadeTat,
          (void*)G.cPowerUpDrop, (void*)G.cQuestPhone, (void*)G.cQuestAltarMgr, (void*)G.cQuestMgr,
          (void*)G.cPerkMachine, (void*)G.cPowerSwitch, (void*)G.cVendingMachine,
          (void*)G.cBossEntry, (void*)G.mBossEntrySan, (void*)G.cInteractBase, (void*)G.mInteract, (void*)G.mMotorSetPos);
    }
    if (firstTime) {
        L("resolve v35: waveHp=%p waveRate=%p bubSpawn=%p bwlQ=%p bwlY=%p bwlCour=%p bvl=%p bzSpd=%p np=%p(mmo=%p,mnx=%p,mns=%p,mmw=%p) lobby=%p",
          (void*)G.mWaveHp, (void*)G.mWaveRate, (void*)G.mBubSpawn, (void*)G.mBwlSpawnQ, (void*)G.mBwlSpawnY,
          (void*)G.mBwlCourier, (void*)G.mBvlSpawn, (void*)G.mBzSetSpeed,
          (void*)G.cNetPlayer, (void*)G.mNpSync, (void*)G.mNpSetPitch, (void*)G.mNpDamage, (void*)G.mNpTeleport, (void*)G.cLobby);
    }
    if (firstTime) {
        L("resolve p2: bmt=%p bjw=%p boj=%p bni=%p elites=(%p,%p,%p,%p,%p,%p) bnh=%p rph=%p bmq=%p reo=%p xvm=%p xvn=%p phys=%p lc4=%p col=%p(%p) rnd=%p(%p) mask=0x%X riq=%p lcy=%p pki=%p sfj=%p xol=%p xop=%p",
          (void*)G.cBmt, (void*)G.cBjw, (void*)G.cBoj, (void*)G.cBni,
          (void*)G.cBvy, (void*)G.cBwk, (void*)G.cBwl, (void*)G.cBwm, (void*)G.cBwn, (void*)G.cBwo,
          (void*)G.cBnh, (void*)G.mBnhDrop, (void*)G.cBmq, (void*)G.mBmqDrop,
          (void*)G.mGunXvm, (void*)G.mGunXvn, (void*)G.cPhysics, (void*)G.mLinecast4,
          (void*)G.cCollider, (void*)G.mColliderBounds, (void*)G.cRenderer, (void*)G.mRendererBounds,
          G.shotThroughMask,
          (void*)G.mRogueRoll, (void*)G.mWaveLcy, (void*)G.mElemPki, (void*)G.mEliteSfj,
          (void*)G.mCamRecoil, (void*)G.mCamPunch);
        L("resolve loop: cq=%p czl=%p lct=%p killAll=%p beginRound=%p bz=%p gate=%p(%p) fh=%p(dzg=%p,dza=%p)",
          (void*)G.cCq, (void*)G.mCqCzl, (void*)G.mWaveLct, (void*)G.mWaveKillAll, (void*)G.mWaveBeginRound,
          (void*)G.cBz, (void*)G.cGate, (void*)G.mGateOpen, (void*)G.cFh, (void*)G.mGunGiveDzg, (void*)G.mGunGiveDza);
    }
    L("resolve score class bnn=%p", (void*)G.cScore);
    G.cPlayer = FindClass("", "btu");
    G.cBvv = FindClass("", "cdx");
    G.cPower = FindClass("", "bno");
    G.cNetPower = FindClass("", "bbz");
    G.cDowned = FindClass("", "bsm");
    if (G.cPower) {
        G.mPowerIsOn = FindMethod(G.cPower, "rax", 0);
        G.mPowerTurnOn = FindMethod(G.cPower, "rbb", 0);
    }
    if (G.cNetPower) {
        G.mNetPowerOn = FindMethod(G.cNetPower, "lrq", 0);
    }
    if (G.cDowned) {
        G.fDownedInst = FindField(G.cDowned, "buwr");
        G.mDownedState = FindMethod(G.cDowned, "swm", 0);
        G.mDownedSet = FindMethod(G.cDowned, "sxn", 1);
    }
    if (G.cBvv) {
        G.mBvvReviveGrace = FindMethod(G.cBvv, "yoc", 1);
        G.mBvvRevive = FindMethod(G.cBvv, "Revive", 0);
        G.mBvvHeal = FindMethod(G.cBvv, "Heal", 1);
    }
    if (firstTime) {
        L("resolve revive/power: bnm=%p(raf=%p,raj=%p) bbx=%p(lqz=%p) bsk=%p(buvr=%p,svv=%p,sww=%p) cdv=%p(ynl=%p,rev=%p,heal=%p)",
          (void*)G.cPower, (void*)G.mPowerIsOn, (void*)G.mPowerTurnOn,
          (void*)G.cNetPower, (void*)G.mNetPowerOn,
          (void*)G.cDowned, (void*)G.fDownedInst, (void*)G.mDownedState, (void*)G.mDownedSet,
          (void*)G.cBvv, (void*)G.mBvvReviveGrace, (void*)G.mBvvRevive, (void*)G.mBvvHeal);
    }
    if (G.cObj) G.mObjGetName = FindMethod(G.cObj, "get_name", 0);
    G.cScreen = FindClass("UnityEngine", "Screen");
    if (G.cScreen) {
        const MethodInfo* mw = FindMethod(G.cScreen, "get_width", 0);
        const MethodInfo* mh = FindMethod(G.cScreen, "get_height", 0);
        Il2CppObject* rw = mw ? g_api.runtime_invoke(mw, nullptr, nullptr, nullptr) : nullptr;
        Il2CppObject* rh = mh ? g_api.runtime_invoke(mh, nullptr, nullptr, nullptr) : nullptr;
        if (rw) G.scrW = *(int*)((char*)rw + 0x10);
        if (rh) G.scrH = *(int*)((char*)rh + 0x10);
    }

    if (firstTime) {
        L("resolve: obj=%p cam=%p comp=%p tr=%p zombie=%p stats=%p waves=%p rogue=%p dev=%p gun=%p player=%p",
          (void*)G.cObj, (void*)G.cCamera, (void*)G.cComp, (void*)G.cTr, (void*)G.cZombie, (void*)G.cStats,
          (void*)G.cWaves, (void*)G.cRogue, (void*)G.cDev, (void*)G.cGun, (void*)G.cPlayer);
    }
    if (G.cObj) {
        G.mFindAllByType = FindMethod(G.cObj, "FindObjectsOfTypeAll", 1);
        if (!G.mFindAllByType) G.mFindAllByType = FindMethod(G.cObj, "FindObjectsOfType", 1);
    }
    if (G.cCamera) {
        G.mCamMain = FindMethod(G.cCamera, "get_main", 0);
        G.mW2S = FindMethod(G.cCamera, "WorldToScreenPoint", 1);
        G.mCamW2C = FindMethod(G.cCamera, "get_worldToCameraMatrix", 0);
        G.mCamProj = FindMethod(G.cCamera, "get_projectionMatrix", 0);
        G.mPixelW = FindMethod(G.cCamera, "get_pixelWidth", 0);
        G.mPixelH = FindMethod(G.cCamera, "get_pixelHeight", 0);
        G.mCamTargetTex = FindMethod(G.cCamera, "get_targetTexture", 0);
        G.mCamGetFov = FindMethod(G.cCamera, "get_fieldOfView", 0);
        G.mCamSetFov = FindMethod(G.cCamera, "set_fieldOfView", 1);
        if (firstTime) L("resolve cam: w2s=%p w2c=%p proj=%p fov=%p/%p", (void*)G.mW2S, (void*)G.mCamW2C, (void*)G.mCamProj, (void*)G.mCamGetFov, (void*)G.mCamSetFov);
    }
    if (G.cComp) {
        G.mGetTransform = FindMethod(G.cComp, "get_transform", 0);
        G.mGetGameObject = FindMethod(G.cComp, "get_gameObject", 0);
    }
    if (G.cGameObject) G.mActiveInHierarchy = FindMethod(G.cGameObject, "get_activeInHierarchy", 0);
    if (G.cTr) {
        G.mGetPosition = FindMethod(G.cTr, "get_position", 0);
        G.mSetPosition = FindMethod(G.cTr, "set_position", 1);
        G.mTrGetRot = FindMethod(G.cTr, "get_rotation", 0);
        G.mTrSetRot = FindMethod(G.cTr, "set_rotation", 1);
        G.mTrGetFwd = FindMethod(G.cTr, "get_forward", 0);
        G.mTrGetScale = FindMethod(G.cTr, "get_localScale", 0);
        G.mTrSetScale = FindMethod(G.cTr, "set_localScale", 1);
    }
    if (Il2CppClass* cb = FindClass("UnityEngine", "Behaviour")) { G.mSetEnabled = FindMethod(cb, "set_enabled", 1); G.mGetEnabled = FindMethod(cb, "get_enabled", 0); }
    if (firstTime) L("resolve setters: set_position=%p set_enabled=%p go=%p act=%p blb=%p", (void*)G.mSetPosition, (void*)G.mSetEnabled, (void*)G.mGetGameObject, (void*)G.mActiveInHierarchy, (void*)G.cBlb);
    if (G.cZombie) {
        G.fZombieAll = FindField(G.cZombie, "All");
        G.mZombieEye = FindMethod(G.cZombie, "yre", 0);
        G.mZombieMaxHp = FindMethod(G.cZombie, "yqs", 0);
        G.mZombieDie = FindMethod(G.cZombie, "yri", 0);
        if (firstTime) L("resolve zombie: all=%p yre=%p yqs=%p yri=%p", (void*)G.fZombieAll, (void*)G.mZombieEye, (void*)G.mZombieMaxHp, (void*)G.mZombieDie);
    }
    if (G.cDev && firstTime) {
        G.mSetPoints = FindMethod(G.cDev, "SetPoints", 1);
        G.mAddPoints = FindMethod(G.cDev, "AddPoints", 1);
        G.mSetRound = FindMethod(G.cDev, "SetRound", 1);
        G.mKillAll = FindMethod(G.cDev, "KillAllZombies", 0);
    G.mUnlockFull = FindMethod(G.cDev, "UnlockFullGame", 0);
        G.mGiveAllPerks = FindMethod(G.cDev, "GiveAllPerks", 0);
        G.mReviveAll = FindMethod(G.cDev, "ReviveAll", 0);
        G.mTurnPowerOn = FindMethod(G.cDev, "TurnPowerOn", 0);
        G.mOpenAllDoors = FindMethod(G.cDev, "OpenAllDoors", 0);
        S.devGod = StB(G.cDev, "GodMode");
        S.devOneHit = StB(G.cDev, "OneHitKill");
        S.devFree = StB(G.cDev, "FreePurchases");
        S.devDmg = StF(G.cDev, "DamageMultiplier");
        S.devPts = StF(G.cDev, "PointsMultiplier");
        S.devSpd = StF(G.cDev, "SpeedMultiplier");
        S.haveDev = true;
        L("saved dev: god=%d onehit=%d free=%d dmg=%.2f pts=%.2f spd=%.2f | methods pts=%p round=%p perks=%p",
          S.devGod, S.devOneHit, S.devFree, S.devDmg, S.devPts, S.devSpd,
          (void*)G.mSetPoints, (void*)G.mSetRound, (void*)G.mGiveAllPerks);
    }
    if (G.cGun && firstTime) {
        G.mRefillAmmo = FindMethod(G.cGun, "RefillAmmo", 0);
        G.mGiveGun = FindMethod(G.cGun, "GiveGun", 1);
        S.gunMag = StB(G.cGun, "InfiniteMagazine");
        S.gunRes = StB(G.cGun, "InfiniteReserve");
        S.gunRecoil = StB(G.cGun, "NoRecoil");
        S.gunSpread = StB(G.cGun, "NoSpread");
        S.gunRate = StF(G.cGun, "FireRateMultiplier");
        S.haveGun = true;
        L("saved gun: mag=%d reserve=%d recoil=%d spread=%d rate=%.2f", S.gunMag, S.gunRes, S.gunRecoil, S.gunSpread, S.gunRate);
    }
    return G.cZombie && G.cCamera && G.mFindAllByType;
}

// camera / projection
static void RefreshPlayerBvv() {
    if (!G.cBvv) return;
    static DWORD lastChk = 0;
    DWORD now = GetTickCount();
    if (G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x88) && now - lastChk < 1000) return;
    lastChk = now;
    FieldInfo* f = FindField(G.cBvv, "<cbgj>k__BackingField");
    if (f) {
        void* v = nullptr;
        g_api.field_static_get_value(f, &v);
        if (v && UnityAlive(v)) {
            if (v != G.bvv) { G.bvv = (Il2CppObject*)v; L("player bvv via static -> %p", v); }
            return;
        }
    }
    if (G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x88)) return;
    G.bvv = nullptr;
    auto objs = FindAll(G.cBvv);
    if (!objs.empty() && UnityAlive(objs[0])) {
        G.bvv = (Il2CppObject*)objs[0];
        L("player bvv via FindAll -> %p (count=%zu)", (void*)G.bvv, objs.size());
    }
}

// ---- keyed inline patcher (per-feature patch & restore, safe on unload)
enum PatchId {
    PATCH_GOD_VKP = 0,
    PATCH_GOD_VKJ,
    PATCH_ELEM_PKI,
    PATCH_ELITE_SFJ,
    PATCH_WAVE_LCY,
    PATCH_RECOIL_XOL,
    PATCH_RECOIL_XOP,
    PATCH_BUFF_DROP,
    PATCH_BUFF_CAP,
    PATCH_BT_XVN,
    PATCH_SELF_PTS_EIE,
    PATCH_SELF_PTS_NQF,
    PATCH_CQ_CZL,
    PATCH_WAVE_HP,
    PATCH_WAVE_RATE,
    PATCH_ELITE_KIND,
    PATCH_BOSS_FORCE,
    PATCH_NP_ANTIAIM,
    PATCH_GHOST_BUD,
    PATCH_GHOST_BVN,
    PATCH_GHOST_BWN,
    PATCH_LIGHTING_RIE,
    PATCH_COUNT
};
struct PatchSlot {
    void* addr = nullptr;
    unsigned char orig[16]{};
    int len = 0;
    bool active = false;
};
static PatchSlot g_patches[PATCH_COUNT];
static unsigned char* g_cavePage = nullptr;

static unsigned char* EnsureCave() {
    if (g_cavePage) return g_cavePage;
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return nullptr;
    uintptr_t base = (uintptr_t)ga;
    for (uintptr_t off = 0x10000; off < 0x60000000ULL; off += 0x10000) {
        for (int dir = 0; dir < 2; ++dir) {
            uintptr_t cand = (dir == 0) ? (base + off) : (base > off ? base - off : 0);
            if (cand < 0x10000000ULL) continue;
            void* p = VirtualAlloc((void*)cand, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) {
                memset(p, 0xCC, 0x1000);
                memset(p, 0, 0x20);
                g_cavePage = (unsigned char*)p;
                L("cave alloc ok @ %p (ga=%p delta=%lld)", p, (void*)base, (long long)((intptr_t)p - (intptr_t)base));
                return g_cavePage;
            }
        }
    }
    L("cave alloc failed near GameAssembly");
    return nullptr;
}

static bool ApplyPatchBytes(PatchId id, void* dest, const unsigned char* bytes, int len) {
    if (id < 0 || id >= PATCH_COUNT || !dest || !bytes || len <= 0 || len > 16) return false;
    PatchSlot& p = g_patches[id];
    if (p.active && (p.addr != dest || p.len != len)) return false;
    DWORD old = 0;
    if (!VirtualProtect(dest, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    if (!p.active) {
        p.addr = dest;
        p.len = len;
        memcpy(p.orig, dest, len);
        p.active = true;
    }
    memcpy(dest, bytes, len);
    VirtualProtect(dest, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dest, len);
    return true;
}
static bool PatchRet(PatchId id, void* dest) {
    unsigned char b[1] = { 0xC3 };
    return ApplyPatchBytes(id, dest, b, 1);
}
static bool PatchReturnInt32(PatchId id, void* dest, int32_t val) {
    unsigned char b[6] = { 0xB8, 0, 0, 0, 0, 0xC3 };
    memcpy(b + 1, &val, 4);
    return ApplyPatchBytes(id, dest, b, 6);
}
static bool PatchReturnFloat(PatchId id, void* dest, float val) {
    unsigned char b[10] = { 0xB8, 0, 0, 0, 0, 0x66, 0x0F, 0x6E, 0xC0, 0xC3 };
    memcpy(b + 1, &val, 4);
    return ApplyPatchBytes(id, dest, b, 10);
}
static void RestorePatch(PatchId id) {
    if (id < 0 || id >= PATCH_COUNT) return;
    PatchSlot& p = g_patches[id];
    if (!p.active || !p.addr) return;
    DWORD old = 0;
    if (VirtualProtect(p.addr, p.len, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy(p.addr, p.orig, p.len);
        VirtualProtect(p.addr, p.len, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p.addr, p.len);
    }
    p.active = false;
    p.addr = nullptr;
    p.len = 0;
}
static void RestoreAllPatches() {
    for (int i = 0; i < PATCH_COUNT; ++i) RestorePatch((PatchId)i);
}

typedef void(__cdecl* FnCdvYni)(void*, void*, const MethodInfo*);
static FnCdvYni g_origCdvYni = nullptr;
static bool g_yniHooked = false;

static void __cdecl HookCdvYni(void* self, void* info, const MethodInfo* mi) {
    if (C.god) return;
    float mul = C.enemyDmgMul;
    if (mul < 0.f) mul = 0.f;
    if (mul > 2.f) mul = 2.f;
    if (mul <= 0.0005f) return;
    if (!g_origCdvYni) return;
    if (fabsf(mul - 1.f) > 0.0005f && info && !IsBadReadPtr(info, 72)) {
        unsigned char tmp[72];
        memcpy(tmp, info, 72);
        float amt = 0.f;
        memcpy(&amt, tmp, 4);
        amt *= mul;
        memcpy(tmp, &amt, 4);
        g_origCdvYni(self, tmp, mi);
        return;
    }
    g_origCdvYni(self, info, mi);
}

static void ApplyGod() {
    if (!G.cBvv) return;
    RefreshPlayerBvv();
    if (G.bvv) {
        Wr<unsigned char>(G.bvv, OFF_BVV_INVULN, C.god ? 1 : 0);
        // Custom Max Health (coexists cleanly with God Mode — never disables invulnerability!)
        static bool s_prevCustomHp = false;
        if (C.customMaxHpOn) {
            float curMax = Rd<float>(G.bvv, OFF_BVV_MAXHP);
            float curHp  = Rd<float>(G.bvv, OFF_BVV_HP);
            if (!S.haveBaseMaxHp && curMax > 1.f && curMax < 50000.f) {
                S.baseMaxHp = curMax;
                S.haveBaseMaxHp = true;
            }
            float want = std::max(10.f, std::min(999999.f, C.customMaxHp));
            if (fabsf(curMax - want) > 0.01f) {
                Wr<float>(G.bvv, OFF_BVV_MAXHP, want);
                if (C.god || !s_prevCustomHp || want > curMax) {
                    Wr<float>(G.bvv, OFF_BVV_HP, want);
                } else if (curHp > want) {
                    Wr<float>(G.bvv, OFF_BVV_HP, want);
                }
            }
            s_prevCustomHp = true;
        } else if (s_prevCustomHp) {
            s_prevCustomHp = false;
            if (S.haveBaseMaxHp && S.baseMaxHp > 1.f) {
                Wr<float>(G.bvv, OFF_BVV_MAXHP, S.baseMaxHp);
                float curHp = Rd<float>(G.bvv, OFF_BVV_HP);
                if (C.god || curHp > S.baseMaxHp) Wr<float>(G.bvv, OFF_BVV_HP, S.baseMaxHp);
            }
        }
    }
    bool needHook = C.god || (fabsf(C.enemyDmgMul - 1.f) > 0.001f);
    if (needHook) {
        if (!g_yniHooked && !g_godPatched) {
            const MethodInfo* mj = FindMethod(G.cBvv, "ynz", 1);
            unsigned char* fj = mj ? *(unsigned char**)mj : nullptr;
            unsigned char* cave = EnsureCave();
            // Verify exact 13-byte RIP-free prologue of cdx.ynz:
            // 48 89 5C 24 08 | 57 | 48 81 EC 80 00 00 00
            if (fj && cave && !IsBadReadPtr(fj, 16) &&
                fj[0] == 0x48 && fj[1] == 0x89 && fj[5] == 0x57 &&
                fj[6] == 0x48 && fj[7] == 0x81 && fj[8] == 0xEC) {
                unsigned char* tramp = cave + 0x140;
                memcpy(tramp, fj, 13);
                uint64_t retAddr = (uint64_t)(fj + 13);
                tramp[13] = 0x48; tramp[14] = 0xB8;
                memcpy(tramp + 15, &retAddr, 8);
                tramp[23] = 0xFF; tramp[24] = 0xE0;
                FlushInstructionCache(GetCurrentProcess(), tramp, 25);
                g_origCdvYni = (FnCdvYni)tramp;

                unsigned char* stub = cave + 0x120;
                uint64_t hk = (uint64_t)&HookCdvYni;
                stub[0] = 0x48; stub[1] = 0xB8;
                memcpy(stub + 2, &hk, 8);
                stub[10] = 0xFF; stub[11] = 0xE0;
                FlushInstructionCache(GetCurrentProcess(), stub, 12);

                int32_t rel = (int32_t)((uintptr_t)stub - (uintptr_t)(fj + 5));
                unsigned char pb[5] = { 0xE9, 0, 0, 0, 0 };
                memcpy(pb + 1, &rel, 4);
                bool ok = ApplyPatchBytes(PATCH_GOD_VKJ, fj, pb, 5);
                g_yniHooked = ok;
                L("cdx.ynz hook: fn=%p tramp=%p ok=%d (god=%d enemyDmg=%.2f)", (void*)fj, (void*)tramp, ok ? 1 : 0, C.god ? 1 : 0, C.enemyDmgMul);
            } else if (C.god) {
                const MethodInfo* mk = FindMethod(G.cBvv, "yoe", 1);
                void* fk = mk ? *(void**)mk : nullptr;
                int okK = PatchRet(PATCH_GOD_VKP, fk) ? 1 : 0;
                int okJ = PatchRet(PATCH_GOD_VKJ, fj) ? 1 : 0;
                L("god fallback patch: yoe=%p(%d) ynz=%p(%d)", fk, okK, (void*)fj, okJ);
                g_godPatched = (okK || okJ);
            }
        }
        if (C.god && G.bvv) {
            float mx = Rd<float>(G.bvv, OFF_BVV_MAXHP);
            float hp = Rd<float>(G.bvv, OFF_BVV_HP);
            if (mx > 0.01f && hp < mx - 0.01f) Wr<float>(G.bvv, OFF_BVV_HP, mx);
        }
    } else if (g_yniHooked || g_godPatched) {
        RestorePatch(PATCH_GOD_VKP);
        RestorePatch(PATCH_GOD_VKJ);
        g_yniHooked = false;
        g_godPatched = false;
        g_origCdvYni = nullptr;
        L("cdv.yni hook reverted");
    }
    static int once = 0;
    if (once++ < 4 && G.bvv) {
        L("player bvv=%p Invulnerable=%d MaxHealth=%.1f HP=%.1f", (void*)G.bvv,
          (int)Rd<unsigned char>(G.bvv, OFF_BVV_INVULN), Rd<float>(G.bvv, OFF_BVV_MAXHP), Rd<float>(G.bvv, OFF_BVV_HP));
    }
}

static bool IsCameraValidMain(Il2CppObject* cam) {
    if (!cam || !UnityAlive(cam)) return false;
    if (G.mGetEnabled) {
        Il2CppObject* r = InvokeObj(G.mGetEnabled, cam, nullptr, nullptr);
        if (!r || *(unsigned char*)((char*)r + 0x10) == 0) return false;
    }
    if (G.mGetGameObject && G.mActiveInHierarchy) {
        Il2CppObject* go = InvokeObj(G.mGetGameObject, cam, nullptr, nullptr);
        if (!UnityAlive(go)) return false;
        Il2CppObject* r = InvokeObj(G.mActiveInHierarchy, go, nullptr, nullptr);
        if (!r || *(unsigned char*)((char*)r + 0x10) == 0) return false;
    }
    if (G.mCamTargetTex) {
        Il2CppObject* rt = InvokeObj(G.mCamTargetTex, cam, nullptr, nullptr);
        if (rt && UnityAlive(rt)) return false; // render-texture cameras are NOT the main viewport camera
    }
    return true;
}

static void RefreshCamera() {
    if (!IsGameMainThread()) return;
    bool camChanged = false;
    static DWORD lastMainPoll = 0;
    DWORD now = GetTickCount();
    if (G.cam && !UnityAlive(G.cam)) { G.cam = nullptr; G.camTr = nullptr; }

    // Always keep checking Camera.main every 350ms so MP lobby <-> match transitions never stay stuck on a dead/lobby camera
    if (G.mCamMain && (!G.cam || now - lastMainPoll >= 350)) {
        lastMainPoll = now;
        Il2CppObject* mainCam = InvokeObj(G.mCamMain, nullptr, nullptr, nullptr);
        if (mainCam && UnityAlive(mainCam)) {
            if (mainCam != G.cam) {
                G.cam = mainCam;
                G.camTr = nullptr;
                camChanged = true;
                L("camera via get_main -> %p", (void*)G.cam);
            }
        } else if (G.cam && !IsCameraValidMain(G.cam)) {
            L("camera invalid/disabled/RT (%p) -> clearing", (void*)G.cam);
            G.cam = nullptr; G.camTr = nullptr;
        }
    }

    if (!G.cam) {
        auto cams = FindAll(G.cCamera);
        Il2CppObject* fallback = nullptr;
        for (void* cp : cams) {
            Il2CppObject* c = (Il2CppObject*)cp;
            if (!UnityAlive(c)) continue;
            if (!fallback) fallback = c;
            if (IsCameraValidMain(c)) {
                G.cam = c;
                camChanged = true; G.camTr = nullptr;
                L("camera via FindAll(active/no-RT) -> %p (count=%zu)", (void*)G.cam, cams.size());
                break;
            }
        }
        if (!G.cam && fallback) {
            G.cam = fallback;
            camChanged = true; G.camTr = nullptr;
            L("camera via FindObjectsOfTypeAll -> %p (count=%zu)", (void*)G.cam, cams.size());
        }
    }
    // NOTE: camera.pixelWidth/Height lie here (reports 1920x1080 while the camera renders 2560x1600).
    // The only trustworthy projection space is Camera.pixelRect. Throttle readback to 1 Hz.
    if (G.cam && UnityAlive(G.cam)) {
        if ((!G.camTr || !UnityAlive(G.camTr)) && G.mGetTransform) {
            G.camTr = InvokeObj(G.mGetTransform, G.cam, nullptr, nullptr);
            if (!UnityAlive(G.camTr)) G.camTr = nullptr;
        }
        static bool loggedRect = false;
        static DWORD lastRectMs = 0;
        if (camChanged || !loggedRect || now - lastRectMs >= 1000) {
            lastRectMs = now;
            static const MethodInfo* s_mpr = nullptr;
            if (!s_mpr) s_mpr = FindMethod(G.cCamera, "get_pixelRect", 0);
            if (s_mpr) {
                Il2CppObject* r = g_api.runtime_invoke(s_mpr, G.cam, nullptr, nullptr);
                if (r) {
                    float* f = (float*)((char*)r + 0x10);
                    if (f[2] > 1.f && (int)f[2] != G.pixW) { G.pixW = (int)f[2]; }
                    if (f[3] > 1.f && (int)f[3] != G.pixH) { G.pixH = (int)f[3]; }
                    if (!loggedRect || camChanged) { loggedRect = true; L("cam pixelRect w=%.0f h=%.0f -> projection space %dx%d", f[2], f[3], G.pixW, G.pixH); }
                }
            }
        }
    }
}
static float g_vpMat[16] = {};
static float g_camViewMat[16] = {};
static volatile LONG g_vpSeq = 0;
static volatile bool g_vpValid = false;
static volatile bool g_vpDisabled = false;
static void* g_vpCamPtr = nullptr;

static void UpdateCameraMatrixOnMainThread() {
    if (!g_running || g_vpDisabled || !G.mCamW2C || !G.mCamProj) return;
    if (!C.esp && !C.wesp && !C.aim && !C.bt && !C.espRays && !C.radarOn && !C.offscreenArrows && !C.espTeammates) return;
    Il2CppObject* cam = G.cam;
    if (!cam || !UnityAlive(cam)) { g_vpValid = false; return; }
    Il2CppObject* e1 = nullptr;
    Il2CppObject* rv = g_api.runtime_invoke(G.mCamW2C, cam, nullptr, &e1);
    if (e1 || !rv) return;
    Il2CppObject* e2 = nullptr;
    Il2CppObject* rp = g_api.runtime_invoke(G.mCamProj, cam, nullptr, &e2);
    if (e2 || !rp) return;
    float v[16], p[16], vp[16];
    memcpy(v, (char*)rv + 0x10, 64);
    memcpy(p, (char*)rp + 0x10, 64);
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            vp[col * 4 + row] =
                p[0 * 4 + row] * v[col * 4 + 0] +
                p[1 * 4 + row] * v[col * 4 + 1] +
                p[2 * 4 + row] * v[col * 4 + 2] +
                p[3 * 4 + row] * v[col * 4 + 3];
        }
    }
    InterlockedIncrement(&g_vpSeq);
    memcpy(g_vpMat, vp, 64);
    memcpy(g_camViewMat, v, 64);
    g_vpCamPtr = cam;
    g_vpValid = true;
    InterlockedIncrement(&g_vpSeq);
}

static bool WorldToScreen(V3 w, V3* out) {
    if (!G.cam || !UnityAlive(G.cam)) return false;
    if (g_vpValid && !g_vpDisabled && g_vpCamPtr == G.cam) {
        float vp[16];
        for (;;) {
            LONG s1 = g_vpSeq;
            if (s1 & 1) continue;
            memcpy(vp, g_vpMat, 64);
            if (g_vpSeq == s1) break;
        }
        float cx = vp[0] * w.x + vp[4] * w.y + vp[8]  * w.z + vp[12];
        float cy = vp[1] * w.x + vp[5] * w.y + vp[9]  * w.z + vp[13];
        float cw = vp[3] * w.x + vp[7] * w.y + vp[11] * w.z + vp[15];
        if (cw <= 0.001f) return false;
        float invW = 1.f / cw;
        out->x = (cx * invW * 0.5f + 0.5f) * (float)G.pixW;
        out->y = (0.5f - cy * invW * 0.5f) * (float)G.pixH;
        out->z = cw;
        return true;
    }
    if (!G.mW2S || !IsGameMainThread()) return false;
    V3 arg = w;
    void* argv[1] = { &arg };
    Il2CppObject* r = InvokeObj(G.mW2S, G.cam, argv, nullptr);
    if (!r) return false;
    memcpy(out, (char*)r + 0x10, 12);
    out->y = (float)G.pixH - out->y;   // Unity screen space is bottom-up; GDI is top-down
    return out->z > 0.f;
}
static V3 g_camPos{};
static V3 CameraPos() {
    if (!IsGameMainThread()) return g_camPos;
    V3 p{};
    if (!G.cam || !UnityAlive(G.cam) || !G.mGetPosition) return p;
    if ((!G.camTr || !UnityAlive(G.camTr)) && G.mGetTransform) {
        G.camTr = InvokeObj(G.mGetTransform, G.cam, nullptr, nullptr);
        if (!UnityAlive(G.camTr)) G.camTr = nullptr;
    }
    if (G.camTr && UnityAlive(G.camTr)) GetV3(G.mGetPosition, G.camTr, &p);
    return p;
}

// ------------------------------------------------------------------ zombies
enum EnemyKind {
    EK_ZOMBIE = 0,
    EK_GIANT,
    EK_LOPE,
    EK_SKITTER,
    EK_BLOATER,
    EK_BOSS,
    EK_DRONE,
    EK_RAM,
    EK_SENTRY,
    EK_BWM,
    EK_BWN,
    EK_BWO,
    EK_ELITE_OTHER
};

struct EliteBounds {
    V3 center{};
    V3 extents{};
    bool valid = false;
    bool hasHead = false;
    V3 headPos{};
    bool hasChest = false;
    V3 chestPos{};
};

struct Target {
    void* obj;
    V3 world; V3 frozen{}; bool hasFrozen = false; void* tr = nullptr;
    float hp = 0, maxHp = 1; float dist = 0; float scale = 1.f;
    V3 sh{}; V3 sf{}; bool onOk = false;   // screen-space cache
    bool hasExactBox = false;
    float bx1 = 0.f, by1 = 0.f, bx2 = 0.f, by2 = 0.f;
    bool hasBox3D = false;
    V3 boxCenter{}, boxExtents{};
    V3 headPos{}, chestPos{}, legPos{};
    bool visible = true;                  // Physics.Linecast cover check result
    int kind = EK_ZOMBIE;
    int typeIdx = 0;
};
static std::vector<Target> g_targets;
static CRITICAL_SECTION g_targLock;
static bool g_targLockInit = false;
struct TargGuard { TargGuard() { if (g_targLockInit) EnterCriticalSection(&g_targLock); } ~TargGuard() { if (g_targLockInit) LeaveCriticalSection(&g_targLock); } };
static bool g_aimHave = false;
static int  g_aimDx = 0, g_aimDy = 0;
static bool g_aimHasLock = false;
static bool g_aimLockOnScreen = false;
static float g_aimLockX = 0.f, g_aimLockY = 0.f;
static bool g_aimLockVis = false;
static bool g_btHasLock = false;
static bool g_btLockOnScreen = false;
static float g_btLockX = 0.f, g_btLockY = 0.f;
struct BtCand {
    void* obj = nullptr;
    int kind = EK_ZOMBIE;
    int part = 0;
    V3 worldPos{};
    V3 vel{};
    DWORD stampMs = 0;
};
static CRITICAL_SECTION g_btCs;
static bool g_btCsInit = false;
static BtCand g_btCands[4]{};
static int g_btCandCount = 0;
static volatile LONG g_btLockReady = 0;
static std::map<void*, bool> g_visCache;
static std::map<void*, EliteBounds> g_eliteBounds;
static CRITICAL_SECTION g_visLock;
static bool g_visLockInit = false;
struct VisGuard { VisGuard() { if (g_visLockInit) EnterCriticalSection(&g_visLock); } ~VisGuard() { if (g_visLockInit) LeaveCriticalSection(&g_visLock); } };
static size_t g_visCursor = 0;
static size_t g_eliteCursor = 0;
static void* g_origTick = nullptr;
static volatile long g_ticks = 0;
static std::vector<std::pair<void*, V3>> g_prevPos;   // for lead prediction
static std::map<void*, V3> g_velocity;
static std::map<void*, V3> g_frozenPos;
static std::set<void*> g_disabledZombies;
static std::set<void*> g_speedPatched;   // persistent freeze anchors (survive rescans)
static std::map<void*, void*> g_trCache;  // zombie -> Transform cache


// ---- Transform.set_position hook: runs on the game's main thread, no IL2CPP calls inside
static void (*g_origSetPos)(void*, V3, const MethodInfo*) = nullptr;
static std::set<void*> g_pinTr;                 // transforms we keep pinned
static std::map<void*, V3> g_pinAnchor;         // per-transform anchor
static volatile long g_posHits = 0, g_lposHits = 0;
static void (*g_origSetLocalPos)(void*, V3, const MethodInfo*) = nullptr;
static void HookSetLocalPos(void* self, V3 v, const MethodInfo* m) {
    ++g_lposHits;
    if (C.freezeZombies && !g_pinTr.empty() && g_pinTr.find(self) != g_pinTr.end()) {
        auto it = g_pinAnchor.find(self);
        if (it == g_pinAnchor.end()) g_pinAnchor[self] = v; else v = it->second;
    }
    g_origSetLocalPos(self, v, m);
}
static void HookSetPos(void* self, V3 v, const MethodInfo* m) {
    ++g_posHits;
    if (C.freezeZombies && !g_pinTr.empty() && g_pinTr.find(self) != g_pinTr.end()) {
        auto it = g_pinAnchor.find(self);
        if (it == g_pinAnchor.end()) g_pinAnchor[self] = v;   // first write wins -> anchor
        else v = it->second;
    }
    g_origSetPos(self, v, m);
}
static bool InstallSetPosHook() {
    if (g_origSetPos) return true;
    static Il2CppClass* s_trClass = nullptr;
    if (!s_trClass) s_trClass = FindClass("UnityEngine", "Transform");
    const MethodInfo* sp = s_trClass ? FindMethod(s_trClass, "set_position", 1) : nullptr;
    if (!sp) { L("pin: set_position not found"); return false; }
    void** slot = (void**)sp;
    g_origSetPos = (void(*)(void*, V3, const MethodInfo*))*slot;
    DWORD old = 0;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) { L("pin: VirtualProtect failed"); return false; }
    *slot = (void*)&HookSetPos;
    VirtualProtect(slot, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), slot, 8);
    L("pin: hooked Transform.set_position=%p orig=%p", (void*)sp, (void*)g_origSetPos);
    const MethodInfo* slp = s_trClass ? FindMethod(s_trClass, "set_localPosition", 1) : nullptr;
    if (slp) {
        void** slot2 = (void**)slp;
        g_origSetLocalPos = (void(*)(void*, V3, const MethodInfo*))*slot2;
        DWORD o2 = 0;
        if (VirtualProtect(slot2, 8, PAGE_READWRITE, &o2)) {
            *slot2 = (void*)&HookSetLocalPos;
            VirtualProtect(slot2, 8, o2, &o2);
            FlushInstructionCache(GetCurrentProcess(), slot2, 8);
            L("pin: hooked Transform.set_localPosition=%p orig=%p", (void*)slp, (void*)g_origSetLocalPos);
        }
    } else L("pin: set_localPosition not found");
    return true;
}

static bool IsZombieActive(void* o) {
    if (!UnityAlive(o) || IsBadReadPtr(o, 0x90)) return false;
    if (Rd<unsigned char>(o, OFF_ZOMBIE_DEAD) != 0) return false;
    if (Rd<float>(o, OFF_ZOMBIE_HP) <= 0.001f) return false;
    if (G.cBlb && g_api.object_get_class((Il2CppObject*)o) == G.cBlb) {
        if (IsBadReadPtr(o, 0xFC)) return false;
        void* mgr = Rd<void*>(o, 0xF0);
        int idx = Rd<int>(o, 0xF8);
        if (!mgr || IsBadReadPtr(mgr, 0x6E8) || idx < 0 || idx >= 640) return false;
        void* activeArr = Rd<void*>(mgr, 0x6D8);
        if (!activeArr || IsBadReadPtr(activeArr, 0x20)) return false;
        if (idx >= (int)g_api.array_length((Il2CppObject*)activeArr)) return false;
        if (((unsigned char*)activeArr)[0x20 + idx] == 0) return false;
        void* zsBuf = Rd<void*>(mgr, 0x648);
        int zsLen = Rd<int>(mgr, 0x650);
        if (zsBuf && !IsBadReadPtr(zsBuf, 0xA4) && idx < zsLen) {
            unsigned char st = *(unsigned char*)((char*)zsBuf + (size_t)idx * 0xA4 + 0x58);
            if (st == 7) return false;  // ZombieStateId.Dead
        }
    }
    if (G.mGetGameObject && G.mActiveInHierarchy) {
        Il2CppObject* go = InvokeObj(G.mGetGameObject, o, nullptr, nullptr);
        if (!UnityAlive(go)) return false;
        Il2CppObject* r = InvokeObj(G.mActiveInHierarchy, go, nullptr, nullptr);
        if (!r || *(unsigned char*)((char*)r + 0x10) == 0) return false;
    }
    return true;
}

static std::vector<void*> CollectActiveZombies() {
    std::vector<void*> out;
    bool gotAll = false;
    if (G.fZombieAll && G.cZombie) {
        void* listObj = nullptr;
        g_api.field_static_get_value(G.fZombieAll, &listObj);
        if (listObj && !IsBadReadPtr(listObj, 0x20)) {
            void* items = Rd<void*>(listObj, 0x10);
            int sz = Rd<int>(listObj, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz >= 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                out.reserve((size_t)sz + g_disabledZombies.size());
                for (int i = 0; i < sz; ++i) {
                    void* p = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (p) out.push_back(p);
                }
                gotAll = true;
            }
        }
    }
    if (!gotAll) {
        out = FindAll(G.cZombie);
    } else if (!g_disabledZombies.empty()) {
        for (void* dz : g_disabledZombies) {
            if (UnityAlive(dz) && std::find(out.begin(), out.end(), dz) == out.end()) out.push_back(dz);
        }
    }
    static bool s_loggedAll = false;
    if (!s_loggedAll && !out.empty()) {
        s_loggedAll = true;
        L("scan: source=%s raw=%zu", gotAll ? "bvz.All" : "FindAll", out.size());
    }
    return out;
}

static int ClassifyEnemy(void* o) {
    if (!o || !g_api.object_get_class) return EK_ZOMBIE;
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    if (!k || k == G.cBlb) return EK_ZOMBIE;
    if (k == G.cBoj) {
        if (!IsBadReadPtr(o, 0x120)) {
            unsigned char rk = Rd<unsigned char>(o, 0x119); // boj.<bsoi>k__BackingField (RoundEnemyKind)
            if (rk == 0) return EK_LOPE;
            if (rk == 1) return EK_SKITTER;
            if (rk == 2) return EK_BLOATER;
        }
        return EK_ELITE_OTHER;
    }
    if (k == G.cBni) return EK_BOSS;
    if (k == G.cBvy) return EK_DRONE;
    if (k == G.cBwk) return EK_RAM;
    if (k == G.cBwl) return EK_SENTRY;
    if (k == G.cBwm) return EK_BWM;
    if (k == G.cBwn) return EK_BWN;
    if (k == G.cBwo) return EK_BWO;
    return EK_ELITE_OTHER;
}

static const wchar_t* EnemyKindLabel(int kind) {
    switch (kind) {
        case EK_GIANT:       return T(L"巨型僵尸",       L"巨型殭屍",       L"GIANT");
        case EK_LOPE:        return T(L"LOPE [精英]",    L"LOPE [菁英]",    L"LOPE [ELITE]");
        case EK_SKITTER:     return T(L"SKITTER [精英]", L"SKITTER [菁英]", L"SKITTER [ELITE]");
        case EK_BLOATER:     return T(L"BLOATER [精英]", L"BLOATER [菁英]", L"BLOATER [ELITE]");
        case EK_BOSS:        return L"BOSS";
        case EK_DRONE:       return T(L"DRONE [精英]",   L"DRONE [菁英]",   L"DRONE [ELITE]");
        case EK_RAM:         return T(L"RAM [精英]",     L"RAM [菁英]",     L"RAM [ELITE]");
        case EK_SENTRY:      return T(L"SENTRY [精英]",  L"SENTRY [菁英]",  L"SENTRY [ELITE]");
        case EK_BWM:         return T(L"BWM [精英]",     L"BWM [菁英]",     L"BWM [ELITE]");
        case EK_BWN:         return T(L"BWN [精英]",     L"BWN [菁英]",     L"BWN [ELITE]");
        case EK_BWO:         return T(L"BWO [精英]",     L"BWO [菁英]",     L"BWO [ELITE]");
        case EK_ELITE_OTHER: return T(L"ELITE [精英]",   L"ELITE [菁英]",   L"ELITE [ELITE]");
        default:             return L"ZOMBIE";
    }
}

// Reads exact live animated pose & tight world AABB directly from bud.bwus (ZombieState) + bud.bwva (17-part Matrix4x4[]).
// Handles 0.30x..3.00x scaled zombies, native Giant Normal Zombies (BigParty), and close-range head-swaying animations!
static bool ReadHordeZombiePose(void* btgObj, V3* outHead, V3* outChest, V3* outLegs,
                                V3* outBoxCenter, V3* outBoxExtents, float* outScale,
                                bool* outIsGiant, bool clampForHitbox) {
    if (!btgObj || !G.cBlb || !g_api.object_get_class) return false;
    if (g_api.object_get_class((Il2CppObject*)btgObj) != G.cBlb) return false;
    if (IsBadReadPtr(btgObj, 0xFC)) return false;
    void* bud = Rd<void*>(btgObj, 0xF0);
    int idx = Rd<int>(btgObj, 0xF8);
    if (!bud || idx < 0 || idx >= 640 || IsBadReadPtr(bud, 0x6E8)) return false;

    void* zsBuf = Rd<void*>(bud, 0x648);
    int zsLen = Rd<int>(bud, 0x650);
    if (!zsBuf || idx >= zsLen || IsBadReadPtr((char*)zsBuf + (size_t)idx * 0xA4, 0xA4)) return false;
    const char* zs = (const char*)zsBuf + (size_t)idx * 0xA4;
    float px = 0.f, pz = 0.f, feetY = 0.f, realSc = 1.f;
    memcpy(&px, zs + 0x00, 4);
    memcpy(&pz, zs + 0x04, 4);
    memcpy(&feetY, zs + 0x08, 4);
    memcpy(&realSc, zs + 0x4C, 4);
    if (!std::isfinite(px) || !std::isfinite(pz) || !std::isfinite(feetY)) return false;
    if (fabsf(px) < 0.01f && fabsf(pz) < 0.01f) return false;
    if (!std::isfinite(realSc) || realSc < 0.15f || realSc > 6.0f) realSc = 1.0f;

    float activeMul = (g_mpIsHost || !g_hostPolicyAntiCrash) ? std::max(0.30f, std::min(3.00f, C.zombieScaleMul)) : 1.0f;
    float baseSc = realSc / std::max(0.15f, activeMul);
    if (outScale) *outScale = realSc;
    if (outIsGiant) *outIsGiant = (baseSc > 1.22f);

    // Fallback analytic skeleton around true ZombieState feetY * realScale
    V3 head { px, feetY + 1.56f * realSc, pz };
    V3 chest{ px, feetY + 1.12f * realSc, pz };
    V3 legs { px, feetY + 0.58f * realSc, pz };
    bool haveHead = false, haveNeck = false, haveChest = false, haveLegs = false;
    V3 neckPos{};
    V3 bmin{ px - 0.24f * realSc, feetY, pz - 0.24f * realSc };
    V3 bmax{ px + 0.24f * realSc, feetY + 1.72f * realSc, pz + 0.24f * realSc };
    bool haveAnyPart = false;

    // Read live animated bone matrices from bud.bwva (part-major NativeArray<Matrix4x4>, stride 640, parts 0..16)
    void* bwvaBuf = Rd<void*>(bud, 0x6C8);
    int bwvaLen = Rd<int>(bud, 0x6D0);
    if (bwvaBuf && bwvaLen >= 17 * 640 && !IsBadReadPtr(bwvaBuf, (size_t)(17 * 640) * 64)) {
        const float* mats = (const float*)bwvaBuf;
        auto readPart = [&](int p, V3* outPos) -> bool {
            const float* m = mats + ((size_t)p * 640 + (size_t)idx) * 16;
            float activeW = m[15];
            if (!(activeW > 0.5f || activeW < -0.5f)) return false; // dismembered / inactive part
            V3 pos{ m[12], m[13], m[14] };
            if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return false;
            float maxOff = std::max(1.8f, 2.2f * realSc);
            if (fabsf(pos.x - px) > maxOff || fabsf(pos.z - pz) > maxOff) return false;
            if (pos.y < feetY - 0.6f * realSc || pos.y > feetY + 2.8f * realSc) return false;
            *outPos = pos;
            return true;
        };

        V3 p10{}, p9{}, p8{}, p7{}, p0{}, p1{}, p2{};
        if (readPart(10, &p10)) { head = p10; haveHead = true; }
        if (readPart(9, &p9))   { neckPos = p9; haveNeck = true; if (!haveHead) { head = p9; haveHead = true; } }
        if (readPart(8, &p8))   { chest = p8; haveChest = true; }
        else if (readPart(7, &p7)) { chest = p7; haveChest = true; }

        bool ok1 = readPart(1, &p1), ok2 = readPart(2, &p2);
        if (ok1 && ok2) {
            legs = V3{ (p1.x + p2.x) * 0.5f, (p1.y + p2.y) * 0.5f, (p1.z + p2.z) * 0.5f };
            haveLegs = true;
        } else if (readPart(0, &p0)) {
            legs = p0; haveLegs = true;
        }
        (void)haveChest; (void)haveLegs;

        // Build tight world AABB across all active core + limb parts (0..16)
        float minX = 1e9f, minY = 1e9f, minZ = 1e9f;
        float maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;
        for (int p = 0; p < 17; ++p) {
            V3 pp{};
            if (!readPart(p, &pp)) continue;
            // Weight arms tightly so flailing hands don't bloat the torso box
            float padXZ = (p >= 11) ? (0.07f * realSc) : ((p == 9 || p == 10) ? (0.11f * realSc) : (0.14f * realSc));
            float padY  = (p == 10) ? (0.14f * realSc) : (0.10f * realSc);
            minX = std::min(minX, pp.x - padXZ); maxX = std::max(maxX, pp.x + padXZ);
            minY = std::min(minY, pp.y - padY);  maxY = std::max(maxY, pp.y + padY);
            minZ = std::min(minZ, pp.z - padXZ); maxZ = std::max(maxZ, pp.z + padXZ);
            haveAnyPart = true;
        }
        if (haveAnyPart) {
            minY = std::min(minY, feetY);
            maxY = std::max(maxY, head.y + 0.14f * realSc);
            float cx = (minX + maxX) * 0.5f, cy = (minY + maxY) * 0.5f, cz = (minZ + maxZ) * 0.5f;
            float ex = std::max(0.20f * realSc, std::min(0.62f * realSc, (maxX - minX) * 0.5f));
            float ey = std::max(0.18f * realSc, (maxY - minY) * 0.5f);
            float ez = std::max(0.20f * realSc, std::min(0.62f * realSc, (maxZ - minZ) * 0.5f));
            bmin = V3{ cx - ex, cy - ey, cz - ez };
            bmax = V3{ cx + ex, cy + ey, cz + ez };
        }
    }

    if (clampForHitbox) {
        // Blend 85% skull center + 15% neck base & keep XZ inside btg's CapsuleCollider radius so
        // close-range head-swaying zombies NEVER cause Bullet Track rays to graze past the capsule!
        if (haveHead && haveNeck) {
            head.x = head.x * 0.85f + neckPos.x * 0.15f;
            head.y = head.y * 0.85f + neckPos.y * 0.15f;
            head.z = head.z * 0.85f + neckPos.z * 0.15f;
        }
        float dx = head.x - px, dz = head.z - pz;
        float r2 = dx * dx + dz * dz;
        float maxR = 0.28f * realSc;
        if (r2 > maxR * maxR) {
            float k = maxR / sqrtf(r2);
            head.x = px + dx * k;
            head.z = pz + dz * k;
        }
    }

    if (outHead) *outHead = head;
    if (outChest) *outChest = chest;
    if (outLegs) *outLegs = legs;
    if (outBoxCenter)  *outBoxCenter  = V3{ (bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f };
    if (outBoxExtents) *outBoxExtents = V3{ (bmax.x - bmin.x) * 0.5f, (bmax.y - bmin.y) * 0.5f, (bmax.z - bmin.z) * 0.5f };
    return true;
}

static bool ComputeTargetGeometry(Target& t) {
    t.hasExactBox = false;
    t.hasBox3D = false;
    t.onOk = false;

    if (t.kind == EK_ZOMBIE || t.kind == EK_GIANT) {
        bool isGiant = false;
        float realSc = 1.0f;
        if (ReadHordeZombiePose(t.obj, &t.headPos, &t.chestPos, &t.legPos, &t.boxCenter, &t.boxExtents, &realSc, &isGiant, false)) {
            t.kind = isGiant ? EK_GIANT : EK_ZOMBIE;
            t.scale = realSc;
            t.world = t.chestPos;
            t.hasBox3D = true;
        } else {
            V3 eye{};
            if (!GetV3(G.mZombieEye, t.obj, &eye)) return false;
            if (fabsf(eye.x) < 0.01f && fabsf(eye.z) < 0.01f) return false;
            float sc = (g_mpIsHost || !g_hostPolicyAntiCrash) ? std::max(0.30f, std::min(3.00f, C.zombieScaleMul)) : 1.0f;
            float feetY = eye.y - 1.60f;
            t.scale = sc;
            t.headPos  = V3{ eye.x, feetY + 1.56f * sc, eye.z };
            t.chestPos = V3{ eye.x, feetY + 1.12f * sc, eye.z };
            t.legPos   = V3{ eye.x, feetY + 0.58f * sc, eye.z };
            t.world    = t.chestPos;
            t.boxCenter  = V3{ eye.x, feetY + 0.86f * sc, eye.z };
            t.boxExtents = V3{ 0.28f * sc, 0.86f * sc, 0.28f * sc };
            t.hasBox3D   = true;
        }
        // Project all 8 corners of the tight 3D AABB (handles 0.30x mini, 1.0x normal, Giant & 3.00x scaled seamlessly!)
        float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
        int hits = 0;
        for (int c = 0; c < 8; ++c) {
            V3 pt{
                t.boxCenter.x + ((c & 1) ? t.boxExtents.x : -t.boxExtents.x),
                t.boxCenter.y + ((c & 2) ? t.boxExtents.y : -t.boxExtents.y),
                t.boxCenter.z + ((c & 4) ? t.boxExtents.z : -t.boxExtents.z)
            };
            V3 sc{};
            if (WorldToScreen(pt, &sc)) {
                minX = std::min(minX, sc.x); minY = std::min(minY, sc.y);
                maxX = std::max(maxX, sc.x); maxY = std::max(maxY, sc.y);
                ++hits;
            }
        }
        // Also include head/chest/feet so huge close-up giants whose top corners clip still mark onOk!
        V3 sHead{}, sChest{}, sFeet{};
        bool okH = WorldToScreen(t.headPos, &sHead);
        bool okC = WorldToScreen(t.chestPos, &sChest);
        bool okF = WorldToScreen(V3{ t.boxCenter.x, t.boxCenter.y - t.boxExtents.y, t.boxCenter.z }, &sFeet);
        if (okH) { minX = std::min(minX, sHead.x);  maxX = std::max(maxX, sHead.x);  minY = std::min(minY, sHead.y);  maxY = std::max(maxY, sHead.y);  ++hits; }
        if (okC) { minX = std::min(minX, sChest.x); maxX = std::max(maxX, sChest.x); minY = std::min(minY, sChest.y); maxY = std::max(maxY, sChest.y); ++hits; }
        if (okF) { minX = std::min(minX, sFeet.x);  maxX = std::max(maxX, sFeet.x);  minY = std::min(minY, sFeet.y);  maxY = std::max(maxY, sFeet.y);  ++hits; }

        if (hits >= 2 && maxX > -160.f && minX < (float)G.pixW + 160.f && maxY > -260.f && minY < (float)G.pixH + 260.f) {
            float bw = maxX - minX, bh = maxY - minY;
            if (bw >= 2.f && bh >= 3.f && bw < (float)G.pixW * 3.5f && bh < (float)G.pixH * 3.5f) {
                t.onOk = true;
                t.hasExactBox = true;
                t.bx1 = minX; t.by1 = minY; t.bx2 = maxX; t.by2 = maxY;
                t.sh = okH ? sHead : V3{ (minX + maxX) * 0.5f, minY, 1.f };
                t.sf = okF ? sFeet : V3{ (minX + maxX) * 0.5f, maxY, 1.f };
            }
        }
    } else {
        V3 eye{};
        if (!GetV3(G.mZombieEye, t.obj, &eye)) return false;
        if (fabsf(eye.x) < 0.01f && fabsf(eye.z) < 0.01f) return false;
        t.world = eye;
        EliteBounds eb{};
        bool gotEb = false;
        {
            VisGuard vg;
            auto ebit = g_eliteBounds.find(t.obj);
            if (ebit != g_eliteBounds.end() && ebit->second.valid) {
                eb = ebit->second;
                gotEb = true;
            }
        }
        if (gotEb) {
            float botY = eb.center.y - eb.extents.y;
            float topY = eb.center.y + eb.extents.y;
            float h = std::max(0.25f, topY - botY);
            float headFrac = (t.kind == EK_DRONE) ? 0.58f : (t.kind == EK_SKITTER ? 0.72f : (t.kind == EK_BOSS ? 0.86f : 0.84f));
            t.world    = eb.center;
            t.boxCenter = eb.center;
            t.boxExtents = eb.extents;
            t.hasBox3D = true;
            t.headPos  = eb.hasHead ? eb.headPos : V3{ eb.center.x, botY + h * headFrac, eb.center.z };
            t.chestPos = eb.hasChest ? eb.chestPos : V3{ eb.center.x, botY + h * (t.kind == EK_DRONE ? 0.50f : 0.58f), eb.center.z };
            t.legPos   = V3{ eb.center.x, botY + h * (t.kind == EK_DRONE ? 0.28f : 0.25f), eb.center.z };

            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
            int hits = 0;
            for (int c = 0; c < 8; ++c) {
                V3 pt{
                    eb.center.x + ((c & 1) ? eb.extents.x : -eb.extents.x),
                    eb.center.y + ((c & 2) ? eb.extents.y : -eb.extents.y),
                    eb.center.z + ((c & 4) ? eb.extents.z : -eb.extents.z)
                };
                V3 sc{};
                if (WorldToScreen(pt, &sc)) {
                    minX = std::min(minX, sc.x); minY = std::min(minY, sc.y);
                    maxX = std::max(maxX, sc.x); maxY = std::max(maxY, sc.y);
                    ++hits;
                }
            }
            if (hits >= 2 && maxX > -160.f && minX < (float)G.pixW + 160.f && maxY > -260.f && minY < (float)G.pixH + 260.f) {
                float bw = maxX - minX, bh = maxY - minY;
                if (bw >= 3.f && bh >= 5.f && bw < (float)G.pixW * 3.5f && bh < (float)G.pixH * 3.5f) {
                    t.onOk = true;
                    t.hasExactBox = true;
                    t.bx1 = minX; t.by1 = minY; t.bx2 = maxX; t.by2 = maxY;
                    t.sh = V3{ (minX + maxX) * 0.5f, minY, 1.f };
                    t.sf = V3{ (minX + maxX) * 0.5f, maxY, 1.f };
                }
            }
        } else {
            // Calibrated per-subtype coordinate reset while waiting for Collider.get_bounds()
            float topAdd = 0.32f, botSub = 1.95f, chestSub = 0.50f, legSub = 1.25f, widMul = 0.40f;
            if (t.kind == EK_BOSS)         { topAdd = 0.45f; botSub = 2.90f; chestSub = 0.85f; legSub = 1.90f; widMul = 0.48f; }
            else if (t.kind == EK_DRONE)   { topAdd = 0.42f; botSub = 0.45f; chestSub = 0.00f; legSub = 0.28f; widMul = 0.95f; }
            else if (t.kind == EK_SKITTER) { topAdd = 0.35f; botSub = 0.85f; chestSub = 0.22f; legSub = 0.55f; widMul = 0.85f; }
            else if (t.kind == EK_BLOATER) { topAdd = 0.35f; botSub = 1.85f; chestSub = 0.45f; legSub = 1.15f; widMul = 0.56f; }
            t.headPos  = eye;
            t.chestPos = V3{ eye.x, eye.y - chestSub, eye.z };
            t.legPos   = V3{ eye.x, eye.y - legSub, eye.z };
            V3 hd = eye; hd.y += topAdd;
            V3 ft = eye; ft.y -= botSub;
            float halfH = std::max(0.25f, (hd.y - ft.y) * 0.5f);
            float halfW = std::max(0.25f, halfH * widMul);
            t.boxCenter  = V3{ eye.x, (hd.y + ft.y) * 0.5f, eye.z };
            t.boxExtents = V3{ halfW, halfH, halfW };
            t.hasBox3D   = true;
            V3 shh{}, sff{};
            if (WorldToScreen(hd, &shh) && shh.x > -160.f && shh.x < (float)G.pixW + 160.f && shh.y > -260.f && shh.y < (float)G.pixH + 260.f) {
                t.onOk = true;
                t.sh = shh;
                t.sf = WorldToScreen(ft, &sff) ? sff : shh;
                float hgt = std::max(6.f, fabsf(t.sf.y - t.sh.y));
                float wid = hgt * widMul;
                t.hasExactBox = true;
                t.bx1 = t.sh.x - wid * 0.5f; t.by1 = t.sh.y;
                t.bx2 = t.sh.x + wid * 0.5f; t.by2 = std::max(t.sh.y + 6.f, t.sf.y);
            } else {
                t.sh = shh; t.sf = shh;
            }
        }
    }
    t.dist = V3Len(V3Sub(t.world, g_camPos));
    {
        VisGuard vg;
        auto vit = g_visCache.find(t.obj);
        t.visible = (vit != g_visCache.end()) ? vit->second : true;
    }
    return true;
}

static void ScanTargets() {
    auto list = CollectActiveZombies();
    std::vector<Target> nw;
    nw.reserve(list.size());
    for (void* o : list) {
        if (!IsZombieActive(o)) continue;
        Target t{}; t.obj = o;
        t.kind = ClassifyEnemy(o);
        if (!ComputeTargetGeometry(t)) continue;
        t.hp = Rd<float>(o, OFF_ZOMBIE_HP);
        float mx = 0;
        if (GetF(G.mZombieMaxHp, o, &mx) && mx > 1.f) t.maxHp = mx; else t.maxHp = (t.hp > 1.f ? t.hp : 1.f);
        auto fz = g_frozenPos.find(o);
        if (fz != g_frozenPos.end()) { t.frozen = fz->second; t.hasFrozen = true; }
        nw.push_back(t);
    }
    {
        VisGuard vg;
        for (auto it = g_visCache.begin(); it != g_visCache.end(); ) {
            if (!UnityAlive(it->first)) it = g_visCache.erase(it);
            else ++it;
        }
        for (auto it = g_eliteBounds.begin(); it != g_eliteBounds.end(); ) {
            if (!UnityAlive(it->first)) it = g_eliteBounds.erase(it);
            else ++it;
        }
    }
    if (G.waves && UnityAlive(G.waves)) {
        int tot = std::max(0, Rd<int>(G.waves, OFF_W_TOTAL_Z));
        int boj = std::max(0, Rd<int>(G.waves, OFF_W_BOJ_LEFT));
        int bni = std::max(0, Rd<int>(G.waves, OFF_W_BNI_LEFT));
        g_waveRemain = tot + boj + bni;
    } else {
        g_waveRemain = 0;
    }
    // velocity estimation for lead prediction
    std::map<void*, V3> vel;
    for (auto& t : nw) {
        V3 old{};
        bool found = false;
        for (auto& p : g_prevPos) if (p.first == t.obj) { old = p.second; found = true; break; }
        if (found) {
            V3 d = V3Sub(t.world, old);
            if (V3Len(d) < 40.f) vel[t.obj] = V3Mul(d, 60.f);  // per-second estimate at 60Hz scan
        }
    }
    g_velocity = vel;
    g_prevPos.clear();
    for (auto& t : nw) g_prevPos.push_back({ t.obj, t.world });
    { TargGuard g; g_targets.swap(nw); }
}

// Cheap per-frame pass: reuses the object list from ScanTargets (no FindAll, no
// transform lookups) and only refreshes positions / hp / screen projection.
// ScanTargets() runs periodically; this runs every frame so the boxes track smoothly.
static void UpdateTargetsFast() {
    std::vector<Target> snap;
    { TargGuard g; snap = g_targets; }
    if (snap.empty()) return;
    std::vector<Target> alive;
    alive.reserve(snap.size());
    for (auto& t : snap) {
        if (!IsZombieActive(t.obj)) continue;
        if (!ComputeTargetGeometry(t)) continue;
        t.hp = Rd<float>(t.obj, OFF_ZOMBIE_HP);
        alive.push_back(t);
    }
    { TargGuard g; g_targets.swap(alive); }
}

static std::map<void*, float> g_baseZSpeed;   // EnemyStats.MoveSpeed as authored by the game
static std::map<void*, float> g_baseZHpMul;   // per-zombie bvz+0x7C baseline
static std::map<void*, float> g_lastZHpScale; // last applied multiplier per zombie
static std::map<void*, float> g_appliedZHpMul;// exact bvz+0x7C value we last wrote
static std::map<void*, float> g_savedOneHitHp;// saved HP before one-hit kill
static bool g_waveSaved = false;
static bool g_freezeWasOn = false;

// ---- Main-thread action queue (executed inside hooked Update, zero FindAll/type calls!) ----
enum MtJobKind {
    MT_NONE = 0, MT_GIVE_CARD, MT_PICK_DRAFT, MT_GIVE_EXTRA_CARD, MT_KILL_ZOMBIE,
    MT_REROLL_DRAFT, MT_SET_ENABLED, MT_REFRESH_SCORE, MT_JUMP_ROUND, MT_OPEN_DOORS,
    MT_GIVE_GUN, MT_GIVE_MOD_GUN, MT_GIVE_WONDER_GUN, MT_REVIVE, MT_POWER_ON,
    MT_REFILL_AMMO, MT_SUMMON_ENEMY, MT_MP_TP_ALL, MT_MP_FREEZE_ALL, MT_MP_UNFREEZE_ALL,
    MT_MP_KILL_ALL, MT_SELF_PENALTY_DMG,
    MT_MELEE_WEAPON, MT_MELEE_ABILITY,
    MT_BUFF_DROP, MT_BUFF_INSTANT, MT_BUFF_MAGNET,
    MT_TELEPORT_POS, MT_SAVE_BOOKMARK, MT_REMOTE_INTERACT,
    MT_REPAIR_BARRICADES, MT_ENTER_MOTHER_BOSS,
    MT_MP_SINGLE_TP_TO, MT_MP_SINGLE_PULL, MT_MP_SINGLE_REVIVE, MT_MP_SINGLE_POINTS,
    MT_MP_SINGLE_FREEZE, MT_MP_SINGLE_KILL,
    MT_APPLY_WEATHER, MT_APPLY_LOOK, MT_RESET_LOOK
};
static void* volatile g_liveFh = nullptr;

struct GunEntry {
    bool isMod = false;
    bool isWonder = false;
    int xlIndex = -1;       // index in xl.guns if mounted
    int wonderKind = -1;    // WonderWeapons kind enum if isWonder
    std::string id;         // CustomGun.id for modded guns
    std::string name;       // displayName / CustomGun.name
    std::string family;     // vanilla family or "Mod" / "Wonder"
    int gunClass = -1;
    int rpm = 0;
    int magSize = 0;
    float dmg = 0.f;
};
struct GunSnapshot {
    std::vector<GunEntry> vanilla;
    std::vector<GunEntry> modded;
    std::vector<GunEntry> wonder;
    bool inMatch = false;
};
static GunSnapshot g_gunSnap;
static CRITICAL_SECTION g_gunCs;
static bool g_gunCsInit = false;
static volatile LONG g_gunSnapDirty = 1;

static bool CopyGunSnapshot(GunSnapshot* out) {
    if (!out || !g_gunCsInit) return false;
    EnterCriticalSection(&g_gunCs);
    *out = g_gunSnap;
    LeaveCriticalSection(&g_gunCs);
    return true;
}
static volatile LONG g_loopCycles = 0;
static void* g_loopWavesPtr = nullptr;
static int g_loopLastAppliedRound = -1;
static void* volatile g_activeGun = nullptr;
static volatile LONG g_activeMagCap = 0;
static volatile LONG g_activeResCap = 0;
struct MtJob {
    MtJobKind kind = MT_NONE;
    std::string str;
    void* ptr = nullptr;
    int ival = 0;
    int ival2 = 0;
    V3 vec{};
};
static std::vector<MtJob> g_mtQueue;
static CRITICAL_SECTION g_mtCs;
static bool g_mtCsInit = false;
static void** g_tickSlot = nullptr;
static void* g_mtOrigTick = nullptr;
static volatile long g_mtTicks = 0;
static volatile LONG g_mtSpeedSync = 0;
static float g_blzBaseSpeed[640] = {};
static void* g_lastBlz = nullptr;
// Main-thread lifecycle: 0 = not initialized, 1 = initializing, 2 = ready, -1 = failed.
static volatile LONG g_mainInitState = 0;
static volatile LONG g_finalRestoreReq = 0;
static volatile LONG g_finalRestoreDone = 0;
static volatile LONG g_hbPlayerHpBits = (LONG)0xBF800000u;

static void QueueMtJob(MtJobKind kind, const std::string& str = "", void* ptr = nullptr, int ival = 0, int ival2 = 0, V3 vec = {}) {
    if (!g_mtCsInit) return;
    EnterCriticalSection(&g_mtCs);
    g_mtQueue.push_back({ kind, str, ptr, ival, ival2, vec });
    LeaveCriticalSection(&g_mtCs);
}

// ---- v3.6 World ESP & Teleport Snapshot (thread-safe, scanned off HookMainTick) ----
enum WorldCat {
    WC_MYSTERY_BOX = 0,
    WC_POWER,
    WC_PERK,
    WC_UPGRADE,
    WC_POWERUP,
    WC_QUEST,
    WC_WALLBUY,
    WC_VENDING,
    WC_COUNT
};
struct WorldEntry {
    WorldCat cat = WC_MYSTERY_BOX;
    void* obj = nullptr;
    V3 pos{};
    float dist = 0.f;
    std::string name;
    int subKind = -1;
    bool interactable = true;
    bool active = true;
};
struct WorldSnapshot {
    std::vector<WorldEntry> items;
    int counts[WC_COUNT] = {};
    bool inMatch = false;
};
static WorldSnapshot g_worldSnap;
static CRITICAL_SECTION g_worldCs;
static bool g_worldCsInit = false;
static bool CopyWorldSnapshot(WorldSnapshot* out) {
    if (!out || !g_worldCsInit) return false;
    EnterCriticalSection(&g_worldCs);
    *out = g_worldSnap;
    LeaveCriticalSection(&g_worldCs);
    return true;
}
static inline const wchar_t* WorldCatLabel(int c) {
    switch (c) {
        case WC_MYSTERY_BOX: return T(L"神秘箱",   L"神秘箱",   L"Mystery Box");
        case WC_POWER:       return T(L"电闸",     L"電閘",     L"Power Switch");
        case WC_PERK:        return T(L"特长机",   L"特長機",   L"Perk Machine");
        case WC_UPGRADE:     return T(L"升级台",   L"升級台",   L"Upgrade Station");
        case WC_POWERUP:     return T(L"场上Buff", L"場上Buff", L"Power-Up");
        case WC_QUEST:       return T(L"彩蛋任务", L"彩蛋任務", L"Quest / Boss");
        case WC_WALLBUY:     return T(L"墙枪",     L"牆槍",     L"Wall Buy");
        case WC_VENDING:     return T(L"贩卖机",   L"販賣機",   L"Vending");
        default:             return T(L"目标",     L"目標",     L"Target");
    }
}
static inline const wchar_t* BuffKindLabel(int k) {
    switch (k) {
        case 0: return T(L"最大弹药 (Max Ammo)",       L"最大彈藥 (Max Ammo)",       L"Max Ammo");
        case 1: return T(L"核爆清屏 (Implosion)",      L"核爆清屏 (Implosion)",      L"Implosion (Nuke)");
        case 2: return T(L"双倍伤害 (Double Damage)",  L"雙倍傷害 (Double Damage)",  L"Double Damage");
        case 3: return T(L"双倍射速 (Double FireRate)",L"雙倍射速 (Double FireRate)",L"Double Fire Rate");
        case 4: return T(L"无限弹药 (Infinite Ammo)",  L"無限彈藥 (Infinite Ammo)",  L"Infinite Ammo");
        case 5: return T(L"元素涌动 (Element Surge)",  L"元素湧動 (Element Surge)",  L"Element Surge");
        case 6: return T(L"永久强化 (Permanent Boost)",L"永久強化 (Permanent Boost)",L"Permanent Boost");
        default: return T(L"掉落 Buff", L"掉落 Buff", L"Power-Up");
    }
}
static inline bool WorldCatEnabled(int c) {
    switch (c) {
        case WC_MYSTERY_BOX: return C.wespMysteryBox;
        case WC_POWER:       return C.wespPower;
        case WC_PERK:        return C.wespPerk;
        case WC_UPGRADE:     return C.wespUpgrade;
        case WC_POWERUP:     return C.wespPowerUp;
        case WC_QUEST:       return C.wespQuest;
        case WC_WALLBUY:     return C.wespWallBuy;
        case WC_VENDING:     return C.wespVending;
        default: return false;
    }
}

static int RogueOffers(void* inst); // forward decl

static std::string ReadIl2CppAscii(void* str, int maxLen = 180) {
    if (!str || IsBadReadPtr(str, 0x18) || !g_api.string_chars) return "";
    uint16_t* c = g_api.string_chars((Il2CppString*)str);
    if (!c || IsBadReadPtr(c, 2)) return "";
    std::string out;
    out.reserve(64);
    for (int k = 0; k < maxLen && c[k]; ++k) {
        uint16_t ch = c[k];
        if (ch == '\r') continue;
        if (ch < 128) out.push_back((char)ch);
        else out.push_back('?');
    }
    return out;
}

static int QueryCardStacksMT(const std::string& id) {
    if (id.empty() || !G.mCardStacks || !g_api.string_new) return 0;
    Il2CppString* sid = g_api.string_new(id.c_str());
    if (!sid) return 0;
    void* argv[1] = { sid };
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = InvokeObj(G.mCardStacks, nullptr, argv, &exc);
    if (exc || !r) return 0;
    return *(int*)((char*)r + 0x10);
}

static void RefreshCardSnapshotOnMainThread() {
    if (!g_running || !g_cardCsInit || !G.cPool) return;
    static DWORD lastMs = 0;
    DWORD now = GetTickCount();
    bool dirty = (InterlockedExchange(&g_cardSnapDirty, 0) != 0);
    if (!dirty && now - lastMs < 400) return;
    lastMs = now;

    CardSnapshot snap;
    snap.stamp = now;
    void* rogue = g_liveRogue;
    snap.inMatch = (rogue != nullptr && UnityAlive(rogue));
    if (snap.inMatch) snap.draftOffers = RogueOffers(rogue);

    // 1. Official built-in roguelike card pool: bve.bxrr (dynamically reads all cards)
    static FieldInfo* fBxrr = nullptr;
    static FieldInfo* fBxru = nullptr;
    static FieldInfo* fBxwe = nullptr;
    static FieldInfo* fBxwg = nullptr;
    if (!fBxrr) fBxrr = g_api.class_get_field_from_name(G.cPool, "bxsr");
    if (!fBxru) fBxru = g_api.class_get_field_from_name(G.cPool, "bxsu");
    if (!fBxwe) fBxwe = g_api.class_get_field_from_name(G.cPool, "bxxe");
    if (!fBxwg) fBxwg = g_api.class_get_field_from_name(G.cPool, "bxxg");

    if (fBxru) {
        void* ru = nullptr; g_api.field_static_get_value(fBxru, &ru);
        if (ru && !IsBadReadPtr(ru, 0x20)) snap.ownedUnique = Rd<int>(ru, 0x18);
    }
    snap.ownedTotal = 0;

    if (fBxrr) {
        void* lst = nullptr; g_api.field_static_get_value(fBxrr, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                if (sz > 512) sz = 512;
                snap.builtin.reserve((size_t)sz);
                for (int i = 0; i < sz; ++i) {
                    void* card = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (!card || IsBadReadPtr(card, 0x50)) continue;
                    CardEntry e;
                    void* sId = Rd<void*>(card, 0x10);
                    e.id = ReadIl2CppAscii(sId, 96);
                    if (e.id.empty()) continue;
                    e.title = ReadIl2CppAscii(Rd<void*>(card, 0x18), 96);
                    if (e.title.empty()) e.title = e.id;
                    e.desc = ReadIl2CppAscii(Rd<void*>(card, 0x20), 220);
                    e.rarity = Rd<int>(card, 0x28);
                    e.maxStacks = Rd<int>(card, 0x2C);
                    e.isAbility = (Rd<unsigned char>(card, 0x30) != 0);
                    e.prereq = ReadIl2CppAscii(Rd<void*>(card, 0x38), 96);
                    e.elem = (int)Rd<unsigned char>(card, 0x40);
                    e.minRound = Rd<int>(card, 0x44);
                    if (G.mCardStacks && sId) {
                        void* a1[1] = { sId };
                        Il2CppObject* exc = nullptr;
                        Il2CppObject* r = InvokeObj(G.mCardStacks, nullptr, a1, &exc);
                        if (!exc && r) e.stacks = *(int*)((char*)r + 0x10);
                    }
                    if (e.stacks > 0) snap.ownedTotal += e.stacks;
                    if (G.mCardCanTake) {
                        void* a1[1] = { card };
                        Il2CppObject* exc = nullptr;
                        Il2CppObject* r = InvokeObj(G.mCardCanTake, nullptr, a1, &exc);
                        if (!exc && r) e.canTake = (*(unsigned char*)((char*)r + 0x10) != 0);
                    }
                    snap.builtin.push_back(std::move(e));
                }
            }
        }
    }

    // 2. Weapon & Melee upgrade cards (brz.buqe + bsd.busm)
    int curGunIdx = -1;
    if (G.mWpnUpgCurIdx) {
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = InvokeObj(G.mWpnUpgCurIdx, nullptr, nullptr, &exc);
        if (!exc && r) curGunIdx = *(int*)((char*)r + 0x10);
    }
    if (G.cBjw) {
        static FieldInfo* fBuqe = nullptr;
        if (!fBuqe) fBuqe = g_api.class_get_field_from_name(G.cBjw, "bure");
        void* arr = nullptr; if (fBuqe) g_api.field_static_get_value(fBuqe, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            if (len > 64) len = 64;
            for (int i = 0; i < len; ++i) {
                void* u = Rd<void*>(arr, 0x20 + (size_t)i * 8);
                if (!u || IsBadReadPtr(u, 0x30)) continue;
                CardEntry e;
                void* sId = Rd<void*>(u, 0x10);
                e.id = ReadIl2CppAscii(sId, 64);
                if (e.id.empty()) continue;
                e.title = "[枪械] " + ReadIl2CppAscii(Rd<void*>(u, 0x18), 64);
                e.desc = ReadIl2CppAscii(Rd<void*>(u, 0x20), 180);
                std::string note = ReadIl2CppAscii(Rd<void*>(u, 0x28), 100);
                if (!note.empty()) { if (!e.desc.empty()) e.desc += "\n"; e.desc += note; }
                e.rarity = 1;
                e.exKind = EX_WPN_UPG;
                if (curGunIdx >= 0 && G.mWpnUpgStacks && sId) {
                    int idxCopy = curGunIdx;
                    void* a2[2] = { &idxCopy, sId };
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* r = InvokeObj(G.mWpnUpgStacks, nullptr, a2, &exc);
                    if (!exc && r) e.stacks = *(int*)((char*)r + 0x10);
                }
                snap.wpnMelee.push_back(std::move(e));
            }
        }
    }
    if (G.cMeleeUpg) {
        static FieldInfo* fBusm = nullptr;
        if (!fBusm) fBusm = g_api.class_get_field_from_name(G.cMeleeUpg, "butm");
        void* arr = nullptr; if (fBusm) g_api.field_static_get_value(fBusm, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            if (len > 32) len = 32;
            for (int i = 0; i < len; ++i) {
                void* u = Rd<void*>(arr, 0x20 + (size_t)i * 8);
                if (!u || IsBadReadPtr(u, 0x30)) continue;
                CardEntry e;
                e.id = ReadIl2CppAscii(Rd<void*>(u, 0x10), 64);
                if (e.id.empty()) continue;
                e.title = "[近战] " + ReadIl2CppAscii(Rd<void*>(u, 0x18), 64);
                e.desc = ReadIl2CppAscii(Rd<void*>(u, 0x20), 180);
                std::string note = ReadIl2CppAscii(Rd<void*>(u, 0x28), 100);
                if (!note.empty()) { if (!e.desc.empty()) e.desc += "\n"; e.desc += note; }
                e.rarity = 1;
                e.exKind = EX_MELEE_UPG;
                snap.wpnMelee.push_back(std::move(e));
            }
        }
    }

    // 3. Extended game upgrades: Perk Machines (btd 0..7), CandyStat (0..5), BoostStat (0..5), Optics (xs.bkhd)
    if (G.cPerks && G.mPerkGive) {
        static const char* kPerkTitles[8] = {
            "特长: 生命上限 125", "特长: 2x 换弹速度", "特长: +20% 射速", "特长: +22% 移速",
            "特长: 濒死核爆满血", "特长: 倒地自救", "特长: 击杀掉弹药箱", "特长: 倒地保特长"
        };
        for (int i = 0; i < 8; ++i) {
            CardEntry e;
            char idb[32]; snprintf(idb, sizeof(idb), "perk_%d", i);
            e.id = idb;
            e.title = kPerkTitles[i];
            e.maxStacks = 1;
            e.rarity = 2;
            e.exKind = EX_PERK_MACHINE;
            e.exVal = i;
            if (G.mPerkName) {
                int idx = i; void* a1[1] = { &idx };
                Il2CppObject* exc = nullptr;
                Il2CppObject* rn = InvokeObj(G.mPerkName, nullptr, a1, &exc);
                if (!exc && rn) e.desc = ReadIl2CppAscii(rn, 180);
            }
            if (G.mPerkHas) {
                int idx = i; void* a1[1] = { &idx };
                Il2CppObject* exc = nullptr;
                Il2CppObject* rh = InvokeObj(G.mPerkHas, nullptr, a1, &exc);
                if (!exc && rh) e.stacks = (*(unsigned char*)((char*)rh + 0x10) != 0) ? 1 : 0;
            }
            e.canTake = (e.stacks == 0);
            snap.extra.push_back(std::move(e));
        }
    }
    {
        static const char* kCandyNames[6] = { "糖果: 射速", "糖果: 步速", "糖果: 冲刺", "糖果: 血量", "糖果: 备弹", "糖果: 换弹" };
        static const char* kCandyIds[6]   = { "candy_firerate", "candy_walk", "candy_sprint", "candy_health", "candy_reserve", "candy_reload" };
        void* arr = nullptr; if (fBxwe) g_api.field_static_get_value(fBxwe, &arr);
        int arrLen = (arr && !IsBadReadPtr(arr, 0x20)) ? (int)g_api.array_length((Il2CppObject*)arr) : 0;
        for (int i = 0; i < 6; ++i) {
            CardEntry e;
            e.id = kCandyIds[i]; e.title = kCandyNames[i];
            e.desc = "自动售货机永久糖果强化 (bve.CandyStat)";
            e.rarity = 0; e.maxStacks = 0; e.exKind = EX_CANDY; e.exVal = i;
            if (i < arrLen) e.stacks = Rd<int>(arr, 0x20 + (size_t)i * 4);
            snap.extra.push_back(std::move(e));
        }
    }
    {
        static const char* kBoostNames[6] = { "永久加成: 伤害", "永久加成: 射速", "永久加成: 换弹", "永久加成: 移速", "永久加成: 生命上限", "永久加成: 爆头伤害" };
        static const char* kBoostIds[6]   = { "boost_damage", "boost_firerate", "boost_reload", "boost_move", "boost_maxhp", "boost_headshot" };
        void* arr = nullptr; if (fBxwg) g_api.field_static_get_value(fBxwg, &arr);
        int arrLen = (arr && !IsBadReadPtr(arr, 0x20)) ? (int)g_api.array_length((Il2CppObject*)arr) : 0;
        for (int i = 0; i < 6; ++i) {
            CardEntry e;
            e.id = kBoostIds[i]; e.title = kBoostNames[i];
            e.desc = "永久属性提升 (bve.BoostStat)";
            e.rarity = 1; e.maxStacks = 0; e.exKind = EX_BOOST; e.exVal = i;
            if (i < arrLen) e.stacks = Rd<int>(arr, 0x20 + (size_t)i * 4);
            snap.extra.push_back(std::move(e));
        }
    }
    if (G.cOpticsCat && G.mOpticEquip) {
        static FieldInfo* fBkhd = nullptr;
        if (!fBkhd) fBkhd = g_api.class_get_field_from_name(G.cOpticsCat, "bkhz");
        void* arr = nullptr; if (fBkhd) g_api.field_static_get_value(fBkhd, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            if (len > 32) len = 32;
            for (int i = 0; i < len; ++i) {
                void* o = Rd<void*>(arr, 0x20 + (size_t)i * 8);
                if (!o || IsBadReadPtr(o, 0x30)) continue;
                CardEntry e;
                e.id = ReadIl2CppAscii(Rd<void*>(o, 0x10), 64);
                if (e.id.empty()) continue;
                e.title = "[瞄具] " + ReadIl2CppAscii(Rd<void*>(o, 0x18), 64);
                e.desc = "直接为当前武器装配该光学瞄具 (" + ReadIl2CppAscii(Rd<void*>(o, 0x20), 64) + ")";
                e.rarity = 2; e.maxStacks = 0; e.exKind = EX_OPTIC; e.exVal = i;
                snap.extra.push_back(std::move(e));
            }
        }
    }

    if (TryEnterCriticalSection(&g_cardCs)) {
        g_cardSnap = std::move(snap);
        LeaveCriticalSection(&g_cardCs);
    }
}

static bool CopyCardSnapshot(CardSnapshot* out) {
    if (!out || !g_cardCsInit) return false;
    EnterCriticalSection(&g_cardCs);
    *out = g_cardSnap;
    LeaveCriticalSection(&g_cardCs);
    return true;
}

static void RefreshGunSnapshotOnMainThread() {
    if (!g_running || !g_gunCsInit) return;
    static DWORD lastMs = 0;
    DWORD now = GetTickCount();
    bool dirty = (InterlockedExchange(&g_gunSnapDirty, 0) != 0);
    if (!dirty && now - lastMs < 1500) return;
    lastMs = now;

    GunSnapshot snap;
    void* fh = g_liveFh;
    if ((!fh || !UnityAlive(fh)) && G.mFhDya) {
        Il2CppObject* e = nullptr;
        Il2CppObject* r = InvokeObj(G.mFhDya, nullptr, nullptr, &e);
        if (!e && r && UnityAlive(r)) { fh = r; g_liveFh = r; }
    }
    snap.inMatch = (fh && UnityAlive(fh) && !IsBadReadPtr(fh, 0x60));

    void* bllx = nullptr;
    const MethodInfo* mHasKey = nullptr;
    if (G.fZkMap) {
        g_api.field_static_get_value(G.fZkMap, &bllx);
        if (bllx && !IsBadReadPtr(bllx, 0x20)) {
            Il2CppClass* dk = g_api.object_get_class((Il2CppObject*)bllx);
            if (dk) mHasKey = FindMethod(dk, "ContainsKey", 1);
        }
    }

    std::set<std::string> seenModIds;
    if (snap.inMatch) {
        void* lst = Rd<void*>(fh, 0x38); // xl.guns : List<xx>
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                for (int i = 0; i < sz; ++i) {
                    void* xx = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (!xx || IsBadReadPtr(xx, 0x40)) continue;
                    GunEntry ge;
                    ge.xlIndex = i;
                    ge.name = ReadIl2CppAscii(Rd<void*>(xx, 0x20), 96);
                    if (ge.name.empty()) ge.name = "(unnamed)";
                    ge.gunClass = Rd<int>(xx, 0x28);
                    ge.family = ReadIl2CppAscii(Rd<void*>(xx, 0x30), 64);
                    bool isMod = false;
                    if (bllx && mHasKey) {
                        void* av[1] = { xx }; Il2CppObject* e = nullptr;
                        Il2CppObject* r = InvokeObj(mHasKey, bllx, av, &e);
                        if (!e && r) isMod = (*(unsigned char*)((char*)r + 0x10) != 0);
                    }
                    bool isWonder = false;
                    if (!isMod && UnityAlive(xx) && G.mWonderKbp && g_api.string_new) {
                        std::string goName;
                        if (G.mGetGameObject && G.mObjGetName) {
                            Il2CppObject* go = InvokeObj(G.mGetGameObject, xx, nullptr, nullptr);
                            if (go && UnityAlive(go)) {
                                Il2CppObject* gn = InvokeObj(G.mObjGetName, go, nullptr, nullptr);
                                if (gn) goName = ReadIl2CppAscii(gn, 96);
                            }
                        }
                        if (goName.empty() && G.mObjGetName) {
                            Il2CppObject* gn = InvokeObj(G.mObjGetName, xx, nullptr, nullptr);
                            if (gn) goName = ReadIl2CppAscii(gn, 96);
                        }
                        auto checkWonder = [&](const std::string& nm) -> bool {
                            if (nm.empty()) return false;
                            Il2CppString* sn = g_api.string_new(nm.c_str());
                            if (!sn) return false;
                            void* av[1] = { sn }; Il2CppObject* e = nullptr;
                            Il2CppObject* r = InvokeObj(G.mWonderKbp, nullptr, av, &e);
                            return (!e && r && UnityAlive(r));
                        };
                        isWonder = checkWonder(goName) || checkWonder(ge.name);
                        if (isWonder && G.mWonderTitle && !goName.empty()) {
                            Il2CppString* sn = g_api.string_new(goName.c_str());
                            if (sn) {
                                void* av[1] = { sn }; Il2CppObject* e = nullptr;
                                Il2CppObject* tr = InvokeObj(G.mWonderTitle, nullptr, av, &e);
                                if (!e && tr) {
                                    std::string wt = ReadIl2CppAscii(tr, 96);
                                    if (!wt.empty()) ge.name = wt;
                                }
                            }
                        }
                    }
                    ge.isMod = isMod;
                    ge.isWonder = isWonder;
                    if (isWonder) { ge.family = "Wonder"; snap.wonder.push_back(std::move(ge)); }
                    else if (isMod) snap.modded.push_back(std::move(ge));
                    else            snap.vanilla.push_back(std::move(ge));
                }
            }
        }
        // Fallback: if WonderWeapons weren't mounted into xm.guns yet, call WonderWeapons.kbq(fh) once per fh
        static void* s_wonderMountedFh = nullptr;
        if (snap.wonder.empty() && G.mWonderKbq && fh != s_wonderMountedFh) {
            s_wonderMountedFh = fh;
            void* av[1] = { fh }; Il2CppObject* e = nullptr;
            InvokeObj(G.mWonderKbq, nullptr, av, &e);
            if (!e) InterlockedExchange(&g_gunSnapDirty, 1);
        }
    }

    auto collectCustomList = [&](void* lst) {
        if (!lst || IsBadReadPtr(lst, 0x20)) return;
        void* items = Rd<void*>(lst, 0x10);
        int sz = Rd<int>(lst, 0x18);
        if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return;
        int cap = (int)g_api.array_length((Il2CppObject*)items);
        if (sz > cap) sz = cap;
        for (int i = 0; i < sz; ++i) {
            void* cg = Rd<void*>(items, 0x20 + (size_t)i * 8);
            if (!cg || IsBadReadPtr(cg, 0xF0)) continue;
            std::string id = ReadIl2CppAscii(Rd<void*>(cg, 0x18), 80);
            std::string nm = ReadIl2CppAscii(Rd<void*>(cg, 0x20), 96);
            if (nm.empty()) nm = id.empty() ? "(mod gun)" : id;
            if (!id.empty() && seenModIds.count(id)) continue;
            bool merged = false;
            for (auto& existing : snap.modded) {
                if (existing.name == nm || (!id.empty() && existing.id == id)) {
                    existing.id = id;
                    existing.rpm = Rd<int>(cg, 0xD8);
                    existing.magSize = Rd<int>(cg, 0xDC);
                    existing.dmg = Rd<float>(cg, 0xE4);
                    merged = true;
                    break;
                }
            }
            if (!id.empty()) seenModIds.insert(id);
            if (merged) continue;
            GunEntry ge;
            ge.isMod = true;
            ge.xlIndex = -1;
            ge.id = id;
            ge.name = nm;
            ge.family = "Mod";
            ge.gunClass = Rd<int>(cg, 0xD0);
            ge.rpm = Rd<int>(cg, 0xD8);
            ge.magSize = Rd<int>(cg, 0xDC);
            ge.dmg = Rd<float>(cg, 0xE4);
            snap.modded.push_back(std::move(ge));
        }
    };

    if (G.mYtAll) {
        Il2CppObject* e = nullptr;
        Il2CppObject* r = InvokeObj(G.mYtAll, nullptr, nullptr, &e);
        if (!e && r) collectCustomList(r);
    }
    if (G.fModSyncGuns) {
        void* msLst = nullptr;
        g_api.field_static_get_value(G.fModSyncGuns, &msLst);
        if (msLst) collectCustomList(msLst);
    }

    EnterCriticalSection(&g_gunCs);
    g_gunSnap = std::move(snap);
    LeaveCriticalSection(&g_gunCs);
}

static void SyncBlzFreezeOnMainThread() {
    if ((!g_running && !g_mtSpeedSync) || !G.waves || !UnityAlive(G.waves)) return;
    bool freezeNow = g_running && (C.freezeZombies || C.freezeLockHard);
    bool sync = (InterlockedExchange(&g_mtSpeedSync, 0) != 0);
    if (!freezeNow && !sync) return;

    void* blz = Rd<void*>(G.waves, OFF_W_BLZ);
    if (!blz || IsBadReadPtr(blz, 0x800)) return;
    if (blz != g_lastBlz) {
        g_lastBlz = blz;
        memset(g_blzBaseSpeed, 0, sizeof(g_blzBaseSpeed));
    }
    unsigned char busy = Rd<unsigned char>(blz, 0x7C8);
    if (busy != 0) {
        if (sync) InterlockedExchange(&g_mtSpeedSync, 1);
        static int busyCnt = 0;
        if (busyCnt++ < 3) L("blz sync deferred: bqse=%d", (int)busy);
        return;
    }
    void* zsBuf = Rd<void*>(blz, 0x648);
    int zsLen = Rd<int>(blz, 0x650);
    void* activeArr = Rd<void*>(blz, 0x6D8);
    if (!zsBuf || !activeArr || IsBadReadPtr(activeArr, 0x20)) return;
    int arrLen = (int)g_api.array_length((Il2CppObject*)activeArr);
    if (zsLen > 640) zsLen = 640;
    if (zsLen > arrLen) zsLen = arrLen;
    if (zsLen <= 0 || IsBadReadPtr(zsBuf, (size_t)zsLen * 0xA4)) return;

    float mul = std::max(0.01f, C.zombieSpeedMul);
    float fallback = (S.wWalk > 0.05f ? S.wWalk : 1.70f);
    int touched = 0;
    for (int i = 0; i < zsLen; ++i) {
        if (((unsigned char*)activeArr)[0x20 + i] == 0) {
            g_blzBaseSpeed[i] = 0.f;
            continue;
        }
        char* zs = (char*)zsBuf + (size_t)i * 0xA4;
        float curSpd = 0.f; memcpy(&curSpd, zs + 0x30, 4);
        if (g_blzBaseSpeed[i] <= 0.05f && curSpd > 0.05f && curSpd < 100.f) g_blzBaseSpeed[i] = curSpd;
        if (freezeNow) {
            unsigned char fz = 1; float zf = 0.f;
            memcpy(zs + 0x99, &fz, 1);
            memcpy(zs + 0x30, &zf, 4);
            memcpy(zs + 0x10, &zf, 4);
            memcpy(zs + 0x14, &zf, 4);
            ++touched;
        } else {
            unsigned char fz = 0;
            float base = (g_blzBaseSpeed[i] > 0.05f) ? g_blzBaseSpeed[i] : fallback;
            float want = base * mul;
            memcpy(zs + 0x99, &fz, 1);
            memcpy(zs + 0x30, &want, 4);
            ++touched;
        }
    }
    if (sync) {
        L("blz sync [MT]: freeze=%d slots=%d mul=%.2f (bqse=0)", freezeNow ? 1 : 0, touched, mul);
    }
}

static bool IsCompActiveInHierarchy(void* comp);
static bool GetCompPos(void* comp, V3* out);
static std::wstring Widen(const std::string& s);

static void* ResolvePlayerBzOnMainThread() {
    if (G.bz && UnityAlive(G.bz) && !IsBadReadPtr(G.bz, 0x110) && IsCompActiveInHierarchy(G.bz)) {
        return (void*)G.bz;
    }
    void* found = nullptr;
    if (G.fDownedInst) {
        void* bsm = nullptr;
        g_api.field_static_get_value(G.fDownedInst, &bsm);
        if (bsm && UnityAlive(bsm) && !IsBadReadPtr(bsm, 0x40)) {
            void* p = Rd<void*>(bsm, 0x28);
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) found = p;
        }
    }
    if (!found && G.fPlayerSafetyInst) {
        void* ps = nullptr;
        g_api.field_static_get_value(G.fPlayerSafetyInst, &ps);
        if (ps && UnityAlive(ps) && !IsBadReadPtr(ps, 0x30)) {
            void* p = Rd<void*>(ps, 0x20);
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) found = p;
        }
    }
    if (!found && G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, 0x220)) {
        void* p = Rd<void*>(G.waves, OFF_W_BZ);
        if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) found = p;
    }
    if (!found && G.fKccMotors) {
        void* lst = nullptr;
        g_api.field_static_get_value(G.fKccMotors, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                for (int i = 0; i < sz && i < 8; ++i) {
                    void* m = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (!m || !UnityAlive(m) || IsBadReadPtr(m, 0x1D0)) continue;
                    void* p = Rd<void*>(m, 0x1C0);
                    if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) { found = p; break; }
                }
            }
        }
    }
    if (found) {
        if ((void*)G.bz != found) {
            G.bz = (Il2CppObject*)found;
            if (!S.haveBz && !C.fly) {
                S.bzGravity = Rd<V3>(found, OFF_BZ_GRAVITY);
                S.haveBz = true;
            }
            L("player bz [MT] -> %p motor=%p", found, Rd<void*>(found, OFF_BZ_MOTOR));
        }
    }
    return found;
}

static void RunMtQueueOneTick() {
    if (!g_mtCsInit) return;
    if (!TryEnterCriticalSection(&g_mtCs)) return;
    int killed = 0, toggled = 0;
    while (!g_mtQueue.empty()) {
        MtJob job = g_mtQueue.front();
        if (job.kind == MT_SET_ENABLED) {
            if (toggled >= 32) break;
            g_mtQueue.erase(g_mtQueue.begin());
            ++toggled;
            if (job.ptr && UnityAlive(job.ptr) && G.mSetEnabled) {
                unsigned char on = (job.ival != 0) ? 1 : 0;
                void* a[1] = { &on };
                InvokeVoid(G.mSetEnabled, job.ptr, a);
            }
            continue;
        }
        if (!g_running) { g_mtQueue.clear(); break; }
        if (job.kind == MT_KILL_ZOMBIE) {
            if (killed >= 8) break;
            g_mtQueue.erase(g_mtQueue.begin());
            ++killed;
            if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x90) && Rd<unsigned char>(job.ptr, OFF_ZOMBIE_DEAD) == 0 && G.mZombieDie) {
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mZombieDie, job.ptr, nullptr, &exc);
            }
            continue;
        }
        // Only run 1 card/reroll/extra job per main-thread frame with pacing guard
        if (killed > 0 || toggled > 0) break;
        if (job.kind == MT_GIVE_CARD || job.kind == MT_PICK_DRAFT || job.kind == MT_GIVE_EXTRA_CARD) {
            DWORD nowMs = GetTickCount();
            if (nowMs - g_lastMtCardMs < 60) break; // keep Unity UI / bva / Scoreboard rebuilds smooth & crash-free
            g_lastMtCardMs = nowMs;
        }
        g_mtQueue.erase(g_mtQueue.begin());
        if (job.kind == MT_GIVE_CARD) {
            void* rogue = g_liveRogue;
            if (!rogue || !UnityAlive(rogue)) {
                L("card give [MT]: skipped '%s' (no active match)", job.str.c_str());
                break;
            }
            if (!G.cPool || !G.mCardGive || !g_api.string_new) break;
            Il2CppString* sid = g_api.string_new(job.str.c_str());
            if (!sid) break;

            // Look up official bvb card object via bve.ush(id)
            void* card = nullptr;
            if (G.mCardFind) {
                void* fa[1] = { sid };
                Il2CppObject* fexc = nullptr;
                card = InvokeObj(G.mCardFind, nullptr, fa, &fexc);
                if (fexc) card = nullptr;
            }
            if (!card || IsBadReadPtr(card, 0x50)) {
                L("card give [MT]: '%s' not found in bve pool, skipped", job.str.c_str());
                break;
            }

            int maxS = Rd<int>(card, 0x2C);
            int curS = QueryCardStacksMT(job.str);
            if (maxS > 0 && curS >= maxS) {
                L("card give [MT]: '%s' already at cap (%d/%d), skipped", job.str.c_str(), curS, maxS);
                InterlockedExchange(&g_cardSnapDirty, 1);
                break;
            }
            if (maxS == 0 && curS >= 99) {
                L("card give [MT]: '%s' reached safety cap (%d/99), skipped", job.str.c_str(), curS);
                break;
            }

            // Auto-grant prerequisite first on its own tick so only 1 bve.uuv runs per frame
            std::string preId = ReadIl2CppAscii(Rd<void*>(card, 0x38), 96);
            if (!preId.empty() && QueryCardStacksMT(preId) <= 0) {
                SetStB(G.cPool, "bxxb", 0);
                Il2CppString* spre = g_api.string_new(preId.c_str());
                if (spre) {
                    void* pa[1] = { spre };
                    Il2CppObject* pexc = nullptr;
                    InvokeObj(G.mCardGive, nullptr, pa, &pexc);
                    int preAfter = QueryCardStacksMT(preId);
                    L("card give [MT]: auto-prereq '%s' -> stacks=%d exc=%p (re-queuing '%s')",
                      preId.c_str(), preAfter, (void*)pexc, job.str.c_str());
                    if (!pexc && preAfter > 0) {
                        g_mtQueue.insert(g_mtQueue.begin(), job);
                    }
                    InterlockedExchange(&g_cardSnapDirty, 1);
                }
                break;
            }

            // Multi-element unlock: clear single-element lock AND register element in bve.bxrt via bve.uuo
            unsigned char elem = Rd<unsigned char>(card, 0x40);
            SetStB(G.cPool, "bxxb", 0);
            if (elem != 0 && G.mCardUnlockElem) {
                unsigned char el = elem;
                void* ea[1] = { &el };
                Il2CppObject* eexc = nullptr;
                InvokeObj(G.mCardUnlockElem, nullptr, ea, &eexc);
            }

            void* argv[1] = { sid };
            Il2CppObject* exc = nullptr;
            InvokeObj(G.mCardGive, nullptr, argv, &exc);
            int afterS = QueryCardStacksMT(job.str);
            int ownedUnique = 0;
            {
                static FieldInfo* fRu = nullptr;
                if (!fRu && G.cPool) fRu = g_api.class_get_field_from_name(G.cPool, "bxsu");
                void* ru = nullptr; if (fRu) g_api.field_static_get_value(fRu, &ru);
                if (ru && !IsBadReadPtr(ru, 0x20)) ownedUnique = Rd<int>(ru, 0x18);
            }
            L("card give [MT]: bve.uuv('%s') stacks %d -> %d (max=%d elem=%d ownedUnique=%d exc=%p)",
              job.str.c_str(), curS, afterS, maxS, (int)elem, ownedUnique, (void*)exc);
            InterlockedExchange(&g_cardSnapDirty, 1);
        } else if (job.kind == MT_PICK_DRAFT) {
            void* inst = (job.ptr && UnityAlive(job.ptr)) ? job.ptr : g_liveRogue;
            if (inst && UnityAlive(inst) && !IsBadReadPtr(inst, 0xC0) && G.mRoguePick) {
                int before = RogueOffers(inst);
                if (before > 0) {
                    int idx = job.ival >= 0 ? job.ival : 0;
                    if (idx >= before) idx = 0;
                    void* argv[1] = { &idx };
                    Il2CppObject* exc = nullptr;
                    InvokeObj(G.mRoguePick, inst, argv, &exc);
                    int after = RogueOffers(inst);
                    L("draft pick [MT]: uqd(%d) offers %d -> %d exc=%p", idx, before, after, (void*)exc);
                    InterlockedExchange(&g_cardSnapDirty, 1);
                }
            }
        } else if (job.kind == MT_GIVE_EXTRA_CARD) {
            void* rogue = g_liveRogue;
            if (!rogue || !UnityAlive(rogue)) {
                L("extra card [MT]: skipped '%s' (no active match)", job.str.c_str());
                break;
            }
            ExtraCardKind kind = (ExtraCardKind)job.ival;
            int val = job.ival2;
            Il2CppObject* exc = nullptr;
            if (kind == EX_WPN_UPG && G.mWpnUpgApply && g_api.string_new) {
                Il2CppString* sid = g_api.string_new(job.str.c_str());
                unsigned char freeFlag = 1;
                void* a2[2] = { sid, &freeFlag };
                Il2CppObject* r = sid ? InvokeObj(G.mWpnUpgApply, nullptr, a2, &exc) : nullptr;
                int ok = (!exc && r) ? (int)*(unsigned char*)((char*)r + 0x10) : 0;
                L("extra card [MT]: brz.ssz('%s', free=1) -> ok=%d exc=%p", job.str.c_str(), ok, (void*)exc);
            } else if (kind == EX_MELEE_UPG && G.mMeleeUpgApply && g_api.string_new) {
                Il2CppString* sid = g_api.string_new(job.str.c_str());
                unsigned char freeFlag = 1;
                void* a2[2] = { sid, &freeFlag };
                Il2CppObject* r = sid ? InvokeObj(G.mMeleeUpgApply, nullptr, a2, &exc) : nullptr;
                int ok = (!exc && r) ? (int)*(unsigned char*)((char*)r + 0x10) : 0;
                L("extra card [MT]: bsd.suk('%s', free=1) -> ok=%d exc=%p", job.str.c_str(), ok, (void*)exc);
            } else if (kind == EX_PERK_MACHINE && G.mPerkGive) {
                bool has = false;
                if (G.mPerkHas) {
                    int idx = val; void* a1[1] = { &idx };
                    Il2CppObject* rh = InvokeObj(G.mPerkHas, nullptr, a1, &exc);
                    if (!exc && rh) has = (*(unsigned char*)((char*)rh + 0x10) != 0);
                }
                if (!has) {
                    int idx = val; void* a1[1] = { &idx }; exc = nullptr;
                    InvokeObj(G.mPerkGive, nullptr, a1, &exc);
                    L("extra card [MT]: btd.tgm(%d) exc=%p", val, (void*)exc);
                } else {
                    L("extra card [MT]: btd perk %d already owned, skipped", val);
                }
            } else if (kind == EX_CANDY && G.mCardAddCandy) {
                unsigned char st = (unsigned char)val; void* a1[1] = { &st };
                InvokeObj(G.mCardAddCandy, nullptr, a1, &exc);
                L("extra card [MT]: bve.uuy(CandyStat=%d) exc=%p", val, (void*)exc);
            } else if (kind == EX_BOOST && G.mCardAddBoost) {
                unsigned char st = (unsigned char)val; void* a1[1] = { &st };
                InvokeObj(G.mCardAddBoost, nullptr, a1, &exc);
                L("extra card [MT]: bve.uvc(BoostStat=%d) exc=%p", val, (void*)exc);
            } else if (kind == EX_OPTIC && G.cPlayerOptic && G.mOpticEquip && g_api.string_new) {
                static FieldInfo* fOptInst = nullptr;
                if (!fOptInst) fOptInst = g_api.class_get_field_from_name(G.cPlayerOptic, "<bkkr>k__BackingField");
                void* po = nullptr; if (fOptInst) g_api.field_static_get_value(fOptInst, &po);
                if (po && UnityAlive(po)) {
                    Il2CppString* sid = g_api.string_new(job.str.c_str());
                    unsigned char ann = 1, drop = 0;
                    void* a3[3] = { sid, &ann, &drop };
                    if (sid) InvokeObj(G.mOpticEquip, po, a3, &exc);
                    L("extra card [MT]: PlayerOptic.Equip('%s') exc=%p", job.str.c_str(), (void*)exc);
                } else {
                    L("extra card [MT]: PlayerOptic instance unavailable for '%s'", job.str.c_str());
                }
            }
            InterlockedExchange(&g_cardSnapDirty, 1);
        } else if (job.kind == MT_REROLL_DRAFT) {
            void* inst = (job.ptr && UnityAlive(job.ptr)) ? job.ptr : g_liveRogue;
            if (inst && UnityAlive(inst) && !IsBadReadPtr(inst, 0xC0) && G.mRogueRoll) {
                int cnt = job.ival > 0 ? job.ival : 3;
                void* argv[1] = { &cnt };
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mRogueRoll, inst, argv, &exc);
                L("draft reroll [MT]: upz(%d) exc=%p offers=%d", cnt, (void*)exc, RogueOffers(inst));
                InterlockedExchange(&g_cardSnapDirty, 1);
            }
        } else if (job.kind == MT_REFRESH_SCORE) {
            if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x68) && G.mScoreSet) {
                int pts = job.ival, earned = job.ival2;
                void* argv[2] = { &pts, &earned };
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mScoreSet, job.ptr, argv, &exc);
                L("score refresh [MT]: nqb(%d, %d) exc=%p", pts, earned, (void*)exc);
            }
        } else if (job.kind == MT_JUMP_ROUND) {
            if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x220)) {
                int wantR = std::max(1, std::min(200, job.ival));
                int cycles = 0, realR = wantR;
                if (wantR > 25) {
                    cycles = (wantR - 1) / 25;
                    realR = (wantR - 1) % 25 + 1;
                    if (!C.loopMode) C.loopMode = true;
                }
                Il2CppObject* excKill = nullptr;
                if (G.mWaveKillAll) InvokeObj(G.mWaveKillAll, job.ptr, nullptr, &excKill);
                InterlockedExchange(&g_loopCycles, cycles);
                g_loopLastAppliedRound = -1;
                Il2CppObject* excBeg = nullptr;
                if (G.mWaveBeginRound) {
                    void* argv[1] = { &realR };
                    InvokeObj(G.mWaveBeginRound, job.ptr, argv, &excBeg);
                }
                L("jump [MT]: BeginRound(%d) want=%d cycles=%d killExc=%p exc=%p -> curR=%d total=%d",
                  realR, wantR, cycles, (void*)excKill, (void*)excBeg,
                  Rd<int>(job.ptr, OFF_W_CURROUND), Rd<int>(job.ptr, OFF_W_TOTAL_Z));
            }
        } else if (job.kind == MT_OPEN_DOORS) {
            if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x110) && G.mGateOpen) {
                if (Rd<unsigned char>(job.ptr, 0xE8) == 0) {
                    Il2CppObject* exc = nullptr;
                    InvokeObj(G.mGateOpen, job.ptr, nullptr, &exc);
                    L("door open [MT]: gate=%p exc=%p", job.ptr, (void*)exc);
                }
            }
        } else if (job.kind == MT_GIVE_GUN) {
            if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x168)) {
                bool ok = false;
                Il2CppObject* exc = nullptr;
                std::string keyName = job.str;
                if (job.ival >= 0 && G.mObjGetName) {
                    void* lst = Rd<void*>(job.ptr, 0x38);
                    if (lst && !IsBadReadPtr(lst, 0x20)) {
                        void* items = Rd<void*>(lst, 0x10);
                        int sz = Rd<int>(lst, 0x18);
                        if (items && job.ival < sz) {
                            void* xx = Rd<void*>(items, 0x20 + (size_t)job.ival * 8);
                            if (xx && UnityAlive(xx)) {
                                Il2CppObject* eN = nullptr;
                                Il2CppObject* rN = InvokeObj(G.mObjGetName, xx, nullptr, &eN);
                                if (!eN && rN) {
                                    std::string on = ReadIl2CppAscii(rN, 96);
                                    if (!on.empty()) keyName = on;
                                }
                            }
                        }
                    }
                }
                if (!keyName.empty() && g_api.string_new) {
                    Il2CppString* sname = g_api.string_new(keyName.c_str());
                    if (sname) {
                        if (G.mGunGiveDzg) {
                            unsigned char flag = 0;
                            void* argv[2] = { sname, &flag };
                            Il2CppObject* r = InvokeObj(G.mGunGiveDzg, job.ptr, argv, &exc);
                            if (!exc && r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
                        }
                        if (!ok && G.mGunGiveDza) {
                            exc = nullptr;
                            void* argv[1] = { sname };
                            Il2CppObject* r = InvokeObj(G.mGunGiveDza, job.ptr, argv, &exc);
                            if (!exc && r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
                        }
                    }
                }
                if (!ok && G.mGunGiveDzv && job.ival >= 0) {
                    exc = nullptr;
                    int idx = job.ival;
                    unsigned char flag = 0;
                    void* argv[2] = { &idx, &flag };
                    InvokeObj(G.mGunGiveDzv, job.ptr, argv, &exc);
                    ok = (exc == nullptr);
                }
                L("gun give [MT]: '%s' key='%s' idx=%d -> ok=%d exc=%p", job.str.c_str(), keyName.c_str(), job.ival, ok ? 1 : 0, (void*)exc);
            }
        } else if (job.kind == MT_GIVE_MOD_GUN) {
            void* fh = (job.ptr && UnityAlive(job.ptr)) ? job.ptr : g_liveFh;
            if (fh && UnityAlive(fh) && !IsBadReadPtr(fh, 0x168)) {
                Il2CppObject *excMount = nullptr, *excEquip = nullptr;
                void* mountedXx = nullptr;
                std::string dispName, objName;
                if (job.ival >= 0) {
                    void* lst = Rd<void*>(fh, 0x38);
                    if (lst && !IsBadReadPtr(lst, 0x20)) {
                        void* items = Rd<void*>(lst, 0x10);
                        int sz = Rd<int>(lst, 0x18);
                        if (items && job.ival < sz) {
                            mountedXx = Rd<void*>(items, 0x20 + (size_t)job.ival * 8);
                            if (mountedXx && !IsBadReadPtr(mountedXx, 0x40)) {
                                dispName = ReadIl2CppAscii(Rd<void*>(mountedXx, 0x20), 96);
                            }
                        }
                    }
                }
                if (!mountedXx && !job.str.empty() && G.mZkMount) {
                    void* cgObj = nullptr;
                    if (G.mYtGet && g_api.string_new) {
                        Il2CppString* sid = g_api.string_new(job.str.c_str());
                        if (sid) {
                            void* av[1] = { sid }; Il2CppObject* e1 = nullptr;
                            Il2CppObject* r1 = InvokeObj(G.mYtGet, nullptr, av, &e1);
                            if (!e1 && r1) cgObj = r1;
                        }
                    }
                    auto findInList = [&](void* lst) {
                        if (cgObj || !lst || IsBadReadPtr(lst, 0x20)) return;
                        void* items = Rd<void*>(lst, 0x10);
                        int sz = Rd<int>(lst, 0x18);
                        if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return;
                        int cap = (int)g_api.array_length((Il2CppObject*)items);
                        if (sz > cap) sz = cap;
                        for (int i = 0; i < sz; ++i) {
                            void* cg = Rd<void*>(items, 0x20 + (size_t)i * 8);
                            if (!cg || IsBadReadPtr(cg, 0x30)) continue;
                            if (ReadIl2CppAscii(Rd<void*>(cg, 0x18), 80) == job.str) { cgObj = cg; return; }
                        }
                    };
                    if (!cgObj && G.mYtAll) {
                        Il2CppObject* e2 = nullptr;
                        Il2CppObject* r2 = InvokeObj(G.mYtAll, nullptr, nullptr, &e2);
                        if (!e2 && r2) findInList(r2);
                    }
                    if (!cgObj && G.fModSyncGuns) {
                        void* ms = nullptr; g_api.field_static_get_value(G.fModSyncGuns, &ms);
                        if (ms) findInList(ms);
                    }
                    if (cgObj) {
                        unsigned char replaceFlag = 0;
                        void* av[3] = { fh, cgObj, &replaceFlag };
                        Il2CppObject* xxObj = InvokeObj(G.mZkMount, nullptr, av, &excMount);
                        if (!excMount && xxObj && !IsBadReadPtr(xxObj, 0x40)) {
                            mountedXx = xxObj;
                            dispName = ReadIl2CppAscii(Rd<void*>(xxObj, 0x20), 96);
                        }
                    }
                }
                if (mountedXx && UnityAlive(mountedXx) && G.mObjGetName) {
                    Il2CppObject* eN = nullptr;
                    Il2CppObject* rN = InvokeObj(G.mObjGetName, mountedXx, nullptr, &eN);
                    if (!eN && rN) objName = ReadIl2CppAscii(rN, 96);
                }
                std::string keyName = !objName.empty() ? objName : dispName;
                bool ok = false;
                if (!keyName.empty() && g_api.string_new) {
                    Il2CppString* sn = g_api.string_new(keyName.c_str());
                    if (sn && G.mGunGiveDzg) {
                        unsigned char flag = 0;
                        void* av[2] = { sn, &flag };
                        Il2CppObject* r = InvokeObj(G.mGunGiveDzg, fh, av, &excEquip);
                        if (!excEquip && r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
                    }
                    if (!ok && sn && G.mGunGiveDza) {
                        excEquip = nullptr;
                        void* av[1] = { sn };
                        Il2CppObject* r = InvokeObj(G.mGunGiveDza, fh, av, &excEquip);
                        if (!excEquip && r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
                    }
                }
                if (!ok && mountedXx && G.mGunGiveDzv) {
                    void* lst = Rd<void*>(fh, 0x38);
                    if (lst && !IsBadReadPtr(lst, 0x20)) {
                        void* items = Rd<void*>(lst, 0x10);
                        int sz = Rd<int>(lst, 0x18);
                        for (int i = 0; i < sz && items; ++i) {
                            if (Rd<void*>(items, 0x20 + (size_t)i * 8) == mountedXx) {
                                int idx = i; unsigned char flag = 0;
                                void* av[2] = { &idx, &flag };
                                excEquip = nullptr;
                                InvokeObj(G.mGunGiveDzv, fh, av, &excEquip);
                                ok = (excEquip == nullptr);
                                break;
                            }
                        }
                    }
                }
                InterlockedExchange(&g_gunSnapDirty, 1);
                L("mod gun give [MT]: id='%s' disp='%s' key='%s' xx=%p ok=%d exc=(%p,%p)",
                  job.str.c_str(), dispName.c_str(), keyName.c_str(), mountedXx, ok ? 1 : 0, (void*)excMount, (void*)excEquip);
            }
        } else if (job.kind == MT_REVIVE) {
            void* bvv = G.bvv;
            if (G.cBvv) {
                FieldInfo* f = FindField(G.cBvv, "<cbgj>k__BackingField");
                if (f) {
                    void* v = nullptr;
                    g_api.field_static_get_value(f, &v);
                    if (v && UnityAlive(v)) { bvv = v; G.bvv = (Il2CppObject*)v; }
                }
            }
            int lifeBefore = -1, lifeAfter = -1;
            if (G.mDownedState) {
                Il2CppObject* e = nullptr;
                Il2CppObject* r = InvokeObj(G.mDownedState, nullptr, nullptr, &e);
                if (!e && r) lifeBefore = (int)(*(unsigned char*)((char*)r + 0x10));
            }
            void* bskInst = nullptr;
            if (G.fDownedInst) g_api.field_static_get_value(G.fDownedInst, &bskInst);
            int deadBefore = (bvv && UnityAlive(bvv) && !IsBadReadPtr(bvv, 0x60)) ? (int)Rd<unsigned char>(bvv, OFF_BVV_DEAD) : -1;
            float hpBefore = (bvv && UnityAlive(bvv) && !IsBadReadPtr(bvv, 0x60)) ? Rd<float>(bvv, OFF_BVV_HP) : -1.f;
            Il2CppObject *excCdv = nullptr, *excBsk = nullptr;
            if (bvv && UnityAlive(bvv) && !IsBadReadPtr(bvv, 0x88)) {
                if (deadBefore != 0) {
                    if (G.mBvvReviveGrace) {
                        float grace = 2.5f;
                        void* argv[1] = { &grace };
                        InvokeObj(G.mBvvReviveGrace, bvv, argv, &excCdv);
                    } else if (G.mBvvRevive) {
                        InvokeObj(G.mBvvRevive, bvv, nullptr, &excCdv);
                    }
                } else if (G.mBvvHeal) {
                    float healAmt = 99999.f;
                    void* argv[1] = { &healAmt };
                    InvokeObj(G.mBvvHeal, bvv, argv, &excCdv);
                }
            }
            if (bskInst && UnityAlive(bskInst) && G.mDownedSet && lifeBefore > 0) {
                unsigned char upState = 0; // bsk.LifeState.Up
                void* argv[1] = { &upState };
                InvokeObj(G.mDownedSet, bskInst, argv, &excBsk);
            }
            if (G.mDownedState) {
                Il2CppObject* e = nullptr;
                Il2CppObject* r = InvokeObj(G.mDownedState, nullptr, nullptr, &e);
                if (!e && r) lifeAfter = (int)(*(unsigned char*)((char*)r + 0x10));
            }
            int deadAfter = (bvv && UnityAlive(bvv) && !IsBadReadPtr(bvv, 0x60)) ? (int)Rd<unsigned char>(bvv, OFF_BVV_DEAD) : -1;
            float hpAfter = (bvv && UnityAlive(bvv) && !IsBadReadPtr(bvv, 0x60)) ? Rd<float>(bvv, OFF_BVV_HP) : -1.f;
            L("revive [MT]: bvv=%p bsk=%p dead=%d->%d hp=%.1f->%.1f life=%d->%d exc=(%p,%p)",
              bvv, bskInst, deadBefore, deadAfter, hpBefore, hpAfter, lifeBefore, lifeAfter,
              (void*)excCdv, (void*)excBsk);
        } else if (job.kind == MT_POWER_ON) {
            int before = -1, after = -1;
            if (G.mPowerIsOn) {
                Il2CppObject* e = nullptr;
                Il2CppObject* r = InvokeObj(G.mPowerIsOn, nullptr, nullptr, &e);
                if (!e && r) before = (int)(*(unsigned char*)((char*)r + 0x10));
            }
            bool netSent = false;
            Il2CppObject *excNet = nullptr, *excPow = nullptr;
            if (G.mNetPowerOn) {
                Il2CppObject* r = InvokeObj(G.mNetPowerOn, nullptr, nullptr, &excNet);
                if (!excNet && r) netSent = (*(unsigned char*)((char*)r + 0x10) != 0);
            }
            if (!netSent && G.mPowerTurnOn) {
                InvokeObj(G.mPowerTurnOn, nullptr, nullptr, &excPow);
            }
            if (G.mPowerIsOn) {
                Il2CppObject* e = nullptr;
                Il2CppObject* r = InvokeObj(G.mPowerIsOn, nullptr, nullptr, &e);
                if (!e && r) after = (int)(*(unsigned char*)((char*)r + 0x10));
            }
            L("power [MT]: bnm.raf %d->%d netRpc=%d exc=(%p,%p)", before, after, netSent ? 1 : 0, (void*)excNet, (void*)excPow);
        } else if (job.kind == MT_REFILL_AMMO) {
            void* fh = g_liveFh;
            void* w = nullptr;
            if (fh && UnityAlive(fh) && !IsBadReadPtr(fh, 0x30)) w = Rd<void*>(fh, 0x20);
            if (!w || !UnityAlive(w)) w = g_activeGun;
            int mag0 = (w && UnityAlive(w) && !IsBadReadPtr(w, 0x180)) ? Rd<int>(w, 0x16C) : -1;
            int res0 = (w && UnityAlive(w) && !IsBadReadPtr(w, 0x180)) ? Rd<int>(w, 0x170) : -1;
            Il2CppObject* exc = nullptr;
            bool done = false;
            if (fh && UnityAlive(fh) && G.mFhRefill) {
                InvokeObj(G.mFhRefill, fh, nullptr, &exc);
                done = (exc == nullptr);
            }
            if (!done && w && UnityAlive(w) && !IsBadReadPtr(w, 0x180)) {
                int mCap = (int)g_activeMagCap, rCap = (int)g_activeResCap;
                if (G.mGunMaxMag) {
                    Il2CppObject* e1 = nullptr;
                    Il2CppObject* r1 = InvokeObj(G.mGunMaxMag, w, nullptr, &e1);
                    if (!e1 && r1) mCap = std::max(mCap, *(int*)((char*)r1 + 0x10));
                }
                if (G.mFhMaxRes) {
                    void* av[1] = { w }; Il2CppObject* e2 = nullptr;
                    Il2CppObject* r2 = InvokeObj(G.mFhMaxRes, nullptr, av, &e2);
                    if (!e2 && r2) rCap = std::max(rCap, *(int*)((char*)r2 + 0x10));
                }
                if (mCap > 0 && G.mGunSetAmmo) {
                    void* av[2] = { &mCap, &rCap };
                    InvokeObj(G.mGunSetAmmo, w, av, &exc);
                } else {
                    if (mCap > 0) Wr<int>(w, 0x16C, mCap);
                    if (rCap > 0) Wr<int>(w, 0x170, rCap);
                }
            }
            int mag1 = (w && UnityAlive(w) && !IsBadReadPtr(w, 0x180)) ? Rd<int>(w, 0x16C) : -1;
            int res1 = (w && UnityAlive(w) && !IsBadReadPtr(w, 0x180)) ? Rd<int>(w, 0x170) : -1;
            L("refill [MT]: fh=%p w=%p mag=%d->%d res=%d->%d exc=%p", fh, w, mag0, mag1, res0, res1, (void*)exc);
        } else if (job.kind == MT_SUMMON_ENEMY) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("summon [MT]: blocked by host anti-crash policy");
            } else if (G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, 0x220)) {
                int cat = job.ival;    // 0=normal, 1=elite/boss
                int kind = job.ival2;
                int count = std::max(1, std::min(cat == 0 ? 50 : 20, atoi(job.str.c_str())));
                int curR = std::max(1, Rd<int>(G.waves, OFF_W_CURROUND));
                V3 basePos = g_camPos;
                V3 fwd{ 0.f, 0.f, 1.f };
                if (G.camTr && UnityAlive(G.camTr)) {
                    V3 cp{};
                    if (GetV3(G.mGetPosition, G.camTr, &cp)) basePos = cp;
                    if (G.mTrGetFwd) {
                        V3 cf{};
                        if (GetV3(G.mTrGetFwd, G.camTr, &cf)) {
                            cf.y = 0.f;
                            float fl = sqrtf(cf.x * cf.x + cf.z * cf.z);
                            if (fl > 0.01f) { fwd.x = cf.x / fl; fwd.z = cf.z / fl; }
                        }
                    }
                }
                if (G.bz && UnityAlive(G.bz) && G.mGetTransform && G.mGetPosition) {
                    Il2CppObject* btr = InvokeObj(G.mGetTransform, G.bz, nullptr, nullptr);
                    V3 bp{};
                    if (btr && UnityAlive(btr) && GetV3(G.mGetPosition, btr, &bp)) basePos = bp;
                }
                V3 right{ fwd.z, 0.f, -fwd.x };
                float baseYaw = atan2f(fwd.x, fwd.z) * 57.2957795f + 180.f;
                int spawned = 0;
                Il2CppObject* lastExc = nullptr;
                InterlockedExchange(&g_inManualSummon, 1);
                if (cat == 0) {
                    void* bub = Rd<void*>(G.waves, OFF_W_BLZ);
                    float hp = 270.f;
                    if (G.mWaveHp) {
                        typedef float(__cdecl* FnOdm)(int, const MethodInfo*);
                        FnOdm fn = (FnOdm)(*(void**)G.mWaveHp);
                        if (fn) hp = fn(curR, G.mWaveHp);
                    }
                    if (hp < 10.f) hp = 270.f;
                    float spd = (kind == 1) ? 6.5f : ((kind == 2) ? 2.8f : 3.5f);
                    int role = (kind == 1) ? 1 : 0;
                    float scl = (kind == 2) ? 1.45f : 1.0f;
                    if (bub && !IsBadReadPtr(bub, 0x200) && G.mBubSpawn) {
                        for (int i = 0; i < count; ++i) {
                            float ang = ((count > 1) ? (((float)i / (float)(count - 1) - 0.5f) * 1.4f) : 0.f);
                            float dist = 5.0f + (float)(i % 4) * 1.1f;
                            V3 sp{
                                basePos.x + (fwd.x * cosf(ang) + right.x * sinf(ang)) * dist,
                                basePos.y + 0.1f,
                                basePos.z + (fwd.z * cosf(ang) + right.z * sinf(ang)) * dist
                            };
                            float hdg = baseYaw;
                            void* bar = nullptr;
                            float zhp = hp;
                            float zspd = spd;
                            unsigned char flg = 0;
                            unsigned char rising = 0;
                            float tear = 1.0f;
                            int zrole = role;
                            float zscl = scl;
                            void* av[10] = { &sp, &hdg, bar, &zhp, &zspd, &flg, &rising, &tear, &zrole, &zscl };
                            lastExc = nullptr;
                            Il2CppObject* r = InvokeObj(G.mBubSpawn, bub, av, &lastExc);
                            if (!lastExc && r && *(int*)((char*)r + 0x10) >= 0) ++spawned;
                        }
                    }
                } else {
                    for (int i = 0; i < count; ++i) {
                        float ang = ((count > 1) ? (((float)i / (float)(count - 1) - 0.5f) * 1.4f) : 0.f);
                        float dist = 6.0f + (float)(i % 3) * 1.6f;
                        V3 sp{
                            basePos.x + (fwd.x * cosf(ang) + right.x * sinf(ang)) * dist,
                            basePos.y + 0.15f,
                            basePos.z + (fwd.z * cosf(ang) + right.z * sinf(ang)) * dist
                        };
                        lastExc = nullptr;
                        if (kind >= 0 && kind <= 2 && G.mBwlSpawnY) {
                            unsigned char ek = (unsigned char)kind;
                            float yaw = baseYaw;
                            int rCopy = curR;
                            unsigned char rem = 0;
                            uint16_t nid = 0;
                            void* av[7] = { G.waves, &ek, &sp, &yaw, &rCopy, &rem, &nid };
                            Il2CppObject* r = InvokeObj(G.mBwlSpawnY, nullptr, av, &lastExc);
                            if (!lastExc && r) ++spawned;
                        } else if (kind == 3 && G.mBwlCourier) {
                            float yaw = baseYaw;
                            int rCopy = curR;
                            void* av[4] = { G.waves, &sp, &yaw, &rCopy };
                            Il2CppObject* r = InvokeObj(G.mBwlCourier, nullptr, av, &lastExc);
                            if (!lastExc && r) ++spawned;
                        } else if (kind == 4 && G.mBvlSpawn) {
                            V3 dir{ -fwd.x, 0.f, -fwd.z };
                            int rCopy = curR;
                            void* av[4] = { G.waves, &sp, &dir, &rCopy };
                            Il2CppObject* r = InvokeObj(G.mBvlSpawn, nullptr, av, &lastExc);
                            if (!lastExc && r) ++spawned;
                        }
                    }
                }
                InterlockedExchange(&g_inManualSummon, 0);
                L("summon [MT]: cat=%d kind=%d req=%d spawned=%d curR=%d exc=%p", cat, kind, count, spawned, curR, (void*)lastExc);
            }
        } else if (job.kind == MT_MP_TP_ALL || job.kind == MT_MP_FREEZE_ALL || job.kind == MT_MP_UNFREEZE_ALL || job.kind == MT_MP_KILL_ALL) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("mp [MT]: action=%d blocked by host anti-crash policy", (int)job.kind);
                break;
            }
            void* npAll = nullptr; void* npLocal = nullptr;
            if (G.fNetPlayerAll) g_api.field_static_get_value(G.fNetPlayerAll, &npAll);
            if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLocal);
            V3 myPos = g_camPos;
            void* bz = ResolvePlayerBzOnMainThread();
            if (bz) GetCompPos(bz, &myPos);
            if (job.kind == MT_MP_FREEZE_ALL) {
                InterlockedExchange(&g_mpFreezeAll, 1);
                QueueMpLobbyCmd("frz", 0, myPos, 1);
                SetMpToast(T(L"已下发全体冻结指令（对装有 MOD 的队友生效）", L"已下發全體凍結指令（對裝有 MOD 的隊友生效）", L"Sent Freeze All (applies to MOD teammates)"), 3500);
                L("mp [MT]: freeze all players ON");
            } else if (job.kind == MT_MP_UNFREEZE_ALL) {
                InterlockedExchange(&g_mpFreezeAll, 0);
                g_mpSingleFrozen.clear();
                QueueMpLobbyCmd("unfrz", 0, myPos, 0);
                SetMpToast(T(L"已解除全体玩家冻结", L"已解除全體玩家凍結", L"Unfroze all players"), 3000);
                L("mp [MT]: freeze all players OFF");
            } else if (job.kind == MT_MP_TP_ALL) {
                V3 fwd{ 0.f, 0.f, 1.f };
                if (G.camTr && UnityAlive(G.camTr) && G.mTrGetFwd) GetV3(G.mTrGetFwd, G.camTr, &fwd);
                fwd.y = 0.f; float fl = sqrtf(fwd.x * fwd.x + fwd.z * fwd.z);
                if (fl > 0.01f) { fwd.x /= fl; fwd.z /= fl; } else { fwd.x = 0.f; fwd.z = 1.f; }
                V3 dst{ myPos.x + fwd.x * 1.8f, myPos.y + 0.12f, myPos.z + fwd.z * 1.8f };
                QueueMpLobbyCmd("tp", 0, dst, 0);
                SetMpToast(T(L"已下发全体传送指令（原版客户端无传送RPC，仅装有 MOD 的队友生效）", L"已下發全體傳送指令（原版客戶端無傳送RPC，僅裝有 MOD 的隊友生效）", L"Sent TP All (applies to MOD teammates; vanilla has no warp RPC)"), 4000);
                L("mp [MT]: tp all -> (%.1f,%.1f,%.1f)", dst.x, dst.y, dst.z);
            } else if (job.kind == MT_MP_KILL_ALL) {
                int affected = 0;
                if (npAll && !IsBadReadPtr(npAll, 0x20)) {
                    void* items = Rd<void*>(npAll, 0x10);
                    int sz = Rd<int>(npAll, 0x18);
                    for (int i = 0; i < sz && items; ++i) {
                        void* np = Rd<void*>(items, 0x20 + (size_t)i * 8);
                        if (!np || np == npLocal || !UnityAlive(np)) continue;
                        if (g_mpIsHost) {
                            float dmg = 999999.f;
                            V3 dir{ 0.f, -1.f, 0.f };
                            if (G.mNpDamage) {
                                void* av[2] = { &dmg, &dir }; Il2CppObject* e = nullptr;
                                InvokeObj(G.mNpDamage, np, av, &e);
                            }
                            if (G.mNpDamage3) {
                                void* nullGo = nullptr;
                                void* av3[3] = { &dmg, &dir, &nullGo }; Il2CppObject* e = nullptr;
                                InvokeObj(G.mNpDamage3, np, av3, &e);
                            }
                        }
                        ++affected;
                    }
                }
                QueueMpLobbyCmd("kill", 0, myPos, 0);
                SetMpToast(g_mpIsHost
                    ? T(L"已对全体队友发送致命伤害 RPC", L"已對全體隊友發送致命傷害 RPC", L"Sent lethal damage RPC to all teammates")
                    : T(L"非房主已通过 MOD 通道下发击杀（原版队友需房主权限）", L"非房主已透過 MOD 通道下發擊殺（原版隊友需房主權限）", L"Sent MOD kill (Host required for vanilla teammates)"), 3500);
                L("mp [MT]: kill all host=%d affected=%d", (int)g_mpIsHost, affected);
            }
        } else if (job.kind == MT_SELF_PENALTY_DMG) {
            // Host is strictly immune; only deducts 20 HP from non-host who spammed greyed-out Host-Protection buttons
            if (!g_mpIsHost && (g_hostPolicyAntiCrash || g_hostPolicyAntiFly)) {
                RefreshPlayerBvv();
                if (G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x60)) {
                    float curHp = Rd<float>(G.bvv, OFF_BVV_HP);
                    float nextHp = std::max(0.f, curHp - 20.f);
                    Wr<float>(G.bvv, OFF_BVV_HP, nextHp);
                    if (nextHp <= 0.01f && !C.god && G.fNetPlayerLocal && G.mNpDamage) {
                        void* npLoc = nullptr;
                        g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
                        if (npLoc && UnityAlive(npLoc)) {
                            float dmg = 20.f; V3 dir{ 0.f, -1.f, 0.f };
                            void* av[2] = { &dmg, &dir }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mNpDamage, npLoc, av, &e);
                        }
                    }
                    L("anticrash penalty [MT]: deducted 20 HP (%.1f -> %.1f)", curHp, nextHp);
                }
            }
        } else if (job.kind == MT_MELEE_WEAPON) {
            if (G.mYeJuu) {
                int32_t kind = std::max(0, std::min(3, job.ival));
                void* av[1] = { &kind };
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mYeJuu, nullptr, av, &exc);
                L("melee weapon [MT]: ye.juu(%d) exc=%p", (int)kind, (void*)exc);
            }
        } else if (job.kind == MT_MELEE_ABILITY) {
            int32_t kind = std::max(0, std::min(3, job.ival));
            uint8_t ab   = (uint8_t)std::max(0, std::min(3, job.ival2));
            if (ab > 0) {
                if (G.fYeAbilitiesOn) { unsigned char on = 1; g_api.field_static_set_value(G.fYeAbilitiesOn, &on); }
                if (G.mBsfSvf) {
                    void* av[2] = { &kind, &ab };
                    Il2CppObject* exc = nullptr;
                    InvokeObj(G.mBsfSvf, nullptr, av, &exc);
                    L("melee ability [MT]: bsf.svf(%d, %u) exc=%p", (int)kind, (unsigned)ab, (void*)exc);
                }
            } else if (G.fBsfButn) {
                // bsf.svf ignores None(0); clear state+0x20 = 0 in bsf.butn Dictionary<MeleeKind, State>
                void* dict = nullptr;
                g_api.field_static_get_value(G.fBsfButn, &dict);
                if (dict && !IsBadReadPtr(dict, 0x28)) {
                    void* entries = Rd<void*>(dict, 0x18);
                    int cnt = Rd<int>(dict, 0x20);
                    if (entries && !IsBadReadPtr(entries, 0x20) && cnt > 0 && cnt <= 32) {
                        for (int i = 0; i < cnt; ++i) {
                            char* ent = (char*)entries + 0x20 + (size_t)i * 0x18;
                            if (IsBadReadPtr(ent, 0x18)) break;
                            int hc = 0; memcpy(&hc, ent + 0x00, 4);
                            if (hc < 0) continue;
                            int k = 0; memcpy(&k, ent + 0x08, 4);
                            void* st = nullptr; memcpy(&st, ent + 0x10, 8);
                            if (k == kind && st && !IsBadReadPtr(st, 0x28)) {
                                Wr<uint8_t>(st, 0x20, 0);
                                L("melee ability [MT]: cleared kind=%d to None", (int)kind);
                                break;
                            }
                        }
                    }
                }
                if (G.fBsfButo) {
                    void* act = nullptr;
                    g_api.field_static_get_value(G.fBsfButo, &act);
                    if (act && !IsBadReadPtr(act, 0x20)) {
                        Il2CppClass* ak = g_api.object_get_class((Il2CppObject*)act);
                        const MethodInfo* mInv = ak ? FindMethod(ak, "Invoke", 0) : nullptr;
                        if (mInv) { Il2CppObject* e = nullptr; InvokeObj(mInv, act, nullptr, &e); }
                    }
                }
            }
        } else if (job.kind == MT_BUFF_DROP) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("buff drop [MT]: blocked by host anti-crash");
            } else if (G.mBuvDrop) {
                uint8_t kind = (uint8_t)std::max(0, std::min(6, job.ival));
                V3 pos = g_camPos;
                V3 fwd{ 0.f, 0.f, 1.f };
                if (G.bz && UnityAlive(G.bz) && G.mGetTransform && G.mGetPosition) {
                    Il2CppObject* tr = InvokeObj(G.mGetTransform, G.bz, nullptr, nullptr);
                    V3 bp{}; if (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, &bp)) pos = bp;
                }
                if (G.camTr && UnityAlive(G.camTr) && G.mTrGetFwd) {
                    V3 cf{}; if (GetV3(G.mTrGetFwd, G.camTr, &cf)) {
                        cf.y = 0.f; float fl = sqrtf(cf.x * cf.x + cf.z * cf.z);
                        if (fl > 0.01f) { fwd.x = cf.x / fl; fwd.z = cf.z / fl; }
                    }
                }
                V3 dropPos{ pos.x + fwd.x * 1.8f, pos.y + 1.0f, pos.z + fwd.z * 1.8f };
                void* av[2] = { &kind, &dropPos };
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mBuvDrop, nullptr, av, &exc);
                L("buff drop [MT]: buv.Drop(%u, %.1f,%.1f,%.1f) exc=%p", (unsigned)kind, dropPos.x, dropPos.y, dropPos.z, (void*)exc);
            }
        } else if (job.kind == MT_BUFF_INSTANT) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("buff instant [MT]: blocked by host anti-crash");
            } else if (G.mPowerUpUkj) {
                uint8_t kind = (uint8_t)std::max(0, std::min(6, job.ival));
                uint8_t sub = 0;
                void* av[2] = { &kind, &sub };
                Il2CppObject* exc = nullptr;
                InvokeObj(G.mPowerUpUkj, nullptr, av, &exc);
                L("buff instant [MT]: PowerUpEffects.ukj(%u, 0) exc=%p", (unsigned)kind, (void*)exc);
            }
        } else if (job.kind == MT_BUFF_MAGNET) {
            if (G.fPowerUpMap) {
                V3 myPos = g_camPos;
                if (G.bz && UnityAlive(G.bz) && G.mGetTransform && G.mGetPosition) {
                    Il2CppObject* tr = InvokeObj(G.mGetTransform, G.bz, nullptr, nullptr);
                    V3 bp{}; if (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, &bp)) myPos = bp;
                }
                V3 dst{ myPos.x, myPos.y + 1.0f, myPos.z };
                void* dict = nullptr;
                g_api.field_static_get_value(G.fPowerUpMap, &dict);
                int moved = 0;
                if (dict && !IsBadReadPtr(dict, 0x28)) {
                    void* entries = Rd<void*>(dict, 0x18);
                    int cnt = Rd<int>(dict, 0x20);
                    if (entries && !IsBadReadPtr(entries, 0x20) && cnt > 0 && cnt <= 256) {
                        for (int i = 0; i < cnt; ++i) {
                            char* ent = (char*)entries + 0x20 + (size_t)i * 0x18;
                            if (IsBadReadPtr(ent, 0x18)) break;
                            int hc = 0; memcpy(&hc, ent + 0x00, 4);
                            if (hc < 0) continue;
                            void* drop = nullptr; memcpy(&drop, ent + 0x10, 8);
                            if (!drop || !UnityAlive(drop) || IsBadReadPtr(drop, 0x50)) continue;
                            if (Rd<uint8_t>(drop, 0x3C) != 0) continue; // already collected
                            Wr<V3>(drop, 0x40, dst); // but.bxfb -> player feet (but.Update auto-collects!)
                            ++moved;
                        }
                    }
                }
                L("buff magnet [MT]: pulled %d active ground power-ups", moved);
            }
        } else if (job.kind == MT_SAVE_BOOKMARK) {
            int slot = job.ival;
            if (slot >= 0 && slot < 3) {
                void* bz = ResolvePlayerBzOnMainThread();
                V3 cur{ g_camPos.x, g_camPos.y - 1.55f, g_camPos.z };
                bool gotBz = false;
                if (bz && GetCompPos(bz, &cur)) gotBz = true;
                else if (G.camTr && UnityAlive(G.camTr)) {
                    V3 cp{};
                    if (GetV3(G.mGetPosition, G.camTr, &cp)) cur = { cp.x, cp.y - 1.55f, cp.z };
                }
                if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
                g_bookmarks[slot].pos = cur;
                g_bookmarks[slot].valid = true;
                if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
                wchar_t tb[96];
                swprintf(tb, 96, T(L"已保存书签 %d (%.1f, %.1f, %.1f)", L"已保存書籤 %d (%.1f, %.1f, %.1f)", L"Saved Slot %d (%.1f, %.1f, %.1f)"),
                         slot + 1, cur.x, cur.y, cur.z);
                SetWorldToast(tb, 3500);
                L("bookmark %d [MT] saved (bz=%d): (%.1f, %.1f, %.1f)", slot + 1, gotBz ? 1 : 0, cur.x, cur.y, cur.z);
            }
        } else if (job.kind == MT_TELEPORT_POS) {
            if (!g_mpIsHost && g_hostPolicyAntiFly) {
                L("teleport [MT]: blocked by host anti-fly");
            } else {
                void* bz = ResolvePlayerBzOnMainThread();
                void* motor = (bz && UnityAlive(bz) && !IsBadReadPtr(bz, 0x110)) ? Rd<void*>(bz, OFF_BZ_MOTOR) : nullptr;
                if (!bz || !motor || !UnityAlive(motor) || IsBadReadPtr(motor, 0x240)) {
                    L("teleport [MT]: skipped (bz=%p motor=%p)", bz, motor);
                    SetWorldToast(T(L"传送失败：未检测到局内玩家角色", L"傳送失敗：未偵測到局內玩家角色", L"Teleport failed: player not in match"), 3500);
                } else {
                    if (!G.mMotorSetPos) {
                        Il2CppClass* mc = g_api.object_get_class((Il2CppObject*)motor);
                        if (mc) G.mMotorSetPos = FindMethod(mc, "crh", 2);
                    }
                    V3 dst = job.vec;
                    if (job.ival == 1) {
                        // World target: pick open side (+offDir vs -offDir) using Linecast so wall-facing machines never clip outside
                        V3 tPos = dst;
                        V3 offDir{ 0.f, 0.f, 0.f };
                        if (job.ptr && UnityAlive(job.ptr) && G.mGetTransform && G.mGetPosition) {
                            Il2CppObject* tr = InvokeObj(G.mGetTransform, job.ptr, nullptr, nullptr);
                            if (tr && UnityAlive(tr)) {
                                GetV3(G.mGetPosition, tr, &tPos);
                                if (G.mTrGetFwd) {
                                    V3 tf{};
                                    if (GetV3(G.mTrGetFwd, tr, &tf)) {
                                        tf.y = 0.f; float fl = sqrtf(tf.x * tf.x + tf.z * tf.z);
                                        if (fl > 0.01f) { offDir.x = tf.x / fl; offDir.z = tf.z / fl; }
                                    }
                                }
                            }
                        }
                        if (offDir.x == 0.f && offDir.z == 0.f) {
                            V3 toMe = V3Sub(g_camPos, tPos);
                            toMe.y = 0.f; float tl = sqrtf(toMe.x * toMe.x + toMe.z * toMe.z);
                            if (tl > 0.05f) { offDir.x = toMe.x / tl; offDir.z = toMe.z / tl; }
                            else { offDir.z = 1.f; }
                        }
                        V3 candA{ tPos.x + offDir.x * 1.25f, tPos.y + 0.15f, tPos.z + offDir.z * 1.25f };
                        V3 candB{ tPos.x - offDir.x * 1.25f, tPos.y + 0.15f, tPos.z - offDir.z * 1.25f };
                        dst = candA;
                        if (G.mLinecast2) {
                            V3 s0{ tPos.x, tPos.y + 1.0f, tPos.z };
                            V3 eA{ candA.x, candA.y + 1.0f, candA.z };
                            V3 eB{ candB.x, candB.y + 1.0f, candB.z };
                            void* avA[2] = { &s0, &eA }; Il2CppObject* exA = nullptr;
                            Il2CppObject* rA = InvokeObj(G.mLinecast2, nullptr, avA, &exA);
                            bool hitA = (!exA && rA && *(unsigned char*)((char*)rA + 0x10) != 0);
                            if (hitA) {
                                void* avB[2] = { &s0, &eB }; Il2CppObject* exB = nullptr;
                                Il2CppObject* rB = InvokeObj(G.mLinecast2, nullptr, avB, &exB);
                                bool hitB = (!exB && rB && *(unsigned char*)((char*)rB + 0x10) != 0);
                                if (!hitB) dst = candB;
                            }
                        }
                        if (G.mRaycast4) {
                            V3 rOrg{ dst.x, dst.y + 1.5f, dst.z };
                            V3 rDir{ 0.f, -1.f, 0.f };
                            unsigned char hitBuf[64]{};
                            float maxD = 4.0f;
                            void* avR[4] = { &rOrg, &rDir, hitBuf, &maxD };
                            Il2CppObject* exR = nullptr;
                            Il2CppObject* rR = InvokeObj(G.mRaycast4, nullptr, avR, &exR);
                            if (!exR && rR && *(unsigned char*)((char*)rR + 0x10) != 0) {
                                V3 hp{}; memcpy(&hp, hitBuf, 12);
                                dst.y = hp.y + 0.08f;
                            }
                        }
                    } else {
                        dst.y += 0.08f;
                    }
                    if (G.mMotorSetPos) {
                        unsigned char bypass = 1;
                        void* av[2] = { &dst, &bypass };
                        Il2CppObject* exc = nullptr;
                        InvokeObj(G.mMotorSetPos, motor, av, &exc);
                        Wr<float>(motor, OFF_MOTOR_VEL_X, 0.f);
                        Wr<float>(motor, OFF_MOTOR_VEL_Y, 0.f);
                        Wr<float>(motor, OFF_MOTOR_VEL_Z, 0.f);
                        // Sync PlayerSafety safe position & reset rescue timers so it never snaps the player back
                        if (G.fPlayerSafetyInst) {
                            void* ps = nullptr;
                            g_api.field_static_get_value(G.fPlayerSafetyInst, &ps);
                            if (ps && UnityAlive(ps) && !IsBadReadPtr(ps, 0x60)) {
                                Wr<V3>(ps, 0x40, dst);       // bswr
                                Wr<uint8_t>(ps, 0x5C, 1);    // bswt
                                Wr<float>(ps, 0x2C, 0.f);    // bswm
                                Wr<float>(ps, 0x30, 0.f);    // bswn
                                Wr<float>(ps, 0x34, 0.f);    // bswo
                                Wr<float>(ps, 0x38, 0.f);    // bswp
                                Wr<float>(ps, 0x3C, 0.f);    // bswq
                            }
                        }
                        wchar_t tb[96];
                        swprintf(tb, 96, T(L"已传送至 (%.1f, %.1f, %.1f)", L"已傳送至 (%.1f, %.1f, %.1f)", L"Teleported to (%.1f, %.1f, %.1f)"),
                                 dst.x, dst.y, dst.z);
                        SetWorldToast(tb, 3000);
                        L("teleport [MT]: crh(%.1f,%.1f,%.1f) mode=%d exc=%p", dst.x, dst.y, dst.z, job.ival, (void*)exc);
                    } else {
                        L("teleport [MT]: mMotorSetPos missing");
                    }
                }
            }
        } else if (job.kind == MT_REMOTE_INTERACT) {
            if (job.ival == WC_POWERUP) {
                if (job.ptr && UnityAlive(job.ptr) && !IsBadReadPtr(job.ptr, 0x50) && Rd<uint8_t>(job.ptr, 0x3C) == 0) {
                    V3 myPos = g_camPos;
                    void* bz = ResolvePlayerBzOnMainThread();
                    if (bz) GetCompPos(bz, &myPos);
                    Wr<V3>(job.ptr, 0x40, V3{ myPos.x, myPos.y + 1.0f, myPos.z });
                    SetWorldToast(T(L"已将选中 Buff 吸附至脚下", L"已將選中 Buff 吸附至腳下", L"Pulled Power-Up to feet"), 3000);
                    L("remote interact [MT]: pulled powerup %p", job.ptr);
                }
            } else if (job.ptr && UnityAlive(job.ptr) && g_liveInteractor && UnityAlive(g_liveInteractor) && G.mInteract && G.cInteractBase) {
                Il2CppClass* oc = g_api.object_get_class((Il2CppObject*)job.ptr);
                if (IsSubclassOf(oc, G.cInteractBase)) {
                    bool canInt = true;
                    std::string prompt;
                    void* av[1] = { g_liveInteractor };
                    if (G.mInteractCan) {
                        Il2CppObject* ec = nullptr;
                        Il2CppObject* rc = InvokeObj(G.mInteractCan, job.ptr, av, &ec);
                        if (!ec && rc) canInt = (*(unsigned char*)((char*)rc + 0x10) != 0);
                    }
                    if (G.mInteractPrompt) {
                        Il2CppObject* ep = nullptr;
                        Il2CppObject* rp = InvokeObj(G.mInteractPrompt, job.ptr, av, &ep);
                        if (!ep && rp) prompt = ReadIl2CppAscii(rp, 96);
                    }
                    Il2CppObject* exc = nullptr;
                    InvokeObj(G.mInteract, job.ptr, av, &exc);
                    L("remote interact [MT]: Interact(%p) cat=%d can=%d prompt='%s' exc=%p",
                      job.ptr, job.ival, canInt ? 1 : 0, prompt.c_str(), (void*)exc);
                    if (!canInt) {
                        wchar_t tb[160];
                        swprintf(tb, 160, T(L"当前不可交互 (%ls)", L"目前不可互動 (%ls)", L"Cannot interact (%ls)"),
                                 prompt.empty() ? T(L"需通电或冷却中", L"需通電或冷卻中", L"Need power / busy") : Widen(prompt).c_str());
                        SetWorldToast(tb, 4000);
                    } else {
                        wchar_t tb[160];
                        if (!prompt.empty()) {
                            swprintf(tb, 160, T(L"已触发远程交互：%ls (点数不足将无反应)", L"已觸發遠端互動：%ls (點數不足將無反應)", L"Interacted: %ls (needs pts/power)"),
                                     Widen(prompt).c_str());
                        } else {
                            swprintf(tb, 160, T(L"已触发远程交互 (如无反应请检查点数/通电)", L"已觸發遠端互動 (如無反應請檢查點數/通電)", L"Interacted (check points / power if no effect)"));
                        }
                        SetWorldToast(tb, 4000);
                    }
                } else {
                    L("remote interact [MT]: rejected non-InteractableBase %p (%s)", job.ptr, ClsName(job.ptr).c_str());
                }
            } else {
                L("remote interact [MT]: skipped ptr=%p interactor=%p m=%p", job.ptr, g_liveInteractor, (void*)G.mInteract);
            }
        } else if (job.kind == MT_REPAIR_BARRICADES) {
            if (G.fBarricadeAll) {
                void* lst = nullptr;
                g_api.field_static_get_value(G.fBarricadeAll, &lst);
                int repaired = 0;
                if (lst && !IsBadReadPtr(lst, 0x20)) {
                    void* items = Rd<void*>(lst, 0x10);
                    int sz = Rd<int>(lst, 0x18);
                    if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                        int cap = (int)g_api.array_length((Il2CppObject*)items);
                        if (sz > cap) sz = cap;
                        if (sz > 256) sz = 256;
                        for (int i = 0; i < sz; ++i) {
                            void* b = Rd<void*>(items, 0x20 + (size_t)i * 8);
                            if (!b || !UnityAlive(b) || IsBadReadPtr(b, 0xF0)) continue;
                            void* planks = Rd<void*>(b, 0x98);
                            int pCnt = (planks && !IsBadReadPtr(planks, 0x20)) ? Rd<int>(planks, 0x18) : 0;
                            int intact = Rd<int>(b, 0xE8);
                            if (pCnt <= 0 || intact >= pCnt) continue;
                            if (g_mpIsHost) {
                                if (G.mBarricadeTbg) {
                                    Il2CppObject* exc = nullptr;
                                    InvokeObj(G.mBarricadeTbg, b, nullptr, &exc);
                                    if (!exc) ++repaired;
                                }
                            } else if (G.mBarricadeTat) {
                                int need = std::min(8, pCnt - intact);
                                for (int k = 0; k < need; ++k) {
                                    Il2CppObject* exc = nullptr;
                                    InvokeObj(G.mBarricadeTat, b, nullptr, &exc);
                                    if (exc) break;
                                }
                                ++repaired;
                            }
                        }
                    }
                }
                L("barricades [MT]: repaired=%d isHost=%ld", repaired, g_mpIsHost);
            }
        } else if (job.kind == MT_ENTER_MOTHER_BOSS) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("boss entry [MT]: blocked by host anti-crash");
            } else if (G.mBossEntrySan) {
                int32_t target = 1; // QuestBossEntry.Target.Mother
                unsigned char fast = 1;
                void* av[2] = { &target, &fast };
                Il2CppObject* exc = nullptr;
                Il2CppObject* r = InvokeObj(G.mBossEntrySan, nullptr, av, &exc);
                int ok = (!exc && r) ? (int)(*(unsigned char*)((char*)r + 0x10)) : 0;
                L("boss entry [MT]: QuestBossEntry.san(Mother, true) -> %d exc=%p", ok, (void*)exc);
            }
        } else if (job.kind == MT_MP_SINGLE_TP_TO) {
            void* targetNp = job.ptr;
            void* npLocal = nullptr;
            if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLocal);
            void* bz = ResolvePlayerBzOnMainThread();
            void* motor = (bz && UnityAlive(bz) && !IsBadReadPtr(bz, 0x110)) ? Rd<void*>(bz, OFF_BZ_MOTOR) : nullptr;
            if (g_mpSelIsMe || (targetNp && targetNp == npLocal)) {
                SetMpToast(T(L"当前选中的是自己，请在右侧点选其他队友", L"目前選中的是自己，請在右側點選其他隊友", L"Selected yourself — click another teammate on the right"), 3000);
            } else if (!bz || !motor || !UnityAlive(motor)) {
                SetMpToast(T(L"传送失败：尚未进入对局场景", L"傳送失敗：尚未進入對局場景", L"Teleport failed: not in match"), 3000);
            } else {
                V3 tp{};
                bool gotPos = false;
                if (targetNp && UnityAlive(targetNp)) {
                    Il2CppObject* tTr = G.mGetTransform ? InvokeObj(G.mGetTransform, targetNp, nullptr, nullptr) : nullptr;
                    if (tTr && UnityAlive(tTr) && GetV3(G.mGetPosition, tTr, &tp)) gotPos = true;
                }
                if (!gotPos) {
                    MpSnapshot ms; CopyMpSnapshot(&ms);
                    if (g_mpSelIdx >= 0 && g_mpSelIdx < (int)ms.players.size() && ms.players[g_mpSelIdx].hasPos) {
                        tp = ms.players[g_mpSelIdx].pos; gotPos = true;
                    }
                }
                if (!gotPos) {
                    SetMpToast(T(L"传送失败：该队友尚未进入对局或无坐标", L"傳送失敗：該隊友尚未進入對局或無座標", L"Teleport failed: teammate position unavailable"), 3000);
                } else {
                    V3 dst{ tp.x + 1.15f, tp.y + 0.15f, tp.z };
                    if (G.mRaycast4) {
                        V3 rOrg{ dst.x, dst.y + 1.5f, dst.z }, rDir{ 0.f, -1.f, 0.f };
                        unsigned char hitBuf[64]{}; float maxD = 4.0f;
                        void* avR[4] = { &rOrg, &rDir, hitBuf, &maxD }; Il2CppObject* exR = nullptr;
                        Il2CppObject* rR = InvokeObj(G.mRaycast4, nullptr, avR, &exR);
                        if (!exR && rR && *(unsigned char*)((char*)rR + 0x10) != 0) {
                            V3 hp{}; memcpy(&hp, hitBuf, 12);
                            dst.y = hp.y + 0.08f;
                        }
                    }
                    if (!G.mMotorSetPos) {
                        Il2CppClass* mc = g_api.object_get_class((Il2CppObject*)motor);
                        if (mc) G.mMotorSetPos = FindMethod(mc, "crh", 2);
                    }
                    if (G.mMotorSetPos) {
                        unsigned char bypass = 1; void* av[2] = { &dst, &bypass }; Il2CppObject* exc = nullptr;
                        InvokeObj(G.mMotorSetPos, motor, av, &exc);
                        Wr<float>(motor, OFF_MOTOR_VEL_X, 0.f);
                        Wr<float>(motor, OFF_MOTOR_VEL_Y, 0.f);
                        Wr<float>(motor, OFF_MOTOR_VEL_Z, 0.f);
                        if (G.fPlayerSafetyInst) {
                            void* ps = nullptr; g_api.field_static_get_value(G.fPlayerSafetyInst, &ps);
                            if (ps && UnityAlive(ps) && !IsBadReadPtr(ps, 0x60)) {
                                Wr<V3>(ps, 0x40, dst); Wr<uint8_t>(ps, 0x5C, 1);
                                Wr<float>(ps, 0x2C, 0.f); Wr<float>(ps, 0x30, 0.f);
                                Wr<float>(ps, 0x34, 0.f); Wr<float>(ps, 0x38, 0.f); Wr<float>(ps, 0x3C, 0.f);
                            }
                        }
                        SetMpToast(T(L"已传送至该队友身边", L"已傳送至該隊友身邊", L"Teleported to teammate"), 3000);
                        L("mp single tp_to [MT]: np=%p dst=(%.1f,%.1f,%.1f) exc=%p", targetNp, dst.x, dst.y, dst.z, (void*)exc);
                    }
                }
            }
        } else if (job.kind == MT_MP_SINGLE_PULL) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("mp single pull [MT]: blocked by host anti-crash");
            } else if (g_mpSelIsMe) {
                SetMpToast(T(L"不能拉取自己，请在右侧点选其他队友", L"不能拉取自己，請在右側點選其他隊友", L"Cannot pull yourself — select another teammate"), 3000);
            } else {
                V3 myPos = g_camPos;
                void* bz = ResolvePlayerBzOnMainThread();
                if (bz) GetCompPos(bz, &myPos);
                V3 fwd{ 0.f, 0.f, 1.f };
                if (G.camTr && UnityAlive(G.camTr) && G.mTrGetFwd) GetV3(G.mTrGetFwd, G.camTr, &fwd);
                fwd.y = 0.f; float fl = sqrtf(fwd.x * fwd.x + fwd.z * fwd.z);
                if (fl > 0.01f) { fwd.x /= fl; fwd.z /= fl; } else { fwd.x = 0.f; fwd.z = 1.f; }
                V3 dst{ myPos.x + fwd.x * 1.6f, myPos.y + 0.12f, myPos.z + fwd.z * 1.6f };
                QueueMpLobbyCmd("tp", g_mpSelSteamId, dst, 0);
                if (g_mpSelHasMod) {
                    SetMpToast(T(L"已将选中队友拉到身边", L"已將選中隊友拉到身邊", L"Pulled MOD teammate to you"), 3000);
                } else {
                    SetMpToast(T(L"已发送拉取指令（原版客户端无传送RPC，仅装有 MOD 的队友生效）", L"已發送拉取指令（原版客戶端無傳送RPC，僅裝有 MOD 的隊友生效）", L"Sent Pull (vanilla has no warp RPC; works on MOD teammates)"), 4000);
                }
                L("mp single pull [MT]: sid=%llu mod=%d dst=(%.1f,%.1f,%.1f)", (unsigned long long)g_mpSelSteamId, g_mpSelHasMod ? 1 : 0, dst.x, dst.y, dst.z);
            }
        } else if (job.kind == MT_MP_SINGLE_REVIVE) {
            void* targetNp = job.ptr;
            void* npLocal = nullptr;
            if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLocal);
            if (g_mpSelIsMe || !targetNp || targetNp == npLocal) {
                QueueMtJob(MT_REVIVE);
                SetMpToast(T(L"已对自己执行复活/满血", L"已對自己執行復活/滿血", L"Self revived / healed"), 3000);
            } else if (UnityAlive(targetNp) && !IsBadReadPtr(targetNp, 0x108)) {
                uint32_t netId = 0;
                if (G.mNpNetId) {
                    Il2CppObject* e = nullptr;
                    Il2CppObject* r = InvokeObj(G.mNpNetId, targetNp, nullptr, &e);
                    if (!e && r) netId = *(uint32_t*)((char*)r + 0x10);
                }
                Il2CppObject *exCmd = nullptr, *exRpc = nullptr, *exTgt = nullptr;
                if (netId != 0 && npLocal && UnityAlive(npLocal) && G.mNpReviveCmd) {
                    void* av[1] = { &netId };
                    InvokeObj(G.mNpReviveCmd, npLocal, av, &exCmd);
                }
                if (netId != 0 && G.mNpReviveRpc) {
                    // Verified via NetPlayer.moc (0x181AFE34A): arg2 MUST be true (1) or moc returns immediately!
                    unsigned char flg = 1;
                    void* av[2] = { &netId, &flg };
                    InvokeObj(G.mNpReviveRpc, npLocal ? npLocal : targetNp, av, &exRpc);
                }
                if (g_mpIsHost && G.mNpReviveTarget && g_api.string_new) {
                    // Verified via NetPlayer.moc (0x181AFE4C4 -> 0x18450EEA0): connectionToClient = netIdentity(+0x40)->(+0x50)
                    void* netIdObj = Rd<void*>(targetNp, 0x40);
                    void* conn = (netIdObj && !IsBadReadPtr(netIdObj, 0x58)) ? Rd<void*>(netIdObj, 0x50) : nullptr;
                    if (conn && !IsBadReadPtr(conn, 0x20)) {
                        Il2CppString* by = g_api.string_new("Medic");
                        unsigned char full = 1;
                        void* av[3] = { conn, by, &full };
                        InvokeObj(G.mNpReviveTarget, targetNp, av, &exTgt);
                    }
                }
                if (g_mpSelSteamId) QueueMpLobbyCmd("rev", g_mpSelSteamId, V3{}, 1);
                SetMpToast(T(L"已向该队友发送复活/满血指令", L"已向該隊友發送復活/滿血指令", L"Sent Revive & Full Heal RPC to teammate"), 3000);
                L("mp single revive [MT]: np=%p netId=%u exc=(%p,%p,%p)", targetNp, netId, (void*)exCmd, (void*)exRpc, (void*)exTgt);
            } else if (g_mpSelSteamId) {
                QueueMpLobbyCmd("rev", g_mpSelSteamId, V3{}, 1);
                SetMpToast(T(L"已通过 MOD 通道发送复活/满血指令", L"已透過 MOD 通道發送復活/滿血指令", L"Sent MOD revive command"), 3000);
            }
        } else if (job.kind == MT_MP_SINGLE_POINTS) {
            void* targetNp = job.ptr;
            void* npLocal = nullptr;
            if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLocal);
            int delta = (job.ival > 0) ? job.ival : 5000;
            if (g_mpSelIsMe || !targetNp || targetNp == npLocal) {
                if (g_scoreObj && UnityAlive(g_scoreObj) && G.mScoreEie) {
                    void* av[1] = { &delta }; Il2CppObject* e = nullptr;
                    InvokeObj(G.mScoreEie, g_scoreObj, av, &e);
                }
                SetMpToast(T(L"已给自己增加 +5000 点数", L"已給自己增加 +5000 點數", L"Added +5000 points to self"), 3000);
                L("mp single points [MT]: self +%d scoreObj=%p", delta, g_scoreObj);
            } else {
                if (g_mpSelSteamId) QueueMpLobbyCmd("pts", g_mpSelSteamId, V3{}, delta);
                if (UnityAlive(targetNp) && !IsBadReadPtr(targetNp, 0xD0)) {
                    int curPts = Rd<int>(targetNp, 0xAC);
                    int curEarn = Rd<int>(targetNp, 0xC0);
                    int newPts = curPts + delta, newEarn = curEarn + delta;
                    if (g_mpIsHost && G.mNpSetPoints) { void* av[1] = { &newPts }; Il2CppObject* e = nullptr; InvokeObj(G.mNpSetPoints, targetNp, av, &e); }
                    if (g_mpIsHost && G.mNpSetEarned) { void* av[1] = { &newEarn }; Il2CppObject* e = nullptr; InvokeObj(G.mNpSetEarned, targetNp, av, &e); }
                    // For vanilla teammates: also drop a real Double Points Power-Up right at their feet!
                    if (g_mpIsHost && !g_mpSelHasMod && G.mBuvDrop) {
                        Il2CppObject* tr = G.mGetTransform ? InvokeObj(G.mGetTransform, targetNp, nullptr, nullptr) : nullptr;
                        V3 tp{};
                        if (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, &tp)) {
                            int32_t kind = 3; // DoublePoints
                            V3 dropP{ tp.x, tp.y + 0.5f, tp.z };
                            void* av[2] = { &kind, &dropP }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mBuvDrop, nullptr, av, &e);
                        }
                    }
                }
                SetMpToast(g_mpSelHasMod
                    ? T(L"已给该队友直接增加 +5000 点数", L"已給該隊友直接增加 +5000 點數", L"Gave +5000 points to MOD teammate")
                    : T(L"已同步积分并在该原版队友脚下投放双倍点数 Buff", L"已同步積分並在該原版隊友腳下投放雙倍點數 Buff", L"Synced score & dropped Double Points at vanilla teammate"), 3500);
                L("mp single points [MT]: sid=%llu np=%p +%d mod=%d", (unsigned long long)g_mpSelSteamId, targetNp, delta, g_mpSelHasMod ? 1 : 0);
            }
        } else if (job.kind == MT_MP_SINGLE_FREEZE) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("mp single freeze [MT]: blocked by host anti-crash");
            } else if (g_mpSelIsMe) {
                SetMpToast(T(L"不能冻结自己，请在右侧点选其他队友", L"不能凍結自己，請在右側點選其他隊友", L"Cannot freeze yourself — select another teammate"), 3000);
            } else {
                void* key = job.ptr ? job.ptr : (void*)(uintptr_t)g_mpSelSteamId;
                auto it = g_mpSingleFrozen.find(key);
                if (it != g_mpSingleFrozen.end()) {
                    g_mpSingleFrozen.erase(it);
                    if (g_mpSelSteamId) QueueMpLobbyCmd("unfrz", g_mpSelSteamId, V3{}, 0);
                    SetMpToast(T(L"已解除该队友的冻结状态", L"已解除該隊友的凍結狀態", L"Unfroze selected teammate"), 3000);
                    L("mp single freeze [MT]: unfroze key=%p sid=%llu", key, (unsigned long long)g_mpSelSteamId);
                } else {
                    V3 p{};
                    if (job.ptr && UnityAlive(job.ptr) && G.mGetTransform) {
                        Il2CppObject* tr = InvokeObj(G.mGetTransform, job.ptr, nullptr, nullptr);
                        if (tr && UnityAlive(tr)) GetV3(G.mGetPosition, tr, &p);
                    }
                    g_mpSingleFrozen[key] = p;
                    if (g_mpSelSteamId) QueueMpLobbyCmd("frz", g_mpSelSteamId, p, 1);
                    SetMpToast(g_mpSelHasMod
                        ? T(L"已冻结选中队友（再次点击解冻）", L"已凍結選中隊友（再次點擊解凍）", L"Froze selected MOD teammate")
                        : T(L"已下发冻结指令（原版客户端无定身RPC，仅装有 MOD 的队友生效）", L"已下發凍結指令（原版客戶端無定身RPC，僅裝有 MOD 的隊友生效）", L"Sent Freeze (vanilla has no freeze RPC; works on MOD teammates)"), 4000);
                    L("mp single freeze [MT]: froze key=%p sid=%llu", key, (unsigned long long)g_mpSelSteamId);
                }
            }
        } else if (job.kind == MT_MP_SINGLE_KILL) {
            if (!g_mpIsHost && g_hostPolicyAntiCrash) {
                L("mp single kill [MT]: blocked by host anti-crash");
            } else {
                void* targetNp = job.ptr;
                void* npLocal = nullptr;
                if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLocal);
                if (g_mpSelIsMe || (targetNp && targetNp == npLocal)) {
                    if (G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x60)) {
                        Wr<unsigned char>(G.bvv, OFF_BVV_INVULN, 0);
                        Wr<float>(G.bvv, OFF_BVV_HP, 0.f);
                    }
                    SetMpToast(T(L"已对自己执行击杀", L"已對自己執行擊殺", L"Killed self"), 3000);
                } else {
                    bool sentRpc = false;
                    if (g_mpIsHost && targetNp && UnityAlive(targetNp)) {
                        float dmg = 999999.f; V3 dir{ 0.f, -1.f, 0.f };
                        if (G.mNpDamage) {
                            void* av[2] = { &dmg, &dir }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mNpDamage, targetNp, av, &e);
                            if (!e) sentRpc = true;
                        }
                        if (G.mNpDamage3) {
                            void* nullGo = nullptr;
                            void* av3[3] = { &dmg, &dir, &nullGo }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mNpDamage3, targetNp, av3, &e);
                            if (!e) sentRpc = true;
                        }
                    }
                    if (g_mpSelSteamId) QueueMpLobbyCmd("kill", g_mpSelSteamId, V3{}, 0);
                    SetMpToast((sentRpc || g_mpSelHasMod)
                        ? T(L"已对选中玩家发送致命击杀指令", L"已對選中玩家發送致命擊殺指令", L"Sent lethal kill command to selected player")
                        : T(L"非房主无法击杀原版队友（仅房主或对方装有 MOD 时生效）", L"非房主無法擊殺原版隊友（僅房主或對方裝有 MOD 時生效）", L"Non-host cannot kill vanilla teammate (Host or MOD required)"), 3500);
                    L("mp single kill [MT]: np=%p sid=%llu host=%d rpc=%d", targetNp, (unsigned long long)g_mpSelSteamId, (int)g_mpIsHost, sentRpc ? 1 : 0);
                }
            }
        } else if (job.kind == MT_APPLY_WEATHER) {
            int sel = std::max(0, std::min(6, job.ival));
            Il2CppObject* exc = nullptr;
            if (sel == 0) {
                if (G.mWeatherSnp) {
                    int32_t op = 1; // WeatherOp.Auto
                    int32_t wk = 0; // WeatherKind.Standard
                    unsigned char imm = 1;
                    void* av[3] = { &op, &wk, &imm };
                    InvokeObj(G.mWeatherSnp, nullptr, av, &exc);
                }
                L("weather [MT]: restored Auto exc=%p", (void*)exc);
            } else {
                int32_t wk = sel - 1;
                if (G.mWeatherSnp) {
                    int32_t op = 0; // WeatherOp.Hold
                    unsigned char imm = 1;
                    void* av[3] = { &op, &wk, &imm };
                    InvokeObj(G.mWeatherSnp, nullptr, av, &exc);
                }
                if (G.mWeatherSnq) {
                    unsigned char imm = 1;
                    void* av[2] = { &wk, &imm };
                    Il2CppObject* ex2 = nullptr;
                    InvokeObj(G.mWeatherSnq, nullptr, av, &ex2);
                }
                L("weather [MT]: applied kind=%d exc=%p", (int)wk, (void*)exc);
            }
        } else if (job.kind == MT_APPLY_LOOK || job.kind == MT_RESET_LOOK) {
            static bool s_haveOrigLook = false;
            static std::string s_origLookStr;
            void* npLoc = nullptr;
            if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
            if (!s_haveOrigLook) {
                if (npLoc && UnityAlive(npLoc) && !IsBadReadPtr(npLoc, 0xA0)) {
                    void* ls = Rd<void*>(npLoc, 0x90);
                    if (ls) s_origLookStr = ReadIl2CppAscii(ls, 512);
                }
                if (s_origLookStr.empty() && G.mBxbGetLook && G.mBwvToStr) {
                    Il2CppObject* e0 = nullptr;
                    Il2CppObject* curB = InvokeObj(G.mBxbGetLook, nullptr, nullptr, &e0);
                    if (!e0 && curB) {
                        Il2CppObject* s0 = InvokeObj(G.mBwvToStr, curB, nullptr, &e0);
                        if (!e0 && s0) s_origLookStr = ReadIl2CppAscii(s0, 512);
                    }
                }
                s_haveOrigLook = true;
            }
            Il2CppObject* lookBwv = nullptr;
            Il2CppString* lookStrObj = nullptr;
            auto makeInitBwv = [&](const std::string& seed) -> Il2CppObject* {
                Il2CppObject* b = nullptr;
                if (!seed.empty() && G.mBwvFromStr && g_api.string_new) {
                    Il2CppString* bs = g_api.string_new(seed.c_str());
                    void* av[1] = { bs }; Il2CppObject* e = nullptr;
                    b = InvokeObj(G.mBwvFromStr, nullptr, av, &e);
                    if (e) b = nullptr;
                }
                if (!b && G.cBwv && g_api.object_new) {
                    b = g_api.object_new(G.cBwv);
                    if (b && G.mBwvCtor) { Il2CppObject* ce = nullptr; InvokeObj(G.mBwvCtor, b, nullptr, &ce); }
                }
                return b;
            };
            if (job.kind == MT_RESET_LOOK) {
                for (int i = 0; i < 7; ++i) g_lookPieces[i] = true;
                C.lookPreset = 0;
                g_hasAppliedLook = false;
                g_appliedLookStr.clear();
                lookBwv = makeInitBwv(s_origLookStr);
                if (!s_origLookStr.empty() && g_api.string_new) {
                    lookStrObj = g_api.string_new(s_origLookStr.c_str());
                } else if (lookBwv && G.mBwvToStr) {
                    Il2CppObject* se = nullptr;
                    Il2CppObject* sr = InvokeObj(G.mBwvToStr, lookBwv, nullptr, &se);
                    if (!se && sr) lookStrObj = (Il2CppString*)sr;
                }
            } else if (G.cBwv && G.mBwvToStr && g_api.string_new) {
                lookBwv = makeInitBwv(s_origLookStr);
                if (lookBwv && !IsBadReadPtr(lookBwv, 0x28)) {
                    // 7 LookPiece toggles (0=Hood,1=Goggles,2=Vest,3=Holster,4=Wraps,5=Bands,6=Scarf)
                    if (G.mBwvWear) {
                        for (int p = 0; p < 7; ++p) {
                            int32_t piece = p;
                            unsigned char on = g_lookPieces[p] ? 1 : 0;
                            void* wav[2] = { &piece, &on }; Il2CppObject* we = nullptr;
                            InvokeObj(G.mBwvWear, lookBwv, wav, &we);
                        }
                    }
                    // 6 Color Theme Presets -> Color32[10] at bwv+0x20 (RGBA bytes)
                    struct RGBA { uint8_t r, g, b, a; };
                    static const RGBA kThemes[6][4] = {
                        // { Primary/Hood/Jacket, Accent/Scarf/Gear, Lens, Skin }
                        { { 42, 46, 56, 255 },  { 124, 92, 255, 255 }, { 56, 217, 255, 255 }, { 218, 182, 152, 255 } }, // 0: Tactical Violet
                        { { 28, 30, 36, 255 },  { 255, 72, 92, 255 },  { 255, 50, 70, 255 },  { 210, 175, 148, 255 } }, // 1: Crimson Ops
                        { { 235, 240, 248, 255 },{ 56, 200, 255, 255 },{ 0, 245, 255, 255 },  { 225, 190, 162, 255 } }, // 2: Arctic Ghost
                        { { 48, 62, 46, 255 },  { 255, 198, 56, 255 }, { 80, 255, 120, 255 }, { 208, 170, 140, 255 } }, // 3: SpecOps Olive
                        { { 22, 22, 26, 255 },  { 255, 206, 68, 255 }, { 255, 218, 82, 255 }, { 196, 158, 130, 255 } }, // 4: Black & Gold
                        { { 255, 86, 180, 255 },{ 78, 248, 215, 255 }, { 255, 250, 90, 255 }, { 232, 200, 175, 255 } }, // 5: Cyber Neon
                    };
                    int tid = std::max(0, std::min(5, C.lookPreset));
                    // CRITICAL (verified via bwv.vwg 0x180C37350): bwv+0x18 (bzkh : bool[10]) enables each color slot!
                    // Without bzkh[i] = 1, bwv.vwg emits "------" and ignores bzki[i]!
                    void* flgArr = Rd<void*>(lookBwv, 0x18);
                    if (flgArr && !IsBadReadPtr(flgArr, 0x2C) && g_api.array_length((Il2CppObject*)flgArr) >= 10) {
                        uint8_t* fa = (uint8_t*)((char*)flgArr + 0x20);
                        for (int i = 0; i < 10; ++i) fa[i] = 1;
                    }
                    void* colArr = Rd<void*>(lookBwv, 0x20);
                    if (colArr && !IsBadReadPtr(colArr, 0x48) && g_api.array_length((Il2CppObject*)colArr) >= 10) {
                        RGBA* ca = (RGBA*)((char*)colArr + 0x20);
                        ca[0] = kThemes[tid][0]; // Hood
                        ca[1] = kThemes[tid][0]; // Jacket
                        ca[2] = kThemes[tid][0]; // Pants
                        ca[3] = kThemes[tid][1]; // Gear/Vest
                        ca[4] = kThemes[tid][1]; // Scarf
                        ca[5] = kThemes[tid][1]; // Wraps/Gloves
                        ca[6] = kThemes[tid][0]; // Boots
                        ca[7] = kThemes[tid][3]; // Skin
                        ca[8] = kThemes[tid][1]; // Hair/Bands
                        ca[9] = kThemes[tid][2]; // Lens/Goggles
                    }
                    Il2CppObject* se = nullptr;
                    Il2CppObject* sr = InvokeObj(G.mBwvToStr, lookBwv, nullptr, &se);
                    if (!se && sr) lookStrObj = (Il2CppString*)sr;
                }
            }
            if (lookStrObj) {
                if (job.kind == MT_APPLY_LOOK) {
                    g_appliedLookStr = ReadIl2CppAscii(lookStrObj, 512);
                    g_hasAppliedLook = !g_appliedLookStr.empty();
                }
                // 1) Update global local customization profile (bxb) so solo/co-op/preview all sync!
                if (G.mBxbSetLookStr) {
                    void* av[1] = { lookStrObj }; Il2CppObject* e = nullptr;
                    InvokeObj(G.mBxbSetLookStr, nullptr, av, &e);
                }
                // 2) Sync to multiplayer NetPlayer (visible to all teammates!)
                if (npLoc && UnityAlive(npLoc) && G.mNpSetLook) {
                    void* av[1] = { lookStrObj }; Il2CppObject* e = nullptr;
                    InvokeObj(G.mNpSetLook, npLoc, av, &e);
                }
                if (npLoc && UnityAlive(npLoc) && !IsBadReadPtr(npLoc, 0x120)) {
                    void* bdaObj = Rd<void*>(npLoc, 0x118);
                    if (bdaObj && !IsBadReadPtr(bdaObj, 0x40)) {
                        if (lookBwv && G.mBdaSetLookBwv) { void* av[1] = { lookBwv }; Il2CppObject* e = nullptr; InvokeObj(G.mBdaSetLookBwv, bdaObj, av, &e); }
                        else if (G.mBdaSetLookStr) { void* av[1] = { lookStrObj }; Il2CppObject* e = nullptr; InvokeObj(G.mBdaSetLookStr, bdaObj, av, &e); }
                    }
                }
                // 3) Apply directly to local Third Person 3D body if active
                void* tpAv = (void*)g_liveTpAvatar;
                if (tpAv && !IsBadReadPtr(tpAv, 0x40)) {
                    if (lookBwv && G.mBdaSetLookBwv) { void* av[1] = { lookBwv }; Il2CppObject* e = nullptr; InvokeObj(G.mBdaSetLookBwv, tpAv, av, &e); }
                    else if (G.mBdaSetLookStr) { void* av[1] = { lookStrObj }; Il2CppObject* e = nullptr; InvokeObj(G.mBdaSetLookStr, tpAv, av, &e); }
                }
                SetMpToast(job.kind == MT_RESET_LOOK
                    ? T(L"已还原默认角色外观", L"已還原預設角色外觀", L"Restored default avatar look")
                    : T(L"已应用外观（开启第三视角或联机队友视角即可查看）", L"已套用外觀（開啟第三視角或連線隊友視角即可查看）", L"Look applied (visible in 3rd Person & Co-op)"), 3500);
                L("avatar look [MT]: kind=%d preset=%d str=%s np=%p tpAv=%p", (int)job.kind, C.lookPreset, g_appliedLookStr.c_str(), npLoc, tpAv);
            }
        }
        break;
    }
    LeaveCriticalSection(&g_mtCs);
}

static void UpdateVisibilityOnMainThread() {
    if (!g_running || !g_targLockInit) return;
    if (!C.espVisColor && !(C.aim && C.aimVisOnly) && !(C.bt && C.btVisOnly)) return;
    if (!G.mLinecast4 && !G.mLinecast2) return;
    static DWORD lastVisMs = 0;
    DWORD nowMs = GetTickCount();
    if (nowMs - lastVisMs < 40) return;
    lastVisMs = nowMs;
    std::vector<Target> snap;
    if (!TryEnterCriticalSection(&g_targLock)) return;
    snap = g_targets;
    LeaveCriticalSection(&g_targLock);
    if (snap.empty()) return;

    int layerMask = ~((1 << 2) | G.shotThroughMask);
    int qti = 1; // QueryTriggerInteraction.Ignore
    size_t n = snap.size();
    int checked = 0;
    std::vector<std::pair<void*, bool>> updates;
    updates.reserve(4);
    auto testLosPoint = [&](V3 dstPt, float margin) -> bool {
        V3 delta = V3Sub(dstPt, g_camPos);
        float d = V3Len(delta);
        if (d <= margin + 0.55f) return true;
        V3 inv = V3Mul(delta, 1.f / d);
        V3 s = V3Add(g_camPos, V3Mul(inv, 0.35f));
        V3 e = V3Sub(dstPt, V3Mul(inv, margin));
        Il2CppObject* r = nullptr;
        Il2CppObject* exc = nullptr;
        if (G.mLinecast4) {
            void* argv[4] = { &s, &e, &layerMask, &qti };
            r = g_api.runtime_invoke(G.mLinecast4, nullptr, argv, &exc);
        } else if (G.mLinecast2) {
            void* argv[2] = { &s, &e };
            r = g_api.runtime_invoke(G.mLinecast2, nullptr, argv, &exc);
        }
        if (!exc && r) return (*(unsigned char*)((char*)r + 0x10) == 0);
        return true;
    };
    bool need360 = (C.aim && C.aim360 && C.aimVisOnly) || (C.bt && C.bt360 && C.btVisOnly);
    for (size_t k = 0; k < n && checked < 6; ++k) {
        size_t idx = (g_visCursor + k) % n;
        const Target& t = snap[idx];
        if ((!t.onOk && !need360) || t.dist > 150.f || !UnityAlive(t.obj)) continue;
        ++checked;
        // Scale pullback margin by the target's actual collider half-width so scaled (>1.8x) & Giant/Boss
        // zombies NEVER self-occlude their own Linecast!
        float rad = std::max(t.boxExtents.x, t.boxExtents.z);
        float margin = std::max(0.65f, rad + 0.45f);
        bool vis = testLosPoint(t.headPos, margin);
        if (!vis) vis = testLosPoint(t.chestPos, margin);
        updates.push_back({ t.obj, vis });
    }
    if (!updates.empty() && g_visLockInit && TryEnterCriticalSection(&g_visLock)) {
        for (auto& u : updates) g_visCache[u.first] = u.second;
        LeaveCriticalSection(&g_visLock);
    }
    if (n > 0) g_visCursor = (g_visCursor + (size_t)std::max(1, checked)) % n;
}

static bool ReadBoundsMethod(const MethodInfo* m, void* comp, V3* outCenter, V3* outExtents) {
    if (!m || !comp || !UnityAlive(comp)) return false;
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, comp, nullptr, &exc);
    if (exc || !r) return false;
    V3 c{}, e{};
    memcpy(&c, (char*)r + 0x10, 12);
    memcpy(&e, (char*)r + 0x1C, 12);
    e.x = fabsf(e.x); e.y = fabsf(e.y); e.z = fabsf(e.z);
    if (e.x > 30.f || e.y > 30.f || e.z > 30.f || (e.x + e.y + e.z) < 0.05f) return false;
    *outCenter = c; *outExtents = e;
    return true;
}

static void AccumBounds(const MethodInfo* m, void* comp, V3* bmin, V3* bmax, int* count) {
    V3 c{}, e{};
    if (!ReadBoundsMethod(m, comp, &c, &e)) return;
    if (*count == 0) {
        *bmin = V3{ c.x - e.x, c.y - e.y, c.z - e.z };
        *bmax = V3{ c.x + e.x, c.y + e.y, c.z + e.z };
    } else {
        bmin->x = std::min(bmin->x, c.x - e.x); bmin->y = std::min(bmin->y, c.y - e.y); bmin->z = std::min(bmin->z, c.z - e.z);
        bmax->x = std::max(bmax->x, c.x + e.x); bmax->y = std::max(bmax->y, c.y + e.y); bmax->z = std::max(bmax->z, c.z + e.z);
    }
    ++(*count);
}

static void AccumColliderArray(void* arr, V3* bmin, V3* bmax, int* count) {
    if (!arr || IsBadReadPtr(arr, 0x20)) return;
    int len = std::min(16, (int)g_api.array_length((Il2CppObject*)arr));
    for (int i = 0; i < len; ++i) {
        void* c = Rd<void*>(arr, 0x20 + (size_t)i * 8);
        if (c) AccumBounds(G.mColliderBounds, c, bmin, bmax, count);
    }
}

static void AccumColliderList(void* lst, V3* bmin, V3* bmax, int* count) {
    if (!lst || IsBadReadPtr(lst, 0x20)) return;
    void* items = Rd<void*>(lst, 0x10);
    int sz = std::min(16, Rd<int>(lst, 0x18));
    if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return;
    int cap = (int)g_api.array_length((Il2CppObject*)items);
    if (sz > cap) sz = cap;
    for (int i = 0; i < sz; ++i) {
        void* c = Rd<void*>(items, 0x20 + (size_t)i * 8);
        if (c) AccumBounds(G.mColliderBounds, c, bmin, bmax, count);
    }
}

static void UpdateEliteBoundsOnMainThread() {
    if (!g_running || !g_targLockInit || !G.mColliderBounds) return;
    static DWORD lastEliteMs = 0;
    DWORD nowMs = GetTickCount();
    if (nowMs - lastEliteMs < 50) return;
    lastEliteMs = nowMs;
    std::vector<Target> snap;
    if (!TryEnterCriticalSection(&g_targLock)) return;
    snap = g_targets;
    LeaveCriticalSection(&g_targLock);
    if (snap.empty()) return;

    std::vector<size_t> eliteIdx;
    for (size_t i = 0; i < snap.size(); ++i) {
        if (snap[i].kind != EK_ZOMBIE && snap[i].kind != EK_GIANT) eliteIdx.push_back(i);
    }
    if (eliteIdx.empty()) return;

    size_t ne = eliteIdx.size();
    int checked = 0;
    std::vector<std::pair<void*, EliteBounds>> updates;
    updates.reserve(6);
    for (size_t k = 0; k < ne && checked < 6; ++k) {
        const Target& t = snap[eliteIdx[(g_eliteCursor + k) % ne]];
        if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x100)) continue;
        ++checked;
        V3 bmin{}, bmax{}; int count = 0;
        EliteBounds eb{};
        if (t.kind == EK_BOSS && !IsBadReadPtr(t.obj, 0x290)) {
            AccumColliderArray(Rd<void*>(t.obj, 0x258), &bmin, &bmax, &count); // bvn.bybp Collider[]
            if (count == 0) AccumBounds(G.mColliderBounds, Rd<void*>(t.obj, 0x160), &bmin, &bmax, &count); // bvn.byac (HEAD)
            if (count == 0) AccumColliderArray(Rd<void*>(t.obj, 0xD0), &bmin, &bmax, &count);  // ceb.cbiy
            if (count == 0 && G.mRendererBounds) AccumBounds(G.mRendererBounds, Rd<void*>(t.obj, 0x288), &bmin, &bmax, &count); // bvn.byby
            // Verified via bvn.vbx (0x180B04A06) disassembly: +0x160 (byac) == HEAD collider, +0x168 (byad) == CHEST collider!
            void* headCol  = Rd<void*>(t.obj, 0x160); // bvn.byac
            void* chestCol = Rd<void*>(t.obj, 0x168); // bvn.byad
            V3 hc{}, he{}, cc{}, ce{};
            if (headCol && ReadBoundsMethod(G.mColliderBounds, headCol, &hc, &he)) {
                eb.hasHead = true; eb.headPos = hc;
            }
            if (chestCol && ReadBoundsMethod(G.mColliderBounds, chestCol, &cc, &ce)) {
                eb.hasChest = true; eb.chestPos = cc;
            }
        } else if ((t.kind == EK_LOPE || t.kind == EK_SKITTER || t.kind == EK_BLOATER) && !IsBadReadPtr(t.obj, 0x160)) {
            AccumBounds(G.mColliderBounds, Rd<void*>(t.obj, 0x148), &bmin, &bmax, &count); // boj.bsoq
            AccumColliderList(Rd<void*>(t.obj, 0x150), &bmin, &bmax, &count);             // boj.bsor
            if (count == 0) AccumColliderArray(Rd<void*>(t.obj, 0xD0), &bmin, &bmax, &count);
        } else {
            AccumColliderArray(Rd<void*>(t.obj, 0xD0), &bmin, &bmax, &count); // bvz.bvep
        }
        if (count > 0) {
            eb.valid = true;
            eb.center  = V3{ (bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f };
            eb.extents = V3{ (bmax.x - bmin.x) * 0.5f, (bmax.y - bmin.y) * 0.5f, (bmax.z - bmin.z) * 0.5f };
            updates.push_back({ t.obj, eb });
            static int s_ebLogs = 0;
            if (s_ebLogs++ < 6) {
                L("elite bounds [MT]: obj=%p kind=%ls cols=%d c=(%.1f,%.1f,%.1f) ext=(%.2f,%.2f,%.2f) head=%d",
                  t.obj, EnemyKindLabel(t.kind), count,
                  eb.center.x, eb.center.y, eb.center.z,
                  eb.extents.x, eb.extents.y, eb.extents.z, (int)eb.hasHead);
            }
        }
    }
    if (!updates.empty() && g_visLockInit && TryEnterCriticalSection(&g_visLock)) {
        for (auto& u : updates) g_eliteBounds[u.first] = u.second;
        LeaveCriticalSection(&g_visLock);
    }
    g_eliteCursor = (g_eliteCursor + (size_t)std::max(1, checked)) % ne;
}

static void TickLoopModeOnMainThread() {
    if (!g_running || !C.loopMode || !G.waves || !UnityAlive(G.waves) || IsBadReadPtr(G.waves, 0x220)) return;
    int phase = Rd<int>(G.waves, OFF_W_PHASE);
    int curR  = Rd<int>(G.waves, OFF_W_CURROUND);
    float tmr = Rd<float>(G.waves, OFF_W_INTERM);
    if (phase == 2 && curR >= 25 && tmr <= 0.25f) {
        Wr<int>(G.waves, OFF_W_CURROUND, 0);
        InterlockedIncrement(&g_loopCycles);
        g_loopLastAppliedRound = -1;
    }
}

static void TickAmmoOnMainThread() {
    if (!g_running) return;
    static void* s_lastInfW = nullptr;
    static bool s_prevInfMag = false;
    void* fh = g_liveFh;
    void* w = nullptr;
    if (fh && UnityAlive(fh) && !IsBadReadPtr(fh, 0x30)) w = Rd<void*>(fh, 0x20);
    if (!w || !UnityAlive(w)) w = g_activeGun;
    if (!w || !UnityAlive(w) || IsBadReadPtr(w, 0x180)) return;
    g_activeGun = w;

    // If user turned infMag OFF or switched gun, ensure infiniteMagazine (+0xB0) is cleanly cleared
    if (s_lastInfW && s_lastInfW != w && UnityAlive(s_lastInfW) && !IsBadReadPtr(s_lastInfW, 0xB8)) {
        Wr<unsigned char>(s_lastInfW, 0xB0, 0);
        s_lastInfW = nullptr;
    }
    if (!C.infMag && s_prevInfMag) {
        Wr<unsigned char>(w, 0xB0, 0);
        s_lastInfW = nullptr;
    }
    s_prevInfMag = C.infMag;
    if (!C.infMag && !C.infReserve) return;

    // Authoritative caps from game methods (cached per gun+multipliers on MT, never wipes enchantments!)
    static void* s_capW = nullptr;
    static float s_capMM = -1.f, s_capRM = -1.f;
    static int s_capMag = 0, s_capRes = 0;
    float curMM = Rd<float>(w, 0x88);
    float curRM = Rd<float>(w, 0x8C);
    if (w != s_capW || fabsf(curMM - s_capMM) > 0.001f || fabsf(curRM - s_capRM) > 0.001f || s_capMag <= 0) {
        s_capW = w; s_capMM = curMM; s_capRM = curRM;
        int mCap = (int)g_activeMagCap, rCap = (int)g_activeResCap;
        if (G.mGunMaxMag) {
            Il2CppObject* e = nullptr;
            Il2CppObject* r = InvokeObj(G.mGunMaxMag, w, nullptr, &e);
            if (!e && r) mCap = *(int*)((char*)r + 0x10);
        }
        if (G.mFhMaxRes) {
            void* av[1] = { w }; Il2CppObject* e = nullptr;
            Il2CppObject* r = InvokeObj(G.mFhMaxRes, nullptr, av, &e);
            if (!e && r) rCap = *(int*)((char*)r + 0x10);
        }
        s_capMag = std::max(0, mCap);
        s_capRes = std::max(0, rCap);
        InterlockedExchange(&g_activeMagCap, s_capMag);
        InterlockedExchange(&g_activeResCap, s_capRes);
    }

    int curMag = Rd<int>(w, 0x16C);
    int curRes = Rd<int>(w, 0x170);
    // Keep +0xB0 = 0 for multi-round guns so cjy.baxf runs its normal fire/enchantment/shot-event path cleanly!
    // Only use +0xB0 = 1 for 1-round weapons so they don't immediately enter auto-reload after firing.
    if (C.infMag) {
        if (s_capMag == 1) {
            Wr<unsigned char>(w, 0xB0, 1);
            s_lastInfW = w;
        } else if (Rd<unsigned char>(w, 0xB0) != 0) {
            Wr<unsigned char>(w, 0xB0, 0);
        }
        if (s_capMag > 0 && curMag < s_capMag) {
            int newRes = (C.infReserve && s_capRes > 0 && curRes < s_capRes) ? s_capRes : curRes;
            if (G.mGunSetAmmo) {
                void* av[2] = { &s_capMag, &newRes };
                Il2CppObject* e = nullptr;
                InvokeObj(G.mGunSetAmmo, w, av, &e);
            } else {
                Wr<int>(w, 0x16C, s_capMag);
                if (newRes != curRes) Wr<int>(w, 0x170, newRes);
            }
            curMag = s_capMag;
            curRes = newRes;
        }
    }
    if (C.infReserve && s_capRes > 0 && curRes < s_capRes) {
        if (G.mGunSetAmmo) {
            void* av[2] = { &curMag, &s_capRes };
            Il2CppObject* e = nullptr;
            InvokeObj(G.mGunSetAmmo, w, av, &e);
        } else {
            Wr<int>(w, 0x170, s_capRes);
        }
    }
}

static void TickFlyNoclipOnMainThread() {
    if (!g_running || (!C.fly && !C.noclip)) return;
    if (!G.bz || !UnityAlive(G.bz) || IsBadReadPtr(G.bz, 0x110)) return;
    void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
    if (!motor || !UnityAlive(motor) || IsBadReadPtr(motor, 0x240)) return;
    if (C.noclip) {
        Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_COLL, 0);
    }
    if (C.fly) {
        V3 zero{ 0.f, 0.f, 0.f };
        Wr<V3>(G.bz, OFF_BZ_GRAVITY, zero);
        Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_GROUND, 0);
        Wr<unsigned char>(motor, OFF_MOTOR_GROUND_FOUND, 0);
        Wr<unsigned char>(motor, OFF_MOTOR_GROUND_STABLE, 0);
        float spd = std::max(2.f, std::min(40.f, C.flySpeed));
        bool up = !g_menuOpen && ((GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0);
        bool dn = !g_menuOpen && ((GetAsyncKeyState(VK_NEXT)  & 0x8000) != 0);
        float vy = up ? spd : (dn ? -spd : 0.f);
        Wr<float>(motor, OFF_MOTOR_VEL_Y, vy);
    }
}

static void TickPlayerSpeedOnMainThread() {
    if (!g_running || !G.mBzSetSpeed) return;
    static void* s_lastBz = nullptr;
    static float s_lastMul = 1.f;
    static Il2CppString* s_spdKey = nullptr;
    if (!G.bz || !UnityAlive(G.bz) || IsBadReadPtr(G.bz, 0xF0)) { s_lastBz = nullptr; return; }
    float want = std::max(1.f, std::min(20.f, C.playerSpeedMul));
    if (G.bz == s_lastBz && fabsf(want - s_lastMul) < 0.01f) return;
    if (!s_spdKey && g_api.string_new) s_spdKey = g_api.string_new("mortuus_mod_spd");
    if (!s_spdKey) return;
    float mCopy = want;
    void* av[2] = { s_spdKey, &mCopy };
    Il2CppObject* exc = nullptr;
    InvokeObj(G.mBzSetSpeed, G.bz, av, &exc);
    if (!exc) {
        s_lastBz = G.bz;
        s_lastMul = want;
        L("playerSpeed [MT]: bz=%p mul=x%.2f (bcjy=%.3f)", (void*)G.bz, want, Rd<float>(G.bz, 0xE0));
    }
}

static void SetViewmodelHiddenOnMainThread(bool hide) {
    if (!G.bz || !UnityAlive(G.bz) || !G.bvv || !UnityAlive(G.bvv)) return;
    if (!G.cFh || !G.mFhDya || !G.cRenderer || !G.mCompGetCh) return;
    if (!G.mRndForceOff && !G.mRndSetEnabled) return;
    Il2CppObject* e = nullptr;
    Il2CppObject* fh = InvokeObj(G.mFhDya, nullptr, nullptr, &e);
    if (e || !fh || !UnityAlive(fh) || IsBadReadPtr(fh, 0x40)) return;
    void* rendTy = (void*)g_api.type_get_object(g_api.class_get_type(G.cRenderer));
    if (!rendTy) return;
    auto applyTree = [&](void* comp) {
        if (!comp || !UnityAlive(comp)) return;
        unsigned char incInact = 1;
        void* av[2] = { rendTy, &incInact };
        Il2CppObject* ce = nullptr;
        Il2CppObject* arr = InvokeObj(G.mCompGetCh, comp, av, &ce);
        if (ce || !arr) return;
        size_t n = g_api.array_length(arr);
        for (size_t i = 0; i < n; ++i) {
            void* r = Rd<void*>(arr, 0x20 + i * 8);
            if (!r || !UnityAlive(r)) continue;
            if (G.mRndForceOff) {
                unsigned char off = hide ? 1 : 0;
                void* rv[1] = { &off };
                Il2CppObject* re = nullptr;
                InvokeObj(G.mRndForceOff, r, rv, &re);
            } else if (G.mRndSetEnabled) {
                unsigned char en = hide ? 0 : 1;
                void* rv[1] = { &en };
                Il2CppObject* re = nullptr;
                InvokeObj(G.mRndSetEnabled, r, rv, &re);
            }
        }
    };
    void* gun  = Rd<void*>(fh, 0x20);
    void* arms = Rd<void*>(fh, 0x28);
    applyTree(arms);
    applyTree(gun);
}

static void TickThirdPersonOnMainThread() {
    static bool s_wasTp = false;
    static void* s_lastCa = nullptr;
    static void* s_lastBz = nullptr;
    static uintptr_t s_tpGoGc = 0;       // GC-pinned GameObject("MortuusModTPBody") (Unity 6: 64-bit Il2CppGCHandle!)
    static uintptr_t s_tpTrGc = 0;       // GC-pinned Transform
    static uintptr_t s_tpAvatarGc = 0;   // GC-pinned bda managed avatar
    static std::string s_tpLastGun;
    static V3 s_tpPrevPos{};
    static bool s_tpHavePrev = false;
    static ULONGLONG s_tpLastMs = 0;
    static bool s_tpVmHidden = false;
    static int s_tpVmTick = 0;
    static float s_tpAaYaw = 0.f;
    static float s_tpAaDir = 1.f;

    auto getPinned = [](uintptr_t h) -> Il2CppObject* {
        return (h && g_gcGet) ? g_gcGet(h) : nullptr;
    };
    auto releaseHandlesOnly = [&]() {
        // Safe during scene unload / returning to Main Menu: NEVER invoke Unity/bcy methods on torn-down scene!
        if (s_tpAvatarGc && g_gcFree) { g_gcFree(s_tpAvatarGc); s_tpAvatarGc = 0; }
        if (s_tpTrGc     && g_gcFree) { g_gcFree(s_tpTrGc);     s_tpTrGc     = 0; }
        if (s_tpGoGc     && g_gcFree) { g_gcFree(s_tpGoGc);     s_tpGoGc     = 0; }
        g_liveTpAvatar = nullptr;
        s_lastBz = nullptr;
        s_lastCa = nullptr;
        s_wasTp = false;
        s_tpVmHidden = false;
        s_tpHavePrev = false;
        s_tpLastGun.clear();
        S.haveTpBase = false;
    };
    auto destroyLocalBodyInMatch = [&]() {
        // Safe ONLY while still inside a live gameplay scene (toggling TP off or END unload in-match)
        Il2CppObject* go = getPinned(s_tpGoGc);
        if (go && UnityAlive(go) && G.mObjDestroy) {
            void* av[1] = { go };
            Il2CppObject* e = nullptr;
            InvokeObj(G.mObjDestroy, nullptr, av, &e);
        }
        if (s_tpAvatarGc && g_gcFree) { g_gcFree(s_tpAvatarGc); s_tpAvatarGc = 0; }
        if (s_tpTrGc     && g_gcFree) { g_gcFree(s_tpTrGc);     s_tpTrGc     = 0; }
        if (s_tpGoGc     && g_gcFree) { g_gcFree(s_tpGoGc);     s_tpGoGc     = 0; }
        g_liveTpAvatar = nullptr;
        s_lastBz = nullptr;
        s_tpLastGun.clear();
        s_tpHavePrev = false;
        if (s_tpVmHidden) {
            SetViewmodelHiddenOnMainThread(false);
            s_tpVmHidden = false;
        }
    };

    // Strict live-match check: if leaving match -> Main Menu (bz/ca/bvv/waves torn down), ONLY drop GC pins!
    bool bzAlive = (G.bz && UnityAlive(G.bz) && !IsBadReadPtr(G.bz, 0x80));
    void* ca = bzAlive ? Rd<void*>(G.bz, 0x28) : nullptr;
    bool caAlive = (ca && UnityAlive(ca) && !IsBadReadPtr(ca, 0xB8));
    bool matchAlive = bzAlive && caAlive && (G.bvv && UnityAlive(G.bvv)) && (G.waves && UnityAlive(G.waves));
    if (!matchAlive) {
        if (s_wasTp || s_tpAvatarGc || s_tpGoGc || s_tpVmHidden || S.haveTpBase) {
            L("thirdPerson [MT]: scene ended -> releasing GC handles safely (no scene calls)");
            releaseHandlesOnly();
        }
        return;
    }

    void* ucam = Rd<void*>(ca, 0x20);
    if (!ucam || !UnityAlive(ucam)) ucam = G.cam;
    if (!ucam || !UnityAlive(ucam)) {
        if (s_wasTp || s_tpAvatarGc || s_tpGoGc) releaseHandlesOnly();
        return;
    }
    if (!S.haveTpBase || ca != s_lastCa) {
        S.caDef       = Rd<float>(ca, 0x34);
        S.caMin       = Rd<float>(ca, 0x38);
        S.caMax       = Rd<float>(ca, 0x3C);
        S.caDistSharp = Rd<float>(ca, 0x44);
        S.caObsMask   = Rd<int>(ca, 0x68);
        S.caFrmX      = Rd<float>(ca, 0x28);
        S.caFrmY      = Rd<float>(ca, 0x2C);
        S.caBcko      = Rd<unsigned char>(ca, 0xA0);
        if (G.mCamGetFov) {
            Il2CppObject* e = nullptr;
            Il2CppObject* r = InvokeObj(G.mCamGetFov, ucam, nullptr, &e);
            if (!e && r) {
                float fv = *(float*)((char*)r + 0x10);
                if (fv >= 30.f && fv <= 140.f) S.camBaseFov = fv;
            }
        }
        S.haveTpBase = true;
        s_lastCa = ca;
    }

    if (C.thirdPerson && g_running) {
        float dist = std::max(1.f, std::min(12.f, C.tpDist));
        float fov  = std::max(45.f, std::min(120.f, C.tpFov));
        // 1) Pull camera smoothly behind & over right shoulder of the real player body
        Wr<float>(ca, 0x38, 0.5f);      // MinDistance
        Wr<float>(ca, 0x3C, 15.0f);     // MaxDistance
        Wr<float>(ca, 0x34, dist);      // DefaultDistance
        Wr<float>(ca, 0x44, 18.0f);     // DistanceMovementSharpness
        Wr<int>(ca, 0x68, 1);           // ObstructionLayers = Layer 0 (Default walls only)
        Wr<unsigned char>(ca, 0xA0, 0); // bcko = 0 (unlock distance)
        Wr<float>(ca, 0x9C, dist);      // TargetDistance
        if (!s_wasTp) Wr<float>(ca, 0xA4, dist);
        Wr<float>(ca, 0x28, 0.45f);     // FollowPointFraming.x (over-shoulder)
        Wr<float>(ca, 0x2C, 0.16f);     // FollowPointFraming.y
        if (G.mCamSetFov) {
            float fv = fov; void* av[1] = { &fv }; Il2CppObject* e = nullptr;
            InvokeObj(G.mCamSetFov, ucam, av, &e);
        }

        // 2) Spawn GC-pinned official 3D player avatar (bcy) at local bz world position
        Il2CppObject* curGo = getPinned(s_tpGoGc);
        Il2CppObject* curTr = getPinned(s_tpTrGc);
        Il2CppObject* curAv = getPinned(s_tpAvatarGc);
        bool avTreeAlive = (curGo && UnityAlive(curGo) && curTr && UnityAlive(curTr) && curAv && !IsBadReadPtr(curAv, 0x1D0));
        if (avTreeAlive) {
            void* rootTr = Rd<void*>(curAv, 0x1C0);
            if (!rootTr || !UnityAlive(rootTr)) avTreeAlive = false;
        }
        if (s_lastBz != G.bz || !avTreeAlive) {
            destroyLocalBodyInMatch();
            if (g_gcNew && g_gcGet && g_gcFree && G.cBcy && G.mBcyCreate && G.cGameObject && G.mGoCtor && G.mGoGetTr && g_api.object_new && g_api.string_new) {
                Il2CppObject* go = g_api.object_new(G.cGameObject);
                Il2CppString* nm = g_api.string_new("MortuusModTPBody");
                void* cav[1] = { nm }; Il2CppObject* e = nullptr;
                if (go) InvokeObj(G.mGoCtor, go, cav, &e);
                Il2CppObject* tr = (!e && go && UnityAlive(go)) ? InvokeObj(G.mGoGetTr, go, nullptr, &e) : nullptr;
                if (!e && tr && UnityAlive(tr)) {
                    int slot = 0;
                    int look = 5; // bcy.Look.ReconBlocky
                    void* bav[3] = { tr, &slot, &look }; e = nullptr;
                    Il2CppObject* av = InvokeObj(G.mBcyCreate, nullptr, bav, &e);
                    if (!e && av) {
                        s_tpGoGc     = g_gcNew(go, false);
                        s_tpTrGc     = g_gcNew(tr, false);
                        s_tpAvatarGc = g_gcNew(av, false);
                        g_liveTpAvatar = av;
                        s_lastBz = G.bz;
                        s_tpLastGun.clear();
                        curGo = go; curTr = tr; curAv = av; avTreeAlive = true;
                        if (G.mBcySetTag) {
                            Il2CppString* emptyTag = g_api.string_new("");
                            void* tav[1] = { emptyTag }; Il2CppObject* te = nullptr;
                            InvokeObj(G.mBcySetTag, av, tav, &te);
                        }
                        if (g_hasAppliedLook && !g_appliedLookStr.empty() && g_api.string_new) {
                            Il2CppString* ls = g_api.string_new(g_appliedLookStr.c_str());
                            if (ls) {
                                Il2CppObject* le = nullptr;
                                if (G.mBwvFromStr && G.mBdaSetLookBwv) {
                                    void* fav[1] = { ls };
                                    Il2CppObject* bv = InvokeObj(G.mBwvFromStr, nullptr, fav, &le);
                                    if (!le && bv) { void* bav2[1] = { bv }; InvokeObj(G.mBdaSetLookBwv, av, bav2, &le); }
                                } else if (G.mBdaSetLookStr) {
                                    void* sav[1] = { ls };
                                    InvokeObj(G.mBdaSetLookStr, av, sav, &le);
                                }
                            }
                        }
                        L("thirdPerson [MT]: spawned GC-pinned local 3D body bcy=%p go=%p", (void*)av, (void*)go);
                    } else if (go && UnityAlive(go) && G.mObjDestroy) {
                        void* dav[1] = { go }; Il2CppObject* de = nullptr;
                        InvokeObj(G.mObjDestroy, nullptr, dav, &de);
                    }
                }
            }
        }

        // 3) Hide floating camera-attached FPS arms & gun renderers
        bool gunChanged = false;
        std::string curGunStr;
        if (G.mNpCurGun) {
            Il2CppObject* e = nullptr;
            Il2CppObject* gs = InvokeObj(G.mNpCurGun, nullptr, nullptr, &e);
            if (!e && gs) curGunStr = ReadIl2CppAscii(gs);
        }
        if (!curGunStr.empty() && curGunStr != s_tpLastGun) {
            gunChanged = true;
            s_tpLastGun = curGunStr;
            if (avTreeAlive && curAv && G.mBcySetGun && g_api.string_new) {
                Il2CppString* s = g_api.string_new(curGunStr.c_str());
                void* gav[1] = { s }; Il2CppObject* ge = nullptr;
                InvokeObj(G.mBcySetGun, curAv, gav, &ge);
            }
        }
        if (!s_tpVmHidden || gunChanged || (++s_tpVmTick >= 15)) {
            s_tpVmTick = 0;
            SetViewmodelHiddenOnMainThread(true);
            s_tpVmHidden = true;
        }

        // 4) Sync local 3D body position, facing yaw, and procedural walk/sprint/crouch/aim animation
        if (avTreeAlive && curTr && UnityAlive(curTr) && curAv && G.mGetTransform && G.mGetPosition && G.mSetPosition) {
            Il2CppObject* bzTr = InvokeObj(G.mGetTransform, G.bz, nullptr, nullptr);
            V3 bzPos{};
            if (bzTr && UnityAlive(bzTr) && GetV3(G.mGetPosition, bzTr, &bzPos)) {
                ULONGLONG now = (ULONGLONG)GetTickCount();
                float dt = (s_tpLastMs == 0) ? 0.016f : std::max(0.002f, std::min(0.1f, (float)(now - s_tpLastMs) * 0.001f));
                s_tpLastMs = now;

                V3 vel{ 0.f, 0.f, 0.f };
                if (s_tpHavePrev) {
                    vel.x = (bzPos.x - s_tpPrevPos.x) / dt;
                    vel.y = (bzPos.y - s_tpPrevPos.y) / dt;
                    vel.z = (bzPos.z - s_tpPrevPos.z) / dt;
                    if (fabsf(vel.x) > 80.f || fabsf(vel.y) > 80.f || fabsf(vel.z) > 80.f) vel = { 0.f, 0.f, 0.f };
                }
                s_tpPrevPos = bzPos;
                s_tpHavePrev = true;

                float bodyYaw = 0.f, bodyPitch = 0.f;
                if (G.mTrGetFwd) {
                    Il2CppObject* camTr = InvokeObj(G.mGetTransform, ucam, nullptr, nullptr);
                    V3 fwd{};
                    if (camTr && UnityAlive(camTr) && GetV3(G.mTrGetFwd, camTr, &fwd)) {
                        bodyYaw = atan2f(fwd.x, fwd.z) * 57.2957795f;
                        float fy = std::max(-0.999f, std::min(0.999f, fwd.y));
                        bodyPitch = asinf(fy) * 57.2957795f;
                    }
                }
                if (C.antiAim) {
                    float mn = std::min(C.aaMinYaw, C.aaMaxYaw);
                    float mx = std::max(C.aaMinYaw, C.aaMaxYaw);
                    float span = mx - mn;
                    if (span >= 359.f) {
                        s_tpAaYaw += C.aaYawSpeed * dt;
                        while (s_tpAaYaw > 180.f) s_tpAaYaw -= 360.f;
                        while (s_tpAaYaw < -180.f) s_tpAaYaw += 360.f;
                    } else if (span > 0.5f) {
                        s_tpAaYaw += s_tpAaDir * C.aaYawSpeed * dt;
                        if (s_tpAaYaw > mx) { s_tpAaYaw = mx; s_tpAaDir = -1.f; }
                        if (s_tpAaYaw < mn) { s_tpAaYaw = mn; s_tpAaDir = 1.f; }
                    } else {
                        s_tpAaYaw = mn;
                    }
                    bodyYaw = C.aaBaseYaw + s_tpAaYaw;
                    bodyPitch = std::max(-90.f, std::min(90.f, C.aaPitch));
                }

                void* pav[1] = { &bzPos }; Il2CppObject* pe = nullptr;
                InvokeObj(G.mSetPosition, curTr, pav, &pe);
                if (G.mTrSetRot && G.mQuatEuler) {
                    float rx = 0.f, ry = bodyYaw, rz = 0.f;
                    void* eav[3] = { &rx, &ry, &rz }; Il2CppObject* qe = nullptr;
                    Il2CppObject* qBox = InvokeObj(G.mQuatEuler, nullptr, eav, &qe);
                    if (!qe && qBox) {
                        void* rav[1] = { (char*)qBox + 0x10 };
                        InvokeObj(G.mTrSetRot, curTr, rav, &qe);
                    }
                }

                if (G.mBcyAnimate) {
                    float crouchT = Rd<float>(G.bz, 0x74);
                    unsigned char crouched = (crouchT > 0.35f) ? 1 : 0;
                    void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
                    bool grounded = (motor && !IsBadReadPtr(motor, 0xA0)) ? (Rd<unsigned char>(motor, OFF_MOTOR_GROUND_FOUND) != 0) : true;
                    float hSpd = sqrtf(vel.x * vel.x + vel.z * vel.z);
                    unsigned char moveByte = 0;
                    if (!grounded) moveByte = 2;
                    else if (hSpd > 5.0f) moveByte = 1;
                    int life = 0;
                    float rev = 0.f;
                    unsigned char paused = 0;
                    void* aav[8] = { &vel, &moveByte, &crouched, &bodyPitch, &life, &rev, &paused, &dt };
                    Il2CppObject* ae = nullptr;
                    InvokeObj(G.mBcyAnimate, curAv, aav, &ae);
                }
            }
        }

        if (!s_wasTp) {
            s_wasTp = true;
            L("thirdPerson [MT]: ON dist=%.1f fov=%.0f ca=%p ucam=%p", dist, fov, ca, ucam);
        }
    } else if (s_wasTp || s_tpAvatarGc || s_tpGoGc || s_tpVmHidden) {
        s_wasTp = false;
        destroyLocalBodyInMatch();
        Wr<float>(ca, 0x38, S.caMin);
        Wr<float>(ca, 0x3C, S.caMax);
        Wr<float>(ca, 0x34, S.caDef);
        Wr<float>(ca, 0x44, S.caDistSharp);
        Wr<int>(ca, 0x68, S.caObsMask);
        Wr<unsigned char>(ca, 0xA0, S.caBcko);
        Wr<float>(ca, 0x9C, S.caDef);
        Wr<float>(ca, 0xA4, S.caDef);
        Wr<float>(ca, 0x28, S.caFrmX);
        Wr<float>(ca, 0x2C, S.caFrmY);
        if (G.mCamSetFov) {
            float fv = S.camBaseFov; void* av[1] = { &fv }; Il2CppObject* e = nullptr;
            InvokeObj(G.mCamSetFov, ucam, av, &e);
        }
        L("thirdPerson [MT]: OFF restored fov=%.1f", S.camBaseFov);
    }
}

static void TickMultiplayerOnMainThread() {
    if (!g_running) return;
    // 1. Local self-freeze clamp (from Host policyFreeze OR incoming MOD "frz" command)
    bool shouldFreezeSelf = (!g_mpIsHost && g_hostPolicyFreeze) || g_remoteFrozenMe;
    if (shouldFreezeSelf && G.bz && UnityAlive(G.bz) && !IsBadReadPtr(G.bz, 0x30)) {
        void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
        if (motor && UnityAlive(motor) && !IsBadReadPtr(motor, 0x210)) {
            Wr<float>(motor, OFF_MOTOR_VEL_X, 0.f);
            Wr<float>(motor, OFF_MOTOR_VEL_Y, 0.f);
            Wr<float>(motor, OFF_MOTOR_VEL_Z, 0.f);
            if (g_remoteFrozenMe && G.mMotorSetPos) {
                unsigned char bypass = 1; V3 fp = g_remoteFrozenPos;
                void* av[2] = { &fp, &bypass }; Il2CppObject* e = nullptr;
                InvokeObj(G.mMotorSetPos, motor, av, &e);
            }
        }
    }

    // 1b. 60Hz live teammate snapshot (for Radar & Teammate ESP)
    if ((C.radarOn || C.espTeammates) && G.fNetPlayerAll && g_mateCsInit) {
        void* npAll = nullptr; void* npLoc = nullptr;
        g_api.field_static_get_value(G.fNetPlayerAll, &npAll);
        if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
        std::vector<TeammateSnap> mates;
        if (npAll && !IsBadReadPtr(npAll, 0x20)) {
            void* items = Rd<void*>(npAll, 0x10);
            int sz = Rd<int>(npAll, 0x18);
            for (int i = 0; i < sz && items && i < 16; ++i) {
                void* np = Rd<void*>(items, 0x20 + (size_t)i * 8);
                if (!np || np == npLoc || !UnityAlive(np) || IsBadReadPtr(np, 0x108)) continue;
                Il2CppObject* tr = G.mGetTransform ? InvokeObj(G.mGetTransform, np, nullptr, nullptr) : nullptr;
                V3 p{};
                if (!tr || !UnityAlive(tr) || !GetV3(G.mGetPosition, tr, &p)) continue;
                TeammateSnap ms;
                ms.npPtr = np;
                ms.pos = p;
                ms.alive = (Rd<unsigned char>(np, 0x6D) != 0);
                ms.lifeState = (int)Rd<unsigned char>(np, 0x72);
                void* bcz = Rd<void*>(np, 0xE8);
                if (bcz && !IsBadReadPtr(bcz, 0x78)) ms.name = ReadIl2CppAscii(Rd<void*>(bcz, 0x68), 48);
                if (ms.name.empty()) ms.name = "Mate #" + std::to_string(i + 1);
                void* rCdv = Rd<void*>(np, 0xF8);
                if (rCdv && UnityAlive(rCdv) && !IsBadReadPtr(rCdv, 0x60)) {
                    ms.hp = Rd<float>(rCdv, OFF_BVV_HP);
                    ms.maxHp = std::max(1.f, Rd<float>(rCdv, OFF_BVV_MAXHP));
                }
                mates.push_back(std::move(ms));
            }
        }
        if (TryEnterCriticalSection(&g_mateCs)) {
            g_mates = std::move(mates);
            LeaveCriticalSection(&g_mateCs);
        }
    } else if (g_mateCsInit && !g_mates.empty()) {
        if (TryEnterCriticalSection(&g_mateCs)) { g_mates.clear(); LeaveCriticalSection(&g_mateCs); }
    }

    // 2. Fast ~7Hz Steam Lobby "mm_cmd" Command Relay (publish pending + consume incoming MOD commands)
    DWORD now = GetTickCount();
    static DWORD lastCmdPoll = 0;
    static std::map<uint64_t, uint32_t> s_seenCmdSeq;
    if ((now - lastCmdPoll >= 150 || !g_pendingMpCmd.empty()) && G.mBdnLobby && G.cLobby && g_api.string_new) {
        lastCmdPoll = now;
        Il2CppObject* ec = nullptr;
        Il2CppObject* lobBox = InvokeObj(G.mBdnLobby, nullptr, nullptr, &ec);
        if (!ec && lobBox && !IsBadReadPtr(lobBox, 0x18) && Rd<uint64_t>(lobBox, 0x10) != 0) {
            void* lobVal = (char*)lobBox + 0x10;
            // Publish outgoing command
            if (!g_pendingMpCmd.empty()) {
                Il2CppString* sk = g_api.string_new("mm_cmd");
                Il2CppString* sv = g_api.string_new(g_pendingMpCmd.c_str());
                if (sk && sv) {
                    void* av[2] = { sk, sv }; Il2CppObject* ep = nullptr;
                    if (g_mpIsHost && G.mLobbySetData) InvokeObj(G.mLobbySetData, lobVal, av, &ep);
                    else if (G.mLobbySetMemData) InvokeObj(G.mLobbySetMemData, lobVal, av, &ep);
                }
                g_pendingMpCmd.clear();
            }
            // Helper to parse and execute an incoming "mm_cmd" string
            auto handleCmd = [&](uint64_t senderId, const std::string& raw, bool fromHost) {
                if (raw.empty()) return;
                if (!fromHost && g_hostPolicyAntiCrash) return; // Host Anti-Crash blocks non-host MOD commands!
                uint32_t seq = 0; char op[16]{}; unsigned long long dst = 0; float cx = 0.f, cy = 0.f, cz = 0.f; int iv = 0;
                if (sscanf(raw.c_str(), "s=%u;o=%15[^;];d=%llu;x=%f;y=%f;z=%f;v=%d", &seq, op, &dst, &cx, &cy, &cz, &iv) < 3) return;
                if (seq == 0) return;
                auto it = s_seenCmdSeq.find(senderId);
                if (it == s_seenCmdSeq.end()) {
                    // First time seeing this sender: record baseline seq without replaying stale old commands
                    s_seenCmdSeq[senderId] = seq;
                    return;
                }
                if (seq <= it->second) return;
                it->second = seq;
                if (dst != 0 && g_mySteamId != 0 && dst != g_mySteamId) return;
                if (strcmp(op, "tp") == 0) {
                    void* bz = ResolvePlayerBzOnMainThread();
                    void* motor = (bz && UnityAlive(bz) && !IsBadReadPtr(bz, 0x110)) ? Rd<void*>(bz, OFF_BZ_MOTOR) : nullptr;
                    if (motor && UnityAlive(motor)) {
                        if (!G.mMotorSetPos) { Il2CppClass* mc = g_api.object_get_class((Il2CppObject*)motor); if (mc) G.mMotorSetPos = FindMethod(mc, "crh", 2); }
                        if (G.mMotorSetPos) {
                            V3 dstP{ cx, cy, cz }; unsigned char byp = 1; void* av[2] = { &dstP, &byp }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mMotorSetPos, motor, av, &e);
                            Wr<float>(motor, OFF_MOTOR_VEL_X, 0.f); Wr<float>(motor, OFF_MOTOR_VEL_Y, 0.f); Wr<float>(motor, OFF_MOTOR_VEL_Z, 0.f);
                            L("mm_cmd: executed TP -> (%.1f,%.1f,%.1f)", cx, cy, cz);
                        }
                    }
                } else if (strcmp(op, "frz") == 0) {
                    void* bz = ResolvePlayerBzOnMainThread();
                    V3 p = g_camPos;
                    if (bz) GetCompPos(bz, &p);
                    g_remoteFrozenPos = p;
                    g_remoteFrozenMe = true;
                    L("mm_cmd: executed FREEZE at (%.1f,%.1f,%.1f)", p.x, p.y, p.z);
                } else if (strcmp(op, "unfrz") == 0) {
                    g_remoteFrozenMe = false;
                    L("mm_cmd: executed UNFREEZE");
                } else if (strcmp(op, "pts") == 0 && iv > 0 && iv <= 500000) {
                    if (g_scoreObj && UnityAlive(g_scoreObj) && G.mScoreEie) { void* av[1] = { &iv }; Il2CppObject* e = nullptr; InvokeObj(G.mScoreEie, g_scoreObj, av, &e); }
                    L("mm_cmd: executed PTS +%d scoreObj=%p", iv, g_scoreObj);
                } else if (strcmp(op, "rev") == 0) {
                    QueueMtJob(MT_REVIVE);
                    L("mm_cmd: executed REVIVE");
                } else if (strcmp(op, "kill") == 0) {
                    if (G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x60)) {
                        Wr<unsigned char>(G.bvv, OFF_BVV_INVULN, 0);
                        Wr<float>(G.bvv, OFF_BVV_HP, 0.f);
                    }
                    L("mm_cmd: executed KILL");
                }
            };
            // Poll Host's Lobby.GetData("mm_cmd") when we are NOT Host
            if (!g_mpIsHost && G.mLobbyGetData) {
                Il2CppString* sk = g_api.string_new("mm_cmd");
                if (sk) {
                    void* av[1] = { sk }; Il2CppObject* eg = nullptr;
                    Il2CppObject* rv = InvokeObj(G.mLobbyGetData, lobVal, av, &eg);
                    if (!eg && rv) handleCmd(1ull, ReadIl2CppAscii(rv, 160), true);
                }
            }
            // Poll non-host members' "mm_cmd" when Host Anti-Crash is OFF
            if (!g_hostPolicyAntiCrash && G.mLobbyMembers && G.mLobbyGetMemData) {
                Il2CppObject* em = nullptr;
                Il2CppObject* memEnum = InvokeObj(G.mLobbyMembers, lobVal, nullptr, &em);
                if (!em && memEnum) {
                    Il2CppClass* ecc = g_api.object_get_class(memEnum);
                    const MethodInfo* mGetEn = ecc ? FindMethod(ecc, "GetEnumerator", 0) : nullptr;
                    Il2CppObject* itObj = mGetEn ? InvokeObj(mGetEn, memEnum, nullptr, &em) : nullptr;
                    if (!em && itObj) {
                        Il2CppClass* ic = g_api.object_get_class(itObj);
                        const MethodInfo* mMove = ic ? FindMethod(ic, "MoveNext", 0) : nullptr;
                        const MethodInfo* mCurr = ic ? FindMethod(ic, "get_Current", 0) : nullptr;
                        Il2CppString* skCmd = g_api.string_new("mm_cmd");
                        for (int guard = 0; guard < 16 && mMove && mCurr && skCmd; ++guard) {
                            Il2CppObject* e3 = nullptr;
                            Il2CppObject* rM = InvokeObj(mMove, itObj, nullptr, &e3);
                            if (e3 || !rM || *(unsigned char*)((char*)rM + 0x10) == 0) break;
                            Il2CppObject* frBox = InvokeObj(mCurr, itObj, nullptr, &e3);
                            if (e3 || !frBox || IsBadReadPtr(frBox, 0x18)) continue;
                            uint64_t sid = Rd<uint64_t>(frBox, 0x10);
                            if (sid == 0 || sid == g_mySteamId) continue;
                            void* av[2] = { (char*)frBox + 0x10, skCmd };
                            Il2CppObject* rC = InvokeObj(G.mLobbyGetMemData, lobVal, av, &e3);
                            if (!e3 && rC) handleCmd(sid, ReadIl2CppAscii(rC, 160), false);
                        }
                    }
                }
            }
        }
    }

    // 3. Steam Lobby MOD beacon + policy sync + player list snapshot (every 1000ms)
    static DWORD lastMpSync = 0;
    if (now - lastMpSync < 1000) return;
    lastMpSync = now;

    MpSnapshot snap;
    bool isClient = false;
    if (G.mBdfIsClient) {
        Il2CppObject* e = nullptr;
        Il2CppObject* r = InvokeObj(G.mBdfIsClient, nullptr, nullptr, &e);
        if (!e && r) isClient = (*(unsigned char*)((char*)r + 0x10) != 0);
    }
    bool isHost = !isClient; // true in Solo AND when MP host; false ONLY for remote MP clients!
    bool inLobby = false;
    bool polAf = false, polAc = false, polFrz = false;

    // Steam Lobby presence + host policy + member mod detection
    if (G.mBdnLobby && G.cLobby && g_api.string_new) {
        Il2CppObject* e = nullptr;
        Il2CppObject* lobBox = InvokeObj(G.mBdnLobby, nullptr, nullptr, &e);
        if (!e && lobBox && !IsBadReadPtr(lobBox, 0x18)) {
            uint64_t lobId = Rd<uint64_t>(lobBox, 0x10);
            if (lobId != 0) {
                inLobby = true;
                void* lobVal = (char*)lobBox + 0x10; // unboxed struct pointer for ValueType instance methods!
                // 3a. Broadcast self MOD beacon ("mm_v" = "37")
                if (G.mLobbySetMemData) {
                    Il2CppString* sk = g_api.string_new("mm_v");
                    Il2CppString* sv = g_api.string_new("37");
                    if (sk && sv) { void* av[2] = { sk, sv }; Il2CppObject* e2 = nullptr; InvokeObj(G.mLobbySetMemData, lobVal, av, &e2); }
                }
                // 3b. Determine host from Lobby.Owner.IsMe
                uint64_t ownerId = 0;
                if (G.mLobbyOwner) {
                    Il2CppObject* e2 = nullptr;
                    Il2CppObject* owBox = InvokeObj(G.mLobbyOwner, lobVal, nullptr, &e2);
                    if (!e2 && owBox && !IsBadReadPtr(owBox, 0x18)) {
                        ownerId = Rd<uint64_t>(owBox, 0x10);
                        if (G.mFriendIsMe) {
                            Il2CppObject* e3 = nullptr;
                            Il2CppObject* rMe = InvokeObj(G.mFriendIsMe, (char*)owBox + 0x10, nullptr, &e3);
                            if (!e3 && rMe) isHost = (*(unsigned char*)((char*)rMe + 0x10) != 0);
                        }
                    }
                }
                // 3c. Host writes policy; non-host reads policy
                if (isHost) {
                    polAf = C.antiFly; polAc = C.antiCrash; polFrz = (g_mpFreezeAll != 0);
                    if (G.mLobbySetData) {
                        char pbuf[64];
                        snprintf(pbuf, sizeof(pbuf), "af=%d;ac=%d;frz=%d", polAf ? 1 : 0, polAc ? 1 : 0, polFrz ? 1 : 0);
                        Il2CppString* sk = g_api.string_new("mm_pol");
                        Il2CppString* sv = g_api.string_new(pbuf);
                        if (sk && sv) { void* av[2] = { sk, sv }; Il2CppObject* e2 = nullptr; InvokeObj(G.mLobbySetData, lobVal, av, &e2); }
                    }
                } else if (G.mLobbyGetData) {
                    Il2CppString* sk = g_api.string_new("mm_pol");
                    if (sk) {
                        void* av[1] = { sk }; Il2CppObject* e2 = nullptr;
                        Il2CppObject* rv = InvokeObj(G.mLobbyGetData, lobVal, av, &e2);
                        if (!e2 && rv) {
                            std::string ps = ReadIl2CppAscii(rv, 64);
                            polAf  = (ps.find("af=1")  != std::string::npos);
                            polAc  = (ps.find("ac=1")  != std::string::npos);
                            polFrz = (ps.find("frz=1") != std::string::npos);
                        }
                    }
                }
                // 3d. Enumerate Lobby.Members & check who has this mod enabled
                if (G.mLobbyMembers && G.mLobbyGetMemData) {
                    Il2CppObject* e2 = nullptr;
                    Il2CppObject* memEnum = InvokeObj(G.mLobbyMembers, lobVal, nullptr, &e2);
                    if (!e2 && memEnum) {
                        Il2CppClass* ec = g_api.object_get_class(memEnum);
                        const MethodInfo* mGetEn = ec ? FindMethod(ec, "GetEnumerator", 0) : nullptr;
                        Il2CppObject* itObj = mGetEn ? InvokeObj(mGetEn, memEnum, nullptr, &e2) : nullptr;
                        if (!e2 && itObj) {
                            Il2CppClass* ic = g_api.object_get_class(itObj);
                            const MethodInfo* mMove = ic ? FindMethod(ic, "MoveNext", 0) : nullptr;
                            const MethodInfo* mCurr = ic ? FindMethod(ic, "get_Current", 0) : nullptr;
                            Il2CppString* skMod = g_api.string_new("mm_v");
                            for (int guard = 0; guard < 16 && mMove && mCurr; ++guard) {
                                Il2CppObject* e3 = nullptr;
                                Il2CppObject* rM = InvokeObj(mMove, itObj, nullptr, &e3);
                                if (e3 || !rM || *(unsigned char*)((char*)rM + 0x10) == 0) break;
                                Il2CppObject* frBox = InvokeObj(mCurr, itObj, nullptr, &e3);
                                if (e3 || !frBox || IsBadReadPtr(frBox, 0x18)) continue;
                                void* frVal = (char*)frBox + 0x10;
                                MpPlayerInfo pi;
                                pi.steamId = Rd<uint64_t>(frBox, 0x10);
                                pi.isHost = (ownerId != 0 && pi.steamId == ownerId);
                                if (G.mFriendIsMe) {
                                    Il2CppObject* rMe = InvokeObj(G.mFriendIsMe, frVal, nullptr, &e3);
                                    if (!e3 && rMe) pi.isMe = (*(unsigned char*)((char*)rMe + 0x10) != 0);
                                }
                                if (G.mFriendName) {
                                    Il2CppObject* rNm = InvokeObj(G.mFriendName, frVal, nullptr, &e3);
                                    if (!e3 && rNm) pi.name = ReadIl2CppAscii(rNm, 64);
                                }
                                if (pi.name.empty()) pi.name = "Player";
                                if (pi.isMe) {
                                    pi.hasMod = true;
                                    g_mySteamId = pi.steamId;
                                } else if (skMod) {
                                    void* av[2] = { frVal, skMod };
                                    Il2CppObject* rMd = InvokeObj(G.mLobbyGetMemData, lobVal, av, &e3);
                                    if (!e3 && rMd && !ReadIl2CppAscii(rMd, 16).empty()) pi.hasMod = true;
                                }
                                snap.players.push_back(std::move(pi));
                            }
                        }
                    }
                }
            }
        }
    }

    // Merge NetPlayer.All (works even in LAN / non-Steam MP matches)
    if (G.fNetPlayerAll) {
        void* npAll = nullptr; void* npLoc = nullptr;
        g_api.field_static_get_value(G.fNetPlayerAll, &npAll);
        if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
        if (npAll && !IsBadReadPtr(npAll, 0x20)) {
            void* items = Rd<void*>(npAll, 0x10);
            int sz = Rd<int>(npAll, 0x18);
            for (int i = 0; i < sz && items && i < 16; ++i) {
                void* np = Rd<void*>(items, 0x20 + (size_t)i * 8);
                if (!np || !UnityAlive(np) || IsBadReadPtr(np, 0xF8)) continue;
                std::string nm; int slot = -1;
                void* bcz = Rd<void*>(np, 0xE8);
                if (bcz && !IsBadReadPtr(bcz, 0x78)) {
                    nm = ReadIl2CppAscii(Rd<void*>(bcz, 0x68), 64);
                    slot = (int)Rd<unsigned char>(bcz, 0x70);
                }
                bool isMe = (np == npLoc);
                bool alive = (Rd<unsigned char>(np, 0x6D) != 0);
                int lifeState = (int)Rd<unsigned char>(np, 0x72);
                int pts = !IsBadReadPtr(np, 0xC8) ? Rd<int>(np, 0xAC) : 0;
                uint32_t netId = 0;
                if (G.mNpNetId) {
                    Il2CppObject* eN = nullptr;
                    Il2CppObject* rN = InvokeObj(G.mNpNetId, np, nullptr, &eN);
                    if (!eN && rN) netId = *(uint32_t*)((char*)rN + 0x10);
                }
                float hp = 100.f, maxHp = 100.f;
                void* rCdv = !IsBadReadPtr(np, 0x108) ? Rd<void*>(np, 0xF8) : nullptr;
                if (rCdv && UnityAlive(rCdv) && !IsBadReadPtr(rCdv, 0x60)) {
                    hp = Rd<float>(rCdv, OFF_BVV_HP);
                    maxHp = std::max(1.f, Rd<float>(rCdv, OFF_BVV_MAXHP));
                } else if (isMe && G.bvv && UnityAlive(G.bvv) && !IsBadReadPtr(G.bvv, 0x60)) {
                    hp = Rd<float>(G.bvv, OFF_BVV_HP);
                    maxHp = std::max(1.f, Rd<float>(G.bvv, OFF_BVV_MAXHP));
                }
                V3 pos{}; bool hasPos = false;
                if (G.mGetTransform && G.mGetPosition) {
                    Il2CppObject* tr = InvokeObj(G.mGetTransform, np, nullptr, nullptr);
                    if (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, &pos)) hasPos = true;
                }
                bool isFrz = (g_mpSingleFrozen.find(np) != g_mpSingleFrozen.end());
                bool merged = false;
                for (auto& pi : snap.players) {
                    if (pi.npPtr != nullptr) continue;
                    bool nameEq = (!nm.empty() && _stricmp(pi.name.c_str(), nm.c_str()) == 0);
                    if ((isMe && pi.isMe) || (!isMe && !pi.isMe && nameEq)) {
                        pi.slot = slot; pi.alive = alive; pi.lifeState = lifeState;
                        pi.hp = hp; pi.maxHp = maxHp; pi.points = pts; pi.netId = netId;
                        pi.pos = pos; pi.hasPos = hasPos; pi.frozen = isFrz; pi.npPtr = np;
                        merged = true; break;
                    }
                }
                if (!merged && !isMe) {
                    // Fallback: bind unmatched remote NetPlayer to first unmatched non-me Steam Lobby member!
                    for (auto& pi : snap.players) {
                        if (!pi.isMe && pi.npPtr == nullptr) {
                            pi.slot = slot; pi.alive = alive; pi.lifeState = lifeState;
                            pi.hp = hp; pi.maxHp = maxHp; pi.points = pts; pi.netId = netId;
                            pi.pos = pos; pi.hasPos = hasPos; pi.frozen = isFrz; pi.npPtr = np;
                            merged = true; break;
                        }
                    }
                }
                if (!merged) {
                    MpPlayerInfo pi;
                    pi.name = nm.empty() ? ("Player #" + std::to_string(i + 1)) : nm;
                    pi.slot = slot; pi.isMe = isMe; pi.isHost = (slot == 0);
                    pi.hasMod = isMe; pi.alive = alive; pi.lifeState = lifeState;
                    pi.hp = hp; pi.maxHp = maxHp; pi.points = pts; pi.netId = netId;
                    pi.pos = pos; pi.hasPos = hasPos; pi.frozen = isFrz; pi.npPtr = np;
                    snap.players.push_back(std::move(pi));
                }
            }
        }
    }

    InterlockedExchange(&g_mpIsHost, isHost ? 1 : 0);
    InterlockedExchange(&g_mpInLobby, inLobby ? 1 : 0);
    InterlockedExchange(&g_hostPolicyAntiFly, (!isHost && polAf) ? 1 : 0);
    InterlockedExchange(&g_hostPolicyAntiCrash, (!isHost && polAc) ? 1 : 0);
    InterlockedExchange(&g_hostPolicyFreeze, (!isHost && polFrz) ? 1 : 0);

    // Enforce host policies on non-host immediately
    if (!isHost && polAf) {
        if (C.fly) { C.fly = false; L("policy: fly disabled by host anti-fly"); }
        if (C.infAirDash) { C.infAirDash = false; L("policy: infAirDash disabled by host anti-fly"); }
        if (C.infDoubleJump) { C.infDoubleJump = false; L("policy: infDoubleJump disabled by host anti-fly"); }
        if (fabsf(C.jumpMul - 1.f) > 0.01f) { C.jumpMul = 1.f; L("policy: jumpMul reset by host anti-fly"); }
        if (fabsf(C.gravityMul - 1.f) > 0.01f) { C.gravityMul = 1.f; L("policy: gravityMul reset by host anti-fly"); }
    }
    if (!isHost && polAc) {
        if (C.oneHitKill) { C.oneHitKill = false; L("policy: oneHitKill disabled by host anti-crash"); }
        if (C.freezeZombies) { C.freezeZombies = false; L("policy: freezeZombies disabled by host anti-crash"); }
        if (C.autoClear) { C.autoClear = false; L("policy: autoClear disabled by host anti-crash"); }
        if (C.magnetOn) { C.magnetOn = false; L("policy: magnetOn disabled by host anti-crash"); }
        if (fabsf(C.zombieScaleMul - 1.f) > 0.01f) { C.zombieScaleMul = 1.f; L("policy: zombieScaleMul reset by host anti-crash"); }
        if (C.timeScaleOn) { C.timeScaleOn = false; L("policy: timeScaleOn disabled by host anti-crash"); }
        C.killAll = false;
    }
    if (!isHost && C.timeScaleOn) {
        C.timeScaleOn = false;
    }

    snap.inLobby = inLobby;
    snap.isHost = isHost;
    snap.policyAntiFly = polAf;
    snap.policyAntiCrash = polAc;
    snap.policyFreeze = polFrz;
    if (g_mpCsInit && TryEnterCriticalSection(&g_mpCs)) {
        g_mpSnap = std::move(snap);
        LeaveCriticalSection(&g_mpCs);
    }
}

// ---- v3.6.1 Main-Thread Parkour (HamunoPlayer root), Melee No-CD, Black Hole Magnet & Ghost Aggro-Clear ----
struct ParkourSaved {
    void* bz = nullptr;
    void* rootTr = nullptr;
    void* bu = nullptr;
    void* br = nullptr;
    void* bs = nullptr;
    void* ck = nullptr;
    void* co = nullptr;
    void* cj = nullptr;
    bool brAddedByMod = false;
    bool haveBs = false;
    int bsExtraJumps = 0;
    float bsAirJumpSpd = 0.f;
    bool haveJump = false;
    float bzJumpSpd = 10.f;
    bool wasDash = false;
    bool wasDJ = false;
    bool wasUnlock = false;
    bool wasJump = false;
    bool wasGrav = false;
    bool wasFly = false;
};
static ParkourSaved g_pk;

static Il2CppObject* GetCachedTypeObj(Il2CppClass* cls, Il2CppObject** slot, bool* inited) {
    if (!cls || !slot || !inited) return nullptr;
    if (!*inited) {
        *inited = true;
        if (g_api.runtime_class_init) g_api.runtime_class_init(cls);
        Il2CppType* t = g_api.class_get_type ? g_api.class_get_type(cls) : nullptr;
        if (t && g_api.type_get_object) *slot = g_api.type_get_object(t);
    }
    return *slot;
}
static void* GetCompOnObj(void* compOrTr, Il2CppClass* cls, Il2CppObject** slot, bool* inited) {
    if (!compOrTr || !UnityAlive(compOrTr) || !G.mCompGetComp) return nullptr;
    Il2CppObject* ty = GetCachedTypeObj(cls, slot, inited);
    if (!ty) return nullptr;
    void* av[1] = { ty }; Il2CppObject* e = nullptr;
    Il2CppObject* r = InvokeObj(G.mCompGetComp, compOrTr, av, &e);
    return (!e && r && UnityAlive(r)) ? (void*)r : nullptr;
}
static void SetBehEnabledMT(void* beh, bool on) {
    if (!beh || !UnityAlive(beh) || !G.mSetEnabled) return;
    unsigned char v = on ? 1 : 0;
    void* av[1] = { &v }; Il2CppObject* e = nullptr;
    InvokeObj(G.mSetEnabled, beh, av, &e);
}

static void RestoreParkourState() {
    if (g_pk.br && UnityAlive(g_pk.br) && !IsBadReadPtr(g_pk.br, 0x94)) {
        if (Rd<unsigned char>(g_pk.br, 0x50) != 0 && G.mBrEndDash) {
            Il2CppObject* e = nullptr; InvokeObj(G.mBrEndDash, g_pk.br, nullptr, &e);
        }
        if (S.haveBz) Wr<V3>(g_pk.br, 0x84, S.bzGravity);
        if (g_pk.brAddedByMod) SetBehEnabledMT(g_pk.br, false);
    }
    if (g_pk.haveBs && g_pk.bs && UnityAlive(g_pk.bs) && !IsBadReadPtr(g_pk.bs, 0x54)) {
        Wr<int>(g_pk.bs, 0x30, g_pk.bsExtraJumps);
        Wr<float>(g_pk.bs, 0x34, g_pk.bsAirJumpSpd);
        if (g_pk.wasDJ) SetBehEnabledMT(g_pk.bs, QueryCardStacksMT("doublejump") > 0);
    }
    if (g_pk.wasUnlock) {
        if (g_pk.ck && UnityAlive(g_pk.ck)) SetBehEnabledMT(g_pk.ck, QueryCardStacksMT("slide") > 0);
        if (g_pk.co && UnityAlive(g_pk.co)) SetBehEnabledMT(g_pk.co, QueryCardStacksMT("wallrun") > 0);
        if (g_pk.cj && UnityAlive(g_pk.cj)) SetBehEnabledMT(g_pk.cj, QueryCardStacksMT("slam") > 0);
    }
    if (g_pk.haveJump && g_pk.bz && UnityAlive(g_pk.bz) && !IsBadReadPtr(g_pk.bz, 0xB0)) {
        Wr<float>(g_pk.bz, 0x60, g_pk.bzJumpSpd);
    }
    if (g_pk.wasGrav && g_pk.bz && UnityAlive(g_pk.bz) && !IsBadReadPtr(g_pk.bz, 0xB0) && S.haveBz) {
        Wr<V3>(g_pk.bz, OFF_BZ_GRAVITY, S.bzGravity);
    }
    g_pk.wasDash = false; g_pk.wasDJ = false; g_pk.wasUnlock = false;
    g_pk.wasJump = false; g_pk.wasGrav = false;
}

static void TickParkourOnMainThread() {
    static bool s_dashKeyPrev = false;
    bool allowFly   = (g_mpIsHost || !g_hostPolicyAntiFly);
    bool wantDash   = g_running && allowFly && C.infAirDash;
    bool wantDJ     = g_running && allowFly && C.infDoubleJump;
    bool wantUnlock = g_running && C.unlockAllParkour;
    float wantJMul  = (g_running && allowFly) ? std::max(0.5f, std::min(5.f, C.jumpMul)) : 1.f;
    float wantGMul  = (g_running && allowFly) ? std::max(0.1f, std::min(2.f, C.gravityMul)) : 1.f;
    bool wantJump   = (fabsf(wantJMul - 1.f) > 0.01f);
    bool wantGrav   = (fabsf(wantGMul - 1.f) > 0.01f);

    if (!wantDash && !wantDJ && !wantUnlock && !wantJump && !wantGrav &&
        !g_pk.wasDash && !g_pk.wasDJ && !g_pk.wasUnlock && !g_pk.wasJump && !g_pk.wasGrav && !g_pk.wasFly) {
        if (C.fly) g_pk.wasFly = true;
        s_dashKeyPrev = false;
        return;
    }

    void* bz = ResolvePlayerBzOnMainThread();
    if (!bz) {
        g_pk = ParkourSaved{};
        s_dashKeyPrev = false;
        return;
    }
    if (bz != g_pk.bz) {
        g_pk = ParkourSaved{};
        g_pk.bz = bz;
    }
    if (!S.haveBz && !C.fly) {
        S.bzGravity = Rd<V3>(bz, OFF_BZ_GRAVITY);
        S.haveBz = true;
    }

    // Resolve HamunoPlayer root via bz.transform.root (where bu, bs, ck, co, cj live!)
    if ((!g_pk.rootTr || !UnityAlive(g_pk.rootTr)) && G.mGetTransform && G.mTrGetRoot) {
        Il2CppObject* bzTr = InvokeObj(G.mGetTransform, bz, nullptr, nullptr);
        if (bzTr && UnityAlive(bzTr)) {
            Il2CppObject* rTr = InvokeObj(G.mTrGetRoot, bzTr, nullptr, nullptr);
            if (rTr && UnityAlive(rTr)) g_pk.rootTr = rTr;
        }
    }
    static Il2CppObject *s_tyBu = nullptr, *s_tyBr = nullptr, *s_tyBs = nullptr, *s_tyCk = nullptr, *s_tyCo = nullptr, *s_tyCj = nullptr;
    static bool s_inBu = false, s_inBr = false, s_inBs = false, s_inCk = false, s_inCo = false, s_inCj = false;

    if (!g_pk.bu || !UnityAlive(g_pk.bu)) {
        g_pk.bu = nullptr;
        if (G.fDownedInst) {
            void* bsm = nullptr;
            g_api.field_static_get_value(G.fDownedInst, &bsm);
            if (bsm && UnityAlive(bsm) && !IsBadReadPtr(bsm, 0x40)) {
                void* u = Rd<void*>(bsm, 0x30);
                if (u && UnityAlive(u) && !IsBadReadPtr(u, 0xC8)) g_pk.bu = u;
            }
        }
        if (!g_pk.bu && g_pk.rootTr) {
            g_pk.bu = GetCompOnObj(g_pk.rootTr, G.cBu, &s_tyBu, &s_inBu);
        }
    }
    void* bu = (g_pk.bu && UnityAlive(g_pk.bu) && !IsBadReadPtr(g_pk.bu, 0xC8)) ? g_pk.bu : nullptr;

    // 1) Infinite Multi-Jump (bs on HamunoPlayer root)
    if (!g_pk.bs || !UnityAlive(g_pk.bs)) {
        g_pk.bs = nullptr; g_pk.haveBs = false;
        if (bu) {
            void* p = Rd<void*>(bu, 0x98);
            if ((!p || !UnityAlive(p)) && G.mBuCwb) { Il2CppObject* e = nullptr; p = InvokeObj(G.mBuCwb, bu, nullptr, &e); if (e) p = nullptr; }
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x54)) g_pk.bs = p;
        }
        if (!g_pk.bs && g_pk.rootTr) {
            void* p = GetCompOnObj(g_pk.rootTr, G.cBs, &s_tyBs, &s_inBs);
            if (p && !IsBadReadPtr(p, 0x54)) g_pk.bs = p;
        }
    }
    void* bs = (g_pk.bs && UnityAlive(g_pk.bs) && !IsBadReadPtr(g_pk.bs, 0x54)) ? g_pk.bs : nullptr;
    if (bs) {
        if (!g_pk.haveBs) {
            g_pk.bsExtraJumps = Rd<int>(bs, 0x30);
            g_pk.bsAirJumpSpd = Rd<float>(bs, 0x34);
            g_pk.haveBs = true;
            L("parkour [MT]: bs=%p extraJumps=%d airSpd=%.2f", bs, g_pk.bsExtraJumps, g_pk.bsAirJumpSpd);
        }
        if (wantDJ) {
            SetBehEnabledMT(bs, true);
            Wr<int>(bs, 0x30, std::max(g_pk.bsExtraJumps, 2));
            Wr<int>(bs, 0x48, 0); // bcix airJumpsUsed = 0
            g_pk.wasDJ = true;
        } else if (g_pk.wasDJ) {
            Wr<int>(bs, 0x30, g_pk.bsExtraJumps);
            SetBehEnabledMT(bs, QueryCardStacksMT("doublejump") > 0);
            g_pk.wasDJ = false;
        }
    }

    // 2) Infinite Air Dash / Zero Cooldown (native Hamuno br attached to HamunoPlayer root)
    if (wantDash) {
        if (!g_pk.br || !UnityAlive(g_pk.br)) {
            g_pk.br = nullptr; g_pk.brAddedByMod = false;
            if (g_pk.rootTr) {
                void* p = GetCompOnObj(g_pk.rootTr, G.cBr, &s_tyBr, &s_inBr);
                if (!p && G.mGetGameObject && G.mGoAddComp) {
                    Il2CppObject* rGo = InvokeObj(G.mGetGameObject, g_pk.rootTr, nullptr, nullptr);
                    Il2CppObject* tyBr = GetCachedTypeObj(G.cBr, &s_tyBr, &s_inBr);
                    if (rGo && UnityAlive(rGo) && tyBr) {
                        void* av[1] = { tyBr }; Il2CppObject* e = nullptr;
                        Il2CppObject* added = InvokeObj(G.mGoAddComp, rGo, av, &e);
                        if (!e && added && UnityAlive(added) && !IsBadReadPtr(added, 0x98)) {
                            p = added;
                            g_pk.brAddedByMod = true;
                            L("parkour [MT]: attached native br=%p to HamunoPlayer root", p);
                        }
                    }
                }
                if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x98)) {
                    g_pk.br = p;
                    Wr<void*>(p, 0x20, bz); // Character = bz
                    if (bu) Wr<void*>(p, 0x28, bu); // bcii = bu
                    void* da = Rd<void*>(p, 0x48);
                    if (da && !IsBadReadPtr(da, 0x20) && G.mInputActionDisable) {
                        Il2CppObject* e = nullptr; InvokeObj(G.mInputActionDisable, da, nullptr, &e);
                    }
                    SetBehEnabledMT(p, true);
                    if (Rd<unsigned char>(p, 0x90) == 0 && G.mBrCvg) {
                        Il2CppObject* e = nullptr; InvokeObj(G.mBrCvg, p, nullptr, &e);
                    }
                }
            }
        }
        void* br = (g_pk.br && UnityAlive(g_pk.br) && !IsBadReadPtr(g_pk.br, 0x98)) ? g_pk.br : nullptr;
        if (br) {
            SetBehEnabledMT(br, true);
            Wr<unsigned char>(br, 0x3C, 1); // AllowAirDash = true
            Wr<unsigned char>(br, 0x3D, 1); // ZeroGravityDuringDash = true
            float cd = Rd<float>(br, 0x38);
            if (Rd<float>(br, 0x58) < cd) Wr<float>(br, 0x58, cd);
            int maxCh = Rd<int>(br, 0x40);
            if (maxCh > 1) { Wr<int>(br, 0x5C, maxCh); Wr<float>(br, 0x60, 0.f); }
            int dk = (C.dashKey > 0 && C.dashKey < 255) ? C.dashKey : 0x56;
            bool down = !g_menuOpen && !g_bindDashKey && ((GetAsyncKeyState(dk) & 0x8000) != 0);
            if (down && !s_dashKeyPrev && Rd<unsigned char>(br, 0x50) == 0 && G.mBrStartDash) {
                if (Rd<unsigned char>(br, 0x90) == 0 && G.mBrCvg) {
                    Il2CppObject* e = nullptr; InvokeObj(G.mBrCvg, br, nullptr, &e);
                }
                if (Rd<unsigned char>(br, 0x90) != 0) {
                    Il2CppObject* e = nullptr;
                    InvokeObj(G.mBrStartDash, br, nullptr, &e);
                }
            }
            s_dashKeyPrev = down;
            g_pk.wasDash = true;
        }
    } else if (g_pk.wasDash) {
        s_dashKeyPrev = false;
        if (g_pk.br && UnityAlive(g_pk.br) && !IsBadReadPtr(g_pk.br, 0x98)) {
            if (Rd<unsigned char>(g_pk.br, 0x50) != 0 && G.mBrEndDash) {
                Il2CppObject* e = nullptr; InvokeObj(G.mBrEndDash, g_pk.br, nullptr, &e);
            }
            if (g_pk.brAddedByMod) SetBehEnabledMT(g_pk.br, false);
        }
        g_pk.wasDash = false;
    }

    // 3) Unlock All Parkour Moves (Slide ck + WallRun co + Slam cj on HamunoPlayer root)
    if (wantUnlock || g_pk.wasUnlock) {
        if (g_pk.rootTr) {
            if (!g_pk.ck || !UnityAlive(g_pk.ck)) g_pk.ck = GetCompOnObj(g_pk.rootTr, G.cCk, &s_tyCk, &s_inCk);
            if (!g_pk.co || !UnityAlive(g_pk.co)) g_pk.co = GetCompOnObj(g_pk.rootTr, G.cCo, &s_tyCo, &s_inCo);
            if (!g_pk.cj || !UnityAlive(g_pk.cj)) g_pk.cj = GetCompOnObj(g_pk.rootTr, G.cCj, &s_tyCj, &s_inCj);
        }
        if (wantUnlock) {
            if (g_pk.ck) SetBehEnabledMT(g_pk.ck, true);
            if (g_pk.co) SetBehEnabledMT(g_pk.co, true);
            if (g_pk.cj) SetBehEnabledMT(g_pk.cj, true);
            g_pk.wasUnlock = true;
        } else if (g_pk.wasUnlock) {
            if (g_pk.ck) SetBehEnabledMT(g_pk.ck, QueryCardStacksMT("slide") > 0);
            if (g_pk.co) SetBehEnabledMT(g_pk.co, QueryCardStacksMT("wallrun") > 0);
            if (g_pk.cj) SetBehEnabledMT(g_pk.cj, QueryCardStacksMT("slam") > 0);
            g_pk.wasUnlock = false;
        }
    }

    // 4) Jump Height Multiplier (bz+0x60 & bs+0x34)
    if (!g_pk.haveJump) {
        g_pk.bzJumpSpd = Rd<float>(bz, 0x60);
        g_pk.haveJump = true;
    }
    if (wantJump) {
        Wr<float>(bz, 0x60, g_pk.bzJumpSpd * wantJMul);
        if (bs && g_pk.haveBs && g_pk.bsAirJumpSpd > 0.f) {
            Wr<float>(bs, 0x34, g_pk.bsAirJumpSpd * wantJMul);
        }
        g_pk.wasJump = true;
    } else if (g_pk.wasJump) {
        Wr<float>(bz, 0x60, g_pk.bzJumpSpd);
        if (bs && g_pk.haveBs) Wr<float>(bs, 0x34, g_pk.bsAirJumpSpd);
        g_pk.wasJump = false;
    }

    // 5) Custom Gravity Multiplier (bz+0x90 & br+0x84 bciu) — fully compatible with Fly mode!
    void* brLive = (g_pk.br && UnityAlive(g_pk.br) && !IsBadReadPtr(g_pk.br, 0x98)) ? g_pk.br : nullptr;
    if (C.fly) {
        g_pk.wasFly = true;
    } else if (S.haveBz) {
        if (wantGrav || g_pk.wasGrav || g_pk.wasFly) {
            V3 targetG = wantGrav
                ? V3{ S.bzGravity.x * wantGMul, S.bzGravity.y * wantGMul, S.bzGravity.z * wantGMul }
                : S.bzGravity;
            bool midZeroGravDash = (brLive && Rd<unsigned char>(brLive, 0x50) != 0 && Rd<unsigned char>(brLive, 0x3D) != 0);
            if (!midZeroGravDash) Wr<V3>(bz, OFF_BZ_GRAVITY, targetG);
            if (brLive) Wr<V3>(brLive, 0x84, targetG);
            g_pk.wasGrav = wantGrav;
            g_pk.wasFly = false;
        }
    }
}

static bool  g_meleeCdSaved = false;
static float g_meleeCdOrig  = 0.5f;
static bool  g_meleeCdWasOn = false;
static volatile LONG g_ghostClearAggro = 0;

static void RestoreMeleeCooldownState() {
    if (g_meleeCdSaved && G.fYeCooldown) {
        float v = g_meleeCdOrig;
        g_api.field_static_set_value(G.fYeCooldown, &v);
    }
    g_meleeCdWasOn = false;
}

static void TickMeleeNoCdOnMainThread() {
    bool want = g_running && C.meleeNoCd;
    if (want) {
        if (G.fYeCooldown) {
            if (!g_meleeCdSaved) {
                float orig = 0.5f;
                g_api.field_static_get_value(G.fYeCooldown, &orig);
                if (orig > 0.05f && orig < 10.f) g_meleeCdOrig = orig;
                g_meleeCdSaved = true;
            }
            if (!g_meleeCdWasOn) {
                float fast = 0.05f;
                g_api.field_static_set_value(G.fYeCooldown, &fast);
            }
        }
        // Clear ability cooldown timestamp ONLY (never zero Slam/Wind/SprayCooldown -> avoids HUD 0/0 NaN!)
        if (G.fYeBkoi) {
            float z = 0.f;
            g_api.field_static_set_value(G.fYeBkoi, &z);
        } else if (G.mYeJtn) {
            Il2CppObject* e = nullptr;
            InvokeObj(G.mYeJtn, nullptr, nullptr, &e);
        }
        g_meleeCdWasOn = true;
    } else if (g_meleeCdWasOn) {
        RestoreMeleeCooldownState();
    }
}

static void TickGhostClearAggroOnMainThread() {
    if (InterlockedExchange(&g_ghostClearAggro, 0) == 0) return;
    int cleared = 0;
    if (G.fBvnJugs) {
        void* lst = nullptr;
        g_api.field_static_get_value(G.fBvnJugs, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                if (sz > 64) sz = 64;
                for (int i = 0; i < sz; ++i) {
                    void* o = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (o && UnityAlive(o) && !IsBadReadPtr(o, 0x2F8)) { Wr<void*>(o, 0x2E8, nullptr); ++cleared; }
                }
            }
        }
    }
    if (G.fBwnLiving) {
        void* lst = nullptr;
        g_api.field_static_get_value(G.fBwnLiving, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                if (sz > 128) sz = 128;
                for (int i = 0; i < sz; ++i) {
                    void* o = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (o && UnityAlive(o) && !IsBadReadPtr(o, 0x150)) { Wr<void*>(o, 0x140, nullptr); ++cleared; }
                }
            }
        }
    }
    L("ghost [MT]: cleared active aggro on %d elites/bosses", cleared);
}

static void TickBlackHoleMagnetOnMainThread() {
    static bool s_wasPulling = false;
    static bool s_wasAutoFrozen = false;
    bool allowed = (g_mpIsHost || !g_hostPolicyAntiCrash);
    bool keyOk = (C.magnetKey <= 0) || (!g_menuOpen && ((GetAsyncKeyState(C.magnetKey) & 0x8000) != 0));
    bool active = g_running && C.magnetOn && allowed && keyOk && G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, 0x220);

    // Unfreeze horde zombies cleanly whenever EITHER magnet turns off OR autoFreeze turns off mid-pull
    if (s_wasAutoFrozen && !(active && C.magnetAutoFreeze)) {
        s_wasAutoFrozen = false;
        if (!C.freezeZombies) InterlockedExchange(&g_mtSpeedSync, 1);
    }
    if (!active) {
        if (s_wasPulling) {
            s_wasPulling = false;
            if (!C.freezeZombies) InterlockedExchange(&g_mtSpeedSync, 1);
        }
        return;
    }

    // Compute pull point (Mode 0: Player Front 3-15m; Mode 1: Crosshair Raycast max 30m)
    V3 camPos = g_camPos;
    V3 camFwd{ 0.f, 0.f, 1.f };
    if (G.camTr && UnityAlive(G.camTr)) {
        GetV3(G.mGetPosition, G.camTr, &camPos);
        if (G.mTrGetFwd) GetV3(G.mTrGetFwd, G.camTr, &camFwd);
    }
    V3 playerPos{ camPos.x, camPos.y - 1.55f, camPos.z };
    void* bz = ResolvePlayerBzOnMainThread();
    if (bz) GetCompPos(bz, &playerPos);

    V3 dst{};
    float pullDist = std::max(3.f, std::min(15.f, C.magnetDist));
    if (C.magnetMode == 1 && G.mRaycast4) {
        unsigned char hitBuf[64]{};
        float maxD = 30.f;
        V3 org = camPos, dir = camFwd;
        void* av[4] = { &org, &dir, hitBuf, &maxD };
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = InvokeObj(G.mRaycast4, nullptr, av, &exc);
        if (!exc && r && *(unsigned char*)((char*)r + 0x10) != 0) {
            V3 hp{}; memcpy(&hp, hitBuf, 12);
            dst = { hp.x - dir.x * 0.6f, hp.y, hp.z - dir.z * 0.6f };
        } else {
            dst = { camPos.x + dir.x * pullDist, std::max(playerPos.y - 1.f, camPos.y + dir.y * pullDist), camPos.z + dir.z * pullDist };
        }
    } else {
        V3 hf{ camFwd.x, 0.f, camFwd.z };
        float hl = sqrtf(hf.x * hf.x + hf.z * hf.z);
        if (hl > 0.01f) { hf.x /= hl; hf.z /= hl; } else { hf.x = 0.f; hf.z = 1.f; }
        dst = { playerPos.x + hf.x * pullDist, playerPos.y, playerPos.z + hf.z * pullDist };
    }

    // 1) Horde pool zombies (bud NativeArray<ZombieState>) — MUST check busy == 0 (+0x7C8)!
    void* blz = Rd<void*>(G.waves, OFF_W_BLZ);
    if (blz && !IsBadReadPtr(blz, 0x800) && Rd<unsigned char>(blz, 0x7C8) == 0) {
        void* zsBuf = Rd<void*>(blz, 0x648);
        int zsLen = Rd<int>(blz, 0x650);
        void* activeArr = Rd<void*>(blz, 0x6D8);
        if (zsBuf && activeArr && !IsBadReadPtr(activeArr, 0x20)) {
            int arrLen = (int)g_api.array_length((Il2CppObject*)activeArr);
            if (zsLen > 640) zsLen = 640;
            if (zsLen > arrLen) zsLen = arrLen;
            if (zsLen > 0 && !IsBadReadPtr(zsBuf, (size_t)zsLen * 0xA4)) {
                for (int i = 0; i < zsLen; ++i) {
                    if (((unsigned char*)activeArr)[0x20 + i] == 0) continue;
                    char* zs = (char*)zsBuf + (size_t)i * 0xA4;
                    if ((unsigned char)zs[0x58] == 7) continue; // skip Dead state!
                    float ang = (float)i * 2.3999632f;
                    float rad = 0.35f + 0.08f * (float)(i % 6);
                    float px = dst.x + cosf(ang) * rad;
                    float pz = dst.z + sinf(ang) * rad;
                    float py = dst.y;
                    int32_t neg1 = -1;
                    float zf = 0.f;
                    memcpy(zs + 0x00, &px, 4);
                    memcpy(zs + 0x04, &pz, 4);
                    memcpy(zs + 0x08, &py, 4);
                    memcpy(zs + 0x0C, &neg1, 4); // ZombieState.Node = -1 -> skip Lattice room-wall clamp in HordeMoveJob!
                    memcpy(zs + 0x10, &zf, 4);
                    memcpy(zs + 0x14, &zf, 4);
                    if (C.magnetAutoFreeze) {
                        float curSpd = 0.f; memcpy(&curSpd, zs + 0x30, 4);
                        if (g_blzBaseSpeed[i] <= 0.05f && curSpd > 0.05f && curSpd < 100.f) g_blzBaseSpeed[i] = curSpd;
                        unsigned char fz = 1;
                        memcpy(zs + 0x99, &fz, 1);
                        memcpy(zs + 0x30, &zf, 4);
                        s_wasAutoFrozen = true;
                    }
                }
                // Synchronously copy ZombieState Pos/Y into btg proxy Transforms so 3D mesh, hitboxes & ESP align 100%!
                if (G.mBudUfc) {
                    Il2CppObject* exc = nullptr;
                    InvokeObj(G.mBudUfc, blz, nullptr, &exc);
                }
            }
        }
    }

    // 2) Non-btg Elites (bwn.Living) & Bosses (bvn.Juggernauts) via Transform.set_position on MT
    auto pullList = [&](FieldInfo* fList, int idxBase) {
        if (!fList || !G.mGetTransform || !G.mSetPosition) return;
        void* lst = nullptr;
        g_api.field_static_get_value(fList, &lst);
        if (!lst || IsBadReadPtr(lst, 0x20)) return;
        void* items = Rd<void*>(lst, 0x10);
        int sz = Rd<int>(lst, 0x18);
        if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return;
        int cap = (int)g_api.array_length((Il2CppObject*)items);
        if (sz > cap) sz = cap;
        if (sz > 64) sz = 64;
        for (int i = 0; i < sz; ++i) {
            void* o = Rd<void*>(items, 0x20 + (size_t)i * 8);
            if (!o || !UnityAlive(o) || IsBadReadPtr(o, 0x90)) continue;
            if (Rd<unsigned char>(o, OFF_ZOMBIE_DEAD) != 0) continue;
            Il2CppObject* tr = InvokeObj(G.mGetTransform, o, nullptr, nullptr);
            if (!tr || !UnityAlive(tr)) continue;
            float ang = (float)(idxBase + i) * 1.9f;
            V3 ep{ dst.x + cosf(ang) * 0.85f, dst.y, dst.z + sinf(ang) * 0.85f };
            void* av[1] = { &ep }; Il2CppObject* e = nullptr;
            InvokeObj(G.mSetPosition, tr, av, &e);
        }
    };
    pullList(G.fBwnLiving, 0);
    pullList(G.fBvnJugs, 32);
    s_wasPulling = true;
}

// ---- v3.7 Main-Thread HUD Telemetry, Zombie Scale, Environment, TimeScale & Freecam/Spectate ----
static void TickHudTelemetryOnMainThread() {
    // 1. Live game FPS over 500ms window
    static DWORD s_fpsStart = 0;
    static int s_fpsFrames = 0;
    DWORD now = GetTickCount();
    if (s_fpsStart == 0) s_fpsStart = now;
    ++s_fpsFrames;
    if (now - s_fpsStart >= 500) {
        LONG fps = (LONG)((s_fpsFrames * 1000) / std::max<DWORD>(1, now - s_fpsStart));
        InterlockedExchange(&g_gameFps, fps);
        s_fpsFrames = 0;
        s_fpsStart = now;
    }

    // 2. Active timed PowerUp countdowns (PowerUpEffects.bxcv static float[])
    bool readBuffs = false;
    if (G.fPowerUpTimers && G.waves && UnityAlive(G.waves)) {
        void* arr = nullptr;
        g_api.field_static_get_value(G.fPowerUpTimers, &arr);
        if (arr && !IsBadReadPtr(arr, 0x3C) && g_api.array_length((Il2CppObject*)arr) >= 7) {
            float* fp = (float*)((char*)arr + 0x20);
            for (int i = 0; i < 7; ++i) g_activeBuffSec[i] = (fp[i] > 0.f && fp[i] < 9999.f) ? fp[i] : 0.f;
            readBuffs = true;
        }
    }
    if (!readBuffs) {
        for (int i = 0; i < 7; ++i) g_activeBuffSec[i] = 0.f;
    }

    // 3. Zero-hook Hit & Headshot Marker (monitors local NetPlayer Kills/HeadshotKills/Earned & bnn Earned)
    static void* s_hmScoreObj = nullptr;
    static int s_hmLastEarn = -1;
    static void* s_hmNp = nullptr;
    static int s_hmKills = -1, s_hmHeads = -1, s_hmNpEarn = -1;
    if (!C.hitMarkerOn || !G.waves || !UnityAlive(G.waves)) {
        s_hmScoreObj = nullptr; s_hmLastEarn = -1;
        s_hmNp = nullptr; s_hmKills = -1; s_hmHeads = -1; s_hmNpEarn = -1;
        return;
    }
    bool hitFired = false, headFired = false;
    void* npLoc = nullptr;
    if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
    if (npLoc && UnityAlive(npLoc) && !IsBadReadPtr(npLoc, 0xD0)) {
        int k = Rd<int>(npLoc, 0xA4);
        int hk = Rd<int>(npLoc, 0xA8);
        int ne = Rd<int>(npLoc, 0xC0);
        if (npLoc != s_hmNp || s_hmKills < 0) {
            s_hmNp = npLoc; s_hmKills = k; s_hmHeads = hk; s_hmNpEarn = ne;
        } else {
            if (hk > s_hmHeads) { headFired = true; hitFired = true; }
            else if (k > s_hmKills || (ne > s_hmNpEarn && (ne - s_hmNpEarn) < 4000)) { hitFired = true; }
            s_hmKills = k; s_hmHeads = hk; s_hmNpEarn = ne;
        }
    } else {
        s_hmNp = nullptr; s_hmKills = -1; s_hmHeads = -1; s_hmNpEarn = -1;
    }
    if (g_scoreObj && UnityAlive(g_scoreObj) && !IsBadReadPtr(g_scoreObj, OFF_SCORE_EARN + 4)) {
        int e = Rd<int>(g_scoreObj, OFF_SCORE_EARN);
        if (g_scoreObj != s_hmScoreObj || s_hmLastEarn < 0) {
            s_hmScoreObj = g_scoreObj; s_hmLastEarn = e;
        } else {
            int d = e - s_hmLastEarn;
            if (d > 0 && d < 4000) {
                hitFired = true;
                int hsPts = std::max(1, (int)roundf(C.scoreHead));
                int klPts = std::max(1, (int)roundf(C.scoreKill));
                if (!headFired && hsPts > klPts && d >= hsPts) headFired = true;
            }
            s_hmLastEarn = e;
        }
    } else {
        s_hmScoreObj = nullptr; s_hmLastEarn = -1;
    }
    if (headFired) {
        InterlockedExchange(&g_hitMarkerHead, 1);
        g_hitMarkerUntil = now + 260;
    } else if (hitFired) {
        if (now > g_hitMarkerUntil || g_hitMarkerHead == 0) {
            InterlockedExchange(&g_hitMarkerHead, 0);
            g_hitMarkerUntil = now + 170;
        }
    }
}

static void TickZombieScaleOnMainThread() {
    static void* s_lastBlz = nullptr;
    static float s_blzBaseScale[640] = {};
    static std::map<void*, V3> s_btgBaseScale;
    static std::map<void*, V3> s_giantBtgBase;
    static std::map<void*, V3> s_eliteBaseScale;
    static bool s_wasScaled = false;

    bool wantScale = g_running && (fabsf(C.zombieScaleMul - 1.0f) > 0.01f) && (g_mpIsHost || !g_hostPolicyAntiCrash);
    bool matchAlive = (G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, OFF_W_BLZ + 8));
    if (!matchAlive) {
        if (s_wasScaled || !s_btgBaseScale.empty() || !s_giantBtgBase.empty() || !s_eliteBaseScale.empty() || s_lastBlz) {
            memset(s_blzBaseScale, 0, sizeof(s_blzBaseScale));
            s_btgBaseScale.clear();
            s_giantBtgBase.clear();
            s_eliteBaseScale.clear();
            s_lastBlz = nullptr;
            s_wasScaled = false;
        }
        return;
    }
    void* blz = Rd<void*>(G.waves, OFF_W_BLZ);
    if (blz != s_lastBlz) {
        memset(s_blzBaseScale, 0, sizeof(s_blzBaseScale));
        s_btgBaseScale.clear();
        s_giantBtgBase.clear();
        s_lastBlz = blz;
    }
    // Even at 1.00x slider, keep native Giant Normal Zombies' (baseScale > 1.22x) btg CapsuleCollider
    // scaled 1:1 with their 3D model so headshots & Bullet Track always hit their giant head!
    if (!wantScale) {
        if (s_wasScaled) {
            if (blz && !IsBadReadPtr(blz, 0x800) && Rd<unsigned char>(blz, 0x7C8) == 0) {
                void* zsBuf = Rd<void*>(blz, 0x648);
                int zsLen = std::min(640, Rd<int>(blz, 0x650));
                if (zsBuf && zsLen > 0 && !IsBadReadPtr(zsBuf, (size_t)zsLen * 0xA4)) {
                    for (int i = 0; i < zsLen; ++i) {
                        if (s_blzBaseScale[i] > 0.01f) {
                            char* zs = (char*)zsBuf + (size_t)i * 0xA4;
                            memcpy(zs + 0x4C, &s_blzBaseScale[i], 4);
                        }
                    }
                }
            }
            if (G.mTrSetScale) {
                for (auto& kv : s_btgBaseScale) {
                    if (kv.first && UnityAlive(kv.first)) {
                        V3 sc = kv.second; void* av[1] = { &sc }; Il2CppObject* e = nullptr;
                        InvokeObj(G.mTrSetScale, kv.first, av, &e);
                    }
                }
                for (auto& kv : s_eliteBaseScale) {
                    if (kv.first && UnityAlive(kv.first)) {
                        V3 sc = kv.second; void* av[1] = { &sc }; Il2CppObject* e = nullptr;
                        InvokeObj(G.mTrSetScale, kv.first, av, &e);
                    }
                }
            }
            memset(s_blzBaseScale, 0, sizeof(s_blzBaseScale));
            s_btgBaseScale.clear();
            s_eliteBaseScale.clear();
            s_wasScaled = false;
        }
        // On END unload, restore any Giant Normal Zombie btg scales we adjusted
        if (!g_running && !s_giantBtgBase.empty() && G.mTrSetScale) {
            for (auto& kv : s_giantBtgBase) {
                if (kv.first && UnityAlive(kv.first)) {
                    V3 sc = kv.second; void* av[1] = { &sc }; Il2CppObject* e = nullptr;
                    InvokeObj(G.mTrSetScale, kv.first, av, &e);
                }
            }
            s_giantBtgBase.clear();
        }
        // Sync native Giant Normal Zombies' btg CapsuleCollider to their true ZombieState.Scale (when g_running)
        if (g_running && blz && !IsBadReadPtr(blz, 0x800) && Rd<unsigned char>(blz, 0x7C8) == 0 && G.mGetTransform && G.mTrGetScale && G.mTrSetScale) {
            void* zsBuf = Rd<void*>(blz, 0x648);
            int zsLen = Rd<int>(blz, 0x650);
            void* activeArr = Rd<void*>(blz, 0x6D8);
            void* btgArr = Rd<void*>(blz, 0x6E0);
            int btgCap = (btgArr && !IsBadReadPtr(btgArr, 0x20)) ? (int)g_api.array_length((Il2CppObject*)btgArr) : 0;
            if (zsBuf && activeArr && btgArr && !IsBadReadPtr(activeArr, 0x20)) {
                zsLen = std::min(zsLen, std::min(640, std::min((int)g_api.array_length((Il2CppObject*)activeArr), btgCap)));
                if (zsLen > 0 && !IsBadReadPtr(zsBuf, (size_t)zsLen * 0xA4)) {
                    for (int i = 0; i < zsLen; ++i) {
                        if (((unsigned char*)activeArr)[0x20 + i] == 0) continue;
                        float curSc = 1.f; memcpy(&curSc, (char*)zsBuf + (size_t)i * 0xA4 + 0x4C, 4);
                        if (curSc <= 1.22f || curSc > 5.f) continue;
                        void* btg = Rd<void*>(btgArr, 0x20 + (size_t)i * 8);
                        if (!btg || !UnityAlive(btg)) continue;
                        Il2CppObject* tr = InvokeObj(G.mGetTransform, btg, nullptr, nullptr);
                        if (!tr || !UnityAlive(tr)) continue;
                        V3 bCur{};
                        if (!GetV3(G.mTrGetScale, tr, &bCur) || fabsf(bCur.x - curSc) > 0.03f) {
                            if (s_giantBtgBase.find(tr) == s_giantBtgBase.end()) {
                                s_giantBtgBase[tr] = (bCur.x > 0.05f && bCur.x < 10.f) ? bCur : V3{ 1.f, 1.f, 1.f };
                            }
                            V3 bWant{ curSc, curSc, curSc }; void* av[1] = { &bWant }; Il2CppObject* e = nullptr;
                            InvokeObj(G.mTrSetScale, tr, av, &e);
                        }
                    }
                }
            }
        }
        return;
    }

    float mul = std::max(0.30f, std::min(3.00f, C.zombieScaleMul));
    if (blz && !IsBadReadPtr(blz, 0x800) && Rd<unsigned char>(blz, 0x7C8) == 0) {
        void* zsBuf = Rd<void*>(blz, 0x648);
        int zsLen = Rd<int>(blz, 0x650);
        void* activeArr = Rd<void*>(blz, 0x6D8);
        void* btgArr = Rd<void*>(blz, 0x6E0); // bwvc: btg[] proxy GameObjects holding CapsuleCollider hitboxes!
        int btgCap = (btgArr && !IsBadReadPtr(btgArr, 0x20)) ? (int)g_api.array_length((Il2CppObject*)btgArr) : 0;
        if (zsBuf && activeArr && !IsBadReadPtr(activeArr, 0x20)) {
            int arrLen = (int)g_api.array_length((Il2CppObject*)activeArr);
            zsLen = std::min(zsLen, std::min(640, arrLen));
            if (zsLen > 0 && !IsBadReadPtr(zsBuf, (size_t)zsLen * 0xA4)) {
                for (int i = 0; i < zsLen; ++i) {
                    if (((unsigned char*)activeArr)[0x20 + i] == 0) { s_blzBaseScale[i] = 0.f; continue; }
                    char* zs = (char*)zsBuf + (size_t)i * 0xA4;
                    float cur = 0.f; memcpy(&cur, zs + 0x4C, 4);
                    if (s_blzBaseScale[i] <= 0.01f) {
                        s_blzBaseScale[i] = (cur > 0.1f && cur < 5.f) ? cur : 1.0f;
                    }
                    float want = s_blzBaseScale[i] * mul;
                    if (fabsf(cur - want) > 0.005f) memcpy(zs + 0x4C, &want, 4);

                    // Synchronously scale btg proxy Transform so CapsuleCollider hitboxes match the 3D mesh 1:1!
                    if (btgArr && i < btgCap && G.mGetTransform && G.mTrGetScale && G.mTrSetScale) {
                        void* btg = Rd<void*>(btgArr, 0x20 + (size_t)i * 8);
                        if (btg && UnityAlive(btg)) {
                            Il2CppObject* tr = InvokeObj(G.mGetTransform, btg, nullptr, nullptr);
                            if (tr && UnityAlive(tr)) {
                                auto it = s_btgBaseScale.find(tr);
                                if (it == s_btgBaseScale.end()) {
                                    V3 bs{ 1.f, 1.f, 1.f };
                                    GetV3(G.mTrGetScale, tr, &bs);
                                    if (bs.x < 0.05f || bs.x > 10.f) bs = { 1.f, 1.f, 1.f };
                                    s_btgBaseScale[tr] = bs;
                                    it = s_btgBaseScale.find(tr);
                                }
                                V3 bWant{ it->second.x * mul, it->second.y * mul, it->second.z * mul };
                                V3 bCur{};
                                if (!GetV3(G.mTrGetScale, tr, &bCur) || fabsf(bCur.x - bWant.x) > 0.005f) {
                                    void* av[1] = { &bWant }; Il2CppObject* e = nullptr;
                                    InvokeObj(G.mTrSetScale, tr, av, &e);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    auto scaleList = [&](FieldInfo* fList) {
        if (!fList || !G.mGetTransform || !G.mTrGetScale || !G.mTrSetScale) return;
        void* lst = nullptr; g_api.field_static_get_value(fList, &lst);
        if (!lst || IsBadReadPtr(lst, 0x20)) return;
        void* items = Rd<void*>(lst, 0x10);
        int sz = Rd<int>(lst, 0x18);
        if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return;
        int cap = (int)g_api.array_length((Il2CppObject*)items);
        sz = std::min(sz, std::min(cap, 64));
        for (int i = 0; i < sz; ++i) {
            void* o = Rd<void*>(items, 0x20 + (size_t)i * 8);
            if (!o || !UnityAlive(o) || IsBadReadPtr(o, 0x90)) continue;
            if (Rd<unsigned char>(o, OFF_ZOMBIE_DEAD) != 0) continue;
            Il2CppObject* tr = InvokeObj(G.mGetTransform, o, nullptr, nullptr);
            if (!tr || !UnityAlive(tr)) continue;
            auto it = s_eliteBaseScale.find(tr);
            if (it == s_eliteBaseScale.end()) {
                V3 bs{ 1.f, 1.f, 1.f };
                GetV3(G.mTrGetScale, tr, &bs);
                if (bs.x < 0.05f || bs.x > 10.f) bs = { 1.f, 1.f, 1.f };
                s_eliteBaseScale[tr] = bs;
                it = s_eliteBaseScale.find(tr);
            }
            V3 want{ it->second.x * mul, it->second.y * mul, it->second.z * mul };
            void* av[1] = { &want }; Il2CppObject* e = nullptr;
            InvokeObj(G.mTrSetScale, tr, av, &e);
        }
    };
    scaleList(G.fBwnLiving);
    scaleList(G.fBvnJugs);
    for (auto it = s_btgBaseScale.begin(); it != s_btgBaseScale.end(); ) {
        if (!UnityAlive(it->first)) it = s_btgBaseScale.erase(it);
        else ++it;
    }
    for (auto it = s_eliteBaseScale.begin(); it != s_eliteBaseScale.end(); ) {
        if (!UnityAlive(it->first)) it = s_eliteBaseScale.erase(it);
        else ++it;
    }
    s_wasScaled = true;
}

static void TickEnvironmentOnMainThread() {
    static bool s_fogSaved = false, s_fogWasOn = false;
    static unsigned char s_origFroxel = 1;
    static float s_origRsFogDen = 0.01f;
    static void* s_savedBrutal = nullptr;
    static float s_origBrutalHaze = 0.f, s_origBrutalMist = 0.f, s_origBrutalShadowFloor = 0.f;

    static bool s_fbSaved = false, s_fbWasOn = false;
    static unsigned char s_origBoeBal = 1;
    static float s_origBoeLift = 0.f;

    bool wantFog = g_running && C.noFog;
    bool wantFb  = g_running && C.fullbright;
    if (!wantFog && !s_fogWasOn && !wantFb && !s_fbWasOn) return;

    // Resolve live BrutalStyleProfile from boe.<brtf> -> brtk(LightingRig) -> Style(+0x20)
    void* brutal = nullptr;
    if (G.fBoeInst) {
        void* boeInst = nullptr;
        g_api.field_static_get_value(G.fBoeInst, &boeInst);
        if (boeInst && UnityAlive(boeInst) && !IsBadReadPtr(boeInst, 0x28)) {
            void* rig = Rd<void*>(boeInst, 0x20);
            if (rig && !IsBadReadPtr(rig, 0x38)) {
                void* st = Rd<void*>(rig, 0x20);
                if (st && UnityAlive(st) && !IsBadReadPtr(st, 0x170)) brutal = st;
            }
        }
    }
    if (brutal && brutal != s_savedBrutal) {
        s_savedBrutal = brutal;
        s_origBrutalShadowFloor = Rd<float>(brutal, 0x24);
        s_origBrutalHaze        = Rd<float>(brutal, 0x130);
        s_origBrutalMist        = Rd<float>(brutal, 0x168);
    }

    // 1. No Fog (paired with HookLightingRigRie so boe.Update cannot overwrite FogDensity/LowMist/SceneFogDensity)
    if (wantFog) {
        if (!s_fogSaved) {
            if (G.mRsGetFogDen) { Il2CppObject* e = nullptr; Il2CppObject* r = InvokeObj(G.mRsGetFogDen, nullptr, nullptr, &e); if (!e && r) s_origRsFogDen = *(float*)((char*)r + 0x10); }
            if (G.fCinemaFroxelFog) g_api.field_static_get_value(G.fCinemaFroxelFog, &s_origFroxel);
            s_fogSaved = true;
        }
        if (G.mRsSetFogDen) { float z = 0.f; void* av[1] = { &z }; Il2CppObject* e = nullptr; InvokeObj(G.mRsSetFogDen, nullptr, av, &e); }
        if (G.fCinemaFroxelFog) { unsigned char off = 0; g_api.field_static_set_value(G.fCinemaFroxelFog, &off); }
        if (brutal) { Wr<float>(brutal, 0x130, 0.f); Wr<float>(brutal, 0x168, 0.f); }
        s_fogWasOn = true;
    } else if (s_fogWasOn) {
        if (s_fogSaved) {
            if (G.mRsSetFogDen) { void* av[1] = { &s_origRsFogDen }; Il2CppObject* e = nullptr; InvokeObj(G.mRsSetFogDen, nullptr, av, &e); }
            if (G.fCinemaFroxelFog) g_api.field_static_set_value(G.fCinemaFroxelFog, &s_origFroxel);
        }
        if (brutal && brutal == s_savedBrutal) { Wr<float>(brutal, 0x130, s_origBrutalHaze); Wr<float>(brutal, 0x168, s_origBrutalMist); }
        s_fogWasOn = false; s_fogSaved = false;
    }

    // 2. Fullbright Night Vision (paired with HookLightingRigRie)
    if (wantFb) {
        if (!s_fbSaved) {
            if (G.fBoeBalance) g_api.field_static_get_value(G.fBoeBalance, &s_origBoeBal);
            if (G.fBoeDarkLift) g_api.field_static_get_value(G.fBoeDarkLift, &s_origBoeLift);
            s_fbSaved = true;
        }
        if (G.fBoeBalance) { unsigned char off = 0; g_api.field_static_set_value(G.fBoeBalance, &off); }
        if (G.fBoeDarkLift) { float dl = 0.45f; g_api.field_static_set_value(G.fBoeDarkLift, &dl); }
        if (brutal) { Wr<float>(brutal, 0x24, 0.55f); }
        s_fbWasOn = true;
    } else if (s_fbWasOn) {
        if (s_fbSaved) {
            if (G.fBoeBalance) g_api.field_static_set_value(G.fBoeBalance, &s_origBoeBal);
            if (G.fBoeDarkLift) g_api.field_static_set_value(G.fBoeDarkLift, &s_origBoeLift);
        }
        if (brutal && brutal == s_savedBrutal) { Wr<float>(brutal, 0x24, s_origBrutalShadowFloor); }
        s_fbWasOn = false; s_fbSaved = false;
    }
}

static void TickTimeScaleOnMainThread() {
    static bool s_tsActive = false;
    static float s_origFixed = 0.02f;
    static bool s_haveOrigFixed = false;
    bool matchAlive = (G.waves && UnityAlive(G.waves));
    bool want = g_running && C.timeScaleOn && g_mpIsHost && matchAlive;
    if (!G.mTimeSetScale) return;
    if (want) {
        if (!s_haveOrigFixed && G.mTimeGetFixed) {
            Il2CppObject* e = nullptr;
            Il2CppObject* r = InvokeObj(G.mTimeGetFixed, nullptr, nullptr, &e);
            if (!e && r) {
                float fd = *(float*)((char*)r + 0x10);
                if (fd > 0.002f && fd < 0.2f) s_origFixed = fd;
            }
            s_haveOrigFixed = true;
        }
        float ts = std::max(0.10f, std::min(5.00f, C.timeScale));
        void* av[1] = { &ts }; Il2CppObject* e = nullptr;
        InvokeObj(G.mTimeSetScale, nullptr, av, &e);
        if (G.mTimeSetFixed) {
            float fd = std::max(0.002f, s_origFixed * std::min(1.0f, ts));
            void* fav[1] = { &fd }; Il2CppObject* fe = nullptr;
            InvokeObj(G.mTimeSetFixed, nullptr, fav, &fe);
        }
        s_tsActive = true;
    } else if (s_tsActive) {
        float one = 1.0f; void* av[1] = { &one }; Il2CppObject* e = nullptr;
        InvokeObj(G.mTimeSetScale, nullptr, av, &e);
        if (G.mTimeSetFixed) {
            float fd = s_origFixed; void* fav[1] = { &fd }; Il2CppObject* fe = nullptr;
            InvokeObj(G.mTimeSetFixed, nullptr, fav, &fe);
        }
        s_tsActive = false;
    }
}

static void TickFreecamAndSpectateOnMainThread() {
    static bool s_fcActive = false;
    static unsigned char s_fcOrigReadIn = 1, s_fcOrigExtCam = 0;
    static V3 s_fcPos{};
    static float s_fcYaw = 0.f, s_fcPitch = 0.f;
    static ULONGLONG s_fcLastMs = 0;

    static bool s_specActive = false;
    static unsigned char s_specOrigExtCam = 0;
    static float s_specYaw = 0.f, s_specPitch = 16.f;

    void* bz = ResolvePlayerBzOnMainThread();
    bool bzAlive = (bz && UnityAlive(bz) && !IsBadReadPtr(bz, 0xA4));
    bool matchAlive = bzAlive && (G.waves && UnityAlive(G.waves)) && (G.cam && UnityAlive(G.cam));
    if (!matchAlive) {
        if (s_fcActive || s_specActive || g_spectateNp) {
            s_fcActive = false; s_specActive = false;
            g_spectateNp = nullptr; g_spectateName.clear();
        }
        return;
    }

    // Mutually exclusive: Freecam overrides Spectate
    if (C.freecamOn && g_spectateNp) { g_spectateNp = nullptr; g_spectateName.clear(); }

    Il2CppObject* camTr = G.mGetTransform ? InvokeObj(G.mGetTransform, G.cam, nullptr, nullptr) : nullptr;
    if (!camTr || !UnityAlive(camTr)) return;

    // Read native Unity mouse delta without touching Win32 RawInput registration (never steal WM_INPUT from Unity!)
    auto readUnityMouseDelta = [&](float& outDx, float& outDy) {
        outDx = 0.f; outDy = 0.f;
        bool got = false;
        if (G.mMouseCur && G.mMouseDelta) {
            Il2CppObject* e = nullptr;
            Il2CppObject* mObj = InvokeObj(G.mMouseCur, nullptr, nullptr, &e);
            if (!e && mObj) {
                Il2CppObject* dCtrl = InvokeObj(G.mMouseDelta, mObj, nullptr, &e);
                if (!e && dCtrl) {
                    if (!G.mV2CtrlRead) {
                        Il2CppClass* dc = g_api.object_get_class(dCtrl);
                        if (dc) G.mV2CtrlRead = FindMethod(dc, "ReadValue", 0);
                    }
                    if (G.mV2CtrlRead) {
                        Il2CppObject* v2 = InvokeObj(G.mV2CtrlRead, dCtrl, nullptr, &e);
                        if (!e && v2 && !IsBadReadPtr(v2, 0x18)) {
                            outDx = *(float*)((char*)v2 + 0x10);
                            outDy = -(*(float*)((char*)v2 + 0x14)); // screen Y up -> pitch down
                            got = true;
                        }
                    }
                }
            }
        }
        if (!got && G.mInputAxisRaw && g_api.string_new) {
            static Il2CppString* s_mx = nullptr;
            static Il2CppString* s_my = nullptr;
            if (!s_mx) s_mx = g_api.string_new("Mouse X");
            if (!s_my) s_my = g_api.string_new("Mouse Y");
            Il2CppObject* e = nullptr;
            void* ax[1] = { s_mx };
            Il2CppObject* rx = InvokeObj(G.mInputAxisRaw, nullptr, ax, &e);
            if (!e && rx) outDx = *(float*)((char*)rx + 0x10) * 10.f;
            void* ay[1] = { s_my }; e = nullptr;
            Il2CppObject* ry = InvokeObj(G.mInputAxisRaw, nullptr, ay, &e);
            if (!e && ry) outDy = -(*(float*)((char*)ry + 0x10)) * 10.f;
        }
    };

    // 1. Freecam
    if (g_running && C.freecamOn) {
        if (s_specActive) {
            Wr<unsigned char>(bz, 0x9D, s_specOrigExtCam);
            s_specActive = false;
        }
        if (!s_fcActive) {
            s_fcOrigReadIn = Rd<unsigned char>(bz, 0x9C);
            s_fcOrigExtCam = Rd<unsigned char>(bz, 0x9D);
            GetV3(G.mGetPosition, camTr, &s_fcPos);
            V3 fwd{ 0.f, 0.f, 1.f };
            if (G.mTrGetFwd) GetV3(G.mTrGetFwd, camTr, &fwd);
            s_fcYaw = atan2f(fwd.x, fwd.z) * 57.2957795f;
            float fy = std::max(-0.999f, std::min(0.999f, fwd.y));
            s_fcPitch = asinf(-fy) * 57.2957795f;
            s_fcLastMs = (ULONGLONG)GetTickCount();
            s_fcActive = true;
            L("freecam [MT]: ON at (%.1f,%.1f,%.1f) yaw=%.1f pitch=%.1f", s_fcPos.x, s_fcPos.y, s_fcPos.z, s_fcYaw, s_fcPitch);
        }
        Wr<unsigned char>(bz, 0x9C, 0); // ReadPlayerInput = false
        Wr<unsigned char>(bz, 0x9D, 1); // ExternalCamera = true

        ULONGLONG nowMs = (ULONGLONG)GetTickCount();
        float dt = std::max(0.001f, std::min(0.05f, (float)(nowMs - s_fcLastMs) * 0.001f));
        s_fcLastMs = nowMs;

        bool canInput = !g_menuOpen && (GetForegroundWindow() == g_game);
        if (canInput) {
            float mdx = 0.f, mdy = 0.f;
            readUnityMouseDelta(mdx, mdy);
            s_fcYaw += mdx * 0.16f;
            s_fcPitch = std::max(-89.f, std::min(89.f, s_fcPitch + mdy * 0.16f));
            if (GetAsyncKeyState(VK_RIGHT) & 0x8000) s_fcYaw += 110.f * dt;
            if (GetAsyncKeyState(VK_LEFT)  & 0x8000) s_fcYaw -= 110.f * dt;
            if (GetAsyncKeyState(VK_DOWN)  & 0x8000) s_fcPitch = std::min(89.f, s_fcPitch + 90.f * dt);
            if (GetAsyncKeyState(VK_UP)    & 0x8000) s_fcPitch = std::max(-89.f, s_fcPitch - 90.f * dt);
        }
        float yr = s_fcYaw * 0.0174532925f;
        float pr = s_fcPitch * 0.0174532925f;
        V3 fwd{ sinf(yr) * cosf(pr), -sinf(pr), cosf(yr) * cosf(pr) };
        V3 right{ cosf(yr), 0.f, -sinf(yr) };
        if (canInput) {
            float spd = std::max(2.f, std::min(50.f, C.freecamSpeed));
            if (GetAsyncKeyState(VK_SHIFT) & 0x8000) spd *= 2.5f;
            float mvF = 0.f, mvR = 0.f, mvU = 0.f;
            if (GetAsyncKeyState('W') & 0x8000) mvF += 1.f;
            if (GetAsyncKeyState('S') & 0x8000) mvF -= 1.f;
            if (GetAsyncKeyState('D') & 0x8000) mvR += 1.f;
            if (GetAsyncKeyState('A') & 0x8000) mvR -= 1.f;
            if ((GetAsyncKeyState(VK_SPACE) & 0x8000) || (GetAsyncKeyState('E') & 0x8000)) mvU += 1.f;
            if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState('Q') & 0x8000)) mvU -= 1.f;
            s_fcPos.x += (fwd.x * mvF + right.x * mvR) * spd * dt;
            s_fcPos.y += (fwd.y * mvF + mvU) * spd * dt;
            s_fcPos.z += (fwd.z * mvF + right.z * mvR) * spd * dt;
        }
        if (G.mSetPosition) { void* av[1] = { &s_fcPos }; Il2CppObject* e = nullptr; InvokeObj(G.mSetPosition, camTr, av, &e); }
        if (G.mTrSetRot && G.mQuatEuler) {
            float rx = s_fcPitch, ry = s_fcYaw, rz = 0.f;
            void* eav[3] = { &rx, &ry, &rz }; Il2CppObject* qe = nullptr;
            Il2CppObject* qBox = InvokeObj(G.mQuatEuler, nullptr, eav, &qe);
            if (!qe && qBox) { void* rav[1] = { (char*)qBox + 0x10 }; InvokeObj(G.mTrSetRot, camTr, rav, &qe); }
        }
        return;
    } else if (s_fcActive) {
        Wr<unsigned char>(bz, 0x9C, s_fcOrigReadIn);
        Wr<unsigned char>(bz, 0x9D, s_fcOrigExtCam);
        s_fcActive = false;
        L("freecam [MT]: OFF restored ReadPlayerInput=%u ExternalCamera=%u", (unsigned)s_fcOrigReadIn, (unsigned)s_fcOrigExtCam);
    }

    // 2. Temporary Spectate Teammate
    void* specNp = (void*)g_spectateNp;
    if (g_running && specNp) {
        if (!UnityAlive(specNp)) {
            g_spectateNp = nullptr; g_spectateName.clear();
        } else {
            Il2CppObject* tTr = G.mGetTransform ? InvokeObj(G.mGetTransform, specNp, nullptr, nullptr) : nullptr;
            V3 tp{};
            if (!tTr || !UnityAlive(tTr) || !GetV3(G.mGetPosition, tTr, &tp)) {
                g_spectateNp = nullptr; g_spectateName.clear();
            } else {
                if (!s_specActive) {
                    s_specOrigExtCam = Rd<unsigned char>(bz, 0x9D);
                    s_specYaw = 0.f; s_specPitch = 16.f;
                    s_specActive = true;
                    L("spectate [MT]: ON target=%p", specNp);
                }
                Wr<unsigned char>(bz, 0x9D, 1);
                if (!g_menuOpen && GetForegroundWindow() == g_game) {
                    float mdx = 0.f, mdy = 0.f;
                    readUnityMouseDelta(mdx, mdy);
                    s_specYaw += mdx * 0.18f;
                    s_specPitch = std::max(-35.f, std::min(75.f, s_specPitch + mdy * 0.18f));
                }
                float yr = s_specYaw * 0.0174532925f;
                float pr = s_specPitch * 0.0174532925f;
                float dist = 3.2f;
                V3 pivot{ tp.x, tp.y + 1.45f, tp.z };
                V3 camP{ pivot.x - sinf(yr) * cosf(pr) * dist,
                         pivot.y + sinf(pr) * dist,
                         pivot.z - cosf(yr) * cosf(pr) * dist };
                if (G.mSetPosition) { void* av[1] = { &camP }; Il2CppObject* e = nullptr; InvokeObj(G.mSetPosition, camTr, av, &e); }
                if (G.mTrSetRot && G.mQuatEuler) {
                    float rx = s_specPitch, ry = s_specYaw, rz = 0.f;
                    void* eav[3] = { &rx, &ry, &rz }; Il2CppObject* qe = nullptr;
                    Il2CppObject* qBox = InvokeObj(G.mQuatEuler, nullptr, eav, &qe);
                    if (!qe && qBox) { void* rav[1] = { (char*)qBox + 0x10 }; InvokeObj(G.mTrSetRot, camTr, rav, &qe); }
                }
                return;
            }
        }
    }
    if (s_specActive) {
        Wr<unsigned char>(bz, 0x9D, s_specOrigExtCam);
        s_specActive = false;
        L("spectate [MT]: OFF restored");
    }
}

static bool MainThreadInit();
static void MainThreadWorkerTick();
static void SaveAndRestore();
static void RestoreFreeze();

static void HookMainTick(void* self, const MethodInfo* m) {
    static ULONGLONG nextInitAttempt = 0;
    g_gameMainThreadId = (LONG)GetCurrentThreadId();
    // First hooked Update: resolve game types and load config on the real Unity thread.
    if (g_mainInitState == 0) {
        ULONGLONG nowMs = (ULONGLONG)GetTickCount();
        if (nowMs >= nextInitAttempt && InterlockedCompareExchange(&g_mainInitState, 1, 0) == 0) {
            bool ok = MainThreadInit();
            if (ok) {
                InterlockedExchange(&g_mainInitState, 2);
                L("main-thread init ok");
            } else {
                nextInitAttempt = nowMs + 2000;
                InterlockedExchange(&g_mainInitState, 0);
                L("main-thread init failed, retry in 2s");
            }
        }
        if (g_mtOrigTick) ((void(*)(void*, const MethodInfo*))g_mtOrigTick)(self, m);
        return;
    }
    if (g_mainInitState == 2) {
        // Unload path: restore game state on the main thread while the hook is still installed.
        if (g_finalRestoreDone == 0 && InterlockedCompareExchange(&g_finalRestoreReq, 2, 1) == 1) {
            RestoreFreeze();
            SaveAndRestore();
            InterlockedExchange(&g_finalRestoreDone, 1);
        }
        ++g_mtTicks;
        if (g_hookedInteractor && self && UnityAlive(self)) g_liveInteractor = self;
        UpdateCameraMatrixOnMainThread();
        TickLoopModeOnMainThread();
        TickAmmoOnMainThread();
        TickFlyNoclipOnMainThread();
        TickParkourOnMainThread();
        TickMeleeNoCdOnMainThread();
        TickPlayerSpeedOnMainThread();
        TickThirdPersonOnMainThread();
        TickMultiplayerOnMainThread();
        TickGhostClearAggroOnMainThread();
        TickBlackHoleMagnetOnMainThread();
        TickHudTelemetryOnMainThread();
        TickZombieScaleOnMainThread();
        TickEnvironmentOnMainThread();
        TickTimeScaleOnMainThread();
        TickFreecamAndSpectateOnMainThread();
        SyncBlzFreezeOnMainThread();
        UpdateVisibilityOnMainThread();
        UpdateEliteBoundsOnMainThread();
        RefreshCardSnapshotOnMainThread();
        RefreshGunSnapshotOnMainThread();
        RunMtQueueOneTick();
        if (g_running) MainThreadWorkerTick();
    }
    if (g_mtOrigTick) ((void(*)(void*, const MethodInfo*))g_mtOrigTick)(self, m);
}

static bool InstallMainTickHook() {
    if (!g_gunCsInit) { InitializeCriticalSection(&g_gunCs); g_gunCsInit = true; }
    if (!g_mpCsInit)  { InitializeCriticalSection(&g_mpCs);  g_mpCsInit  = true; }
    if (g_tickSlot) return true;
    Il2CppClass* k = FindClass("Brutalist.Interaction", "Interactor");
    const MethodInfo* upd = k ? FindMethod(k, "Update", 0) : nullptr;
    const char* name = "Interactor.Update";
    g_hookedInteractor = (upd != nullptr);
    if (!upd) {
        Il2CppClass* rk = G.cRogue ? G.cRogue : FindClass("Brutalist.Dungeon", "DungeonRoguelike");
        if (rk) upd = FindMethod(rk, "Update", 0);
        name = "DungeonRoguelike.Update";
        g_hookedInteractor = false;
    }
    if (!upd) { L("mt hook: no Update method found"); return false; }
    void** slot = (void**)upd;
    void* orig = *slot;
    DWORD old = 0;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) { L("mt hook: VirtualProtect failed %lu", GetLastError()); return false; }
    g_mtOrigTick = orig;
    g_tickSlot = slot;
    *slot = (void*)&HookMainTick;
    VirtualProtect(slot, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), slot, 8);
    L("tick hook installed: %s=%p orig=%p", name, (void*)upd, g_mtOrigTick);
    return true;
}

static void UninstallMainTickHook() {
    g_liveInteractor = nullptr;
    if (!g_tickSlot || !g_mtOrigTick) return;
    DWORD old = 0;
    if (VirtualProtect(g_tickSlot, 8, PAGE_READWRITE, &old)) {
        *g_tickSlot = g_mtOrigTick;
        VirtualProtect(g_tickSlot, 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_tickSlot, 8);
    }
    L("tick hook uninstalled");
    g_tickSlot = nullptr;
}

static float ZombieBaseSpeed(void* st) {
    if (!UnityAlive(st) || IsBadReadPtr(st, 0x44)) return -1.f;
    auto it = g_baseZSpeed.find(st);
    if (it != g_baseZSpeed.end()) return it->second;
    float v = Rd<float>(st, OFF_STATS_MOVESPEED);
    if (v > 0.05f && v < 200.f) { g_baseZSpeed[st] = v; return v; }
    return -1.f;
}

static void RestoreFreeze() {
    InterlockedExchange(&g_mtSpeedSync, 1);
    int nSpeed = 0;
    float mul = std::max(0.01f, C.zombieSpeedMul);
    if (G.waves && UnityAlive(G.waves) && g_waveSaved) {
        Wr<float>(G.waves, OFF_W_WALK,   S.wWalk * mul);
        Wr<float>(G.waves, OFF_W_RUN,    S.wRun * mul);
        Wr<float>(G.waves, OFF_W_SPRINT, S.wSprint * mul);
    }
    for (auto it = g_baseZSpeed.begin(); it != g_baseZSpeed.end(); ) {
        if (!UnityAlive(it->first) || IsBadReadPtr(it->first, 0x44)) {
            it = g_baseZSpeed.erase(it);
            continue;
        }
        Wr<float>(it->first, OFF_STATS_MOVESPEED, it->second * mul);
        ++nSpeed;
        ++it;
    }
    int nEn = 0;
    for (void* o : g_disabledZombies) {
        if (!UnityAlive(o) || !G.mSetEnabled) continue;
        if (!IsGameMainThread()) QueueMtJob(MT_SET_ENABLED, "", o, 1);
        else { unsigned char on = 1; void* a[1] = { &on }; InvokeVoid(G.mSetEnabled, o, a); }
        ++nEn;
    }
    g_disabledZombies.clear();
    g_frozenPos.clear();
    L("freeze: OFF restored (blz sync=1, waves walk=%.2f, stats=%d, elites=%d)", S.wWalk * mul, nSpeed, nEn);
}

static void ApplyFreeze() {
    bool wantFreeze = C.freezeZombies || C.freezeLockHard;
    if (!wantFreeze) {
        if (g_freezeWasOn) {
            g_freezeWasOn = false;
            RestoreFreeze();
            TargGuard g; for (auto& t : g_targets) t.hasFrozen = false;
        }
        return;
    }
    bool entering = !g_freezeWasOn;
    g_freezeWasOn = true;
    if (entering) InterlockedExchange(&g_mtSpeedSync, 1);
    // Prune destroyed zombies so set doesn't accumulate stale pointers across waves
    for (auto it = g_disabledZombies.begin(); it != g_disabledZombies.end(); ) {
        if (!UnityAlive(*it)) it = g_disabledZombies.erase(it);
        else ++it;
    }
    // Pool zombies (blb) are frozen on the main thread inside blz.bqqs via SyncBlzFreezeOnMainThread().
    // Non-blb elite/special subclasses run standalone MonoBehaviour logic -> toggle enabled on MT.
    int elitesNew = 0;
    if (C.freezeHard && G.mSetEnabled) {
        std::vector<Target> snapD; { TargGuard g; snapD = g_targets; }
        for (auto& t : snapD) {
            if (!UnityAlive(t.obj) || g_disabledZombies.count(t.obj)) continue;
            if (G.cBlb && g_api.object_get_class((Il2CppObject*)t.obj) == G.cBlb) continue;
            if (!IsGameMainThread()) QueueMtJob(MT_SET_ENABLED, "", t.obj, 0);
            else { unsigned char off = 0; void* a[1] = { &off }; InvokeVoid(G.mSetEnabled, t.obj, a); }
            g_disabledZombies.insert(t.obj);
            ++elitesNew;
        }
    }
    if (entering || elitesNew > 0) {
        L("freeze: ON (blz slots freezing on MT, elites disabled=%d total=%zu)", elitesNew, g_disabledZombies.size());
    }
}

static void ApplyZombieSpeed() {
    if (!G.waves || !UnityAlive(G.waves)) { G.waves = nullptr; return; }
    if (!g_waveSaved) {
        float w = Rd<float>(G.waves, OFF_W_WALK);
        float r = Rd<float>(G.waves, OFF_W_RUN);
        float sp = Rd<float>(G.waves, OFF_W_SPRINT);
        if (w > 0.05f && w < 100.f) {
            S.wWalk = w; S.wRun = r; S.wSprint = sp;
            L("speed: saved waves walk=%.2f run=%.2f sprint=%.2f", S.wWalk, S.wRun, S.wSprint);
        } else {
            S.wWalk = 1.70f; S.wRun = 3.90f; S.wSprint = 5.40f;
            L("speed: waves walk=%.2f invalid, fallback defaults (1.70/3.90/5.40)", w);
        }
        g_waveSaved = true;
    }
    float mul = std::max(0.05f, C.zombieSpeedMul);
    // Keep DungeonWaves spawn speeds non-zero even when freezing so mid-wave spawns
    // bake real speeds and unfreeze cleanly; live zombies are halted in blz/MT.
    Wr<float>(G.waves, OFF_W_WALK,   S.wWalk * mul);
    Wr<float>(G.waves, OFF_W_RUN,    S.wRun * mul);
    Wr<float>(G.waves, OFF_W_SPRINT, S.wSprint * mul);
    if (!(C.freezeZombies || C.freezeLockHard)) {
        std::vector<Target> snap; { TargGuard g; snap = g_targets; }
        for (auto& t : snap) {
            if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x90)) continue;
            void* st = Rd<void*>(t.obj, OFF_ZOMBIE_STATS);
            if (!UnityAlive(st)) continue;
            float base = ZombieBaseSpeed(st);
            if (base < 0.f) continue;
            float want = base * mul;
            if (fabsf(Rd<float>(st, OFF_STATS_MOVESPEED) - want) > 0.001f) Wr<float>(st, OFF_STATS_MOVESPEED, want);
        }
    }
    static float lastMul = -1.f;
    if (fabsf(mul - lastMul) > 0.001f) {
        lastMul = mul;
        InterlockedExchange(&g_mtSpeedSync, 1);
        L("speed: wave multiplier -> %.2f (walk=%.2f run=%.2f sprint=%.2f)", mul, S.wWalk * mul, S.wRun * mul, S.wSprint * mul);
    }
}

// ------------------------------------------------------------------ feature apply
static void ApplyDevCheats() {
    // Brutalist.Dungeon.DevCheats is stripped/unused in Mortuus Demo gameplay (only referenced by debug reset class `fa`).
    // Real GodMode / OneHitKill / WeaponDamage / SelfPointsMul / Speed are applied via live hooks and gameplay fields.
}

static void ApplyZombieHealth() {
    for (auto it = g_baseZHpMul.begin(); it != g_baseZHpMul.end(); ) {
        if (!UnityAlive(it->first) || IsBadReadPtr(it->first, 0x90) || Rd<unsigned char>(it->first, OFF_ZOMBIE_DEAD) != 0) {
            g_lastZHpScale.erase(it->first);
            g_appliedZHpMul.erase(it->first);
            g_savedOneHitHp.erase(it->first);
            it = g_baseZHpMul.erase(it);
        } else ++it;
    }
    std::vector<Target> snap; { TargGuard g; snap = g_targets; }
    if (snap.empty()) return;
    float wantScale = std::max(0.1f, std::min(9999999.f, C.zombieHpMul));
    static float lastLoggedMul = 1.f;
    static DWORD lastNewLog = 0;
    int updated = 0;
    float sampHp = 0.f, sampMul = 0.f;
    for (auto& t : snap) {
        if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x90)) continue;
        if (Rd<unsigned char>(t.obj, OFF_ZOMBIE_DEAD)) continue;
        float curMul = Rd<float>(t.obj, OFF_ZOMBIE_HP2);
        auto itApp = g_appliedZHpMul.find(t.obj);
        bool needRebase = !g_baseZHpMul.count(t.obj) || itApp == g_appliedZHpMul.end() ||
                          fabsf(curMul - itApp->second) > std::max(0.01f, fabsf(itApp->second) * 0.005f);
        if (needRebase && curMul > 0.01f && curMul < 1e9f) {
            g_baseZHpMul[t.obj] = curMul;
            g_lastZHpScale[t.obj] = 1.0f;
            g_appliedZHpMul[t.obj] = curMul;
        }
        auto itScale = g_lastZHpScale.find(t.obj);
        if (itScale != g_lastZHpScale.end() && fabsf(itScale->second - wantScale) > 0.001f) {
            float ratio = wantScale / itScale->second;
            float newMul = std::min(1e12f, g_baseZHpMul[t.obj] * wantScale);
            Wr<float>(t.obj, OFF_ZOMBIE_HP2, newMul);
            g_appliedZHpMul[t.obj] = newMul;
            if (!C.oneHitKill) {
                float hp = Rd<float>(t.obj, OFF_ZOMBIE_HP);
                if (hp > 0.f && hp < 1e13f) Wr<float>(t.obj, OFF_ZOMBIE_HP, std::min(1e13f, hp * ratio));
            }
            itScale->second = wantScale;
            sampHp = Rd<float>(t.obj, OFF_ZOMBIE_HP);
            sampMul = newMul;
            ++updated;
        }
    }
    DWORD nowMs = GetTickCount();
    if (updated > 0 && (fabsf(wantScale - lastLoggedMul) > 0.001f || (fabsf(wantScale - 1.f) > 0.001f && nowMs - lastNewLog >= 3000))) {
        lastLoggedMul = wantScale;
        lastNewLog = nowMs;
        L("zhp: applied mul=%.2f to %d zombies (sample hp=%.1f mul=%.2f)", wantScale, updated, sampHp, sampMul);
    }

    static bool prevOneHit = false;
    if (C.oneHitKill) {
        int ohCnt = 0;
        for (auto& t : snap) {
            if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x90)) continue;
            if (Rd<unsigned char>(t.obj, OFF_ZOMBIE_DEAD)) continue;
            float hp = Rd<float>(t.obj, OFF_ZOMBIE_HP);
            if (hp > 0.05f && hp < 1e13f) {
                if (!g_savedOneHitHp.count(t.obj)) g_savedOneHitHp[t.obj] = hp;
                Wr<float>(t.obj, OFF_ZOMBIE_HP, 0.01f);
                ++ohCnt;
            }
        }
        if (!prevOneHit || ohCnt > 0) {
            prevOneHit = true;
            if (ohCnt > 0) L("onehit: clamped %d zombies to 0.01 HP", ohCnt);
        }
    } else if (prevOneHit) {
        prevOneHit = false;
        int rest = 0;
        for (auto& t : snap) {
            if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x90)) continue;
            auto it = g_savedOneHitHp.find(t.obj);
            if (it != g_savedOneHitHp.end()) {
                if (!Rd<unsigned char>(t.obj, OFF_ZOMBIE_DEAD)) {
                    float scale = g_lastZHpScale.count(t.obj) ? g_lastZHpScale[t.obj] : 1.0f;
                    Wr<float>(t.obj, OFF_ZOMBIE_HP, std::min(1e13f, it->second * scale));
                    ++rest;
                }
            }
        }
        g_savedOneHitHp.clear();
        L("onehit: restored %d zombies", rest);
    }
}

static void ApplyElementChance() {
    static bool wasOn = false;
    static float lastPct = -1.f;
    if (C.elemOverride) {
        if (!S.haveBmt && G.cBmt) {
            S.bmtV = StB(G.cBmt, "bxjv");
            S.bmtW = StB(G.cBmt, "bxjw");
            S.bmtX = StB(G.cBmt, "bxjx");
            S.haveBmt = true;
        }
        if (G.cBmt) {
            SetStB(G.cBmt, "bxjv", 1);
            SetStB(G.cBmt, "bxjw", 1);
            SetStB(G.cBmt, "bxjx", 1);
        }
        if (G.cPool) {
            FieldInfo* fb = g_api.class_get_field_from_name(G.cPool, "bxxc");
            if (fb) {
                Il2CppObject* arr = nullptr;
                g_api.field_static_get_value(fb, &arr);
                if (arr && g_api.array_length(arr) >= 6) {
                    unsigned char* elems = (unsigned char*)arr + 0x20;
                    if (!S.haveBnbElem) {
                        memcpy(S.bnbElem, elems, 6);
                        S.haveBnbElem = true;
                    }
                    for (int i = 1; i <= 5; ++i) elems[i] = 1;
                }
            }
        }
        float pct = std::max(0.f, std::min(100.f, C.elemChancePct));
        if (!wasOn || fabsf(pct - lastPct) > 0.1f) {
            void* fn = G.mElemPki ? *(void**)G.mElemPki : nullptr;
            bool ok = PatchReturnFloat(PATCH_ELEM_PKI, fn, pct / 100.f);
            wasOn = true;
            lastPct = pct;
            L("elem: override=1 chance=%.0f%% ssu=%p(%d)", pct, fn, ok ? 1 : 0);
        }
    } else if (wasOn) {
        wasOn = false;
        lastPct = -1.f;
        RestorePatch(PATCH_ELEM_PKI);
        if (S.haveBmt && G.cBmt) {
            SetStB(G.cBmt, "bxjv", S.bmtV);
            SetStB(G.cBmt, "bxjw", S.bmtW);
            SetStB(G.cBmt, "bxjx", S.bmtX);
        }
        if (S.haveBnbElem && G.cPool) {
            FieldInfo* fb = g_api.class_get_field_from_name(G.cPool, "bxxc");
            if (fb) {
                Il2CppObject* arr = nullptr;
                g_api.field_static_get_value(fb, &arr);
                if (arr && g_api.array_length(arr) >= 6) {
                    memcpy((unsigned char*)arr + 0x20, S.bnbElem, 6);
                }
            }
        }
        L("elem: restored");
    }
}

static void ApplyBuffDrop() {
    static bool wasOn = false;
    static float lastPct = -1.f;
    static unsigned char* callSite = nullptr;
    static unsigned char* capSite = nullptr;
    if (!G.mBmqDrop) return;
    if (C.buffDropOverride) {
        unsigned char* cave = EnsureCave();
        if (!cave) return;
        float pct = std::max(0.f, std::min(100.f, C.buffDropPct));
        float* pChance = (float*)(cave + 0x00);
        *pChance = (pct >= 99.9f) ? 1.01f : (pct <= 0.1f ? -1.0f : (pct / 100.f));
        if (pct <= 0.1f && G.cBmq) SetStB(G.cBmq, "bxhy", 0); // clear pity drop flag when 0%
        if (!wasOn) {
            unsigned char* fn = *(unsigned char**)G.mBmqDrop;
            if (fn && !IsBadReadPtr(fn, 0x380)) {
                // 1) Locate `call Random.get_value` before `comiss xmm0, [rip+disp32]; jae ...` in but.umc
                callSite = nullptr;
                if (fn[0x155] == 0xE8 && fn[0x15A] == 0x0F && fn[0x15B] == 0x2F && fn[0x15C] == 0x05 &&
                    fn[0x161] == 0x0F && fn[0x162] == 0x83) {
                    callSite = fn + 0x155;
                } else {
                    for (int i = 0x100; i < 0x240; ++i) {
                        if (fn[i] == 0xE8 && fn[i + 5] == 0x0F && fn[i + 6] == 0x2F && fn[i + 7] == 0x05 &&
                            fn[i + 12] == 0x0F && fn[i + 13] == 0x83) {
                            callSite = fn + i;
                            break;
                        }
                    }
                }
                // 2) Locate per-round 6-drop limit `cmp dword ptr [rax/rcx+0x28], 6; jge ...` in but.umc
                capSite = nullptr;
                if (fn[0x149] == 0x83 && (fn[0x14A] == 0x78 || fn[0x14A] == 0x79) && fn[0x14B] == 0x28 && fn[0x14C] == 0x06 &&
                    fn[0x14D] == 0x0F && fn[0x14E] == 0x8D) {
                    capSite = fn + 0x14D;
                } else {
                    for (int i = 0x100; i < 0x240; ++i) {
                        if (fn[i] == 0x83 && (fn[i + 1] == 0x78 || fn[i + 1] == 0x79) && fn[i + 2] == 0x28 && fn[i + 3] == 0x06 &&
                            fn[i + 4] == 0x0F && fn[i + 5] == 0x8D) {
                            capSite = fn + i + 4;
                            break;
                        }
                    }
                }
                if (callSite) {
                    int32_t origRel = 0;
                    memcpy(&origRel, callSite + 1, 4);
                    uintptr_t origTarget = (uintptr_t)(callSite + 5) + (intptr_t)origRel;
                    unsigned char* code = cave + 0x20;
                    int k = 0;
                    // sub rsp, 0x28
                    code[k++] = 0x48; code[k++] = 0x83; code[k++] = 0xEC; code[k++] = 0x28;
                    // mov rax, origTarget
                    code[k++] = 0x48; code[k++] = 0xB8;
                    memcpy(code + k, &origTarget, 8); k += 8;
                    // call rax
                    code[k++] = 0xFF; code[k++] = 0xD0;
                    // movss xmm1, dword ptr [rip + disp32 to pChance]
                    int32_t disp = (int32_t)((uintptr_t)pChance - (uintptr_t)(code + k + 8));
                    code[k++] = 0xF3; code[k++] = 0x0F; code[k++] = 0x10; code[k++] = 0x0D;
                    memcpy(code + k, &disp, 4); k += 4;
                    // comiss xmm0, xmm1
                    code[k++] = 0x0F; code[k++] = 0x2F; code[k++] = 0xC1;
                    // jb .drop (+11 bytes)
                    code[k++] = 0x72; code[k++] = 0x0B;
                    // mov eax, 0x40000000 (2.0f -> skip drop)
                    code[k++] = 0xB8; code[k++] = 0x00; code[k++] = 0x00; code[k++] = 0x00; code[k++] = 0x40;
                    // movd xmm0, eax
                    code[k++] = 0x66; code[k++] = 0x0F; code[k++] = 0x6E; code[k++] = 0xC0;
                    // jmp .done (+9 bytes)
                    code[k++] = 0xEB; code[k++] = 0x09;
                    // .drop: mov eax, 0xBF800000 (-1.0f -> guaranteed xmm6 > xmm0 drop)
                    code[k++] = 0xB8; code[k++] = 0x00; code[k++] = 0x00; code[k++] = 0x80; code[k++] = 0xBF;
                    // movd xmm0, eax
                    code[k++] = 0x66; code[k++] = 0x0F; code[k++] = 0x6E; code[k++] = 0xC0;
                    // .done: add rsp, 0x28; ret
                    code[k++] = 0x48; code[k++] = 0x83; code[k++] = 0xC4; code[k++] = 0x28;
                    code[k++] = 0xC3;
                    FlushInstructionCache(GetCurrentProcess(), code, (size_t)k);

                    int32_t patchRel = (int32_t)((uintptr_t)code - (uintptr_t)(callSite + 5));
                    unsigned char pb[5] = { 0xE8, 0, 0, 0, 0 };
                    memcpy(pb + 1, &patchRel, 4);
                    bool okDrop = ApplyPatchBytes(PATCH_BUFF_DROP, callSite, pb, 5);
                    bool okCap = false;
                    if (capSite) {
                        unsigned char nops[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
                        okCap = ApplyPatchBytes(PATCH_BUFF_CAP, capSite, nops, 6);
                    }
                    wasOn = okDrop;
                    lastPct = pct;
                    L("buffdrop: override=1 chance=%.0f%% bmq.reo site=%p(%d) cap=%p(%d) orig=%p",
                      pct, (void*)callSite, okDrop ? 1 : 0, (void*)capSite, okCap ? 1 : 0, (void*)origTarget);
                } else {
                    L("buffdrop: call site not found in bmq.reo=%p", (void*)fn);
                }
            }
        } else if (fabsf(pct - lastPct) > 0.1f) {
            lastPct = pct;
            L("buffdrop: chance=%.0f%%", pct);
        }
    } else if (wasOn) {
        wasOn = false;
        lastPct = -1.f;
        RestorePatch(PATCH_BUFF_DROP);
        RestorePatch(PATCH_BUFF_CAP);
        L("buffdrop: restored");
    }
}
static void ApplyGunDebug() {
    // Brutalist.Guns.GunDebug is unused by real weapon code; never write to it so enchantments stay clean.
}

static void RestoreScoreState(bool fullRestore, bool refreshHud) {
    if (!g_scoreObj || !UnityAlive(g_scoreObj) || IsBadReadPtr(g_scoreObj, 0x68)) return;
    if (!g_scoreSaved) return;
    Wr<unsigned char>(g_scoreObj, OFF_SCORE_INF, g_origScoreInf);
    if (fullRestore) {
        Wr<int>(g_scoreObj, OFF_SCORE_HIT, g_origScoreHit);
        Wr<int>(g_scoreObj, OFF_SCORE_KILL, g_origScoreKill);
        Wr<int>(g_scoreObj, OFF_SCORE_HEAD, g_origScoreHead);
    }
    int pts = Rd<int>(g_scoreObj, OFF_SCORE_PTS);
    int earn = Rd<int>(g_scoreObj, OFF_SCORE_EARN);
    if (refreshHud) QueueMtJob(MT_REFRESH_SCORE, "", g_scoreObj, pts, earn);
    L("score: restored inf=%d full=%d pts=%d earned=%d", (int)g_origScoreInf, fullRestore ? 1 : 0, pts, earn);
}

static void ApplyScoreBoost() {
    if (!G.cScore) return;
    static ULONGLONG lastFind = 0;
    static bool s_wasOn = false;
    static int s_lastHit = -1, s_lastKill = -1, s_lastHead = -1;
    if (!g_scoreObj || !UnityAlive(g_scoreObj)) {
        g_scoreObj = nullptr;
        s_lastHit = s_lastKill = s_lastHead = -1;
        if (GetTickCount() - lastFind < 500) return;
        lastFind = GetTickCount();
        FieldInfo* fs = FindField(G.cScore, "<brli>k__BackingField");
        if (fs) {
            void* p = nullptr;
            g_api.field_static_get_value(fs, &p);
            if (p && UnityAlive(p)) g_scoreObj = p;
        }
        if (!g_scoreObj) {
            auto v = FindAll(G.cScore);
            if (!v.empty() && UnityAlive(v[0])) g_scoreObj = v[0];
        }
        if (g_scoreObj) {
            g_origScoreInf = Rd<unsigned char>(g_scoreObj, OFF_SCORE_INF);
            g_origScoreHit = Rd<int>(g_scoreObj, OFF_SCORE_HIT);
            g_origScoreKill = Rd<int>(g_scoreObj, OFF_SCORE_KILL);
            g_origScoreHead = Rd<int>(g_scoreObj, OFF_SCORE_HEAD);
            g_scoreSaved = true;
            L("score config instance %p (origInf=%d hit=%d kill=%d head=%d)", g_scoreObj, (int)g_origScoreInf, g_origScoreHit, g_origScoreKill, g_origScoreHead);
        }
        return;
    }
    if (!g_scoreSaved) {
        g_origScoreInf = Rd<unsigned char>(g_scoreObj, OFF_SCORE_INF);
        g_origScoreHit = Rd<int>(g_scoreObj, OFF_SCORE_HIT);
        g_origScoreKill = Rd<int>(g_scoreObj, OFF_SCORE_KILL);
        g_origScoreHead = Rd<int>(g_scoreObj, OFF_SCORE_HEAD);
        g_scoreSaved = true;
    }

    // Always apply Hit / Kill / Headshot score values independently of 无限点数
    int wantHit  = std::max(0, (int)roundf(C.scoreHit));
    int wantKill = std::max(0, (int)roundf(C.scoreKill));
    int wantHead = std::max(0, (int)roundf(C.scoreHead));
    Wr<int>(g_scoreObj, OFF_SCORE_HIT,  wantHit);
    Wr<int>(g_scoreObj, OFF_SCORE_KILL, wantKill);
    Wr<int>(g_scoreObj, OFF_SCORE_HEAD, wantHead);
    if (wantHit != s_lastHit || wantKill != s_lastKill || wantHead != s_lastHead) {
        s_lastHit = wantHit; s_lastKill = wantKill; s_lastHead = wantHead;
        L("score: rates hit=%d kill=%d head=%d", wantHit, wantKill, wantHead);
    }

    if (C.scoreBoost) {
        Wr<unsigned char>(g_scoreObj, OFF_SCORE_INF, 1);
        if (!s_wasOn) {
            s_wasOn = true;
            QueueMtJob(MT_REFRESH_SCORE, "", g_scoreObj, Rd<int>(g_scoreObj, OFF_SCORE_PTS), Rd<int>(g_scoreObj, OFF_SCORE_EARN));
            L("score: infinite ON");
        }
    } else if (s_wasOn) {
        s_wasOn = false;
        RestoreScoreState(false, true);
    }
}

static unsigned char* FindCallBeforeMovd(unsigned char* fn, uintptr_t targetAddr) {
    if (!fn || IsBadReadPtr(fn, 0x100)) return nullptr;
    for (int i = 0x28; i < 0x90; ++i) {
        if (fn[i] == 0xE8 && fn[i + 5] == 0x66 && fn[i + 6] == 0x0F && fn[i + 7] == 0x6E && fn[i + 8] == 0xCF) {
            int32_t rel = 0; memcpy(&rel, fn + i + 1, 4);
            uintptr_t dst = (uintptr_t)(fn + i + 5) + (intptr_t)rel;
            if (!targetAddr || dst == targetAddr) return fn + i;
        }
    }
    return nullptr;
}

static void ApplySelfPointsMul() {
    static bool wasOn = false;
    static float lastMul = 1.f;
    if (!G.mScoreEie || !G.mCardPtsMul) return;
    float mul = std::max(0.1f, std::min(100.f, C.selfPointsMul));
    bool wantOn = (fabsf(mul - 1.0f) > 0.005f);
    if (wantOn) {
        unsigned char* cave = EnsureCave();
        if (!cave) return;
        float* pMul = (float*)(cave + 0x08);
        *pMul = mul;
        if (!wasOn) {
            void* fnRlk = *(void**)G.mCardPtsMul;
            unsigned char* fnEie = *(unsigned char**)G.mScoreEie;
            unsigned char* fnNqf = G.mScoreNqf ? *(unsigned char**)G.mScoreNqf : nullptr;
            unsigned char* siteE = FindCallBeforeMovd(fnEie, (uintptr_t)fnRlk);
            unsigned char* siteN = fnNqf ? FindCallBeforeMovd(fnNqf, (uintptr_t)fnRlk) : nullptr;
            if (siteE || siteN) {
                unsigned char* code = cave + 0xB0;
                int k = 0;
                code[k++] = 0x48; code[k++] = 0x83; code[k++] = 0xEC; code[k++] = 0x28; // sub rsp, 0x28
                uint64_t tgt = (uint64_t)fnRlk;
                code[k++] = 0x48; code[k++] = 0xB8; memcpy(code + k, &tgt, 8); k += 8; // mov rax, fnRlk
                code[k++] = 0xFF; code[k++] = 0xD0;                                     // call rax
                int32_t disp = (int32_t)((uintptr_t)pMul - (uintptr_t)(code + k + 8));
                code[k++] = 0xF3; code[k++] = 0x0F; code[k++] = 0x59; code[k++] = 0x05; // mulss xmm0, [rip+disp]
                memcpy(code + k, &disp, 4); k += 4;
                code[k++] = 0x48; code[k++] = 0x83; code[k++] = 0xC4; code[k++] = 0x28; // add rsp, 0x28
                code[k++] = 0xC3;                                                       // ret
                FlushInstructionCache(GetCurrentProcess(), code, (size_t)k);

                bool okE = false, okN = false;
                if (siteE) {
                    int32_t rel = (int32_t)((uintptr_t)code - (uintptr_t)(siteE + 5));
                    unsigned char pb[5] = { 0xE8, 0, 0, 0, 0 }; memcpy(pb + 1, &rel, 4);
                    okE = ApplyPatchBytes(PATCH_SELF_PTS_EIE, siteE, pb, 5);
                }
                if (siteN) {
                    int32_t rel = (int32_t)((uintptr_t)code - (uintptr_t)(siteN + 5));
                    unsigned char pb[5] = { 0xE8, 0, 0, 0, 0 }; memcpy(pb + 1, &rel, 4);
                    okN = ApplyPatchBytes(PATCH_SELF_PTS_NQF, siteN, pb, 5);
                }
                wasOn = (okE || okN);
                lastMul = mul;
                L("selfPtsMul: patched mul=x%.1f eie=%p(%d) nqf=%p(%d)", mul, (void*)siteE, okE ? 1 : 0, (void*)siteN, okN ? 1 : 0);
            } else {
                L("selfPtsMul: call sites not found in bfi.eie/nqf");
            }
        } else if (fabsf(mul - lastMul) > 0.05f) {
            lastMul = mul;
            L("selfPtsMul: mul=x%.1f", mul);
        }
    } else if (wasOn) {
        wasOn = false;
        lastMul = 1.0f;
        RestorePatch(PATCH_SELF_PTS_EIE);
        RestorePatch(PATCH_SELF_PTS_NQF);
        L("selfPtsMul: restored x1.0");
    }
}
// ProceduralGuns.ccb is the live weapon state (in MP multiple instances may exist, pick active closest to camera).
// +0x15C <bwfj>k__BackingField int = rounds in magazine, +0x160 <bwfk>k__BackingField int = reserve,
// +0xB0 infiniteMagazine bool. Verified against the HUD reading 5 / 72.
#define OFF_GUN_MAG      0x16C
#define OFF_GUN_RESERVE  0x170
#define OFF_GUN_INFMAG   0xB0

static void* GunStateInst() {
    if (!IsGameMainThread()) return nullptr;
    static void* cached = nullptr;
    static DWORD last = 0;
    DWORD now = GetTickCount();
    if (cached && UnityAlive(cached) && now - last < 250) {
        bool stillActive = true;
        if (G.mGetEnabled) {
            Il2CppObject* er = InvokeObj(G.mGetEnabled, cached, nullptr, nullptr);
            if (!er || *(unsigned char*)((char*)er + 0x10) == 0) stillActive = false;
        }
        if (stillActive && G.mGetGameObject && G.mActiveInHierarchy) {
            Il2CppObject* go = InvokeObj(G.mGetGameObject, cached, nullptr, nullptr);
            if (!UnityAlive(go)) stillActive = false;
            else {
                Il2CppObject* ar = InvokeObj(G.mActiveInHierarchy, go, nullptr, nullptr);
                if (!ar || *(unsigned char*)((char*)ar + 0x10) == 0) stillActive = false;
            }
        }
        if (stillActive) return cached;
    }
    last = now;
    cached = nullptr;
    if (!G.cGunState) return nullptr;
    std::vector<void*> v = FindAll(G.cGunState);
    if (v.empty()) return nullptr;
    if (v.size() == 1 && UnityAlive(v[0])) { cached = v[0]; return cached; }

    float bestD = 1e9f;
    void* fallback = nullptr;
    for (void* w : v) {
        if (!UnityAlive(w)) continue;
        if (!fallback) fallback = w;
        if (G.mGetEnabled) {
            Il2CppObject* er = InvokeObj(G.mGetEnabled, w, nullptr, nullptr);
            if (!er || *(unsigned char*)((char*)er + 0x10) == 0) continue;
        }
        if (G.mGetGameObject && G.mActiveInHierarchy) {
            Il2CppObject* go = InvokeObj(G.mGetGameObject, w, nullptr, nullptr);
            if (!UnityAlive(go)) continue;
            Il2CppObject* ar = InvokeObj(G.mActiveInHierarchy, go, nullptr, nullptr);
            if (!ar || *(unsigned char*)((char*)ar + 0x10) == 0) continue;
        }
        if (G.mGetTransform && G.mGetPosition) {
            Il2CppObject* tr = InvokeObj(G.mGetTransform, w, nullptr, nullptr);
            V3 wp{};
            if (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, &wp)) {
                float d = V3Len(V3Sub(wp, g_camPos));
                if (d < bestD) { bestD = d; cached = w; }
                continue;
            }
        }
        if (!cached) cached = w;
    }
    if (!cached) cached = fallback;
    return cached;
}

static void ApplyAmmo() {
    // Worker thread only refreshes authoritative active weapon pointer & caps;
    // all actual ammo writes run strictly on the main thread in TickAmmoOnMainThread().
    void* fh = FhInst();
    if (fh && UnityAlive(fh)) g_liveFh = fh;
    void* w = (fh && UnityAlive(fh) && !IsBadReadPtr(fh, 0x30)) ? Rd<void*>(fh, 0x20) : nullptr;
    if (!w || !UnityAlive(w)) w = GunStateInst();
    if (!w || !UnityAlive(w) || IsBadReadPtr(w, 0x180)) {
        g_activeGun = nullptr;
        InterlockedExchange(&g_activeMagCap, 0);
        InterlockedExchange(&g_activeResCap, 0);
        return;
    }
    g_activeGun = w;
    static DWORD lastLog = 0;
    if ((C.infMag || C.infReserve) && GetTickCount() - lastLog > 5000) {
        lastLog = GetTickCount();
        L("ammo: state fh=%p w=%p mag=%d/%ld reserve=%d/%ld", fh, w,
          Rd<int>(w, OFF_GUN_MAG), (long)g_activeMagCap,
          Rd<int>(w, OFF_GUN_RESERVE), (long)g_activeResCap);
    }
}

// ProceduralGuns.ccb also carries the real tuning multipliers (verified layout):
// +0x64 reloadSpeedMultiplier  +0x68 damageMultiplier  +0x80 fireRateMultiplier
// +0x88 magazineMultiplier     +0x8C reserveMultiplier +0x98 gunSpreadMultiplier
// +0xB4 recoilMultiplier       +0xB8 hipSpreadMultiplier +0xC0 adsSpreadMultiplier
#define OFF_GUN_RELOAD    0x64
#define OFF_GUN_DMG       0x68
#define OFF_GUN_FIRE      0x80
#define OFF_GUN_MAGMUL    0x88
#define OFF_GUN_RESMUL    0x8C
#define OFF_GUN_SPREAD    0x98
#define OFF_GUN_RECOIL    0xB4
#define OFF_GUN_HIPSPREAD 0xC4
#define OFF_GUN_ADSSPREAD 0xCC

struct WfpRecoilBase { float adsKick, adsCam, hipCam, hipKick; };
static std::map<void*, WfpRecoilBase> g_wfpRecoilBase;
static std::map<void*, std::pair<float, float>> g_cbfMaxBase;
static std::map<void*, int> g_wfpFireModeBase;

static void RestoreFireModeState() {
    for (auto& kv : g_wfpFireModeBase) {
        if (kv.first && UnityAlive(kv.first) && !IsBadReadPtr(kv.first, 0x28)) {
            Wr<int>(kv.first, 0x20, kv.second);
        }
    }
    g_wfpFireModeBase.clear();
}

static void WrF(void* o, int off, float v) { memcpy((char*)o + off, &v, 4); }

static void RestoreRecoilState(void* w) {
    RestorePatch(PATCH_RECOIL_XOL);
    RestorePatch(PATCH_RECOIL_XOP);
    if (w && UnityAlive(w)) WrF(w, OFF_GUN_RECOIL, 1.f);
    for (auto& kv : g_cbfMaxBase) {
        if (!UnityAlive(kv.first)) continue;
        WrF(kv.first, 0x54, kv.second.first);
        WrF(kv.first, 0x58, kv.second.second);
    }
    for (auto& kv : g_wfpRecoilBase) {
        if (!UnityAlive(kv.first)) continue;
        WrF(kv.first, 0x12C, kv.second.adsKick);
        WrF(kv.first, 0x130, kv.second.adsCam);
        WrF(kv.first, 0x2DC, kv.second.hipCam);
        WrF(kv.first, 0x334, kv.second.hipKick);
    }
}

static void ApplyWeaponTune() {
    static void* lastW = nullptr;
    static void* lastProf = nullptr;
    static float lDmg = -1.f, lFire = -1.f, lReload = -1.f;
    static bool prevNoRecoil = false, prevNoSpread = false, prevFullAuto = false;
    void* w = GunStateInst();
    if (!w || !UnityAlive(w)) return;
    void* prof = Rd<void*>(w, 0x20);
    if (w != lastW || prof != lastProf) {
        bool firstSeen = (lastW == nullptr);
        if (!firstSeen) L("[wpn] switch detected w=%p prof=%p -> %p", w, lastProf, prof);
        lastW = w; lastProf = prof;
        if (firstSeen) {
            lDmg = C.weaponDamage; lFire = C.weaponFireRate; lReload = C.weaponReload;
        } else {
            // Re-apply only non-default user overrides so switching guns never wipes card buffs at 1.0x
            if (fabsf(C.weaponDamage - 1.f) > 0.001f)   lDmg = -1.f;
            if (fabsf(C.weaponFireRate - 1.f) > 0.001f) lFire = -1.f;
            if (fabsf(C.weaponReload - 1.f) > 0.001f)   lReload = -1.f;
            if (lDmg < 0.f || lFire < 0.f || lReload < 0.f) {
                L("[wpn] re-apply prof=%p dmg=%.2f fire=%.2f reload=%.2f", prof, C.weaponDamage, C.weaponFireRate, C.weaponReload);
            }
        }
    }
    float dmg = C.weaponDamage, fire = C.weaponFireRate, reload = C.weaponReload;
    if (dmg < 0.1f) dmg = 0.1f;
    if (fire < 0.1f) fire = 0.1f;
    if (reload < 0.1f) reload = 0.1f;
    // change-only writes for dmg/fire/reload so card buffs stay intact
    if (fabsf(dmg - lDmg) > 0.001f)       { WrF(w, OFF_GUN_DMG, dmg);       lDmg = dmg; }
    if (fabsf(fire - lFire) > 0.001f)     { WrF(w, OFF_GUN_FIRE, fire);     lFire = fire; }
    if (fabsf(reload - lReload) > 0.001f) { WrF(w, OFF_GUN_RELOAD, reload); lReload = reload; }

    // No Recoil: enforce ccb+0xB4, patch cbf.xol/xop (camera recoil + punch), zero cbf limits/vector & WeaponFeelProfile kick/recoil multipliers
    if (C.noRecoil) {
        WrF(w, OFF_GUN_RECOIL, 0.f);
        void* fxol = G.mCamRecoil ? *(void**)G.mCamRecoil : nullptr;
        void* fxop = G.mCamPunch ? *(void**)G.mCamPunch : nullptr;
        bool ok1 = PatchRet(PATCH_RECOIL_XOL, fxol);
        bool ok2 = PatchRet(PATCH_RECOIL_XOP, fxop);
        void* rig = Rd<void*>(w, 0x28);
        if (UnityAlive(rig)) {
            if (!g_cbfMaxBase.count(rig)) {
                g_cbfMaxBase[rig] = { Rd<float>(rig, 0x54), Rd<float>(rig, 0x58) };
            }
            WrF(rig, 0x54, 0.f);
            WrF(rig, 0x58, 0.f);
            V3 zero{ 0.f, 0.f, 0.f };
            Wr<V3>(rig, 0x78, zero);
        }
        if (UnityAlive(prof)) {
            if (!g_wfpRecoilBase.count(prof)) {
                g_wfpRecoilBase[prof] = {
                    Rd<float>(prof, 0x12C), Rd<float>(prof, 0x130),
                    Rd<float>(prof, 0x2DC), Rd<float>(prof, 0x334)
                };
            }
            WrF(prof, 0x12C, 0.f);
            WrF(prof, 0x130, 0.f);
            WrF(prof, 0x2DC, 0.f);
            WrF(prof, 0x334, 0.f);
        }
        if (!prevNoRecoil) {
            prevNoRecoil = true;
            L("recoil: noRecoil=1 xol=%p(%d) xop=%p(%d) rig=%p prof=%p", fxol, ok1 ? 1 : 0, fxop, ok2 ? 1 : 0, rig, prof);
        }
    } else if (prevNoRecoil) {
        prevNoRecoil = false;
        RestoreRecoilState(w);
        L("recoil: restored");
    }

    // No Spread: continuously enforce gunSpread / hipSpread / adsSpread multipliers
    if (C.noSpread) {
        WrF(w, OFF_GUN_SPREAD, 0.f);
        WrF(w, OFF_GUN_HIPSPREAD, 0.f);
        WrF(w, OFF_GUN_ADSSPREAD, 0.f);
        if (!prevNoSpread) { prevNoSpread = true; L("spread: noSpread=1"); }
    } else if (prevNoSpread) {
        prevNoSpread = false;
        WrF(w, OFF_GUN_SPREAD, 1.f);
        WrF(w, OFF_GUN_HIPSPREAD, 1.f);
        WrF(w, OFF_GUN_ADSSPREAD, 1.f);
        L("spread: restored");
    }

    // Force Full-Auto: WeaponFeelProfile.fireMode (+0x20) = 2 (Auto), with per-profile baseline restore
    if (C.forceFullAuto) {
        if (prof && UnityAlive(prof) && !IsBadReadPtr(prof, 0x28)) {
            if (!g_wfpFireModeBase.count(prof)) {
                g_wfpFireModeBase[prof] = Rd<int>(prof, 0x20);
            }
            if (Rd<int>(prof, 0x20) != 2) Wr<int>(prof, 0x20, 2);
        }
        if (!prevFullAuto) { prevFullAuto = true; L("fullAuto: ON prof=%p", prof); }
    } else if (prevFullAuto) {
        prevFullAuto = false;
        RestoreFireModeState();
        L("fullAuto: restored");
    }

    static DWORD lastLog = 0;
    if (GetTickCount() - lastLog > 5000) {
        lastLog = GetTickCount();
        float a = 0, b = 0, c = 0, d = 0, e = 0;
        memcpy(&a, (char*)w + OFF_GUN_DMG, 4);
        memcpy(&b, (char*)w + OFF_GUN_FIRE, 4);
        memcpy(&c, (char*)w + OFF_GUN_RELOAD, 4);
        memcpy(&d, (char*)w + OFF_GUN_RECOIL, 4);
        memcpy(&e, (char*)w + OFF_GUN_SPREAD, 4);
        L("weapon: dmg=%.2f fire=%.2f reload=%.2f recoil=%.2f spread=%.2f", a, b, c, d, e);
    }
}

// ---- v3.5 Wave/Loop/Elite/Anti-Aim Trampoline Hooks ----
typedef float(__cdecl* FnDwOdm)(int, const MethodInfo*);
typedef int(__cdecl* FnDwOdl)(int, int, const MethodInfo*);
typedef float(__cdecl* FnDwOdv)(void*, int, const MethodInfo*);
typedef void*(__cdecl* FnBwlSpawnQ)(void*, unsigned char, const void*, const void*, int, unsigned char, uint16_t, const MethodInfo*);
typedef void(__cdecl* FnNpSync)(void*, const MethodInfo*);

static FnDwOdm     g_origDwOdm = nullptr;
static FnDwOdl     g_origDwOdl = nullptr;
static FnDwOdv     g_origDwOdv = nullptr;
static FnBwlSpawnQ g_origBwlSpawnQ = nullptr;
static FnNpSync    g_origNpSync = nullptr;

static bool g_waveHpHooked = false;
static bool g_waveCntHooked = false;
static bool g_waveRateHooked = false;
static bool g_eliteKindHooked = false;
static bool g_npAntiAimHooked = false;
static bool g_ghostBudHooked = false;
static bool g_ghostBvnHooked = false;
static bool g_ghostBwnHooked = false;

typedef void(__cdecl* FnBudUfb)(void*, float, void*, unsigned char, const MethodInfo*);
typedef void*(__cdecl* FnBvnVau)(void*, const MethodInfo*);
typedef void*(__cdecl* FnBwnVna)(void*, const MethodInfo*);
static FnBudUfb g_origBudUfb = nullptr;
static FnBvnVau g_origBvnVau = nullptr;
static FnBwnVna g_origBwnVna = nullptr;

static void __cdecl HookBudUfb(void* self, float dt, void* players, unsigned char canTarget, const MethodInfo* mi) {
    if (C.ghostInvis) canTarget = 0;
    if (g_origBudUfb) g_origBudUfb(self, dt, players, canTarget, mi);
}
static void* __cdecl HookBvnVau(void* self, const MethodInfo* mi) {
    if (C.ghostInvis) return nullptr;
    return g_origBvnVau ? g_origBvnVau(self, mi) : nullptr;
}
static void* __cdecl HookBwnVna(void* self, const MethodInfo* mi) {
    if (C.ghostInvis) return nullptr;
    return g_origBwnVna ? g_origBwnVna(self, mi) : nullptr;
}

static int CalcLoopEffRound(int round) {
    int cycles = (int)g_loopCycles;
    if (!C.loopMode || cycles <= 0) return round;
    return round + cycles * 25;
}

// Enhanced continuation of Mortuus zombie HP scaling (x1.10 per round past R26)
static float __cdecl HookDwOdm(int round, const MethodInfo* mi) {
    if (!g_origDwOdm) return 270.f;
    int effR = CalcLoopEffRound(round);
    if (effR <= 26) return g_origDwOdm(effR, mi);
    float base26 = g_origDwOdm(26, mi);
    return base26 * powf(1.10f, (float)(effR - 26));
}

// Unified Wave Zombie Count override + exact Loop Mode spawn count continuation (+4.5%/round past R26)
static int __cdecl HookDwOdl(int round, int players, const MethodInfo* mi) {
    if (C.waveCountOn) return std::max(1, (int)roundf(C.waveZombieCount));
    if (!g_origDwOdl) return 10;
    int effR = CalcLoopEffRound(round);
    if (effR <= 26) return g_origDwOdl(effR, players, mi);
    int base26 = g_origDwOdl(26, players, mi);
    int scaled = (int)roundf((float)base26 * powf(1.045f, (float)(effR - 26)));
    return std::max(base26, std::min(500, scaled));
}

// Wave Spawn Rate multiplier (divides native spawn interval by C.waveSpawnRateMul)
static float __cdecl HookDwOdv(void* self, int round, const MethodInfo* mi) {
    if (!g_origDwOdv) return 1.f;
    float iv = g_origDwOdv(self, round, mi);
    float mul = std::max(0.2f, std::min(10.f, C.waveSpawnRateMul));
    if (fabsf(mul - 1.f) > 0.01f) return std::max(0.02f, iv / mul);
    return iv;
}

// Wave Elite Kind selector (replaces RoundEnemyKind when not inside manual summon)
static void* __cdecl HookBwlSpawnQ(void* waves, unsigned char kind, const void* posPtr, const void* rotPtr, int round, unsigned char remote, uint16_t id, const MethodInfo* mi) {
    if (!g_inManualSummon && C.eliteKindSel >= 1 && C.eliteKindSel <= 3) {
        kind = (unsigned char)(C.eliteKindSel - 1); // 0=Lope, 1=Skitter, 2=Bloater
    }
    return g_origBwlSpawnQ ? g_origBwlSpawnQ(waves, kind, posPtr, rotPtr, round, remote, id, mi) : nullptr;
}

// Anti-Aim post-hook on NetPlayer.mmo() (rotates ONLY NetPlayer network proxy Yaw + Pitch, local camera stays normal)
static void __cdecl HookNpSync(void* self, const MethodInfo* mi) {
    if (g_origNpSync) g_origNpSync(self, mi);
    if (!C.antiAim || !self || !UnityAlive(self)) return;
    void* npLoc = nullptr;
    if (G.fNetPlayerLocal) g_api.field_static_get_value(G.fNetPlayerLocal, &npLoc);
    if (npLoc && self != npLoc) return;

    static ULONGLONG s_lastMs = 0;
    static float s_yawOff = 0.f;
    static float s_dir = 1.f;
    ULONGLONG now = (ULONGLONG)GetTickCount();
    float dt = (s_lastMs == 0) ? 0.016f : std::min(0.1f, (float)(now - s_lastMs) * 0.001f);
    s_lastMs = now;

    float mn = std::min(C.aaMinYaw, C.aaMaxYaw);
    float mx = std::max(C.aaMinYaw, C.aaMaxYaw);
    float span = mx - mn;
    if (span >= 359.f) {
        s_yawOff += C.aaYawSpeed * dt;
        while (s_yawOff > 180.f) s_yawOff -= 360.f;
        while (s_yawOff < -180.f) s_yawOff += 360.f;
    } else if (span > 0.5f) {
        s_yawOff += s_dir * C.aaYawSpeed * dt;
        if (s_yawOff > mx) { s_yawOff = mx; s_dir = -1.f; }
        if (s_yawOff < mn) { s_yawOff = mn; s_dir = 1.f; }
    } else {
        s_yawOff = mn;
    }
    float finalYaw = C.aaBaseYaw + s_yawOff;
    while (finalYaw > 180.f) finalYaw -= 360.f;
    while (finalYaw < -180.f) finalYaw += 360.f;

    // 1) Write synced Pitch (-90 = head looking straight down to remote players)
    if (G.mNpSetPitch) {
        float pitch = std::max(-90.f, std::min(90.f, C.aaPitch));
        void* av[1] = { &pitch };
        Il2CppObject* e = nullptr;
        InvokeObj(G.mNpSetPitch, self, av, &e);
    }
    // 2) Rotate NetPlayer network proxy Transform Yaw (does NOT touch bz / local FPS camera!)
    if (G.mGetTransform && G.mTrSetRot && G.mQuatEuler) {
        Il2CppObject* tr = InvokeObj(G.mGetTransform, self, nullptr, nullptr);
        if (tr && UnityAlive(tr)) {
            float rx = 0.f, ry = finalYaw, rz = 0.f;
            void* avE[3] = { &rx, &ry, &rz };
            Il2CppObject* e = nullptr;
            Il2CppObject* qBox = InvokeObj(G.mQuatEuler, nullptr, avE, &e);
            if (!e && qBox) {
                void* avR[1] = { (char*)qBox + 0x10 };
                InvokeObj(G.mTrSetRot, tr, avR, &e);
            }
        }
    }
}

static bool InstallCaveTrampoline(PatchId pid, unsigned char* fn, int stealLen, size_t caveStubOff, size_t caveTrampOff, void* hookFn, void** outOrig) {
    unsigned char* cave = EnsureCave();
    if (!fn || !cave || stealLen < 5 || stealLen > 16 || IsBadReadPtr(fn, 20)) return false;
    // Use RIP-relative `jmp qword ptr [rip+0]` (FF 25 00 00 00 00 <addr64>, 14B) — clobbers ZERO registers & ZERO flags!
    // Critical for IL2CPP functions whose prologue executes `mov rax, rsp` and uses RAX as a frame pointer after stealLen.
    unsigned char* tramp = cave + caveTrampOff;
    memcpy(tramp, fn, (size_t)stealLen);
    uint64_t retAddr = (uint64_t)(fn + stealLen);
    tramp[stealLen + 0] = 0xFF; tramp[stealLen + 1] = 0x25;
    memset(tramp + stealLen + 2, 0, 4);
    memcpy(tramp + stealLen + 6, &retAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, (size_t)(stealLen + 14));
    *outOrig = (void*)tramp;

    unsigned char* stub = cave + caveStubOff;
    uint64_t hk = (uint64_t)hookFn;
    stub[0] = 0xFF; stub[1] = 0x25;
    memset(stub + 2, 0, 4);
    memcpy(stub + 6, &hk, 8);
    FlushInstructionCache(GetCurrentProcess(), stub, 14);

    int32_t rel = (int32_t)((uintptr_t)stub - (uintptr_t)(fn + 5));
    unsigned char pb[5] = { 0xE9, 0, 0, 0, 0 };
    memcpy(pb + 1, &rel, 4);
    return ApplyPatchBytes(pid, fn, pb, 5);
}

static void ApplyAntiAimHook() {
    if (C.antiAim && G.mNpSync) {
        if (!g_npAntiAimHooked) {
            unsigned char* fn = *(unsigned char**)G.mNpSync;
            // Verify 11-byte RIP-free prologue of NetPlayer.mnd: 40 53 56 57 48 81 EC 90 00 00 00
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x40 && fn[1] == 0x53 && fn[2] == 0x56 && fn[3] == 0x57 && fn[4] == 0x48 && fn[5] == 0x81) {
                g_npAntiAimHooked = InstallCaveTrampoline(PATCH_NP_ANTIAIM, fn, 11, 0x400, 0x420, (void*)&HookNpSync, (void**)&g_origNpSync);
                L("antiAim: hooked NetPlayer.mnd fn=%p ok=%d", (void*)fn, g_npAntiAimHooked ? 1 : 0);
            }
        }
    } else if (g_npAntiAimHooked) {
        RestorePatch(PATCH_NP_ANTIAIM);
        g_npAntiAimHooked = false;
        g_origNpSync = nullptr;
        L("antiAim: unhooked");
    }
}

// ---- v3.7 LightingRig.rie(ref LightingState) hook for 100% real No Fog + Fullbright ----
typedef void(__cdecl* FnLightingRigRie)(void*, void*, const MethodInfo*);
static FnLightingRigRie g_origLightingRie = nullptr;
static bool g_lightingHooked = false;

static void __cdecl HookLightingRigRie(void* self, void* statePtr, const MethodInfo* mi) {
    if (!g_origLightingRie) return;
    if ((!C.noFog && !C.fullbright) || !statePtr || IsBadReadPtr(statePtr, 0x130)) {
        g_origLightingRie(self, statePtr, mi);
        return;
    }
    // Copy unboxed LightingState (0x130 bytes) so we never mutate LightingRig.Authored
    alignas(16) unsigned char buf[0x130];
    memcpy(buf, statePtr, 0x130);
    auto rdF = [&](size_t off) -> float { float v = 0.f; memcpy(&v, buf + off, 4); return v; };
    auto wrF = [&](size_t off, float v) { memcpy(buf + off, &v, 4); };
    if (C.noFog) {
        wrF(0x60, 0.f);  // Haze.a
        wrF(0x70, 0.f);  // Mist.a
        wrF(0x94, 0.f);  // ShaftIntensity
        wrF(0x98, 0.f);  // PracticalScatter
        wrF(0xB4, 0.f);  // SunScatter
        wrF(0xB8, 0.f);  // LampScatter
        wrF(0xC4, 0.f);  // FogDensity (Cinema)
        wrF(0xCC, 0.f);  // LowMist (Cinema)
        wrF(0xF8, 0.f);  // SceneFogDensity (RenderSettings)
    }
    if (C.fullbright) {
        if (rdF(0x20) < 2.2f) wrF(0x20, 2.2f);   // SunIntensity
        // AmbientSky (+0x24), AmbientEquator (+0x34), AmbientGround (+0x44) RGB >= 0.85
        for (size_t base : { (size_t)0x24, (size_t)0x34, (size_t)0x44 }) {
            for (size_t c = 0; c < 3; ++c) {
                if (rdF(base + c * 4) < 0.85f) wrF(base + c * 4, 0.85f);
            }
            wrF(base + 12, 1.0f);
        }
        if (rdF(0x9C) < 2.4f) wrF(0x9C, 2.4f);   // AmbientStrength
        if (rdF(0xC0) < 1.5f) wrF(0xC0, 1.5f);   // SkyExposure
        if (rdF(0xE0) < 0.55f) wrF(0xE0, 0.55f); // ShadowLift
        wrF(0x12C, 0.f);                         // Night = 0
    }
    g_origLightingRie(self, buf, mi);
}

static void ApplyEnvironmentHook() {
    bool need = g_running && (C.noFog || C.fullbright);
    if (need && G.mLightingRie) {
        if (!g_lightingHooked) {
            unsigned char* fn = *(unsigned char**)G.mLightingRie;
            // Verified 15-byte RIP-free prologue of LightingRig.rie (0x223F450):
            // 48 89 5c 24 08 | 48 89 6c 24 10 | 48 89 74 24 18
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x89 && fn[2] == 0x5C &&
                fn[5] == 0x48 && fn[6] == 0x89 && fn[7] == 0x6C && fn[10] == 0x48 && fn[11] == 0x89 && fn[12] == 0x74) {
                g_lightingHooked = InstallCaveTrampoline(PATCH_LIGHTING_RIE, fn, 15, 0x600, 0x620, (void*)&HookLightingRigRie, (void**)&g_origLightingRie);
                L("env: hooked LightingRig.rie fn=%p ok=%d (noFog=%d fb=%d)", (void*)fn, g_lightingHooked ? 1 : 0, C.noFog ? 1 : 0, C.fullbright ? 1 : 0);
            }
        }
    } else if (g_lightingHooked) {
        RestorePatch(PATCH_LIGHTING_RIE);
        g_lightingHooked = false;
        Sleep(20);
        g_origLightingRie = nullptr;
        L("env: unhooked LightingRig.rie");
    }
}

static void ApplyGhostInvisibility() {
    static bool s_prevGhost = false;
    if (C.ghostInvis) {
        if (!g_ghostBudHooked && G.mBudUfb) {
            unsigned char* fn = *(unsigned char**)G.mBudUfb;
            // Verified 11-byte RIP-free prologue of bud.ufb: 48 8B C4 48 89 58 10 48 89 70 18
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x8B && fn[2] == 0xC4 &&
                fn[3] == 0x48 && fn[4] == 0x89 && fn[5] == 0x58 && fn[6] == 0x10) {
                g_ghostBudHooked = InstallCaveTrampoline(PATCH_GHOST_BUD, fn, 11, 0x480, 0x4A0, (void*)&HookBudUfb, (void**)&g_origBudUfb);
                L("ghost: hooked bud.ufb fn=%p ok=%d", (void*)fn, g_ghostBudHooked ? 1 : 0);
            }
        }
        if (!g_ghostBvnHooked && G.mBvnVau) {
            unsigned char* fn = *(unsigned char**)G.mBvnVau;
            // Verified 11-byte RIP-free prologue of bvn.vau: 48 8B C4 48 89 58 08 48 89 70 10
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x8B && fn[2] == 0xC4 &&
                fn[3] == 0x48 && fn[4] == 0x89 && fn[5] == 0x58 && fn[6] == 0x08) {
                g_ghostBvnHooked = InstallCaveTrampoline(PATCH_GHOST_BVN, fn, 11, 0x500, 0x520, (void*)&HookBvnVau, (void**)&g_origBvnVau);
                L("ghost: hooked bvn.vau fn=%p ok=%d", (void*)fn, g_ghostBvnHooked ? 1 : 0);
            }
        }
        if (!g_ghostBwnHooked && G.mBwnVna) {
            unsigned char* fn = *(unsigned char**)G.mBwnVna;
            // Verified 11-byte RIP-free prologue of bwn.vna: 48 8B C4 48 89 58 08 48 89 70 10
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x8B && fn[2] == 0xC4 &&
                fn[3] == 0x48 && fn[4] == 0x89 && fn[5] == 0x58 && fn[6] == 0x08) {
                g_ghostBwnHooked = InstallCaveTrampoline(PATCH_GHOST_BWN, fn, 11, 0x580, 0x5A0, (void*)&HookBwnVna, (void**)&g_origBwnVna);
                L("ghost: hooked bwn.vna fn=%p ok=%d", (void*)fn, g_ghostBwnHooked ? 1 : 0);
            }
        }
        if (!s_prevGhost) {
            s_prevGhost = true;
            InterlockedExchange(&g_ghostClearAggro, 1);
        }
    } else if (s_prevGhost || g_ghostBudHooked || g_ghostBvnHooked || g_ghostBwnHooked) {
        s_prevGhost = false;
        if (g_ghostBudHooked) { RestorePatch(PATCH_GHOST_BUD); g_ghostBudHooked = false; }
        if (g_ghostBvnHooked) { RestorePatch(PATCH_GHOST_BVN); g_ghostBvnHooked = false; }
        if (g_ghostBwnHooked) { RestorePatch(PATCH_GHOST_BWN); g_ghostBwnHooked = false; }
        Sleep(20); // let any in-flight MT trampoline finish before clearing orig pointers
        g_origBudUfb = nullptr; g_origBvnVau = nullptr; g_origBwnVna = nullptr;
        L("ghost: all 3 hooks restored");
    }
}

// ---- v3.6 World Scanner (runs ONLY on Worker thread, NEVER in HookMainTick!) ----
static bool IsCompActiveInHierarchy(void* comp) {
    if (!comp || !UnityAlive(comp)) return false;
    if (!G.mGetGameObject || !G.mActiveInHierarchy) return true;
    Il2CppObject* go = InvokeObj(G.mGetGameObject, comp, nullptr, nullptr);
    if (!go || !UnityAlive(go)) return false;
    Il2CppObject* ar = InvokeObj(G.mActiveInHierarchy, go, nullptr, nullptr);
    return (ar && *(unsigned char*)((char*)ar + 0x10) != 0);
}
static bool GetCompPos(void* comp, V3* out) {
    if (!comp || !UnityAlive(comp) || !G.mGetTransform || !G.mGetPosition) return false;
    Il2CppObject* tr = InvokeObj(G.mGetTransform, comp, nullptr, nullptr);
    return (tr && UnityAlive(tr) && GetV3(G.mGetPosition, tr, out));
}

static void ScanWorldTargets(bool forceFull) {
    if (!g_worldCsInit) return;
    static void* s_lastWaves = nullptr;
    static DWORD s_lastFastMs = 0;
    static DWORD s_lastFullMs = 0;
    static std::vector<WorldEntry> s_cachedMachines;

    bool inMatch = (G.waves && UnityAlive(G.waves));
    if (G.waves != s_lastWaves) {
        s_lastWaves = G.waves;
        s_cachedMachines.clear();
        if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
        for (int b = 0; b < 3; ++b) g_bookmarks[b].valid = false;
        if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
        if (!inMatch) g_liveInteractor = nullptr;
        forceFull = true;
    }
    if (!inMatch) {
        EnterCriticalSection(&g_worldCs);
        g_worldSnap.items.clear();
        memset(g_worldSnap.counts, 0, sizeof(g_worldSnap.counts));
        g_worldSnap.inMatch = false;
        LeaveCriticalSection(&g_worldCs);
        return;
    }

    bool needScan = forceFull || C.wesp || C.radarOn || (g_menuOpen && (g_tab == 17 || g_tab == 18));
    if (!needScan) return;

    DWORD now = GetTickCount();
    bool doFull = forceFull || (now - s_lastFullMs >= 2800) || s_cachedMachines.empty();
    if (!doFull && (now - s_lastFastMs < 500)) return;
    s_lastFastMs = now;

    // 1) Heavy FindAll discovery ONLY on Worker thread, throttled every 2800ms
    if (doFull) {
        s_lastFullMs = now;
        s_cachedMachines.clear();
        // Perk Machines & Upgrade Altar (DungeonPerkMachine with perkIndex < 0 = Upgrade Altar!)
        if (G.cPerkMachine) {
            auto arr = FindAll(G.cPerkMachine);
            for (void* m : arr) {
                if (!m || !IsCompActiveInHierarchy(m) || IsBadReadPtr(m, 0xE0)) continue;
                V3 pos{}; if (!GetCompPos(m, &pos)) continue;
                int perkIdx = Rd<int>(m, 0x98);
                WorldEntry we;
                we.obj = m; we.pos = pos; we.interactable = true; we.active = true;
                if (perkIdx < 0) {
                    we.cat = WC_UPGRADE;
                    we.name = "Upgrade Altar";
                } else {
                    we.cat = WC_PERK;
                    we.name = ReadIl2CppAscii(Rd<void*>(m, 0xA0), 64);
                    if (we.name.empty()) we.name = "Perk #" + std::to_string(perkIdx);
                }
                s_cachedMachines.push_back(std::move(we));
            }
        }
        // Power Switch
        if (G.cPowerSwitch) {
            auto arr = FindAll(G.cPowerSwitch);
            for (void* p : arr) {
                if (!p || !IsCompActiveInHierarchy(p)) continue;
                V3 pos{}; if (!GetCompPos(p, &pos)) continue;
                WorldEntry we;
                we.cat = WC_POWER; we.obj = p; we.pos = pos; we.name = "Power Switch";
                s_cachedMachines.push_back(std::move(we));
            }
        }
        // Vending Machines
        if (G.cVendingMachine) {
            auto arr = FindAll(G.cVendingMachine);
            for (void* v : arr) {
                if (!v || !IsCompActiveInHierarchy(v)) continue;
                V3 pos{}; if (!GetCompPos(v, &pos)) continue;
                WorldEntry we;
                we.cat = WC_VENDING; we.obj = v; we.pos = pos; we.name = "Vending Machine";
                s_cachedMachines.push_back(std::move(we));
            }
        }
    }

    WorldSnapshot snap;
    snap.inMatch = true;
    std::set<void*> seen;
    auto pushUnique = [&](WorldEntry&& we) {
        if (we.obj && seen.count(we.obj)) return;
        if (we.obj) seen.insert(we.obj);
        we.dist = V3Len(V3Sub(we.pos, g_camPos));
        if ((int)we.cat >= 0 && (int)we.cat < WC_COUNT) snap.counts[(int)we.cat]++;
        snap.items.push_back(std::move(we));
    };

    // 2) Static registries (zero FindAll!)
    // Mystery Box (active <brka> first, else Spots)
    if (G.fMBoxActive) {
        void* mb = nullptr;
        g_api.field_static_get_value(G.fMBoxActive, &mb);
        if (mb && UnityAlive(mb) && !IsBadReadPtr(mb, 0x108)) {
            V3 pos{};
            if (GetCompPos(mb, &pos)) {
                WorldEntry we;
                we.cat = WC_MYSTERY_BOX; we.obj = mb; we.pos = pos;
                int st = Rd<int>(mb, 0xE8);
                std::string gun = (st == 2) ? ReadIl2CppAscii(Rd<void*>(mb, 0xF8), 48) : "";
                if (st == 2 && !gun.empty()) we.name = "Box [Offering: " + gun + "]";
                else if (st == 1)            we.name = "Box [Rolling...]";
                else if (st == 3 || st == 4) we.name = "Box [Moving]";
                else                         we.name = "Mystery Box [Idle]";
                pushUnique(std::move(we));
            }
        }
    }
    if (snap.counts[WC_MYSTERY_BOX] == 0 && G.fMBoxSpots) {
        void* lst = nullptr;
        g_api.field_static_get_value(G.fMBoxSpots, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                if (sz > 32) sz = 32;
                for (int i = 0; i < sz; ++i) {
                    void* mb = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (!mb || !IsCompActiveInHierarchy(mb)) continue;
                    V3 pos{}; if (!GetCompPos(mb, &pos)) continue;
                    WorldEntry we;
                    we.cat = WC_MYSTERY_BOX; we.obj = mb; we.pos = pos; we.name = "Mystery Box";
                    pushUnique(std::move(we));
                }
            }
        }
    }

    // Cached FindAll machines (re-validate UnityAlive every pass)
    bool hasUpgrade = false;
    for (const auto& cm : s_cachedMachines) {
        if (!cm.obj || !UnityAlive(cm.obj)) continue;
        WorldEntry copy = cm;
        if (copy.cat == WC_UPGRADE) hasUpgrade = true;
        pushUnique(std::move(copy));
    }
    // Bonus zero-FindAll Upgrade Altar singleton (bom.<brwh>) if not already discovered via DungeonPerkMachine
    if (!hasUpgrade && G.fUpgradeAltar) {
        void* alt = nullptr;
        g_api.field_static_get_value(G.fUpgradeAltar, &alt);
        if (alt && UnityAlive(alt)) {
            V3 pos{};
            if (GetCompPos(alt, &pos)) {
                WorldEntry we;
                we.cat = WC_UPGRADE; we.obj = alt; we.pos = pos; we.name = "Upgrade Altar"; we.interactable = false;
                pushUnique(std::move(we));
            }
        }
    }

    // Active Ground PowerUps (but.bxeq static Dictionary<int, but>)
    if (G.fPowerUpMap) {
        void* dict = nullptr;
        g_api.field_static_get_value(G.fPowerUpMap, &dict);
        if (dict && !IsBadReadPtr(dict, 0x28)) {
            void* entries = Rd<void*>(dict, 0x18);
            int cnt = Rd<int>(dict, 0x20);
            if (entries && !IsBadReadPtr(entries, 0x20) && cnt > 0 && cnt <= 256) {
                for (int i = 0; i < cnt; ++i) {
                    char* ent = (char*)entries + 0x20 + (size_t)i * 0x18;
                    if (IsBadReadPtr(ent, 0x18)) break;
                    int hc = 0; memcpy(&hc, ent + 0x00, 4);
                    if (hc < 0) continue;
                    void* drop = nullptr; memcpy(&drop, ent + 0x10, 8);
                    if (!drop || !UnityAlive(drop) || IsBadReadPtr(drop, 0x50)) continue;
                    if (Rd<uint8_t>(drop, 0x3C) != 0) continue; // collected
                    WorldEntry we;
                    we.cat = WC_POWERUP; we.obj = drop;
                    we.subKind = (int)Rd<uint8_t>(drop, 0x24);
                    we.pos = Rd<V3>(drop, 0x40);
                    pushUnique(std::move(we));
                }
            }
        }
    }

    // Quest objects: QuestPhone, QuestAltarCore (bqa.bszy), QuestItems (bpy.<bsyh>->bszk), QuestBossEntry (btbc)
    if (G.fQuestPhone) {
        void* qp = nullptr; g_api.field_static_get_value(G.fQuestPhone, &qp);
        if (qp && UnityAlive(qp)) {
            V3 pos{};
            if (GetCompPos(qp, &pos)) {
                WorldEntry we; we.cat = WC_QUEST; we.obj = qp; we.pos = pos; we.name = "Quest Phone"; we.subKind = 1;
                pushUnique(std::move(we));
            }
        }
    }
    if (G.fQuestAltar) {
        void* qa = nullptr; g_api.field_static_get_value(G.fQuestAltar, &qa);
        if (qa && UnityAlive(qa)) {
            V3 pos{};
            if (GetCompPos(qa, &pos)) {
                WorldEntry we; we.cat = WC_QUEST; we.obj = qa; we.pos = pos; we.name = "Quest Altar"; we.subKind = 2;
                pushUnique(std::move(we));
            }
        }
    }
    if (G.fQuestMgr) {
        void* qm = nullptr; g_api.field_static_get_value(G.fQuestMgr, &qm);
        if (qm && UnityAlive(qm) && !IsBadReadPtr(qm, 0xE0)) {
            void* lst = Rd<void*>(qm, 0xD0);
            if (lst && !IsBadReadPtr(lst, 0x20)) {
                void* items = Rd<void*>(lst, 0x10);
                int sz = Rd<int>(lst, 0x18);
                if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                    int cap = (int)g_api.array_length((Il2CppObject*)items);
                    if (sz > cap) sz = cap;
                    if (sz > 64) sz = 64;
                    for (int i = 0; i < sz; ++i) {
                        void* qi = Rd<void*>(items, 0x20 + (size_t)i * 8);
                        if (!qi || !IsCompActiveInHierarchy(qi)) continue;
                        V3 pos{}; if (!GetCompPos(qi, &pos)) continue;
                        std::string qn;
                        if (G.mObjGetName) {
                            Il2CppObject* nr = InvokeObj(G.mObjGetName, qi, nullptr, nullptr);
                            if (nr) qn = ReadIl2CppAscii(nr, 48);
                        }
                        if (qn.empty()) qn = "Quest Item #" + std::to_string(i + 1);
                        WorldEntry we; we.cat = WC_QUEST; we.obj = qi; we.pos = pos; we.name = qn; we.subKind = 0;
                        pushUnique(std::move(we));
                    }
                }
            }
        }
    }
    if (G.fBossEntry) {
        void* be = nullptr; g_api.field_static_get_value(G.fBossEntry, &be);
        if (be && UnityAlive(be)) {
            V3 pos{};
            if (GetCompPos(be, &pos)) {
                WorldEntry we; we.cat = WC_QUEST; we.obj = be; we.pos = pos; we.name = "Boss Entry"; we.subKind = 3; we.interactable = false;
                pushUnique(std::move(we));
            }
        }
    }

    // Wall Buys (DungeonWallBuy.All)
    if (G.fWallBuyAll) {
        void* lst = nullptr; g_api.field_static_get_value(G.fWallBuyAll, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = Rd<void*>(lst, 0x10);
            int sz = Rd<int>(lst, 0x18);
            if (items && !IsBadReadPtr(items, 0x20) && sz > 0) {
                int cap = (int)g_api.array_length((Il2CppObject*)items);
                if (sz > cap) sz = cap;
                if (sz > 128) sz = 128;
                for (int i = 0; i < sz; ++i) {
                    void* wb = Rd<void*>(items, 0x20 + (size_t)i * 8);
                    if (!wb || !IsCompActiveInHierarchy(wb) || IsBadReadPtr(wb, 0xB0)) continue;
                    V3 pos{}; if (!GetCompPos(wb, &pos)) continue;
                    std::string gn = ReadIl2CppAscii(Rd<void*>(wb, 0xA0), 64);
                    if (gn.empty()) gn = "Wall Buy";
                    WorldEntry we; we.cat = WC_WALLBUY; we.obj = wb; we.pos = pos; we.name = gn;
                    pushUnique(std::move(we));
                }
            }
        }
    }

    EnterCriticalSection(&g_worldCs);
    g_worldSnap = std::move(snap);
    LeaveCriticalSection(&g_worldCs);
}

static void ApplyWaves() {
    if (!G.waves || !UnityAlive(G.waves)) { G.waves = nullptr; return; }
    if (!S.haveWaves) {
        S.wHardCap = (int)Rd<int>(G.waves, OFF_W_HARDCAP);
        S.wConcurrent = Rd<float>(G.waves, OFF_W_CONCURRENT);
        S.wSpawn = Rd<float>(G.waves, OFF_W_SPAWNRATE);
        S.wRegen = Rd<unsigned char>(G.waves, OFF_W_REGEN_ON);
        S.wRegenDelay = Rd<float>(G.waves, OFF_W_REGEN_DELAY);
        S.wRegenPerSec = Rd<float>(G.waves, OFF_W_REGEN_PER_SEC);
        S.haveWaves = true;
        L("saved waves: hardCap=%d concurrent=%.3f spawn=%.3f regen=%d delay=%.2f perSec=%.2f",
          S.wHardCap, S.wConcurrent, S.wSpawn, S.wRegen, S.wRegenDelay, S.wRegenPerSec);
    }
    Wr<int>(G.waves, OFF_W_HARDCAP, C.waveCapOn ? (int)C.waveHardCap : S.wHardCap);
    Wr<float>(G.waves, OFF_W_CONCURRENT, C.waveCapOn ? C.waveConcurrent : S.wConcurrent);
    Wr<float>(G.waves, OFF_W_SPAWNRATE, C.waveCapOn ? C.waveSpawnRate : S.wSpawn);
    Wr<unsigned char>(G.waves, OFF_W_REGEN_ON, C.regenOn ? 1 : 0);
    Wr<float>(G.waves, OFF_W_REGEN_DELAY, C.regenDelay);
    Wr<float>(G.waves, OFF_W_REGEN_PER_SEC, C.regenPerSec);

    // 1) Unified HookDwOdl for Wave Zombie Count + Loop Mode spawn count scaling
    bool needWaveCnt = C.waveCountOn || (C.loopMode && g_loopCycles > 0);
    if (needWaveCnt && G.mWaveLcy) {
        if (!g_waveCntHooked) {
            unsigned char* fn = *(unsigned char**)G.mWaveLcy;
            // Prologue: 48 89 5c 24 08 | 48 89 74 24 10 | 57 | 48 83 ec 60 (15 bytes)
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x89 && fn[10] == 0x57 && fn[11] == 0x48 && fn[12] == 0x83) {
                g_waveCntHooked = InstallCaveTrampoline(PATCH_WAVE_LCY, fn, 15, 0x280, 0x2A0, (void*)&HookDwOdl, (void**)&g_origDwOdl);
                L("waves: odl hook fn=%p ok=%d (cntOn=%d loopCyc=%ld)", (void*)fn, g_waveCntHooked ? 1 : 0, C.waveCountOn ? 1 : 0, g_loopCycles);
            }
        }
    } else if (g_waveCntHooked) {
        RestorePatch(PATCH_WAVE_LCY);
        g_waveCntHooked = false; g_origDwOdl = nullptr;
        L("waves: odl unhooked");
    }

    // 2) HookDwOdm for Loop Mode zombie HP scaling
    if (C.loopMode && g_loopCycles > 0 && G.mWaveHp) {
        if (!g_waveHpHooked) {
            unsigned char* fn = *(unsigned char**)G.mWaveHp;
            // Prologue: 40 53 | 48 83 ec 20 (6 bytes)
            if (fn && !IsBadReadPtr(fn, 12) && fn[0] == 0x40 && fn[1] == 0x53 && fn[2] == 0x48 && fn[3] == 0x83) {
                g_waveHpHooked = InstallCaveTrampoline(PATCH_WAVE_HP, fn, 6, 0x200, 0x220, (void*)&HookDwOdm, (void**)&g_origDwOdm);
                L("loop: odm HP hook fn=%p ok=%d (cycles=%ld)", (void*)fn, g_waveHpHooked ? 1 : 0, g_loopCycles);
            }
        }
    } else if (g_waveHpHooked) {
        RestorePatch(PATCH_WAVE_HP);
        g_waveHpHooked = false; g_origDwOdm = nullptr;
        L("loop: odm HP unhooked");
    }

    // 3) HookDwOdv for Wave Spawn Rate multiplier
    if (fabsf(C.waveSpawnRateMul - 1.f) > 0.01f && G.mWaveRate) {
        if (!g_waveRateHooked) {
            unsigned char* fn = *(unsigned char**)G.mWaveRate;
            // Prologue: 48 8b c4 | 48 89 58 08 | 48 89 68 10 | 48 89 70 18 (15 bytes)
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x48 && fn[1] == 0x8B && fn[2] == 0xC4 && fn[3] == 0x48 && fn[4] == 0x89) {
                g_waveRateHooked = InstallCaveTrampoline(PATCH_WAVE_RATE, fn, 15, 0x300, 0x320, (void*)&HookDwOdv, (void**)&g_origDwOdv);
                L("waves: odv spawn rate hook fn=%p ok=%d (mul=x%.2f)", (void*)fn, g_waveRateHooked ? 1 : 0, C.waveSpawnRateMul);
            }
        }
    } else if (g_waveRateHooked) {
        RestorePatch(PATCH_WAVE_RATE);
        g_waveRateHooked = false; g_origDwOdv = nullptr;
        L("waves: odv spawn rate unhooked");
    }

    // 4) Elite Count & Elite Kind selection
    static bool prevEliteOn = false;
    static int prevEliteCnt = -1;
    int wantElite = (int)roundf(C.eliteCount);
    if (wantElite < 0) wantElite = 0;
    if (C.eliteCountOn) {
        if (!prevEliteOn || wantElite != prevEliteCnt) {
            void* fn = G.mEliteSfj ? *(void**)G.mEliteSfj : nullptr;
            bool ok = PatchReturnInt32(PATCH_ELITE_SFJ, fn, wantElite);
            int curBoj = Rd<int>(G.waves, OFF_W_BOJ_LEFT);
            Wr<int>(G.waves, OFF_W_BOJ_LEFT, wantElite);
            prevEliteOn = true; prevEliteCnt = wantElite;
            L("elite: sfj patched -> %d fn=%p(%d) liveBoj %d -> %d", wantElite, fn, ok ? 1 : 0, curBoj, wantElite);
        }
    } else if (prevEliteOn) {
        prevEliteOn = false; prevEliteCnt = -1;
        RestorePatch(PATCH_ELITE_SFJ);
        L("elite: sfj restored");
    }

    // Elite kind override (1=Lope, 2=Skitter, 3=Bloater via bwl.Spawn hook; 4=Boss via bvl.uzn patch)
    if (C.eliteKindSel >= 1 && C.eliteKindSel <= 3 && G.mBwlSpawnQ) {
        if (!g_eliteKindHooked) {
            unsigned char* fn = *(unsigned char**)G.mBwlSpawnQ;
            // Prologue: 40 53 57 41 54 41 56 41 57 48 83 ec 70 (13 bytes)
            if (fn && !IsBadReadPtr(fn, 16) && fn[0] == 0x40 && fn[1] == 0x53 && fn[2] == 0x57 && fn[9] == 0x48 && fn[10] == 0x83) {
                g_eliteKindHooked = InstallCaveTrampoline(PATCH_ELITE_KIND, fn, 13, 0x380, 0x3A0, (void*)&HookBwlSpawnQ, (void**)&g_origBwlSpawnQ);
                L("elite: kind hook fn=%p ok=%d sel=%d", (void*)fn, g_eliteKindHooked ? 1 : 0, C.eliteKindSel);
            }
        }
    } else if (g_eliteKindHooked) {
        RestorePatch(PATCH_ELITE_KIND);
        g_eliteKindHooked = false; g_origBwlSpawnQ = nullptr;
        L("elite: kind unhooked");
    }

    static bool prevBossForce = false;
    static int prevBossCnt = -1;
    if (C.eliteKindSel == 4 && G.mBvlBossCnt) {
        int bCnt = C.eliteCountOn ? std::max(1, wantElite) : 1;
        if (!prevBossForce || bCnt != prevBossCnt) {
            void* fn = *(void**)G.mBvlBossCnt;
            bool ok = PatchReturnInt32(PATCH_BOSS_FORCE, fn, bCnt);
            prevBossForce = true; prevBossCnt = bCnt;
            L("elite: boss force bvl.uzn -> %d fn=%p(%d)", bCnt, fn, ok ? 1 : 0);
        }
    } else if (prevBossForce) {
        RestorePatch(PATCH_BOSS_FORCE);
        prevBossForce = false; prevBossCnt = -1;
        L("elite: boss force restored");
    }

    static int lastLogRound = -1;
    static DWORD lastWaveLog = 0;
    int curR = Rd<int>(G.waves, OFF_W_CURROUND);
    if (curR != lastLogRound || GetTickCount() - lastWaveLog > 10000) {
        lastLogRound = curR;
        lastWaveLog = GetTickCount();
        L("waves: round=%d total=%d bojLeft=%d bniLeft=%d",
          curR, Rd<int>(G.waves, OFF_W_TOTAL_Z), Rd<int>(G.waves, OFF_W_BOJ_LEFT), Rd<int>(G.waves, OFF_W_BNI_LEFT));
    }
}

static void ApplyLoopMode() {
    if (G.waves != g_loopWavesPtr) {
        g_loopWavesPtr = G.waves;
        InterlockedExchange(&g_loopCycles, 0);
        g_loopLastAppliedRound = -1;
    }
    if (g_resetLoopCyclesFire) {
        g_resetLoopCyclesFire = false;
        InterlockedExchange(&g_loopCycles, 0);
        g_loopLastAppliedRound = -1;
        L("loop: cycles reset to 0");
    }
    static bool prevLoopOn = false;
    if (C.loopMode) {
        if (!prevLoopOn) {
            void* fn = G.mCqCzl ? *(void**)G.mCqCzl : nullptr;
            bool ok = PatchRet(PATCH_CQ_CZL, fn);
            prevLoopOn = true;
            L("loop: ON, cq.dhd=%p(%d)", fn, ok ? 1 : 0);
        }
        if (!G.waves || !UnityAlive(G.waves) || IsBadReadPtr(G.waves, 0x220)) return;
        int phase = Rd<int>(G.waves, OFF_W_PHASE);
        int curR  = Rd<int>(G.waves, OFF_W_CURROUND);
        float tmr = Rd<float>(G.waves, OFF_W_INTERM);
        if (g_mtTicks == 0 && phase == 2 && curR >= 25 && tmr <= 0.5f) {
            Wr<int>(G.waves, OFF_W_CURROUND, 0);
            InterlockedIncrement(&g_loopCycles);
            g_loopLastAppliedRound = -1;
        }
        int cycles = (int)g_loopCycles;
        if (cycles > 0 && phase == 1 && curR >= 1 && curR != g_loopLastAppliedRound) {
            g_loopLastAppliedRound = curR;
            int effR = curR + cycles * 25;
            int players = std::max(1, std::min(8, Rd<int>(G.waves, OFF_W_PLAYERS)));
            // Compute continuous spawn count (past Demo R26 cap using +4.5%/round)
            if (!C.waveCountOn && G.mWaveLcy) {
                int effTotal = 0;
                if (g_origDwOdl) {
                    int b26 = g_origDwOdl(26, players, G.mWaveLcy);
                    effTotal = (effR <= 26) ? g_origDwOdl(effR, players, G.mWaveLcy)
                                            : std::min(500, (int)roundf((float)b26 * powf(1.045f, (float)(effR - 26))));
                } else {
                    int r26 = std::min(26, effR);
                    void* argv[2] = { &r26, &players };
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* r = InvokeObj(G.mWaveLcy, nullptr, argv, &exc);
                    if (!exc && r) {
                        int baseC = *(int*)((char*)r + 0x10);
                        effTotal = (effR <= 26) ? baseC : std::min(500, (int)roundf((float)baseC * powf(1.045f, (float)(effR - 26))));
                    }
                }
                if (effTotal > 0) Wr<int>(G.waves, OFF_W_TOTAL_Z, effTotal);
            }
            if (!C.eliteCountOn && G.mEliteSfj) {
                int totZ = Rd<int>(G.waves, OFF_W_TOTAL_Z);
                unsigned char deduct = 0;
                void* argv[4] = { &effR, &totZ, &players, &deduct };
                Il2CppObject* exc = nullptr;
                Il2CppObject* r = InvokeObj(G.mEliteSfj, nullptr, argv, &exc);
                if (!exc && r) {
                    int effBoj = *(int*)((char*)r + 0x10);
                    Wr<int>(G.waves, OFF_W_BOJ_LEFT, effBoj);
                    if (deduct != 0) Wr<int>(G.waves, OFF_W_TOTAL_Z, std::max(1, totZ - effBoj));
                }
            }
            L("loop: cycle=%d curR=%d effR=%d total=%d boj=%d (hpHook=%d)",
              cycles, curR, effR, Rd<int>(G.waves, OFF_W_TOTAL_Z), Rd<int>(G.waves, OFF_W_BOJ_LEFT), g_waveHpHooked ? 1 : 0);
        }
    } else if (prevLoopOn) {
        prevLoopOn = false;
        RestorePatch(PATCH_CQ_CZL);
        L("loop: OFF, cq.dhd restored");
    }
}

static void RefreshPlayerBz() {
    if (G.bz && UnityAlive(G.bz) && !IsBadReadPtr(G.bz, 0x110) && IsCompActiveInHierarchy(G.bz)) return;
    G.bz = nullptr;
    if (G.fDownedInst) {
        void* bsm = nullptr; g_api.field_static_get_value(G.fDownedInst, &bsm);
        if (bsm && UnityAlive(bsm) && !IsBadReadPtr(bsm, 0x40)) {
            void* p = Rd<void*>(bsm, 0x28);
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) G.bz = (Il2CppObject*)p;
        }
    }
    if (!G.bz && G.fPlayerSafetyInst) {
        void* ps = nullptr; g_api.field_static_get_value(G.fPlayerSafetyInst, &ps);
        if (ps && UnityAlive(ps) && !IsBadReadPtr(ps, 0x30)) {
            void* p = Rd<void*>(ps, 0x20);
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) G.bz = (Il2CppObject*)p;
        }
    }
    if (!G.bz && G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, 0x220)) {
        void* p = Rd<void*>(G.waves, OFF_W_BZ);
        if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) G.bz = (Il2CppObject*)p;
    }
    if (!G.bz && G.cBz) {
        auto v = FindAll(G.cBz);
        for (void* p : v) {
            if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x110) && IsCompActiveInHierarchy(p)) { G.bz = (Il2CppObject*)p; break; }
        }
    }
    if (G.bz && !S.haveBz) {
        S.bzGravity = Rd<V3>(G.bz, OFF_BZ_GRAVITY);
        S.haveBz = true;
        void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
        L("player bz -> %p motor=%p grav=(%.1f,%.1f,%.1f)", (void*)G.bz, motor, S.bzGravity.x, S.bzGravity.y, S.bzGravity.z);
    }
}

static void ApplyFlyNoclip() {
    static bool prevFly = false, prevNoclip = false;
    if (!C.fly && !C.noclip && !prevFly && !prevNoclip) return;
    RefreshPlayerBz();
    if (!G.bz || !UnityAlive(G.bz) || IsBadReadPtr(G.bz, 0x110)) return;
    void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
    if (!motor || !UnityAlive(motor) || IsBadReadPtr(motor, 0x240)) motor = nullptr;

    if (C.fly) {
        Wr<V3>(G.bz, OFF_BZ_GRAVITY, V3{ 0.f, 0.f, 0.f });
        if (motor) Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_GROUND, 0);
    } else if (prevFly) {
        if (S.haveBz) Wr<V3>(G.bz, OFF_BZ_GRAVITY, S.bzGravity);
        if (motor) {
            Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_GROUND, 1);
            Wr<float>(motor, OFF_MOTOR_VEL_Y, 0.f);
        }
    }

    if (C.noclip) {
        if (motor) Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_COLL, 0);
    } else if (prevNoclip) {
        if (motor) Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_COLL, 1);
    }

    if (C.fly != prevFly || C.noclip != prevNoclip) {
        L("fly=%d noclip=%d bz=%p motor=%p", (int)C.fly, (int)C.noclip, (void*)G.bz, motor);
        prevFly = C.fly;
        prevNoclip = C.noclip;
    }
}
static int InvokeInt1(const MethodInfo* m, void* self) {
    if (!m) return -999;
    Il2CppObject* r = g_api.runtime_invoke(m, self, nullptr, nullptr);
    return r ? *(int*)((char*)r + 0x10) : -998;
}

static int KillAllViaVnu() {
    std::vector<Target> snap; { TargGuard g; snap = g_targets; }
    int n = 0;
    for (auto& t : snap) {
        if (!UnityAlive(t.obj) || IsBadReadPtr(t.obj, 0x90)) continue;
        if (Rd<unsigned char>(t.obj, OFF_ZOMBIE_DEAD)) continue;
        QueueMtJob(MT_KILL_ZOMBIE, "", t.obj, 0);
        ++n;
    }
    L("killall: queued %d zombies for bvz.vnu() (mtTicks=%ld)", n, g_mtTicks);
    return n;
}


// ------------------------------------------------------------------ roguelike draft cards
static void* RogueInst() {
    static void* cached = nullptr; static DWORD stamp = 0;
    DWORD t = GetTickCount();
    if (cached && UnityAlive(cached) && t - stamp < 2000) return cached;
    stamp = t; cached = nullptr;
    if (!G.cRogue) return nullptr;
    std::vector<void*> v = FindAll(G.cRogue);
    if (!v.empty() && UnityAlive(v[0])) cached = v[0];
    return cached;
}

// List<T> layout: +0x10 _items array, +0x18 _size. array_length is the CAPACITY, not Count,
// so read _size -- using capacity made an idle draft look like 4 live offers and picking did nothing.
static int RogueOffers(void* inst) {
    if (!inst) return 0;
    void* lst = nullptr; memcpy(&lst, (char*)inst + 0x68, 8);
    if (!lst) return 0;
    int size = 0; memcpy(&size, (char*)lst + 0x18, 4);
    return size;
}

static const char* RogueOfferName(void* inst, int i) {
    static char buf[96]; buf[0] = 0;
    if (!inst) return buf;
    void* lst = nullptr; memcpy(&lst, (char*)inst + 0x68, 8);
    if (!lst) return buf;
    void* items = nullptr; memcpy(&items, (char*)lst + 0x10, 8);
    if (!items) return buf;
    int cap = (int)g_api.array_length((Il2CppObject*)items);
    if (i < 0 || i >= cap) return buf;
    void* card = nullptr; memcpy(&card, (char*)items + 0x20 + (size_t)i * 8, 8);
    if (!card) return buf;
    void* str = nullptr; memcpy(&str, (char*)card + 0x10, 8);
    if (!str) return buf;
    uint16_t* c = g_api.string_chars((Il2CppString*)str);
    if (!c) return buf;
    int k = 0;
    while (c[k] && k < 90) { buf[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    buf[k] = 0;
    return buf;
}

static int PickDraftCards(int maxPicks) {
    if (g_mtTicks <= 0) { L("draft pick: deferred (MT hook not active)"); return 0; }
    void* inst = RogueInst();
    if (!inst || !UnityAlive(inst) || !G.mRoguePick) return 0;
    int offers = RogueOffers(inst);
    if (offers <= 0) return 0;
    int cnt = std::min(maxPicks, offers);
    // Queue 1 draft pick onto the main thread to avoid Unity UI / DOTween cross-thread crashes
    QueueMtJob(MT_PICK_DRAFT, "", inst, 0, 0);
    L("draft pick: queued MT uqd(0) (offers=%d, want=%d)", offers, cnt);
    return 1;
}

static bool GiveCardEntry(const CardEntry& e) {
    if (g_mtTicks <= 0) {
        L("card give: skipped '%s' (MT hook not active -- refusing unsafe off-thread call)", e.id.c_str());
        return false;
    }
    if (!g_liveRogue || !UnityAlive(g_liveRogue)) {
        L("card give: skipped '%s' (not in an active match)", e.id.c_str());
        return false;
    }
    if (e.exKind == EX_NONE) {
        if (e.maxStacks > 0 && e.stacks >= e.maxStacks) {
            L("card give: '%s' already maxed (%d/%d), skipped", e.id.c_str(), e.stacks, e.maxStacks);
            return false;
        }
        QueueMtJob(MT_GIVE_CARD, e.id, nullptr, 0, 0);
        L("card give: queued built-in '%s' (%s) cur=%d/%d", e.id.c_str(), e.title.c_str(), e.stacks, e.maxStacks);
        return true;
    } else {
        if (e.exKind == EX_PERK_MACHINE && e.stacks > 0) {
            L("extra card: perk '%s' already owned, skipped", e.id.c_str());
            return false;
        }
        QueueMtJob(MT_GIVE_EXTRA_CARD, e.id, nullptr, (int)e.exKind, e.exVal);
        L("extra card: queued '%s' kind=%d val=%d", e.id.c_str(), (int)e.exKind, e.exVal);
        return true;
    }
}

static void TryStartDraft() {
    if (g_mtTicks <= 0) { L("draft reroll: skipped (MT hook not active)"); return; }
    void* inst = RogueInst();
    if (!inst || !UnityAlive(inst)) { L("draft reroll: no roguelike instance"); return; }
    if (G.mRogueRoll) {
        QueueMtJob(MT_REROLL_DRAFT, "", inst, 3);
        L("draft reroll: queued MT upz(3) inst=%p offers=%d", inst, RogueOffers(inst));
        return;
    }
    L("draft reroll: upz missing");
}

static void GiveRandomCard() {
    if (g_mtTicks <= 0 || !g_liveRogue || !UnityAlive(g_liveRogue)) {
        L("card random: skipped (no active match or MT hook inactive)");
        return;
    }
    CardSnapshot snap;
    if (!CopyCardSnapshot(&snap) || snap.builtin.empty()) {
        L("card random: pool empty");
        return;
    }
    // Prefer unowned cards first, then any card below its maxStacks cap
    std::vector<int> pool;
    for (int i = 0; i < (int)snap.builtin.size(); ++i) {
        const auto& c = snap.builtin[i];
        if (c.stacks == 0) pool.push_back(i);
    }
    if (pool.empty()) {
        for (int i = 0; i < (int)snap.builtin.size(); ++i) {
            const auto& c = snap.builtin[i];
            if (c.maxStacks == 0 ? (c.stacks < 99) : (c.stacks < c.maxStacks)) pool.push_back(i);
        }
    }
    if (pool.empty()) { L("card random: all cards at cap"); return; }
    static uint32_t s_rng = 0;
    if (s_rng == 0) s_rng = GetTickCount() ^ 0x9E3779B9u;
    s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5;
    const auto& pick = snap.builtin[pool[s_rng % pool.size()]];
    GiveCardEntry(pick);
}

static void* FhInst() {
    static void* cached = nullptr;
    static DWORD stamp = 0;
    DWORD t = GetTickCount();
    if (cached && UnityAlive(cached) && !IsBadReadPtr(cached, 0x168) && t - stamp < 2000) return cached;
    if (!cached && t - stamp < 1000) return nullptr;
    stamp = t; cached = nullptr;
    if (!G.cFh) return nullptr;
    if (G.mFhDya) {
        Il2CppObject* r = InvokeObj(G.mFhDya, nullptr, nullptr, nullptr);
        if (r && UnityAlive(r) && !IsBadReadPtr(r, 0x168)) { cached = r; return cached; }
    }
    FieldInfo* fb = FindField(G.cFh, "<bjyo>k__BackingField");
    if (fb) {
        void* v = nullptr;
        g_api.field_static_get_value(fb, &v);
        if (v && UnityAlive(v) && !IsBadReadPtr(v, 0x168)) { cached = v; return cached; }
    }
    auto v = FindAll(G.cFh);
    for (void* p : v) {
        if (p && UnityAlive(p) && !IsBadReadPtr(p, 0x168)) { cached = p; break; }
    }
    return cached;
}

static void* GunPoolItems(int* countOut) {
    if (countOut) *countOut = 0;
    void* fh = FhInst();
    if (!fh) return nullptr;
    void* lst = Rd<void*>(fh, 0x38); // fh.guns : List<fv>
    if (!lst || IsBadReadPtr(lst, 0x20)) return nullptr;
    int sz = Rd<int>(lst, 0x18);
    void* items = Rd<void*>(lst, 0x10);
    if (!items || IsBadReadPtr(items, 0x20) || sz <= 0) return nullptr;
    int cap = (int)g_api.array_length((Il2CppObject*)items);
    if (sz > cap) sz = cap;
    if (sz < 0) sz = 0;
    if (countOut) *countOut = sz;
    return items;
}

static void* GunItemAt(int i) {
    int n = 0; void* items = GunPoolItems(&n);
    if (!items || i < 0 || i >= n) return nullptr;
    void* p = Rd<void*>(items, 0x20 + (size_t)i * 8);
    return (p && !IsBadReadPtr(p, 0x48)) ? p : nullptr;
}

static std::string GunItemStr(int i, int off) {
    void* fv = GunItemAt(i);
    if (!fv) return "";
    void* str = Rd<void*>(fv, off);
    if (!str || IsBadReadPtr(str, 0x18)) return "";
    uint16_t* c = g_api.string_chars((Il2CppString*)str);
    if (!c) return "";
    char buf[128];
    int k = 0;
    while (c[k] && k < 120) { buf[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    buf[k] = 0;
    return std::string(buf);
}

static int GunItemClass(int i) {
    void* fv = GunItemAt(i);
    return fv ? Rd<int>(fv, 0x28) : -1;
}

static const wchar_t* GunClassLabel(int cls) {
    switch (cls) {
        case 0: return T(L"手枪", L"手槍", L"Pistol");
        case 1: return T(L"冲锋枪", L"衝鋒槍", L"SMG");
        case 2: return T(L"步枪", L"步槍", L"Rifle");
        case 3: return T(L"霰弹枪", L"霰彈槍", L"Shotgun");
        case 4: return T(L"狙击枪", L"狙擊槍", L"Sniper");
        case 5: return T(L"轻机枪", L"輕機槍", L"LMG");
        case 6: return T(L"特殊武器", L"特殊武器", L"Special");
        default: return T(L"其它", L"其它", L"Other");
    }
}

static bool GiveGunEntry(const GunEntry& ge) {
    void* fh = FhInst();
    if (!fh) {
        L("gun give: missing fh name='%s'", ge.name.c_str());
        return false;
    }
    if (fh && UnityAlive(fh)) g_liveFh = fh;
    if (g_mtTicks <= 0) {
        L("gun give: skipped '%s' (MT hook not ready)", ge.name.c_str());
        return false;
    }
    if (ge.isMod) {
        QueueMtJob(MT_GIVE_MOD_GUN, ge.id, fh, ge.xlIndex);
        L("mod gun give: queued id='%s' name='%s' idx=%d", ge.id.c_str(), ge.name.c_str(), ge.xlIndex);
    } else {
        QueueMtJob(MT_GIVE_GUN, ge.name, fh, ge.xlIndex);
        L("gun give: queued '%s' (idx=%d)", ge.name.c_str(), ge.xlIndex);
    }
    return true;
}

static bool GiveGunIndex(int i) {
    void* fh = FhInst();
    std::string name = GunItemStr(i, 0x20); // fv.displayName
    if (!fh) {
        L("gun give: missing fh idx=%d", i);
        return false;
    }
    if (g_mtTicks > 0) {
        QueueMtJob(MT_GIVE_GUN, name, fh, i);
        L("gun give: queued '%s' (idx=%d)", name.c_str(), i);
        return true;
    }
    bool ok = false;
    if (!name.empty() && g_api.string_new) {
        Il2CppString* sname = g_api.string_new(name.c_str());
        if (sname) {
            if (G.mGunGiveDzg) {
                unsigned char flag = 0;
                void* argv[2] = { sname, &flag };
                Il2CppObject* r = InvokeObj(G.mGunGiveDzg, fh, argv, nullptr);
                if (r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
            }
            if (!ok && G.mGunGiveDza) {
                void* argv[1] = { sname };
                Il2CppObject* r = InvokeObj(G.mGunGiveDza, fh, argv, nullptr);
                if (r) ok = (*(unsigned char*)((char*)r + 0x10) != 0);
            }
        }
    }
    if (!ok && G.mGunGiveDzv && i >= 0) {
        int idx = i;
        unsigned char flag = 0;
        void* argv[2] = { &idx, &flag };
        InvokeObj(G.mGunGiveDzv, fh, argv, nullptr);
        ok = true;
    }
    L("gun give [direct]: '%s' idx=%d -> ok=%d", name.c_str(), i, ok ? 1 : 0);
    return ok;
}

static void FireActions() {
    g_liveRogue = RogueInst(); // refresh on Worker thread (4 Hz) so MT hook never calls FindAll
    if (C.wantAllCards) {
        C.wantAllCards = false;
        if (!g_allQueue.empty()) {
            g_allQueue.clear();
            g_allTotal = 0;
            L("cards: batch queue cancelled by user");
        } else if (g_mtTicks > 0 && g_liveRogue && UnityAlive(g_liveRogue)) {
            CardSnapshot snap;
            if (CopyCardSnapshot(&snap)) {
                g_allQueue.clear();
                // 3-stage topological order: (0) base ability cards, (1) other no-prereq cards, (2) prereq-dependent cards
                // Preserves ALL built-in cards (no blacklist), skips cards already owned (stacks > 0)
                for (int pass = 0; pass < 3; ++pass) {
                    for (const auto& c : snap.builtin) {
                        if (c.stacks > 0) continue;
                        bool hasPre = !c.prereq.empty();
                        if (pass == 0 && (hasPre || !c.isAbility)) continue;
                        if (pass == 1 && (hasPre || c.isAbility)) continue;
                        if (pass == 2 && !hasPre) continue;
                        g_allQueue.push_back(c.id);
                    }
                }
                g_allTotal = (int)g_allQueue.size();
                g_allNext = GetTickCount() - 250;
                L("cards: queued %d unowned built-in cards across 3 topological passes (pool=%d mtTicks=%ld)",
                  g_allTotal, (int)snap.builtin.size(), g_mtTicks);
            }
        } else {
            L("cards: batch all skipped (no active match or MT hook not ready)");
        }
    }
    if (!g_allQueue.empty()) {
        if (!g_liveRogue || !UnityAlive(g_liveRogue) || g_mtTicks <= 0) {
            L("cards: batch queue auto-cleared (left match)");
            g_allQueue.clear();
            g_allTotal = 0;
        } else if (GetTickCount() - g_allNext >= 220) {
            g_allNext = GetTickCount();
            std::string id = g_allQueue.front();
            g_allQueue.erase(g_allQueue.begin());
            QueueMtJob(MT_GIVE_CARD, id, nullptr, 0, 0);
            if (g_allQueue.empty()) {
                L("cards: batch queue dispatched all %d cards", g_allTotal);
                g_allTotal = 0;
            }
        }
    }
    if (C.wantRefill) {
        C.wantRefill = false;
        void* fh = FhInst();
        if (fh && UnityAlive(fh)) g_liveFh = fh;
        if (g_mtTicks > 0) QueueMtJob(MT_REFILL_AMMO);
        else L("action: refill skipped (MT hook not ready)");
    }
    if (C.wantRevive) {
        C.wantRevive = false;
        if (g_mtTicks > 0) QueueMtJob(MT_REVIVE);
        else L("action: revive skipped (MT hook not ready)");
    }
    if (C.wantPower) {
        C.wantPower = false;
        if (g_mtTicks > 0) QueueMtJob(MT_POWER_ON);
        else L("action: power skipped (MT hook not ready)");
    }
    if (g_summonFire) {
        g_summonFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) {
            L("summon: blocked by host anti-crash policy");
        } else if (g_mtTicks > 0) {
            char cbuf[16]; snprintf(cbuf, sizeof(cbuf), "%d", std::max(1, (int)roundf(C.summonCount)));
            QueueMtJob(MT_SUMMON_ENEMY, cbuf, nullptr, C.summonCat, C.summonType);
        }
    }
    if (g_mpTpAllFire) {
        g_mpTpAllFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: tpAll blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_TP_ALL);
    }
    if (g_mpFreezeAllFire) {
        g_mpFreezeAllFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: freezeAll blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_FREEZE_ALL);
    }
    if (g_mpUnfreezeAllFire) {
        g_mpUnfreezeAllFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: unfreezeAll blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_UNFREEZE_ALL);
    }
    if (g_mpKillAllFire) {
        g_mpKillAllFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: killAll blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_KILL_ALL);
    }
    if (g_mpSingleTpToFire) {
        g_mpSingleTpToFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_TP_TO, "", g_mpSelPtr);
    }
    if (g_mpSinglePullFire) {
        g_mpSinglePullFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: single pull blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_PULL, "", g_mpSelPtr);
    }
    if (g_mpSingleReviveFire) {
        g_mpSingleReviveFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_REVIVE, "", g_mpSelPtr);
    }
    if (g_mpSinglePtsFire) {
        g_mpSinglePtsFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_POINTS, "", g_mpSelPtr, 5000);
    }
    if (g_mpSingleFreezeFire) {
        g_mpSingleFreezeFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: single freeze blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_FREEZE, "", g_mpSelPtr);
    }
    if (g_mpSingleKillFire) {
        g_mpSingleKillFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("mp: single kill blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_MP_SINGLE_KILL, "", g_mpSelPtr);
    }
    if (g_weatherApplyFire) {
        g_weatherApplyFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_APPLY_WEATHER, "", nullptr, C.weatherSel);
    }
    if (g_lookApplyFire) {
        g_lookApplyFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_APPLY_LOOK);
    }
    if (g_lookResetFire) {
        g_lookResetFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_RESET_LOOK);
    }
    if (C.wantDoors) {
        C.wantDoors = false;
        if (g_mtTicks > 0) QueueMtJob(MT_POWER_ON);
        int queued = 0;
        if (G.cGate) {
            auto gates = FindAll(G.cGate);
            for (void* gate : gates) {
                if (!gate || !UnityAlive(gate) || IsBadReadPtr(gate, 0x110)) continue;
                if (Rd<unsigned char>(gate, 0xE8) != 0) continue;
                if (g_mtTicks > 0) { QueueMtJob(MT_OPEN_DOORS, "", gate, 0); ++queued; }
                else if (G.mGateOpen) { InvokeVoid(G.mGateOpen, gate, nullptr); ++queued; }
            }
        }
        if (G.mOpenAllDoors) InvokeVoid(G.mOpenAllDoors, nullptr, nullptr);
        L("action: OpenAllDoors queued=%d", queued);
    }
    if (C.killAll) {
        KillAllViaVnu();
        C.killAll = false;
    }
    if (C.autoClear) {
        static DWORD s_lastClear = 0;
        DWORD t = GetTickCount();
        size_t n = 0; { TargGuard g; n = g_targets.size(); }
        if (n > 0 && t - s_lastClear > 3000) {
            s_lastClear = t;
            KillAllViaVnu();
        }
    }
    // v3.6 One-shot UI triggers
    if (g_meleeWpnApply) {
        g_meleeWpnApply = false;
        if (g_mtTicks > 0) QueueMtJob(MT_MELEE_WEAPON, "", nullptr, C.meleeWeaponSel, 0);
    }
    if (g_meleeAbilApply) {
        g_meleeAbilApply = false;
        if (g_mtTicks > 0) QueueMtJob(MT_MELEE_ABILITY, "", nullptr, C.meleeWeaponSel, C.meleeAbilitySel);
    }
    if (g_buffDropFire) {
        g_buffDropFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("buff drop: blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_BUFF_DROP, "", nullptr, C.buffSel, 0);
    }
    if (g_buffInstantFire) {
        g_buffInstantFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("buff instant: blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_BUFF_INSTANT, "", nullptr, C.buffSel, 0);
    }
    if (g_buffMagnetFire) {
        g_buffMagnetFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_BUFF_MAGNET);
    }
    if (g_repairBarricadesFire) {
        g_repairBarricadesFire = false;
        if (g_mtTicks > 0) QueueMtJob(MT_REPAIR_BARRICADES);
    }
    if (g_enterMotherBossFire) {
        g_enterMotherBossFire = false;
        if (!g_mpIsHost && g_hostPolicyAntiCrash) L("boss entry: blocked by host anti-crash");
        else if (g_mtTicks > 0) QueueMtJob(MT_ENTER_MOTHER_BOSS);
    }
    if (g_worldRescanFire) {
        g_worldRescanFire = false;
        ScanWorldTargets(true);
    }
    for (int b = 0; b < 3; ++b) {
        if (g_bmSaveFire[b]) {
            g_bmSaveFire[b] = false;
            if (g_mtTicks > 0) QueueMtJob(MT_SAVE_BOOKMARK, "", nullptr, b, 0);
        }
        if (g_bmTpFire[b]) {
            g_bmTpFire[b] = false;
            if (!g_mpIsHost && g_hostPolicyAntiFly) L("bookmark tp: blocked by host anti-fly");
            else if (g_mtTicks > 0) {
                TpBookmark bm{};
                if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
                bm = g_bookmarks[b];
                if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
                if (bm.valid) {
                    QueueMtJob(MT_TELEPORT_POS, "bookmark", nullptr, 0, b, bm.pos);
                } else {
                    SetWorldToast(T(L"该书签尚未保存位置，请先点左侧保存", L"該書籤尚未保存位置，請先點左側保存", L"Slot empty — save a position first"), 3000);
                }
            }
        }
    }
}

// ------------------------------------------------------------------ aimbot & bullet track
static V3 TargetPartPos(const Target& t, int part) {
    if (part == 1) return t.chestPos;
    if (part == 2) return t.legPos;
    return t.headPos;
}

static bool IsTriggerHeld(int mode, int customVk) {
    if (mode == 0) return (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (mode == 1) return (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    if (mode == 2) return ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) && ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    if (mode == 3) return true;
    if (mode == 4) return customVk > 0 && ((GetAsyncKeyState(customVk) & 0x8000) != 0);
    return false;
}

static const wchar_t* VkDisplayName(int vk) {
    static wchar_t s_buf[24];
    switch (vk) {
        case VK_LBUTTON:  return L"LMB";
        case VK_RBUTTON:  return L"RMB";
        case VK_MBUTTON:  return L"MMB";
        case VK_XBUTTON1: return L"MB4";
        case VK_XBUTTON2: return L"MB5";
        case VK_LMENU: case VK_RMENU: case VK_MENU: return L"ALT";
        case VK_LSHIFT: case VK_RSHIFT: case VK_SHIFT: return L"SHIFT";
        case VK_LCONTROL: case VK_RCONTROL: case VK_CONTROL: return L"CTRL";
        case VK_SPACE:    return L"SPACE";
        case VK_CAPITAL:  return L"CAPS";
        case VK_TAB:      return L"TAB";
        default: break;
    }
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        swprintf(s_buf, 24, L"%c", (wchar_t)vk);
        return s_buf;
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        swprintf(s_buf, 24, L"F%d", vk - VK_F1 + 1);
        return s_buf;
    }
    swprintf(s_buf, 24, L"0x%02X", vk & 0xFF);
    return s_buf;
}

static bool CopyCamViewMatrix(float out[16]);

static void DoAimbot(const RECT& /*client*/) {
    std::vector<Target> snap; { TargGuard g; snap = g_targets; }
    if (!C.aim || snap.empty()) {
        g_aimHave = false;
        g_aimHasLock = false;
        g_aimLockOnScreen = false;
        return;
    }
    V3 center{ (float)G.pixW * 0.5f, (float)G.pixH * 0.5f, 0.f };
    float maxR2 = C.aimFov * C.aimFov;
    float vm[16];
    bool haveVm = CopyCamViewMatrix(vm);
    float bestMetric = 1e18f;
    V3 bestScreen{};
    V3 bestWorld{};
    bool bestOnScreen = false;
    bool bestVis = false;
    bool have = false;
    for (auto& t : snap) {
        if (C.aimVisOnly && !t.visible) continue;
        V3 aimPt = TargetPartPos(t, C.aimPart);
        V3 s{};
        bool projOk = WorldToScreen(aimPt, &s);
        if (!C.aim360) {
            if (!projOk) continue;
            float dx = s.x - center.x, dy = s.y - center.y;
            float d2 = dx * dx + dy * dy;
            if (d2 > maxR2) continue;
            float metric = (C.aimPriority == 1) ? t.dist : d2;
            if (metric < bestMetric) {
                bestMetric = metric;
                bestScreen = s;
                bestWorld = aimPt;
                bestOnScreen = true;
                bestVis = t.visible;
                have = true;
            }
        } else {
            // 360-degree omnidirectional aimbot: rank all enemies around the player!
            float ang = 0.f;
            if (haveVm) {
                float cx = vm[0] * aimPt.x + vm[4] * aimPt.y + vm[8]  * aimPt.z + vm[12];
                float cy = vm[1] * aimPt.x + vm[5] * aimPt.y + vm[9]  * aimPt.z + vm[13];
                float cz = vm[2] * aimPt.x + vm[6] * aimPt.y + vm[10] * aimPt.z + vm[14];
                ang = atan2f(sqrtf(cx * cx + cy * cy), -cz);
            } else {
                ang = t.dist;
            }
            float metric = (C.aimPriority == 1) ? t.dist : ang;
            if (metric < bestMetric) {
                bestMetric = metric;
                bestScreen = s;
                bestWorld = aimPt;
                bestOnScreen = projOk && s.x >= -80.f && s.x <= (float)G.pixW + 80.f && s.y >= -80.f && s.y <= (float)G.pixH + 80.f;
                bestVis = t.visible;
                have = true;
            }
        }
    }
    g_aimHasLock = have;
    g_aimLockOnScreen = have && bestOnScreen;
    if (!have) { g_aimHave = false; return; }
    g_aimLockX = bestScreen.x;
    g_aimLockY = bestScreen.y;
    g_aimLockVis = bestVis;

    if (g_menuOpen) { g_aimHave = false; return; }

    // Auto-triggerbot: visible + on-screen lock -> fire click pulse
    if (C.aimTrigger && bestVis && bestOnScreen && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
        static DWORD s_lastTrig = 0;
        DWORD now = GetTickCount();
        if (now - s_lastTrig >= 75) {
            s_lastTrig = now;
            INPUT trig[2]{};
            trig[0].type = INPUT_MOUSE; trig[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            trig[1].type = INPUT_MOUSE; trig[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, trig, sizeof(INPUT));
        }
    }

    if (C.aimStrength <= 0.01f || !IsTriggerHeld(C.aimTriggerMode, C.aimKey)) {
        g_aimHave = false;
        return;
    }

    float dx = 0.f, dy = 0.f;
    if (bestOnScreen) {
        dx = bestScreen.x - center.x;
        dy = bestScreen.y - center.y;
        RECT cr{}; if (g_game) GetClientRect(g_game, &cr);
        float scale = (cr.right - cr.left) > 0 ? (float)(cr.right - cr.left) / (float)G.pixW : 1.f;
        dx *= scale; dy *= scale;
    } else if (C.aim360 && haveVm) {
        // Off-screen or behind player: convert 3D camera-space yaw/pitch error into mouse delta
        float cx = vm[0] * bestWorld.x + vm[4] * bestWorld.y + vm[8]  * bestWorld.z + vm[12];
        float cy = vm[1] * bestWorld.x + vm[5] * bestWorld.y + vm[9]  * bestWorld.z + vm[13];
        float cz = vm[2] * bestWorld.x + vm[6] * bestWorld.y + vm[10] * bestWorld.z + vm[14];
        float yawErr = atan2f(cx, -cz);
        float pitchErr = -atan2f(cy, std::max(0.01f, sqrtf(cx * cx + cz * cz)));
        dx = std::max(-320.f, std::min(320.f, yawErr * 620.f));
        dy = std::max(-220.f, std::min(220.f, pitchErr * 620.f));
    }
    float s = std::max(0.f, std::min(1.f, C.aimStrength / 10.f));
    float factor = (s >= 0.995f) ? 1.f : powf(s, 1.35f);
    g_aimDx = (int)roundf(dx * factor);
    g_aimDy = (int)roundf(dy * factor);
    g_aimHave = (g_aimDx != 0 || g_aimDy != 0);
}

// mouse move is issued from the overlay thread: no IL2CPP involved
static void SendAim() {
    if (!g_aimHave) return;
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = g_aimDx;
    in.mi.dy = g_aimDy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof(INPUT));
    g_aimHave = false;
}

typedef unsigned char (*FnCcbXvn)(void* self, V3* origin, V3* dir, void* hit, const MethodInfo* methodInfo);
static FnCcbXvn g_origCcbXvn = nullptr;

static unsigned char HookBulletTrackXvn(void* self, V3* origin, V3* dir, void* hit, const MethodInfo* methodInfo) {
    V3 localDir{};
    V3* useDir = dir;
    bool trigOk = false;
    if (C.bt && !g_menuOpen && g_btLockReady && origin && dir && C.btChancePct > 0.1f) {
        if (C.btTriggerMode == 0 || C.btTriggerMode == 3) trigOk = true;
        else if (C.btTriggerMode == 1 || C.btTriggerMode == 2) trigOk = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
        else if (C.btTriggerMode == 4) trigOk = (GetAsyncKeyState(C.btKey) & 0x8000) != 0;
    }
    if (trigOk) {
        bool hitRoll = (C.btChancePct >= 99.9f);
        if (!hitRoll) {
            static uint32_t s_btRng = 0x6D2B79F5u;
            s_btRng ^= s_btRng << 13; s_btRng ^= s_btRng >> 17; s_btRng ^= s_btRng << 5;
            uint32_t roll = s_btRng % 10000u;
            uint32_t thresh = (uint32_t)(std::max(0.f, std::min(100.f, C.btChancePct)) * 100.f + 0.5f);
            hitRoll = (roll < thresh);
        }
        if (hitRoll && g_btCsInit && TryEnterCriticalSection(&g_btCs)) {
            BtCand localCands[4]{};
            int n = std::min(4, std::max(0, g_btCandCount));
            for (int i = 0; i < n; ++i) localCands[i] = g_btCands[i];
            LeaveCriticalSection(&g_btCs);

            DWORD nowMs = GetTickCount();
            for (int i = 0; i < n; ++i) {
                const BtCand& c = localCands[i];
                if (!c.obj || !UnityAlive(c.obj) || IsBadReadPtr(c.obj, 0x90)) continue;
                if (Rd<unsigned char>(c.obj, OFF_ZOMBIE_DEAD) != 0) continue;
                V3 aimPos{};
                bool gotLive = false;
                // Zero-lag Main-Thread live pose read right at shot instant (eliminates close-range head-sway misses!)
                if (c.kind == EK_ZOMBIE || c.kind == EK_GIANT) {
                    V3 lh{}, lc{}, ll{};
                    if (ReadHordeZombiePose(c.obj, &lh, &lc, &ll, nullptr, nullptr, nullptr, nullptr, true)) {
                        aimPos = (c.part == 1) ? lc : ((c.part == 2) ? ll : lh);
                        gotLive = true;
                    }
                } else if (c.kind == EK_BOSS && G.mColliderBounds && !IsBadReadPtr(c.obj, 0x170)) {
                    // Live Boss head (+0x160 byac) / chest (+0x168 byad) collider center on Main Thread!
                    if (c.part == 0 || c.part == 1) {
                        void* col = Rd<void*>(c.obj, c.part == 0 ? 0x160 : 0x168);
                        V3 cc{}, ce{};
                        if (col && ReadBoundsMethod(G.mColliderBounds, col, &cc, &ce)) {
                            aimPos = cc;
                            gotLive = true;
                        }
                    }
                }
                if (!gotLive) {
                    float dt = std::min(0.05f, (float)(nowMs - c.stampMs) * 0.001f);
                    aimPos = V3Add(c.worldPos, V3Mul(c.vel, dt));
                }
                V3 delta = V3Sub(aimPos, *origin);
                float len = V3Len(delta);
                if (len > 0.05f && len < 500.f) {
                    localDir = V3Mul(delta, 1.f / len);
                    useDir = &localDir;
                    static int btLogs = 0;
                    if (btLogs++ < 5) {
                        L("bt [MT]: redirected shot -> cand[%d] kind=%d part=%d live=%d (%.1f,%.1f,%.1f) prob=%.0f%%",
                          i, c.kind, c.part, gotLive ? 1 : 0, aimPos.x, aimPos.y, aimPos.z, C.btChancePct);
                    }
                    break;
                }
            }
        }
    }
    return g_origCcbXvn ? g_origCcbXvn(self, origin, useDir, hit, methodInfo) : 0;
}

static void ApplyBulletTrackHook() {
    static bool wasHooked = false;
    if (!G.mGunXvm || !G.mGunXvn) return;
    if (C.bt) {
        if (!wasHooked) {
            unsigned char* cave = EnsureCave();
            unsigned char* xvmFn = *(unsigned char**)G.mGunXvm;
            void* xvnFn = *(void**)G.mGunXvn;
            if (cave && xvmFn && xvnFn && !IsBadReadPtr(xvmFn, 0x1500)) {
                unsigned char* callSite = nullptr;
                for (int i = 0; i < 0x1480; ++i) {
                    if (xvmFn[i] == 0xE8) {
                        int32_t rel = 0;
                        memcpy(&rel, xvmFn + i + 1, 4);
                        uintptr_t dst = (uintptr_t)(xvmFn + i + 5) + (intptr_t)rel;
                        if (dst == (uintptr_t)xvnFn) {
                            callSite = xvmFn + i;
                            break;
                        }
                    }
                }
                if (callSite) {
                    g_origCcbXvn = (FnCcbXvn)xvnFn;
                    unsigned char* stub = cave + 0x80;
                    uint64_t hk = (uint64_t)&HookBulletTrackXvn;
                    // mov rax, hk; jmp rax
                    stub[0] = 0x48; stub[1] = 0xB8;
                    memcpy(stub + 2, &hk, 8);
                    stub[10] = 0xFF; stub[11] = 0xE0;
                    FlushInstructionCache(GetCurrentProcess(), stub, 12);

                    int32_t rel = (int32_t)((uintptr_t)stub - (uintptr_t)(callSite + 5));
                    unsigned char pb[5] = { 0xE8, 0, 0, 0, 0 };
                    memcpy(pb + 1, &rel, 4);
                    bool ok = ApplyPatchBytes(PATCH_BT_XVN, callSite, pb, 5);
                    wasHooked = ok;
                    L("bt: hooked ccb.xvm->xvn callSite=%p orig=%p(%d)", (void*)callSite, xvnFn, ok ? 1 : 0);
                } else {
                    L("bt: call ccb.xvn not found inside ccb.xvm=%p (xvn=%p)", (void*)xvmFn, xvnFn);
                }
            }
        }
    } else if (wasHooked) {
        wasHooked = false;
        RestorePatch(PATCH_BT_XVN);
        L("bt: unhooked");
    }
}

static void DoBulletTrack() {
    std::vector<Target> snap; { TargGuard g; snap = g_targets; }
    if (!C.bt || snap.empty()) {
        g_btHasLock = false;
        g_btLockOnScreen = false;
        if (g_btCsInit) { EnterCriticalSection(&g_btCs); g_btCandCount = 0; LeaveCriticalSection(&g_btCs); }
        InterlockedExchange(&g_btLockReady, 0);
        return;
    }
    V3 center{ (float)G.pixW * 0.5f, (float)G.pixH * 0.5f, 0.f };
    float maxR2 = C.btFov * C.btFov;
    float vm[16];
    bool haveVm = CopyCamViewMatrix(vm);
    struct RankedCand { float metric; BtCand cand; V3 screen; bool onScr; };
    std::vector<RankedCand> ranked;
    ranked.reserve(snap.size());
    DWORD nowMs = GetTickCount();
    for (auto& t : snap) {
        if (C.btVisOnly && !t.visible) continue;
        V3 aimPt = TargetPartPos(t, C.btPart);
        V3 s{};
        bool projOk = WorldToScreen(aimPt, &s);
        float metric = 0.f;
        bool onScr = projOk && s.x >= -80.f && s.x <= (float)G.pixW + 80.f && s.y >= -80.f && s.y <= (float)G.pixH + 80.f;
        if (!C.bt360) {
            if (!projOk) continue;
            float dx = s.x - center.x, dy = s.y - center.y;
            float d2 = dx * dx + dy * dy;
            if (d2 > maxR2) continue;
            metric = (C.btPriority == 1) ? t.dist : d2;
        } else {
            // 360-degree silent bullet track: locks enemies even directly behind player!
            float ang = t.dist;
            if (haveVm) {
                float cx = vm[0] * aimPt.x + vm[4] * aimPt.y + vm[8]  * aimPt.z + vm[12];
                float cy = vm[1] * aimPt.x + vm[5] * aimPt.y + vm[9]  * aimPt.z + vm[13];
                float cz = vm[2] * aimPt.x + vm[6] * aimPt.y + vm[10] * aimPt.z + vm[14];
                ang = atan2f(sqrtf(cx * cx + cy * cy), -cz);
            }
            metric = (C.btPriority == 1) ? t.dist : ang;
        }
        BtCand c{};
        c.obj = t.obj;
        c.kind = t.kind;
        c.part = C.btPart;
        c.worldPos = aimPt;
        auto vit = g_velocity.find(t.obj);
        if (vit != g_velocity.end()) c.vel = vit->second;
        c.stampMs = nowMs;
        ranked.push_back({ metric, c, s, onScr });
    }
    int cnt = std::min(4, (int)ranked.size());
    if (cnt > 1) {
        std::partial_sort(ranked.begin(), ranked.begin() + cnt, ranked.end(),
                          [](const RankedCand& a, const RankedCand& b) { return a.metric < b.metric; });
    }
    if (g_btCsInit) {
        EnterCriticalSection(&g_btCs);
        g_btCandCount = cnt;
        for (int i = 0; i < cnt; ++i) g_btCands[i] = ranked[i].cand;
        LeaveCriticalSection(&g_btCs);
    }
    g_btHasLock = (cnt > 0);
    g_btLockOnScreen = (cnt > 0) && ranked[0].onScr;
    if (cnt > 0) {
        g_btLockX = ranked[0].screen.x;
        g_btLockY = ranked[0].screen.y;
        InterlockedExchange(&g_btLockReady, 1);
    } else {
        InterlockedExchange(&g_btLockReady, 0);
    }
}

// ------------------------------------------------------------------ overlay: GDI+ drawing
#include <objidl.h>
#include <gdiplus.h>
using namespace Gdiplus;
static ULONG_PTR g_gdiplus = 0;
static HDC g_mdc = nullptr;
static HBITMAP g_dib = nullptr;
static void* g_bits = nullptr;
static int g_bw = 0, g_bh = 0;

static void DestroySurface() {
    if (g_mdc && g_dib) { SelectObject(g_mdc, GetStockObject(NULL_BRUSH)); DeleteObject(g_dib); }
    if (g_mdc) DeleteDC(g_mdc);
    g_mdc = nullptr; g_dib = nullptr; g_bits = nullptr; g_bw = g_bh = 0;
}
static bool EnsureSurface(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (g_mdc && g_bw == w && g_bh == h) return true;
    DestroySurface();
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_mdc = CreateCompatibleDC(nullptr);
    g_dib = CreateDIBSection(g_mdc, &bi, DIB_RGB_COLORS, &g_bits, nullptr, 0);
    if (!g_dib) { DestroySurface(); return false; }
    SelectObject(g_mdc, g_dib);
    g_bw = w; g_bh = h;
    return true;
}

static Font* g_font = nullptr;
static Font* g_fontB = nullptr;
static Font* g_fontSB = nullptr;
static Font* g_fontS = nullptr;
static FontFamily* g_ff = nullptr;
static Bitmap* g_colorSvBmp = nullptr;
static float g_colorSvHue = -1.f;
static Bitmap* g_colorHueBmp = nullptr;

static Color Accent(int a = 255) { return Color(a, 0x8B, 0x6C, 0xFF); }
static Color Panel(int a = 246) { return Color(a, 0x12, 0x14, 0x1D); }
static Color TextC(int a = 255) { return Color(a, 255, 255, 255); }
static Color DimC(int a = 255) { return Color(a, 226, 228, 244); }
static Color ValueC(int a = 255) { return Color(a, 118, 235, 255); }
static Color SecC(int a = 255) { return Color(a, 198, 178, 255); }

static void FillRound(Graphics& g, RectF r, float rad, Color c) {
    GraphicsPath p;
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
    SolidBrush b(c);
    g.FillPath(&b, &p);
}
static void StrokeRound(Graphics& g, RectF r, float rad, Color c, float w = 1.f) {
    GraphicsPath p;
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
    Pen pen(c, w);
    g.DrawPath(&pen, &p);
}
static void Text(Graphics& g, const wchar_t* s, RectF r, Color c, Font* f, bool center = false, bool right = false) {
    StringFormat sf;
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetAlignment(center ? StringAlignmentCenter : (right ? StringAlignmentFar : StringAlignmentNear));
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush b(c);
    g.DrawString(s, -1, f, r, &sf, &b);
}
static void TextWrap(Graphics& g, const wchar_t* s, RectF r, Color c, Font* f) {
    StringFormat sf;
    sf.SetLineAlignment(StringAlignmentNear);
    sf.SetAlignment(StringAlignmentNear);
    sf.SetTrimming(StringTrimmingEllipsisWord);
    SolidBrush b(c);
    g.DrawString(s, -1, f, r, &sf, &b);
}
static void TextOutlined(Graphics& g, const wchar_t* s, RectF r, Color c, Font* f, bool center = false, bool right = false) {
    Text(g, s, RectF(r.X + 1, r.Y + 1, r.Width, r.Height), Color(210, 0, 0, 0), f, center, right);
    Text(g, s, r, c, f, center, right);
}
static std::wstring Widen(const char* s) {
    wchar_t buf[512]; MultiByteToWideChar(CP_UTF8, 0, s, -1, buf, 512); return buf;
}
static std::wstring Widen(const std::string& s) { return Widen(s.c_str()); }

// immediate-mode widget bookkeeping
struct Hit { RECT r; int id; };
static std::vector<Hit> g_hits;

static bool MouseIn(float x, float y, float w, float h) {
    return g_mx >= x && g_mx <= x + w && g_my >= y && g_my <= y + h;
}
static bool Clicked(float x, float y, float w, float h) {
    if (g_clickLatch && g_clickX >= x && g_clickX <= x + w && g_clickY >= y && g_clickY <= y + h) {
        g_clickLatch = false;
        return true;
    }
    return false;
}

// ---- keyboard navigation -------------------------------------------------
// The overlay is click-through (it must never be hit-testable, see OverlayProc),
// and a fullscreen FPS keeps the cursor captured, so keyboard navigation + latched
// 4ms Win32 GetAsyncKeyState polling keep every click and keypress responsive.
struct RowRef { int kind; bool* b; float* f; float lo, hi; };
static std::vector<RowRef> g_rows;
static int g_sel = 0;

static bool KeyOnce(int vk) {
    if (vk < 0 || vk > 255) return false;
    if (g_keyLatch[vk]) {
        g_keyLatch[vk] = false;
        return true;
    }
    return false;
}

static int RegisterRow(int kind, bool* b, float* f, float lo, float hi) {
    int idx = (int)g_rows.size();
    RowRef r{ kind, b, f, lo, hi };
    g_rows.push_back(r);
    return idx;
}

static float* g_editFloatPtr = nullptr;
static float g_editLo = 0.1f, g_editHi = 9999999.f;
static std::string g_editBuf;

static void CommitNumericEdit() {
    if (!g_editFloatPtr) return;
    if (!g_editBuf.empty()) {
        float nv = (float)atof(g_editBuf.c_str());
        if (nv < g_editLo) nv = g_editLo;
        if (nv > g_editHi) nv = g_editHi;
        *g_editFloatPtr = nv;
    }
    g_editFloatPtr = nullptr;
    g_editBuf.clear();
}

static void CancelNumericEdit() {
    g_editFloatPtr = nullptr;
    g_editBuf.clear();
}

static void ApplyKeyboard() {
    if (g_editFloatPtr) return; // typing numeric value consumes navigation keys
    if (KeyOnce(VK_F8)) TryStartDraft();   // debug: probe DungeonRoguelike draft triggers
    if (KeyOnce(VK_TAB)) {
        static const int kOrder[19][3] = {
            {0,0,0},{0,1,1},{0,2,2},
            {1,0,3},{1,1,7},{1,2,8},{1,3,15},
            {2,0,4},{2,1,5},{2,2,12},
            {3,0,6},{3,1,10},{3,2,16},
            {4,0,17},{4,1,18},
            {5,0,13},{5,1,14},
            {6,0,9},{6,1,11}
        };
        int cur = 0;
        for (int i = 0; i < 19; ++i) if (kOrder[i][2] == g_tab) { cur = i; break; }
        int nxt = (cur + 1) % 19;
        g_mainCat = kOrder[nxt][0];
        g_catSub[g_mainCat] = kOrder[nxt][1];
        g_tab = kOrder[nxt][2];
        g_sel = 0; g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindFreecamKey = false; g_bindTimeKey = false; g_colorDragMode = 0; CancelNumericEdit();
        L("tab -> cat=%d sub=%d page=%d", g_mainCat, g_catSub[g_mainCat], g_tab);
    }
    int n = (int)g_rows.size();
    if (n <= 0) { g_sel = 0; return; }
    if (g_sel >= n) g_sel = n - 1;
    if (g_sel < 0) g_sel = 0;
    if (KeyOnce(VK_DOWN)) g_sel = (g_sel + 1) % n;
    if (KeyOnce(VK_UP)) g_sel = (g_sel - 1 + n) % n;
    RowRef& r = g_rows[g_sel];
    if (KeyOnce(VK_SPACE) || KeyOnce(VK_RETURN)) {
        if (r.kind == 1 && r.b) *r.b = !*r.b;             // toggle
        else if (r.kind == 3 && r.b) *r.b = true;         // button
    }
    if (r.kind == 2 && r.f) {
        float step = (r.hi - r.lo) / 20.f;
        if (KeyOnce(VK_RIGHT)) { *r.f += step; if (*r.f > r.hi) *r.f = r.hi; }
        if (KeyOnce(VK_LEFT)) { *r.f -= step; if (*r.f < r.lo) *r.f = r.lo; }
    }
}

static void Toggle(Graphics& g, float x, float y, float w, const wchar_t* label, bool* v) {
    int row = RegisterRow(1, v, nullptr, 0.f, 0.f);
    float h = 38.f;
    bool hover = MouseIn(x, y, w, h);
    bool sel = (row == g_sel);
    FillRound(g, RectF(x, y, w, h), 8, sel ? Color(255, 58, 46, 102) : (hover ? Color(255, 42, 46, 66) : Color(255, 30, 33, 46)));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1, h - 1), 8, sel ? Color(255, 180, 158, 255) : Color(70, 255, 255, 255), sel ? 1.5f : 1.f);
    Text(g, label, RectF(x + 14, y, w - 92, h), TextC(), g_font);
    float sx = x + w - 66.f, sy = y + 7.f;
    RectF track(sx, sy, 52, 24);
    FillRound(g, track, 12, *v ? Accent(255) : Color(255, 74, 78, 100));
    if (!*v) StrokeRound(g, track, 12, Color(140, 200, 204, 224), 1.f);
    float knob = *v ? sx + 52 - 18 - 3 : sx + 3;
    SolidBrush kb(Color(255, 255, 255, 255));
    g.FillEllipse(&kb, (REAL)knob, (REAL)(sy + 3), (REAL)18, (REAL)18);
    if (Clicked(x, y, w, h)) { g_sel = row; *v = !*v; }
}
static void Slider(Graphics& g, float x, float y, float w, const wchar_t* label, float* v, float lo, float hi, const wchar_t* fmt) {
    float h = 48.f;
    int row = RegisterRow(2, nullptr, v, lo, hi);
    bool hover = MouseIn(x, y, w, h);
    bool sel = (row == g_sel);
    FillRound(g, RectF(x, y, w, h), 8, sel ? Color(255, 52, 42, 92) : (hover ? Color(255, 40, 44, 62) : Color(255, 30, 33, 46)));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1, h - 1), 8, sel ? Color(255, 180, 158, 255) : Color(70, 255, 255, 255), sel ? 1.5f : 1.f);
    Text(g, label, RectF(x + 14, y + 4, w - 140, 22), TextC(), g_fontS);
    wchar_t val[64]; swprintf(val, 64, fmt, *v);
    Text(g, val, RectF(x, y + 4, w - 14, 22), ValueC(), g_fontSB, false, true);
    RectF track(x + 14, y + 32, w - 28, 7);
    FillRound(g, track, 3.5f, Color(255, 68, 72, 96));
    float t = (*v - lo) / (hi - lo); if (t < 0) t = 0; if (t > 1) t = 1;
    if (t > 0.01f) FillRound(g, RectF(x + 14, y + 32, (w - 28) * t, 7), 3.5f, Accent(255));
    SolidBrush kb(Color(255, 255, 255, 255));
    float kx = x + 14 + (w - 28) * t - 6.5f;
    g.FillEllipse(&kb, (REAL)kx, (REAL)(y + 29.f), (REAL)13, (REAL)13);
    if (Clicked(x, y, w, h) || (MouseIn(x, y, w, h) && g_mdown)) { g_dragRow = row; g_sel = row; }
    if (g_dragRow == row && g_mdown) {
        float nt = (g_mx - (x + 14)) / (w - 28);
        if (nt < 0) nt = 0;
        if (nt > 1) nt = 1;
        *v = lo + nt * (hi - lo);
    }
}
static void Button(Graphics& g, float x, float y, float w, const wchar_t* label, bool* fire) {
    float h = 38.f;
    int row = RegisterRow(3, fire, nullptr, 0.f, 0.f);
    bool hover = MouseIn(x, y, w, h) || (row == g_sel);
    FillRound(g, RectF(x, y, w, h), 8, hover ? Accent(255) : Color(255, 42, 46, 66));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1, h - 1), 8, hover ? Color(255, 236, 232, 255) : Color(120, 155, 136, 255), hover ? 1.5f : 1.f);
    Text(g, label, RectF(x + 8, y, w - 16, h), TextC(), g_fontSB, true);
    if (Clicked(x, y, w, h) && fire) { g_sel = row; *fire = true; }
}
static void SelectButton(Graphics& g, float x, float y, float w, const wchar_t* label, bool selected, bool* fire) {
    float h = 38.f;
    int row = RegisterRow(3, fire, nullptr, 0.f, 0.f);
    bool hover = MouseIn(x, y, w, h) || (row == g_sel);
    Color bg = selected ? Color(255, 68, 54, 128) : (hover ? Color(255, 48, 52, 76) : Color(255, 34, 38, 54));
    Color bd = selected ? Color(255, 198, 178, 255) : (hover ? Color(220, 210, 200, 255) : Color(100, 145, 136, 220));
    FillRound(g, RectF(x, y, w, h), 8, bg);
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1, h - 1), 8, bd, selected ? 1.8f : (hover ? 1.4f : 1.f));
    if (selected) FillRound(g, RectF(x + 4.f, y + 7.f, 4.f, h - 14.f), 2.f, ValueC());
    Text(g, label, RectF(x + 14.f, y, w - 22.f, h), selected ? TextC() : DimC(), selected ? g_fontSB : g_font, false);
    if (Clicked(x, y, w, h) && fire) { g_sel = row; *fire = true; }
}
static void DrawHelpBadge(Graphics& g, float bx, float by, const wchar_t* tip) {
    bool hov = MouseIn(bx, by, 26.f, 26.f);
    FillRound(g, RectF(bx, by, 26.f, 26.f), 13.f, hov ? Accent(255) : Color(255, 46, 50, 74));
    StrokeRound(g, RectF(bx + 0.5f, by + 0.5f, 25.f, 25.f), 13.f, hov ? TextC(240) : Color(160, 178, 160, 255), 1.2f);
    Text(g, L"?", RectF(bx, by, 26.f, 26.f), TextC(), g_fontSB, true);
    if (hov && tip) { g_tooltipText = tip; g_tooltipX = bx + 34.f; g_tooltipY = by - 4.f; }
}
static void OnGreyAntiCrashClicked() {
    // Host is NEVER affected; only non-host clicking greyed-out Host-Protection buttons counts!
    if (g_mpIsHost || (!g_hostPolicyAntiCrash && !g_hostPolicyAntiFly)) return;
    DWORD now = GetTickCount();
    if (g_greyClickCount == 0 || (now - g_greyClickStartMs) > 10000) {
        g_greyClickStartMs = now;
        g_greyClickCount = 1;
    } else {
        ++g_greyClickCount;
    }
    L("policy: grey button clicked count=%d (window=%lums)", g_greyClickCount, (unsigned long)(now - g_greyClickStartMs));
    if (g_greyClickCount > 3) {
        g_greyClickCount = 0;
        g_greyClickStartMs = 0;
        g_greyPenaltyToastUntil = now + 4000;
        if (g_mtTicks > 0) QueueMtJob(MT_SELF_PENALTY_DMG);
    }
}
static void DrawAntiFlyNotice(Graphics& g, float x, float y, float w) {
    bool penalized = (g_greyPenaltyToastUntil > GetTickCount());
    FillRound(g, RectF(x, y, w, 36.f), 8.f, penalized ? Color(255, 88, 28, 32) : Color(255, 46, 44, 52));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1.f, 35.f), 8.f, penalized ? Color(240, 255, 110, 90) : Color(150, 160, 164, 178), 1.2f);
    const wchar_t* msg = penalized
        ? T(L"惊喜触发！10秒内连点灰色按钮超过3次，已扣除 20 点血量！",
            L"驚喜觸發！10秒內連點灰色按鈕超過3次，已扣除 20 點血量！",
            L"Surprise! Clicked grey buttons >3 times in 10s: -20 HP!")
        : T(L"房主打开了防飞功能（以下功能已变灰禁用）",
            L"房主打開了防飛功能（以下功能已變灰停用）",
            L"Host enabled Anti-Fly (controls greyed out)");
    Text(g, msg, RectF(x + 12.f, y, w - 24.f, 36.f), penalized ? Color(255, 255, 200, 175) : Color(255, 198, 202, 214), g_fontS, true);
}
static void DrawAntiCrashNotice(Graphics& g, float x, float y, float w) {
    bool penalized = (g_greyPenaltyToastUntil > GetTickCount());
    FillRound(g, RectF(x, y, w, 36.f), 8.f, penalized ? Color(255, 88, 28, 32) : Color(255, 46, 44, 52));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, w - 1.f, 35.f), 8.f, penalized ? Color(240, 255, 110, 90) : Color(150, 160, 164, 178), 1.2f);
    const wchar_t* msg = penalized
        ? T(L"惊喜触发！10秒内连点灰色按钮超过3次，已扣除 20 点血量！",
            L"驚喜觸發！10秒內連點灰色按鈕超過3次，已扣除 20 點血量！",
            L"Surprise! Clicked grey buttons >3 times in 10s: -20 HP!")
        : T(L"房主打开了防崩溃功能（以下功能已变灰禁用）",
            L"房主打開了防崩潰功能（以下功能已變灰停用）",
            L"Host enabled Anti-Crash (controls greyed out)");
    Text(g, msg, RectF(x + 12.f, y, w - 24.f, 36.f), penalized ? Color(255, 255, 200, 175) : Color(255, 198, 202, 214), g_fontS, true);
}
static void LockedToggle(Graphics& g, float x, float y, float w, const wchar_t* label) {
    float h = 40.f;
    float bw = w - 34.f;
    bool hov = MouseIn(x, y, bw, h);
    FillRound(g, RectF(x, y, bw, h), 8.f, hov ? Color(255, 46, 48, 54) : Color(255, 36, 38, 44));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, bw - 1.f, h - 1.f), 8.f, Color(110, 125, 130, 140), 1.f);
    Text(g, label, RectF(x + 14.f, y, bw - 82.f, h), Color(255, 128, 132, 144), g_font);
    float px = x + bw - 56.f, py = y + 9.f;
    FillRound(g, RectF(px, py, 44.f, 22.f), 11.f, Color(255, 58, 60, 68));
    StrokeRound(g, RectF(px, py, 44.f, 22.f), 11.f, Color(100, 120, 124, 134), 1.f);
    SolidBrush kb(Color(255, 140, 144, 154));
    g.FillEllipse(&kb, (REAL)(px + 3.f), (REAL)(py + 3.f), (REAL)16.f, (REAL)16.f);
    if (Clicked(x, y, bw, h)) OnGreyAntiCrashClicked();
    DrawHelpBadge(g, x + bw + 8.f, y + (h - 26.f) * 0.5f,
                  T(L"连续点击灰色按钮3次有惊喜!!!", L"連續點擊灰色按鈕3次有驚喜!!!", L"Click grey button 3+ times for a surprise!!!"));
}
static void LockedSlider(Graphics& g, float x, float y, float w, const wchar_t* label, const wchar_t* valStr) {
    float h = 48.f;
    float bw = w - 34.f;
    bool hov = MouseIn(x, y, bw, h);
    FillRound(g, RectF(x, y, bw, h), 8.f, hov ? Color(255, 46, 48, 54) : Color(255, 36, 38, 44));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, bw - 1.f, h - 1.f), 8.f, Color(110, 125, 130, 140), 1.f);
    Text(g, label, RectF(x + 14.f, y + 4.f, bw - 110.f, 22.f), Color(255, 128, 132, 144), g_fontS);
    Text(g, valStr, RectF(x, y + 4.f, bw - 14.f, 22.f), Color(255, 128, 132, 144), g_fontSB, false, true);
    FillRound(g, RectF(x + 14.f, y + 32.f, bw - 28.f, 7.f), 3.5f, Color(255, 58, 60, 68));
    if (Clicked(x, y, bw, h)) OnGreyAntiCrashClicked();
    DrawHelpBadge(g, x + bw + 8.f, y + (h - 26.f) * 0.5f,
                  T(L"连续点击灰色按钮3次有惊喜!!!", L"連續點擊灰色按鈕3次有驚喜!!!", L"Click grey button 3+ times for a surprise!!!"));
}
static void LockedButton(Graphics& g, float x, float y, float w, const wchar_t* label) {
    float h = 38.f;
    float bw = w - 34.f;
    bool hov = MouseIn(x, y, bw, h);
    FillRound(g, RectF(x, y, bw, h), 8.f, hov ? Color(255, 48, 50, 56) : Color(255, 38, 40, 46));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, bw - 1.f, h - 1.f), 8.f, Color(115, 128, 134, 144), 1.f);
    Text(g, label, RectF(x + 10.f, y, bw - 20.f, h), Color(255, 132, 136, 148), g_fontSB, true);
    if (Clicked(x, y, bw, h)) OnGreyAntiCrashClicked();
    DrawHelpBadge(g, x + bw + 8.f, y + (h - 26.f) * 0.5f,
                  T(L"连续点击灰色按钮3次有惊喜!!!", L"連續點擊灰色按鈕3次有驚喜!!!", L"Click grey button 3+ times for a surprise!!!"));
}
static void SliderReset(Graphics& g, float x, float y, float w, const wchar_t* label, float* v, float lo, float hi, const wchar_t* fmt, float resetVal = 1.f) {
    const float bw = 64.f;
    Slider(g, x, y, w - bw - 8.f, label, v, lo, hi, fmt);
    float rx = x + w - bw;
    bool hov = MouseIn(rx, y, bw, 48.f);
    FillRound(g, RectF(rx, y, bw, 48.f), 8, hov ? Accent(255) : Color(255, 40, 44, 64));
    StrokeRound(g, RectF(rx + 0.5f, y + 0.5f, bw - 1.f, 47.f), 8, hov ? Color(255, 236, 232, 255) : Color(120, 155, 136, 255), hov ? 1.5f : 1.f);
    Text(g, T(L"重置", L"重置", L"Reset"), RectF(rx, y, bw, 48.f), TextC(), g_fontSB, true);
    if (Clicked(rx, y, bw, 48.f) && v) {
        if (g_editFloatPtr == v) CancelNumericEdit();
        *v = resetVal;
    }
}
static void NumericInputReset(Graphics& g, float x, float y, float w, const wchar_t* label, float* v, float editLo, float editHi, float resetVal = 1.f, const wchar_t* prefix = L"x") {
    const float bw = 64.f, cardW = w - bw - 8.f;
    float h = 48.f;
    int row = RegisterRow(2, nullptr, v, editLo, std::min(editHi, 100.f));
    bool editing = (g_editFloatPtr == v);
    bool hover = MouseIn(x, y, cardW, h);
    bool sel = (row == g_sel);

    FillRound(g, RectF(x, y, cardW, h), 8, (sel || editing) ? Color(255, 52, 42, 92) : (hover ? Color(255, 40, 44, 62) : Color(255, 30, 33, 46)));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, cardW - 1.f, h - 1.f), 8, (sel || editing) ? Color(255, 180, 158, 255) : Color(70, 255, 255, 255), (sel || editing) ? 1.5f : 1.f);
    Text(g, label, RectF(x + 14.f, y, cardW - 190.f, h), TextC(), g_font);

    const float iw = 160.f;
    float ix = x + cardW - iw - 10.f, iy = y + 7.f, ih = 34.f;
    bool ihov = MouseIn(ix, iy, iw, ih);
    FillRound(g, RectF(ix, iy, iw, ih), 7.f, editing ? Color(255, 44, 36, 82) : (ihov ? Color(255, 36, 40, 58) : Color(255, 20, 22, 34)));
    StrokeRound(g, RectF(ix + 0.5f, iy + 0.5f, iw - 1.f, ih - 1.f), 7.f, editing ? Accent(255) : (ihov ? ValueC() : Color(120, 150, 175, 210)), editing ? 1.8f : 1.1f);

    wchar_t disp[64];
    if (editing) {
        std::wstring wb = Widen(g_editBuf);
        swprintf(disp, 64, L"%ls%ls_", prefix, wb.c_str());
    } else if (*v >= 100.f || prefix[0] == 0) {
        swprintf(disp, 64, L"%ls%.0f", prefix, *v);
    } else {
        swprintf(disp, 64, L"%ls%.2f", prefix, *v);
    }
    Text(g, disp, RectF(ix + 6.f, iy, iw - 12.f, ih), editing ? TextC() : ValueC(), g_fontSB, true);
    if (Clicked(x, y, cardW, h)) {
        g_sel = row;
        if (editing) {
            CommitNumericEdit();
        } else {
            CommitNumericEdit();
            g_editFloatPtr = v;
            g_editLo = editLo;
            g_editHi = editHi;
            char tmp[32];
            if (*v >= 100.f) snprintf(tmp, sizeof(tmp), "%.0f", *v);
            else snprintf(tmp, sizeof(tmp), "%.2f", *v);
            g_editBuf = tmp;
        }
    }

    float bx = x + w - bw;
    bool bhov = MouseIn(bx, y, bw, h);
    FillRound(g, RectF(bx, y, bw, h), 8, bhov ? Accent(255) : Color(255, 40, 44, 64));
    StrokeRound(g, RectF(bx + 0.5f, y + 0.5f, bw - 1.f, h - 1.f), 8, bhov ? Color(255, 236, 232, 255) : Color(120, 155, 136, 255), bhov ? 1.5f : 1.f);
    Text(g, T(L"重置", L"重置", L"Reset"), RectF(bx, y, bw, h), TextC(), g_fontSB, true);
    if (Clicked(bx, y, bw, h) && v) {
        if (g_editFloatPtr == v) CancelNumericEdit();
        *v = resetVal;
    }
}
static void SliderHelp(Graphics& g, float x, float y, float w, const wchar_t* label, float* v, float lo, float hi, const wchar_t* fmt, const wchar_t* tip) {
    Slider(g, x, y, w - 34.f, label, v, lo, hi, fmt);
    DrawHelpBadge(g, x + w - 26.f, y + 11.f, tip);
}
static void SegmentedRow(Graphics& g, float x, float y, float w, const wchar_t* const* items, int count, int* sel, float h = 36.f) {
    float gap = 8.f;
    float bw = (w - gap * (float)(count - 1)) / (float)count;
    for (int i = 0; i < count; ++i) {
        float bx = x + i * (bw + gap);
        bool act = (*sel == i);
        bool hov = MouseIn(bx, y, bw, h);
        FillRound(g, RectF(bx, y, bw, h), 8, act ? Accent(255) : (hov ? Color(255, 52, 56, 80) : Color(255, 36, 40, 58)));
        StrokeRound(g, RectF(bx + 0.5f, y + 0.5f, bw - 1.f, h - 1.f), 8, act ? TextC(230) : Color(100, 145, 150, 185), act ? 1.5f : 1.f);
        Text(g, items[i], RectF(bx + 4.f, y, bw - 8.f, h), TextC(), g_fontS, true);
        if (Clicked(bx, y, bw, h)) *sel = i;
    }
}

static void DrawAimAndBtVisuals(Graphics& g, int w, int h, float scale, float vscale) {
    float cx = w * 0.5f, cy = h * 0.5f;
    if (C.aim) {
        if (C.aimDrawFov && !C.aim360) {
            float r = C.aimFov * scale;
            Pen fovPen(Color(165, 198, 178, 255), 1.4f);
            g.DrawEllipse(&fovPen, cx - r, cy - r, r * 2.f, r * 2.f);
        }
        if (C.aimDrawLine && g_aimHasLock && g_aimLockOnScreen) {
            float tx = g_aimLockX * scale, ty = g_aimLockY * vscale;
            Pen linePen(Color(220, 210, 185, 255), 1.6f);
            g.DrawLine(&linePen, cx, cy, tx, ty);
            SolidBrush dot(Color(255, 255, 110, 160));
            g.FillEllipse(&dot, tx - 3.5f, ty - 3.5f, 7.f, 7.f);
        }
    }
    if (C.bt) {
        if (C.btDrawFov && !C.bt360) {
            float r = C.btFov * scale;
            Pen fovPen(Color(165, 118, 235, 255), 1.4f);
            g.DrawEllipse(&fovPen, cx - r, cy - r, r * 2.f, r * 2.f);
        }
        if (C.btDrawLine && g_btHasLock && g_btLockOnScreen) {
            float tx = g_btLockX * scale, ty = g_btLockY * vscale;
            Pen linePen(Color(220, 118, 235, 255), 1.6f);
            g.DrawLine(&linePen, cx, cy, tx, ty);
            SolidBrush dot(Color(255, 118, 235, 255));
            g.FillEllipse(&dot, tx - 3.5f, ty - 3.5f, 7.f, 7.f);
        }
    }
}

static Color RgbColor(int rgb, BYTE a = 255);
static void DrawIsland(Graphics& g, int w, int h) {
    (void)h;
    bool showZ = (C.esp && C.espIsland);
    bool showExtra = C.espIsland && (C.islandBuffs || C.islandFps);
    bool showCamBanner = C.freecamOn || (g_spectateNp != nullptr);
    if (!showZ && !showExtra && !showCamBanner) return;

    std::wstring line;
    if (showZ) {
        int liveCnt = 0; { TargGuard tg; liveCnt = (int)g_targets.size(); }
        int remTotal = liveCnt + g_waveRemain;
        wchar_t zbuf[64];
        if (g_waveRemain > 0) swprintf(zbuf, 64, T(L"剩余僵尸 %d (场上 %d)", L"剩餘殭屍 %d (場上 %d)", L"Zombies %d (Live %d)"), remTotal, liveCnt);
        else swprintf(zbuf, 64, T(L"剩余僵尸 %d", L"剩餘殭屍 %d", L"Zombies %d"), liveCnt);
        line += zbuf;
    }
    if (C.espIsland && C.islandBuffs) {
        static const wchar_t* kBuffShortSC[7] = { L"满弹", L"核弹", L"一击", L"双倍", L"修窗", L"双伤", L"无限" };
        static const wchar_t* kBuffShortTC[7] = { L"滿彈", L"核彈", L"一擊", L"雙倍", L"修窗", L"雙傷", L"無限" };
        static const wchar_t* kBuffShortEN[7] = { L"AMMO", L"NUKE", L"INSTA", L"2xPTS", L"CARP", L"2xDMG", L"INF" };
        for (int i = 0; i < 7; ++i) {
            float sec = g_activeBuffSec[i];
            if (sec > 0.1f) {
                wchar_t bb[48];
                swprintf(bb, 48, L"%ls %ls %.0fs", line.empty() ? L"" : L"  |  ", T(kBuffShortSC[i], kBuffShortTC[i], kBuffShortEN[i]), sec);
                line += bb;
            }
        }
    }
    if (C.espIsland && C.islandFps && g_gameFps > 0) {
        wchar_t fb[32];
        swprintf(fb, 32, L"%ls %ld FPS", line.empty() ? L"" : L"  |  ", (long)g_gameFps);
        line += fb;
    }
    if (C.freecamOn) {
        wchar_t cb[64];
        swprintf(cb, 64, L"%ls %ls", line.empty() ? L"" : L"  |  ", T(L"自由视角 (WASD/Shift)", L"自由視角 (WASD/Shift)", L"FREECAM (WASD/Shift)"));
        line += cb;
    } else if (g_spectateNp != nullptr) {
        wchar_t sb[96];
        swprintf(sb, 96, L"%ls %ls %ls", line.empty() ? L"" : L"  |  ",
                 T(L"观战中:", L"觀戰中:", L"SPECTATING:"),
                 g_spectateName.empty() ? T(L"队友", L"隊友", L"Teammate") : Widen(g_spectateName).c_str());
        line += sb;
    }
    if (line.empty()) return;

    Font* fnt = (line.size() > 26) ? g_fontSB : g_fontB;
    RectF mb{}; g.MeasureString(line.c_str(), -1, fnt, PointF(0, 0), &mb);
    float iw = std::max(210.f, std::min((float)w - 40.f, mb.Width + 62.f)), ih = 44.f;
    float ix = (w - iw) * 0.5f, iy = 14.f;
    FillRound(g, RectF(ix - 3, iy - 3, iw + 6, ih + 6), 23, Color(140, 0, 0, 0));
    FillRound(g, RectF(ix, iy, iw, ih), 21, Color(248, 14, 15, 22));
    StrokeRound(g, RectF(ix + 0.5f, iy + 0.5f, iw - 1, ih - 1), 21,
                showCamBanner ? Color(230, 56, 217, 255) : Accent(210), 1.4f);
    SolidBrush dot(showCamBanner ? Color(255, 255, 198, 66) : Color(255, 118, 235, 255));
    g.FillEllipse(&dot, (REAL)(ix + 16), (REAL)(iy + ih * 0.5f - 4.5f), (REAL)9, (REAL)9);
    TextOutlined(g, line.c_str(), RectF(ix + 22.f, iy, iw - 30.f, ih), Color(255, 255, 255, 255), fnt, true);
}

static bool CopyCamViewMatrix(float out[16]) {
    if (!g_vpValid || g_vpDisabled) return false;
    for (;;) {
        LONG s1 = g_vpSeq;
        if (s1 & 1) continue;
        memcpy(out, g_camViewMat, 64);
        if (g_vpSeq == s1) break;
    }
    return true;
}

static void DrawRadar(Graphics& g, int w, int h) {
    if (!C.radarOn) return;
    float vm[16];
    if (!CopyCamViewMatrix(vm)) return;

    float sz = std::max(120.f, std::min(260.f, C.radarSize));
    float range = std::max(20.f, std::min(120.f, C.radarRange));
    float margin = 22.f;
    float rx = margin, ry = margin;
    if (C.radarPos == 1)      { rx = (float)w - sz - margin; ry = margin; }
    else if (C.radarPos == 2) { rx = margin;                 ry = (float)h - sz - margin; }
    else if (C.radarPos == 3) { rx = (float)w - sz - margin; ry = (float)h - sz - margin; }
    float cx = rx + sz * 0.5f, cy = ry + sz * 0.5f;
    float rad = sz * 0.5f - 4.f;

    // Horizontal right & forward axes from Unity worldToCameraMatrix (OpenGL row2 = -forward)
    float rX = vm[0], rZ = vm[8];
    float rLen = sqrtf(rX * rX + rZ * rZ);
    if (rLen > 0.001f) { rX /= rLen; rZ /= rLen; } else { rX = 1.f; rZ = 0.f; }
    float fX = -vm[2], fZ = -vm[10];
    float fLen = sqrtf(fX * fX + fZ * fZ);
    if (fLen > 0.001f) { fX /= fLen; fZ /= fLen; } else { fX = 0.f; fZ = 1.f; }

    // Panel background & grid rings
    FillRound(g, RectF(rx - 2.f, ry - 2.f, sz + 4.f, sz + 4.f), 14.f, Color(140, 0, 0, 0));
    FillRound(g, RectF(rx, ry, sz, sz), 12.f, Color(235, 14, 16, 24));
    StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, sz - 1.f, sz - 1.f), 12.f, Accent(195), 1.4f);

    Pen penGrid(Color(55, 165, 175, 210), 1.f);
    Pen penFov(Color(65, 124, 92, 255), 1.1f);
    g.DrawEllipse(&penGrid, cx - rad * 0.5f, cy - rad * 0.5f, rad, rad);
    g.DrawEllipse(&penGrid, cx - rad, cy - rad, rad * 2.f, rad * 2.f);
    g.DrawLine(&penGrid, cx - rad, cy, cx + rad, cy);
    g.DrawLine(&penGrid, cx, cy - rad, cx, cy + rad);
    g.DrawLine(&penFov, cx, cy, cx - rad * 0.58f, cy - rad * 0.80f);
    g.DrawLine(&penFov, cx, cy, cx + rad * 0.58f, cy - rad * 0.80f);

    // Pre-allocated brushes (zero allocations inside entity loops)
    SolidBrush brNormal(Color(255, 255, 88, 96));
    SolidBrush brElite(Color(255, 255, 186, 48));
    SolidBrush brBoss(Color(255, 214, 92, 255));
    SolidBrush brMate(RgbColor(C.colTeammate, 255));
    SolidBrush brDowned(Color(255, 255, 56, 72));
    SolidBrush brPower(Color(255, 72, 255, 138));
    SolidBrush brSelf(Color(255, 255, 255, 255));
    Pen penRing(Color(220, 255, 255, 255), 1.2f);

    auto mapPt = [&](V3 wp, float& px, float& py) -> bool {
        float dx = wp.x - g_camPos.x, dz = wp.z - g_camPos.z;
        float lx = dx * rX + dz * rZ;
        float ly = dx * fX + dz * fZ;
        float sc = (rad - 6.f) / range;
        float ox = lx * sc, oy = -ly * sc;
        float d = sqrtf(ox * ox + oy * oy);
        if (d > rad - 5.f) {
            float k = (rad - 5.f) / d;
            ox *= k; oy *= k;
        }
        px = cx + ox; py = cy + oy;
        return (dx * dx + dz * dz) <= (range * range * 1.44f);
    };

    // 1. Active Ground Power-Ups
    {
        WorldSnapshot ws;
        if (CopyWorldSnapshot(&ws)) {
            for (const auto& it : ws.items) {
                if (it.cat != WC_POWERUP) continue;
                float px, py;
                if (!mapPt(it.pos, px, py)) continue;
                g.FillRectangle(&brPower, px - 3.f, py - 3.f, 6.f, 6.f);
            }
        }
    }

    // 2. Zombies, Elites & Bosses
    {
        std::vector<Target> snap; { TargGuard tg; snap = g_targets; }
        for (const auto& t : snap) {
            float px, py;
            if (!mapPt(t.world, px, py)) continue;
            if (t.kind == EK_BOSS) {
                g.FillEllipse(&brBoss, px - 5.f, py - 5.f, 10.f, 10.f);
                g.DrawEllipse(&penRing, px - 5.f, py - 5.f, 10.f, 10.f);
            } else if (t.kind != EK_ZOMBIE) {
                g.FillEllipse(&brElite, px - 3.8f, py - 3.8f, 7.6f, 7.6f);
            } else {
                g.FillEllipse(&brNormal, px - 2.6f, py - 2.6f, 5.2f, 5.2f);
            }
        }
    }

    // 3. Teammates (pulsing red ring when Downed!)
    if (g_mateCsInit) {
        std::vector<TeammateSnap> ms;
        EnterCriticalSection(&g_mateCs); ms = g_mates; LeaveCriticalSection(&g_mateCs);
        bool pulse = ((GetTickCount() / 260) & 1) != 0;
        for (const auto& m : ms) {
            float px, py;
            mapPt(m.pos, px, py);
            if (m.lifeState == 1) {
                g.FillEllipse(pulse ? &brDowned : &brMate, px - 4.8f, py - 4.8f, 9.6f, 9.6f);
                g.DrawEllipse(&penRing, px - 6.5f, py - 6.5f, 13.f, 13.f);
            } else {
                g.FillEllipse(&brMate, px - 4.f, py - 4.f, 8.f, 8.f);
            }
        }
    }

    // 4. Local Player chevron at center
    PointF tri[3] = { PointF(cx, cy - 5.5f), PointF(cx - 4.2f, cy + 4.2f), PointF(cx + 4.2f, cy + 4.2f) };
    g.FillPolygon(&brSelf, tri, 3);
    wchar_t rlb[24]; swprintf(rlb, 24, L"%.0fm", range);
    Text(g, rlb, RectF(rx + sz - 48.f, ry + sz - 20.f, 44.f, 18.f), DimC(), g_fontS, false, true);
}

static void DrawOffscreenArrows(Graphics& g, int w, int h) {
    if (!C.offscreenArrows) return;
    float vm[16];
    if (!CopyCamViewMatrix(vm)) return;

    std::vector<Target> snap; { TargGuard tg; snap = g_targets; }
    if (snap.empty()) return;

    float maxD = std::max(15.f, std::min(120.f, C.offscreenRange));
    float cx = w * 0.5f, cy = h * 0.5f;
    float radX = std::min(cx - 46.f, 340.f);
    float radY = std::min(cy - 46.f, 220.f);

    SolidBrush brNorm(Color(215, 255, 86, 96));
    SolidBrush brElite(Color(240, 255, 192, 48));
    SolidBrush brBoss(Color(255, 220, 96, 255));
    Pen penOut(Color(210, 10, 12, 18), 1.4f);

    int drawn = 0;
    for (const auto& t : snap) {
        if (t.onOk || t.dist > maxD) continue;
        if (++drawn > 24) break;
        float camX = vm[0] * t.world.x + vm[4] * t.world.y + vm[8]  * t.world.z + vm[12];
        float camY = vm[1] * t.world.x + vm[5] * t.world.y + vm[9]  * t.world.z + vm[13];
        float camZ = vm[2] * t.world.x + vm[6] * t.world.y + vm[10] * t.world.z + vm[14];
        float dx = camX;
        float dy = -camY;
        if (camZ > 0.f) dy += camZ * 0.55f; // behind player -> push toward lower arc
        float dl = sqrtf(dx * dx + dy * dy);
        if (dl < 0.001f) { dx = 0.f; dy = 1.f; dl = 1.f; }
        dx /= dl; dy /= dl;

        float px = cx + dx * radX;
        float py = cy + dy * radY;
        float s = (t.kind == EK_BOSS) ? 13.f : ((t.kind != EK_ZOMBIE) ? 10.5f : 8.5f);
        float nx = -dy, ny = dx;
        PointF pts[3] = {
            PointF(px + dx * s, py + dy * s),
            PointF(px - dx * s * 0.65f + nx * s * 0.7f, py - dy * s * 0.65f + ny * s * 0.7f),
            PointF(px - dx * s * 0.65f - nx * s * 0.7f, py - dy * s * 0.65f - ny * s * 0.7f)
        };
        SolidBrush* br = (t.kind == EK_BOSS) ? &brBoss : ((t.kind != EK_ZOMBIE) ? &brElite : &brNorm);
        g.FillPolygon(br, pts, 3);
        g.DrawPolygon(&penOut, pts, 3);
    }
}

static void DrawTeammateESP(Graphics& g, const RECT& client) {
    if (!C.espTeammates || !g_mateCsInit) return;
    std::vector<TeammateSnap> mates;
    EnterCriticalSection(&g_mateCs); mates = g_mates; LeaveCriticalSection(&g_mateCs);
    if (mates.empty()) return;

    float scale = (float)(client.right - client.left) / (float)G.pixW;
    float vscale = (float)(client.bottom - client.top) / (float)G.pixH;
    float swMax = (float)(client.right - client.left) + 80.f;
    float shMax = (float)(client.bottom - client.top) + 80.f;
    bool pulse = ((GetTickCount() / 280) & 1) != 0;

    Pen penMate(RgbColor(C.colTeammate, 240), 2.f);
    Pen penDown(Color(255, 255, 64, 80), 2.5f);
    Pen penBack(Color(180, 0, 0, 0), 4.f);
    SolidBrush brBg(Color(195, 8, 10, 16));
    SolidBrush brShadow(Color(220, 0, 0, 0));
    SolidBrush brTxt(RgbColor(C.colTeammate, 255));
    SolidBrush brDownTxt(Color(255, 255, 92, 104));
    SolidBrush brHpOk(Color(255, 80, 245, 145));
    SolidBrush brHpLo(Color(255, 255, 82, 82));
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingNone);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);

    for (const auto& m : mates) {
        V3 sFeet{}, sHead{};
        V3 headW{ m.pos.x, m.pos.y + 1.80f, m.pos.z };
        if (!WorldToScreen(m.pos, &sFeet) || !WorldToScreen(headW, &sHead)) continue;
        float fx = sFeet.x * scale, fy = sFeet.y * vscale;
        float hx = sHead.x * scale, hy = sHead.y * vscale;
        if (fx < -80.f || fx > swMax || fy < -80.f || fy > shMax) continue;
        float bh = std::max(24.f, fabsf(fy - hy));
        float bw = std::max(14.f, bh * 0.48f);
        RectF box(hx - bw * 0.5f, std::min(hy, fy), bw, bh);
        bool downed = (m.lifeState == 1);

        g.DrawRectangle(&penBack, box);
        g.DrawRectangle(downed && pulse ? &penDown : &penMate, box);
        float ratio = std::max(0.f, std::min(1.f, m.hp / std::max(1.f, m.maxHp)));
        g.FillRectangle(&brBg, box.X - 6.f, box.Y, 4.f, box.Height);
        g.FillRectangle(ratio < 0.35f ? &brHpLo : &brHpOk, box.X - 6.f, box.Y + box.Height * (1.f - ratio), 4.f, box.Height * ratio);

        float dist = V3Len(V3Sub(m.pos, g_camPos));
        wchar_t lb[128];
        swprintf(lb, 128, L"%ls  %.0fHP  %.0fm", Widen(m.name).c_str(), m.hp, dist);
        float pw = std::max(90.f, (float)wcslen(lb) * 8.5f + 16.f);
        RectF nr(hx - pw * 0.5f, box.Y - 23.f, pw, 20.f);
        g.FillRectangle(&brBg, nr);
        g.DrawString(lb, -1, g_fontS, RectF(nr.X + 1.f, nr.Y + 1.f, nr.Width, nr.Height), &sf, &brShadow);
        g.DrawString(lb, -1, g_fontS, nr, &sf, &brTxt);

        if (downed) {
            const wchar_t* dmsg = T(L"[倒地求救!]", L"[倒地求救!]", L"[DOWNED!]");
            RectF dr(hx - 62.f, box.Y - 46.f, 124.f, 22.f);
            g.FillRectangle(&brBg, dr);
            g.DrawString(dmsg, -1, g_fontSB, dr, &sf, pulse ? &brDownTxt : &brTxt);
        }
    }
}

static void DrawCustomCrosshairAndHitMarker(Graphics& g, int w, int h) {
    float cx = w * 0.5f, cy = h * 0.5f;
    if (C.crosshairOn) {
        float sz = std::max(4.f, std::min(24.f, C.crosshairSize));
        float gp = std::max(0.f, std::min(14.f, C.crosshairGap));
        float th = std::max(1.f, std::min(4.f, C.crosshairThick));
        Pen penOut(Color(210, 0, 0, 0), th + 2.f);
        Pen penCh(RgbColor(C.colCrosshair, 255), th);
        SolidBrush brOut(Color(210, 0, 0, 0));
        SolidBrush brCh(RgbColor(C.colCrosshair, 255));
        if (C.crosshairStyle == 0 || C.crosshairStyle == 2) {
            g.DrawLine(&penOut, cx - gp - sz, cy, cx - gp, cy);
            g.DrawLine(&penOut, cx + gp, cy, cx + gp + sz, cy);
            g.DrawLine(&penOut, cx, cy - gp - sz, cx, cy - gp);
            g.DrawLine(&penOut, cx, cy + gp, cx, cy + gp + sz);
            g.DrawLine(&penCh,  cx - gp - sz, cy, cx - gp, cy);
            g.DrawLine(&penCh,  cx + gp, cy, cx + gp + sz, cy);
            g.DrawLine(&penCh,  cx, cy - gp - sz, cx, cy - gp);
            g.DrawLine(&penCh,  cx, cy + gp, cx, cy + gp + sz);
        }
        if (C.crosshairStyle == 1 || C.crosshairStyle == 2) {
            float dr = th + 1.5f;
            g.FillEllipse(&brOut, cx - dr - 1.f, cy - dr - 1.f, (dr + 1.f) * 2.f, (dr + 1.f) * 2.f);
            g.FillEllipse(&brCh,  cx - dr, cy - dr, dr * 2.f, dr * 2.f);
        }
    }
    if (C.hitMarkerOn && GetTickCount() < g_hitMarkerUntil) {
        bool isHead = (g_hitMarkerHead != 0);
        Color hc = isHead ? Color(255, 255, 58, 72) : Color(255, 255, 255, 255);
        Pen penO(Color(200, 0, 0, 0), isHead ? 4.2f : 3.4f);
        Pen penH(hc, isHead ? 2.4f : 1.8f);
        float d1 = 5.5f, d2 = isHead ? 15.f : 12.f;
        g.DrawLine(&penO, cx - d2, cy - d2, cx - d1, cy - d1);
        g.DrawLine(&penO, cx + d1, cy - d1, cx + d2, cy - d2);
        g.DrawLine(&penO, cx - d2, cy + d2, cx - d1, cy + d1);
        g.DrawLine(&penO, cx + d1, cy + d1, cx + d2, cy + d2);
        g.DrawLine(&penH, cx - d2, cy - d2, cx - d1, cy - d1);
        g.DrawLine(&penH, cx + d1, cy - d1, cx + d2, cy - d2);
        g.DrawLine(&penH, cx - d2, cy + d2, cx - d1, cy + d1);
        g.DrawLine(&penH, cx + d1, cy + d1, cx + d2, cy + d2);
        if (isHead) {
            TextOutlined(g, L"HEADSHOT", RectF(cx - 60.f, cy + 18.f, 120.f, 20.f), hc, g_fontSB, true);
        }
    }
}

static Color RgbColor(int rgb, BYTE a) {
    return Color(a, (BYTE)((rgb >> 16) & 0xFF), (BYTE)((rgb >> 8) & 0xFF), (BYTE)(rgb & 0xFF));
}
static void RgbToHsv(int rgb, float& h, float& s, float& v) {
    float r = ((rgb >> 16) & 0xFF) / 255.f;
    float g = ((rgb >> 8) & 0xFF) / 255.f;
    float b = (rgb & 0xFF) / 255.f;
    float mx = std::max(r, std::max(g, b));
    float mn = std::min(r, std::min(g, b));
    float d = mx - mn;
    v = mx;
    s = (mx > 1e-5f) ? (d / mx) : 0.f;
    if (d < 1e-5f) { h = 0.f; return; }
    if (mx == r)      h = 60.f * fmodf((g - b) / d + 6.f, 6.f);
    else if (mx == g) h = 60.f * ((b - r) / d + 2.f);
    else              h = 60.f * ((r - g) / d + 4.f);
    if (h < 0.f) h += 360.f;
    if (h >= 360.f) h -= 360.f;
}
static int HsvToRgb(float h, float s, float v) {
    h = fmodf(h, 360.f); if (h < 0.f) h += 360.f;
    s = std::max(0.f, std::min(1.f, s));
    v = std::max(0.f, std::min(1.f, v));
    float c = v * s;
    float x = c * (1.f - fabsf(fmodf(h / 60.f, 2.f) - 1.f));
    float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 60.f)       { r = c; g = x; b = 0; }
    else if (h < 120.f) { r = x; g = c; b = 0; }
    else if (h < 180.f) { r = 0; g = c; b = x; }
    else if (h < 240.f) { r = 0; g = x; b = c; }
    else if (h < 300.f) { r = x; g = 0; b = c; }
    else                { r = c; g = 0; b = x; }
    int ri = std::max(0, std::min(255, (int)roundf((r + m) * 255.f)));
    int gi = std::max(0, std::min(255, (int)roundf((g + m) * 255.f)));
    int bi = std::max(0, std::min(255, (int)roundf((b + m) * 255.f)));
    return (ri << 16) | (gi << 8) | bi;
}
static void EnsureColorPickerBitmaps(float hue) {
    if (!g_colorHueBmp) {
        g_colorHueBmp = new Bitmap(180, 1, PixelFormat32bppARGB);
        for (int i = 0; i < 180; ++i) {
            int rgb = HsvToRgb((float)i * 2.f, 1.f, 1.f);
            g_colorHueBmp->SetPixel(i, 0, RgbColor(rgb, 255));
        }
    }
    if (!g_colorSvBmp) {
        g_colorSvBmp = new Bitmap(124, 86, PixelFormat32bppARGB);
        g_colorSvHue = -999.f;
    }
    if (fabsf(hue - g_colorSvHue) > 0.25f) {
        g_colorSvHue = hue;
        BitmapData bd{};
        Rect rc(0, 0, 124, 86);
        if (g_colorSvBmp->LockBits(&rc, ImageLockModeWrite, PixelFormat32bppARGB, &bd) == Ok) {
            for (int yy = 0; yy < 86; ++yy) {
                float vv = 1.f - (float)yy / 85.f;
                UINT* row = (UINT*)((BYTE*)bd.Scan0 + yy * bd.Stride);
                for (int xx = 0; xx < 124; ++xx) {
                    float ss = (float)xx / 123.f;
                    int rgb = HsvToRgb(hue, ss, vv);
                    row[xx] = 0xFF000000u | (UINT)rgb;
                }
            }
            g_colorSvBmp->UnlockBits(&bd);
        }
    }
}

// rays start right from the bottom center of the Dynamic Island and fan out to targets
static void DrawRays(Graphics& g, int w, int h, float scale, float vscale) {
    (void)h;
    if (!C.esp || !C.espRays) return;
    float ox = w * 0.5f;
    float oy = C.espIsland ? (14.f + 44.f) : 10.f;
    std::vector<Target> snap; { TargGuard tg; snap = g_targets; }
    if (snap.empty()) return;
    Pen pen(RgbColor(C.colEspRays, 220), 1.7f);
    SolidBrush tip(RgbColor(C.colEspRays, 255));
    for (auto& t : snap) {
        if (!t.onOk || t.dist > 300.f) continue;
        float tx = t.sh.x * scale, ty = t.sh.y * vscale;
        if (tx < -40.f || tx > (float)w + 40.f) continue;
        g.DrawLine(&pen, (REAL)ox, (REAL)oy, (REAL)tx, (REAL)ty);
        g.FillEllipse(&tip, (REAL)(tx - 2.5f), (REAL)(ty - 2.5f), (REAL)5, (REAL)5);
    }
}

static void DrawESP(Graphics& g, const RECT& client) {
    if (!C.esp) return;
    std::vector<Target> snap; { TargGuard tg; snap = g_targets; }
    if (snap.empty()) return;

    g.SetSmoothingMode(SmoothingModeHighSpeed);
    float scale = (float)(client.right - client.left) / (float)G.pixW;
    float vscale = (float)(client.bottom - client.top) / (float)G.pixH;

    static float s_zombieW = 0.f;
    if (s_zombieW <= 1.f) {
        RectF mb{}; g.MeasureString(L"ZOMBIE", -1, g_fontSB, PointF(0, 0), &mb);
        s_zombieW = mb.Width + 12.f;
    }

    Pen penBack(Color(150, 0, 0, 0), 3.2f);
    Pen penBack3D(Color(135, 0, 0, 0), 2.8f);
    Pen penBox2D(RgbColor(C.colEspBox2D, 240), 1.8f);
    Pen penBox3D(RgbColor(C.colEspBox3D, 240), 1.6f);
    Pen penVis(RgbColor(C.colEspVis, 245), 1.8f);
    Pen penHidden(RgbColor(C.colEspHid, 235), 1.8f);
    SolidBrush brHead(RgbColor(C.colEspHead, 250));
    SolidBrush brBg(Color(200, 8, 10, 14));
    SolidBrush brHpBar(RgbColor(C.colEspHpBar, 255));
    SolidBrush brNameCol(RgbColor(C.colEspName, 255));
    SolidBrush brDistCol(RgbColor(C.colEspDist, 255));
    SolidBrush brHpTextCol(RgbColor(C.colEspHpText, 255));
    SolidBrush brShadow(Color(210, 0, 0, 0));
    StringFormat sf;
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingNone);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);

    auto DrawLabel = [&](const wchar_t* s, float cx, float topY, float minW, Brush* textBr) {
        size_t len = wcslen(s);
        float pw = std::max(minW, (float)len * 9.5f + 14.f);
        RectF r(cx - pw * 0.5f, topY, pw, 20.f);
        g.FillRectangle(&brBg, r.X, topY, pw, 19.f);
        RectF rs(r.X + 1.f, r.Y + 1.f, r.Width, r.Height);
        g.DrawString(s, (INT)len, g_fontSB, rs, &sf, &brShadow);
        g.DrawString(s, (INT)len, g_fontSB, r, &sf, textBr);
    };

    static const float kSign[8][3] = {
        {-1.f,-1.f,-1.f}, {+1.f,-1.f,-1.f}, {+1.f,-1.f,+1.f}, {-1.f,-1.f,+1.f},
        {-1.f,+1.f,-1.f}, {+1.f,+1.f,-1.f}, {+1.f,+1.f,+1.f}, {-1.f,+1.f,+1.f}
    };
    static const int kEdge[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };

    for (auto& t : snap) {
        if (!t.onOk) continue;
        if (t.dist > 300.f) continue;
        RectF box{};
        float hx = t.sh.x * scale, hy = t.sh.y * vscale;
        if (t.hasExactBox) {
            float x1 = t.bx1 * scale, y1 = t.by1 * vscale;
            float x2 = t.bx2 * scale, y2 = t.by2 * vscale;
            float bw = x2 - x1, bh = y2 - y1;
            if (bh < 3.f || bh > 4500.f || bw < 2.f || bw > 4500.f) continue;
            box = RectF(x1, y1, bw, bh);
            if (C.espHead) {
                V3 shHead{};
                if (WorldToScreen(t.headPos, &shHead)) {
                    hx = shHead.x * scale; hy = shHead.y * vscale;
                } else {
                    hx = x1 + bw * 0.5f; hy = y1 + bh * 0.14f;
                }
            }
        } else {
            float fy = t.sf.y * vscale;
            if (hx < -50.f || hx > (float)G.pixW + 50.f || hy < -50.f || hy > (float)G.pixH + 50.f) continue;
            float hgt = fabsf(fy - hy);
            if (hgt < 4 || hgt > 4200) continue;
            float wid = hgt * 0.36f;
            box = RectF(hx - wid * 0.5f, hy, wid, hgt);
        }
        float ratio = t.hp / (t.maxHp > 0.01f ? t.maxHp : 1.f);
        Pen* box2DPen = C.espVisColor ? (t.visible ? &penVis : &penHidden) : &penBox2D;
        Pen* box3DPen = C.espVisColor ? (t.visible ? &penVis : &penHidden) : &penBox3D;
        if (C.espBox) {
            g.DrawRectangle(&penBack, box.X, box.Y, box.Width, box.Height);
            g.DrawRectangle(box2DPen, box.X, box.Y, box.Width, box.Height);
        }
        bool drew3D = false;
        float b3MinX = 1e9f, b3MaxX = -1e9f, b3MinY = 1e9f, b3MaxY = -1e9f;
        if (C.espBox3D && t.hasBox3D) {
            PointF pts[8];
            bool allOk = true;
            float swMax = (float)(client.right - client.left) + 320.f;
            float shMax = (float)(client.bottom - client.top) + 320.f;
            for (int c = 0; c < 8; ++c) {
                V3 wp{
                    t.boxCenter.x + kSign[c][0] * t.boxExtents.x,
                    t.boxCenter.y + kSign[c][1] * t.boxExtents.y,
                    t.boxCenter.z + kSign[c][2] * t.boxExtents.z
                };
                V3 sc{};
                if (!WorldToScreen(wp, &sc)) { allOk = false; break; }
                float px = sc.x * scale, py = sc.y * vscale;
                if (px < -320.f || px > swMax || py < -320.f || py > shMax) { allOk = false; break; }
                pts[c] = PointF(px, py);
                b3MinX = std::min(b3MinX, px); b3MaxX = std::max(b3MaxX, px);
                b3MinY = std::min(b3MinY, py); b3MaxY = std::max(b3MaxY, py);
            }
            if (allOk) {
                for (int e = 0; e < 12; ++e) {
                    const PointF& a = pts[kEdge[e][0]];
                    const PointF& b = pts[kEdge[e][1]];
                    g.DrawLine(&penBack3D, a, b);
                    g.DrawLine(box3DPen, a, b);
                }
                drew3D = true;
            }
        }
        float mid = drew3D ? ((b3MinX + b3MaxX) * 0.5f) : (box.X + box.Width * 0.5f);
        float topEdge = drew3D ? b3MinY : box.Y;
        float botEdge = drew3D ? b3MaxY : (box.Y + box.Height);
        float refW = drew3D ? std::max(28.f, b3MaxX - b3MinX) : box.Width;
        float underY = botEdge + 3.f;
        if (C.espHp) {
            float cl = ratio > 1.f ? 1.f : (ratio < 0.f ? 0.f : ratio);
            if (C.espBox3D) {
                // 3D mode: sleek horizontal health bar centered neatly beneath the 3D box (no stray vertical stick)
                float hw = std::max(32.f, std::min(80.f, refW));
                float hxBar = mid - hw * 0.5f;
                float hyBar = underY;
                g.FillRectangle(&brBg, hxBar - 1.f, hyBar - 1.f, hw + 2.f, 7.f);
                g.FillRectangle(&brHpBar, hxBar, hyBar, hw * cl, 5.f);
                underY += 9.f;
            } else {
                // 2D / no-box mode: original vertical health bar along left edge
                g.FillRectangle(&brBg, box.X - 7.f, box.Y, 4.f, box.Height);
                g.FillRectangle(&brHpBar, box.X - 7.f, box.Y + box.Height * (1.f - cl), 4.f, box.Height * cl);
            }
        }
        if (C.espHead) {
            g.FillEllipse(&brHead, (REAL)(hx - 3.f), (REAL)(hy - 3.f), (REAL)6, (REAL)6);
        }
        if (C.espName) {
            const wchar_t* label = EnemyKindLabel(t.kind);
            DrawLabel(label, mid, topEdge - 23.f, std::max(s_zombieW, refW + 12.f), &brNameCol);
        }
        if (C.espDist) {
            wchar_t dbuf[32]; swprintf(dbuf, 32, L"%.0fm", t.dist);
            DrawLabel(dbuf, mid, underY, refW + 14.f, &brDistCol);
            underY += 20.f;
        }
        if (C.espHpText) {
            wchar_t hbuf[32]; swprintf(hbuf, 32, L"HP %.0f", t.hp);
            DrawLabel(hbuf, mid, underY, refW + 14.f, &brHpTextCol);
        }
    }
}

static void DrawWorldESP(Graphics& g, const RECT& client) {
    if (!C.wesp) return;
    WorldSnapshot snap;
    if (!CopyWorldSnapshot(&snap) || snap.items.empty()) return;

    g.SetSmoothingMode(SmoothingModeHighSpeed);
    float scale = (float)(client.right - client.left) / (float)G.pixW;
    float vscale = (float)(client.bottom - client.top) / (float)G.pixH;
    float swMax = (float)(client.right - client.left) + 80.f;
    float shMax = (float)(client.bottom - client.top) + 80.f;
    float maxDist = std::max(20.f, std::min(300.f, C.wespMaxDist));

    // Pre-allocate all GDI+ objects ONCE outside the loop (zero per-entity allocation!)
    static const int kWorldRgb[WC_COUNT] = {
        0xFFD84A, // Mystery Box (Gold)
        0xFF8C32, // Power Switch (Orange)
        0x38BDF8, // Perk Machine (Cyan)
        0xC68BFF, // Upgrade Station (Purple)
        0x48FF8A, // Ground PowerUp (Green)
        0xFF66B2, // Quest / Boss (Pink)
        0xB8C8E0, // Wall Buy (Silver)
        0x38F2C8  // Vending Machine (Teal)
    };
    SolidBrush brCat[WC_COUNT] = {
        SolidBrush(RgbColor(kWorldRgb[0], 255)),
        SolidBrush(RgbColor(kWorldRgb[1], 255)),
        SolidBrush(RgbColor(kWorldRgb[2], 255)),
        SolidBrush(RgbColor(kWorldRgb[3], 255)),
        SolidBrush(RgbColor(kWorldRgb[4], 255)),
        SolidBrush(RgbColor(kWorldRgb[5], 255)),
        SolidBrush(RgbColor(kWorldRgb[6], 255)),
        SolidBrush(RgbColor(kWorldRgb[7], 255))
    };
    Pen penCat[WC_COUNT] = {
        Pen(RgbColor(kWorldRgb[0], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[1], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[2], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[3], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[4], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[5], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[6], 235), 1.8f),
        Pen(RgbColor(kWorldRgb[7], 235), 1.8f)
    };
    SolidBrush brBg(Color(195, 8, 10, 16));
    SolidBrush brShadow(Color(215, 0, 0, 0));
    Pen penBack(Color(165, 0, 0, 0), 3.0f);
    StringFormat sf;
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingNone);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);

    for (const auto& it : snap.items) {
        if (!it.active) continue;
        int ci = (int)it.cat;
        if (ci < 0 || ci >= WC_COUNT) continue;
        if (!WorldCatEnabled(ci)) continue;
        float dist = V3Len(V3Sub(it.pos, g_camPos));
        if (dist > maxDist) continue;
        V3 sc{};
        if (!WorldToScreen(it.pos, &sc)) continue;
        float px = sc.x * scale;
        float py = sc.y * vscale;
        if (px < -80.f || px > swMax || py < -80.f || py > shMax) continue;

        // Diamond marker at world position
        PointF dia[4] = {
            PointF(px, py - 5.5f), PointF(px + 5.5f, py),
            PointF(px, py + 5.5f), PointF(px - 5.5f, py)
        };
        g.DrawPolygon(&penBack, dia, 4);
        g.FillPolygon(&brCat[ci], dia, 4);
        g.DrawPolygon(&penCat[ci], dia, 4);

        wchar_t lb[128];
        if (it.cat == WC_POWERUP && it.subKind >= 0 && it.subKind <= 6) {
            if (C.wespDist) swprintf(lb, 128, L"%ls [%.0fm]", BuffKindLabel(it.subKind), dist);
            else            swprintf(lb, 128, L"%ls", BuffKindLabel(it.subKind));
        } else if (!it.name.empty()) {
            std::wstring wn = Widen(it.name);
            if (C.wespDist) swprintf(lb, 128, L"[%ls] %ls %.0fm", WorldCatLabel(ci), wn.c_str(), dist);
            else            swprintf(lb, 128, L"[%ls] %ls", WorldCatLabel(ci), wn.c_str());
        } else {
            if (C.wespDist) swprintf(lb, 128, L"%ls %.0fm", WorldCatLabel(ci), dist);
            else            swprintf(lb, 128, L"%ls", WorldCatLabel(ci));
        }
        size_t len = wcslen(lb);
        float pw = std::max(54.f, (float)len * 8.6f + 14.f);
        RectF r(px - pw * 0.5f, py - 27.f, pw, 20.f);
        g.FillRectangle(&brBg, r.X, r.Y, pw, 19.f);
        RectF rs(r.X + 1.f, r.Y + 1.f, r.Width, r.Height);
        g.DrawString(lb, (INT)len, g_fontS, rs, &sf, &brShadow);
        g.DrawString(lb, (INT)len, g_fontS, r, &sf, &brCat[ci]);
    }
}

static void DrawMenu(Graphics& g, int w, int h) {
    g_rows.clear();
    float mw = std::min(1040.f, (float)w - 60.f);
    float mh = std::min(900.f, (float)h - 60.f);
    if (g_menuX < 0.f || g_menuY < 0.f) {
        g_menuX = (w - mw) * 0.5f;
        g_menuY = (h - mh) * 0.5f;
    }
    if (g_menuDragging && g_mdown) {
        g_menuX = (float)g_mx - g_menuDragOffX;
        g_menuY = (float)g_my - g_menuDragOffY;
    } else if (!g_mdown) {
        g_menuDragging = false;
    }
    g_menuX = std::max(8.f, std::min((float)w - mw - 8.f, g_menuX));
    g_menuY = std::max(8.f, std::min((float)h - mh - 8.f, g_menuY));
    float x = g_menuX, y = g_menuY;

    // shadow & frame
    FillRound(g, RectF(x - 8, y - 8, mw + 16, mh + 16), 18, Color(110, 0, 0, 0));
    FillRound(g, RectF(x, y, mw, mh), 12, Panel(248));
    StrokeRound(g, RectF(x + 0.5f, y + 0.5f, mw - 1, mh - 1), 12, Color(160, 152, 130, 255), 1.5f);

    // Draggable top header (entire header is draggable EXCEPT the language pill)
    float hh = 62.f;
    LinearGradientBrush grad(PointF(x, y), PointF(x + mw, y), Accent(110), Color(20, 139, 108, 255));
    {
        GraphicsPath p; float d = 24;
        p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + mw - d, y, d, d, 270, 90);
        p.AddLine(x + mw, y + hh, x, y + hh); p.CloseFigure();
        g.FillPath(&grad, &p);
    }
    FillRound(g, RectF(x + 1, y + hh - 1, mw - 2, 1), 0.5f, Color(90, 255, 255, 255));
    Text(g, L"MORTUUS MOD", RectF(x + 22, y + 6, 260, 50), TextC(), g_fontB);

    // Top segmented language pill: [ 简 | 繁 | EN ] (NOT draggable)
    float lw = 156.f, lh = 36.f;
    float lx = x + mw - 420.f, ly = y + (hh - lh) * 0.5f;
    {
        FillRound(g, RectF(lx, ly, lw, lh), 11.f, Color(255, 26, 29, 42));
        StrokeRound(g, RectF(lx + 0.5f, ly + 0.5f, lw - 1.f, lh - 1.f), 11.f, Color(115, 165, 170, 215), 1.f);
        static const wchar_t* kLangs[3] = { L"简", L"繁", L"EN" };
        float pad = 3.f;
        float swSeg = (lw - pad * 2.f) / 3.f;
        for (int i = 0; i < 3; ++i) {
            float sxSeg = lx + pad + i * swSeg;
            float sySeg = ly + pad;
            float shSeg = lh - pad * 2.f;
            bool act = (C.uiLang == i);
            bool hov = MouseIn(sxSeg, sySeg, swSeg, shSeg);
            if (act) {
                FillRound(g, RectF(sxSeg, sySeg, swSeg, shSeg), 8.f, Color(255, 244, 245, 252));
            } else if (hov) {
                FillRound(g, RectF(sxSeg, sySeg, swSeg, shSeg), 8.f, Color(90, 150, 156, 200));
            }
            Text(g, kLangs[i], RectF(sxSeg, sySeg, swSeg, shSeg),
                 act ? Color(255, 22, 24, 36) : (hov ? TextC() : Color(255, 176, 182, 208)),
                 act ? g_fontSB : g_fontS, true);
            if (Clicked(sxSeg, sySeg, swSeg, shSeg)) {
                C.uiLang = i;
                L("ui: lang -> %d", C.uiLang);
            }
        }
    }

    wchar_t vbuf[64]; swprintf(vbuf, 64, T(L"v3.7.1  |  目标 %d", L"v3.7.1  |  目標 %d", L"v3.7.1  |  Targets %d"), (int)g_targets.size());
    Text(g, vbuf, RectF(x + mw - 256, y + 6, 232, 50), TextC(), g_fontSB, false, true);

    // Header drag trigger (exclude language pill rect)
    {
        bool clickInLang = (g_clickX >= lx - 2.f && g_clickX <= lx + lw + 2.f && g_clickY >= ly - 2.f && g_clickY <= ly + lh + 2.f);
        if (!clickInLang && g_clickLatch && g_clickX >= x && g_clickX <= x + mw && g_clickY >= y && g_clickY <= y + hh) {
            g_clickLatch = false;
            g_menuDragging = true;
            g_menuDragOffX = (float)g_clickX - g_menuX;
            g_menuDragOffY = (float)g_clickY - g_menuY;
        }
    }

    // ---- 2-Level Navigation (7 Left Primary Categories + Top Horizontal Sub-Tabs) ----
    struct SubTabDef { const wchar_t* sc; const wchar_t* tc; const wchar_t* en; int pageId; };
    struct MainCatDef { const wchar_t* sc; const wchar_t* tc; const wchar_t* en; int subCount; SubTabDef subs[4]; };
    static const MainCatDef kNav[7] = {
        { L"透视战斗", L"透視戰鬥", L"Combat", 4, {
            { L"ESP 透视", L"ESP 透視", L"ESP", 0 },
            { L"自瞄",     L"自瞄",     L"Aimbot", 1 },
            { L"子弹追踪", L"子彈追蹤", L"Bullet Track", 2 },
            { L"雷达与HUD", L"雷達與HUD", L"Radar & HUD", 19 }
        }},
        { L"武器装备", L"武器裝備", L"Loadout", 4, {
            { L"武器调校", L"武器調校", L"Weapon", 3 },
            { L"强化卡牌", L"強化卡牌", L"Cards", 7 },
            { L"枪械库",   L"槍械庫",   L"Guns", 8 },
            { L"主动 Buff", L"主動 Buff", L"Power-Ups", 15 }
        }},
        { L"敌人波次", L"敵人波次", L"Enemies", 3, {
            { L"敌人属性",   L"敵人屬性",   L"Enemy", 4 },
            { L"波次与回血", L"波次與回血", L"Waves", 5 },
            { L"敌人召唤",   L"敵人召喚",   L"Summon", 12 },
            { L"", L"", L"", -1 }
        }},
        { L"玩家状态", L"玩家狀態", L"Player", 3, {
            { L"状态与行动", L"狀態與行動", L"Player", 6 },
            { L"移动与循环", L"移動與循環", L"Move & Loop", 10 },
            { L"机动强化",   L"機動強化",   L"Parkour", 16 },
            { L"", L"", L"", -1 }
        }},
        { L"世界环境", L"世界環境", L"World", 3, {
            { L"世界透视",   L"世界透視",   L"World ESP", 17 },
            { L"传送与彩蛋", L"傳送與彩蛋", L"TP & Quests", 18 },
            { L"环境与镜头", L"環境與鏡頭", L"Env & Cam", 20 },
            { L"", L"", L"", -1 }
        }},
        { L"联机功能", L"連線功能", L"Co-op", 2, {
            { L"玩家", L"玩家", L"Players", 13 },
            { L"整活", L"整活", L"Fun & Anti", 14 },
            { L"", L"", L"", -1 },
            { L"", L"", L"", -1 }
        }},
        { L"配置颜色", L"設定顏色", L"Config", 2, {
            { L"配置管理", L"設定管理", L"Config", 9 },
            { L"ESP 颜色", L"ESP 顏色", L"ESP Colors", 11 },
            { L"", L"", L"", -1 },
            { L"", L"", L"", -1 }
        }}
    };
    if (g_mainCat < 0 || g_mainCat >= 7) g_mainCat = 0;
    if (g_catSub[g_mainCat] < 0 || g_catSub[g_mainCat] >= kNav[g_mainCat].subCount) g_catSub[g_mainCat] = 0;
    g_tab = kNav[g_mainCat].subs[g_catSub[g_mainCat]].pageId;

    // Left Primary Sidebar
    float sx = x, sy = y + hh, sw = 158.f, sh = mh - hh;
    SolidBrush sb(Color(255, 12, 13, 20));
    g.FillRectangle(&sb, (REAL)(sx + 1), (REAL)sy, (REAL)(sw - 1), (REAL)(sh - 12));
    FillRound(g, RectF(sx + 1, sy, sw - 1, sh - 1), 12, Color(255, 12, 13, 20));
    g.FillRectangle(&sb, (REAL)(sx + sw - 12), (REAL)sy, (REAL)12, (REAL)sh);
    SolidBrush div(Color(70, 255, 255, 255));
    g.FillRectangle(&div, (REAL)(sx + sw), (REAL)sy, (REAL)1, (REAL)sh);

    for (int i = 0; i < 7; ++i) {
        float iy = sy + 18.f + i * 52.f;
        bool act = (g_mainCat == i);
        bool hover = MouseIn(sx + 10.f, iy, sw - 20.f, 44.f);
        if (act) {
            FillRound(g, RectF(sx + 10.f, iy, sw - 20.f, 44.f), 8.f, Color(255, 42, 40, 76));
            FillRound(g, RectF(sx + sw - 4.f, iy + 6.f, 3.5f, 32.f), 1.5f, ValueC());
        } else if (hover) {
            FillRound(g, RectF(sx + 10.f, iy, sw - 20.f, 44.f), 8.f, Color(255, 28, 31, 44));
        }
        Text(g, T(kNav[i].sc, kNav[i].tc, kNav[i].en), RectF(sx + 14.f, iy, sw - 28.f, 44.f),
             act ? ValueC() : (hover ? TextC() : DimC()), act ? g_fontSB : g_font, true);
        if (Clicked(sx + 10.f, iy, sw - 20.f, 44.f)) {
            g_mainCat = i;
            g_tab = kNav[g_mainCat].subs[g_catSub[g_mainCat]].pageId;
            g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindFreecamKey = false; g_bindTimeKey = false; g_colorDragMode = 0;
            CancelNumericEdit();
        }
    }
    FillRound(g, RectF(sx + 14, sy + sh - 166, sw - 28, 1), 0.5f, Color(70, 255, 255, 255));
    Text(g, T(L"INSERT 开关", L"INSERT 開關", L"INS  Menu"),     RectF(sx + 14, sy + sh - 156, sw - 20, 22), Color(255, 235, 238, 255), g_fontS);
    Text(g, T(L"END    卸载", L"END    卸載", L"END  Unload"),   RectF(sx + 14, sy + sh - 132, sw - 20, 22), Color(255, 235, 238, 255), g_fontS);
    Text(g, T(L"TAB    换页", L"TAB    換頁", L"TAB  Next"),     RectF(sx + 14, sy + sh - 108, sw - 20, 22), Color(255, 214, 218, 240), g_fontS);
    Text(g, T(L"↑ ↓    选择", L"↑ ↓    選擇", L"↑ ↓  Select"),   RectF(sx + 14, sy + sh - 84,  sw - 20, 22), Color(255, 214, 218, 240), g_fontS);
    Text(g, T(L"← →    调值", L"← →    調值", L"← →  Adjust"),   RectF(sx + 14, sy + sh - 60,  sw - 20, 22), Color(255, 214, 218, 240), g_fontS);
    Text(g, T(L"SPACE  确认", L"SPACE  確認", L"SPC  Confirm"),  RectF(sx + 14, sy + sh - 36,  sw - 20, 22), Color(255, 214, 218, 240), g_fontS);

    // Top Horizontal Sub-Tab Bar (Image 1 style with crisp bottom underline)
    float subX = x + sw + 1.f, subY = sy, subW = mw - sw - 2.f, subH = 46.f;
    SolidBrush subBg(Color(255, 16, 18, 27));
    g.FillRectangle(&subBg, (REAL)subX, (REAL)subY, (REAL)subW, (REAL)subH);
    FillRound(g, RectF(subX, subY + subH - 1.f, subW, 1.f), 0.5f, Color(65, 255, 255, 255));
    {
        const auto& cat = kNav[g_mainCat];
        float curX = subX + 24.f;
        for (int s = 0; s < cat.subCount; ++s) {
            const wchar_t* slb = T(cat.subs[s].sc, cat.subs[s].tc, cat.subs[s].en);
            float tw = 128.f;
            bool act = (g_catSub[g_mainCat] == s);
            bool hov = MouseIn(curX, subY, tw, subH);
            Text(g, slb, RectF(curX, subY, tw, subH - 2.f), act ? TextC() : (hov ? DimC() : Color(255, 145, 152, 180)), act ? g_fontSB : g_font, true);
            if (act) {
                FillRound(g, RectF(curX + 10.f, subY + subH - 3.5f, tw - 20.f, 3.f), 1.5f, Color(255, 242, 244, 255));
            } else if (hov) {
                FillRound(g, RectF(curX + 18.f, subY + subH - 2.5f, tw - 36.f, 2.f), 1.f, Color(110, 180, 188, 220));
            }
            if (Clicked(curX, subY, tw, subH)) {
                g_catSub[g_mainCat] = s;
                g_tab = cat.subs[s].pageId;
                g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindFreecamKey = false; g_bindTimeKey = false; g_colorDragMode = 0;
                CancelNumericEdit();
            }
            curX += tw + 14.f;
        }
    }

    // content: starts right below the top sub-tab bar
    float contentTop = sy + subH + 16.f;
    float cx = x + sw + 28.f, cy = contentTop;
    const float colW = 500.f;
    const float rowT = 42.f, rowS = 52.f, rowB = 42.f;
    auto Sec = [&](const wchar_t* t) {
        FillRound(g, RectF(cx, cy + 12, colW, 1), 0.5f, Color(85, 180, 160, 255));
        Text(g, t, RectF(cx, cy, colW, 24), SecC(), g_fontSB);
        cy += 28.f;
    };
    auto Tog = [&](const wchar_t* t, bool* v) { Toggle(g, cx, cy, colW, t, v); cy += rowT; };
    auto Sld = [&](const wchar_t* t, float* v, float lo, float hi, const wchar_t* f) {
        Slider(g, cx, cy, colW, t, v, lo, hi, f); cy += rowS;
    };
    auto Btn = [&](const wchar_t* t, bool* fire) { Button(g, cx, cy, colW, t, fire); cy += rowB; };

    auto SldR = [&](const wchar_t* t, float* v, float lo, float hi, const wchar_t* f, float rst = 1.f) {
        SliderReset(g, cx, cy, colW, t, v, lo, hi, f, rst); cy += rowS;
    };
    auto NumRE = [&](const wchar_t* t, float* v, float editLo, float editHi, float rst = 1.f, const wchar_t* pfx = L"x") {
        NumericInputReset(g, cx, cy, colW, t, v, editLo, editHi, rst, pfx); cy += rowS;
    };
    auto SldH = [&](const wchar_t* t, float* v, float lo, float hi, const wchar_t* f, const wchar_t* tip) {
        SliderHelp(g, cx, cy, colW, t, v, lo, hi, f, tip); cy += rowS;
    };
    auto DrawLockTab = [&](bool isAim) {
        bool* pOn = isAim ? &C.aim : &C.bt;
        bool* p360 = isAim ? &C.aim360 : &C.bt360;
        bool* pVis = isAim ? &C.aimVisOnly : &C.btVisOnly;
        bool* pFovDraw = isAim ? &C.aimDrawFov : &C.btDrawFov;
        bool* pLineDraw = isAim ? &C.aimDrawLine : &C.btDrawLine;
        float* pFov = isAim ? &C.aimFov : &C.btFov;
        int* pPri = isAim ? &C.aimPriority : &C.btPriority;
        int* pPart = isAim ? &C.aimPart : &C.btPart;
        int* pMode = isAim ? &C.aimTriggerMode : &C.btTriggerMode;
        int* pKey = isAim ? &C.aimKey : &C.btKey;
        bool* pBind = isAim ? &g_bindAimKey : &g_bindBtKey;

        Sec(isAim ? T(L"自瞄", L"自瞄", L"Aimbot") : T(L"子弹追踪", L"子彈追蹤", L"Bullet Track"));
        Tog(isAim ? T(L"开启自瞄", L"開啟自瞄", L"Enable Aimbot")
                  : T(L"开启子弹追踪 (静默弹道)", L"開啟子彈追蹤 (靜默彈道)", L"Enable Bullet Track (Silent)"), pOn);
        Tog(isAim ? T(L"360° 全向自瞄 (含身后目标)", L"360° 全向自瞄 (含身後目標)", L"360° Omnidirectional Aimbot")
                  : T(L"360° 全向子追 (含身后目标)", L"360° 全向子追 (含身後目標)", L"360° Omnidirectional Bullet Track"), p360);
        Tog(T(L"漏打 (仅在视野/无掩体时启用)", L"漏打 (僅在視野/無掩體時啟用)", L"Visible Only (Line-of-Sight)"), pVis);
        if (isAim) Tog(T(L"自动扳机 (无掩体且在范围内开火)", L"自動扳機 (無掩體且在範圍內開火)", L"Auto Trigger (Fire When Locked)"), &C.aimTrigger);
        Tog(T(L"显示范围圈", L"顯示範圍圈", L"Draw FOV Circle"), pFovDraw);
        Tog(isAim ? T(L"自瞄准线 (中心射线指向目标)", L"自瞄準線 (中心射線指向目標)", L"Aim Snapline (Center to Target)")
                  : T(L"子追准线 (中心射线指向目标)", L"子追準線 (中心射線指向目標)", L"Track Snapline (Center to Target)"), pLineDraw);
        Sld(T(L"范围圈大小", L"範圍圈大小", L"FOV Radius"), pFov, 20.f, 1500.f, L"%.0f px");
        if (isAim) {
            SldH(T(L"自瞄强度", L"自瞄強度", L"Aim Strength"), &C.aimStrength, 0.f, 10.f, L"%.1f",
                 T(L"自瞄强度：数字越大自瞄强度越大，10.0 时始终保持在指定部位",
                   L"自瞄強度：數值越大自瞄強度越大，10.0 時始終鎖定在指定部位",
                   L"Aim Strength: higher = stronger lock; 10.0 snaps directly to target."));
        } else {
            SldH(T(L"子追概率", L"子追機率", L"Track Chance"), &C.btChancePct, 0.f, 100.f, L"%.0f%%",
                 T(L"子追概率 (0–100)：数字越大触发子弹追踪的概率越大，100% 时每发必中指定部位",
                   L"子追機率 (0–100)：數值越大觸發子彈追蹤的機率越大，100% 時每發必中指定部位",
                   L"Track Chance (0-100%): probability each shot redirects silently to target."));
        }

        Sec(T(L"目标判断与部位", L"目標判斷與部位", L"Target Priority & Hitbox"));
        const wchar_t* pris[2] = {
            T(L"准星最近 (屏幕中心)", L"準星最近 (螢幕中心)", L"Closest to Crosshair"),
            T(L"距离最近 (三维米数)", L"距離最近 (三維公尺)", L"Closest Distance (3D)")
        };
        SegmentedRow(g, cx, cy, colW - 34.f, pris, 2, pPri, 36.f);
        DrawHelpBadge(g, cx + colW - 26.f, cy + 5.f,
                      T(L"判断依据参考：准星最近以屏幕中心准星为基准（建议开启无后坐力防止连射准星上抬偏离）；距离最近以角色实际三维距离为准。",
                        L"判斷依據參考：準星最近以螢幕中心準星為基準（建議開啟無後座力防止連射準星上抬偏離）；距離最近以角色實際三維距離為準。",
                        L"Priority: Crosshair picks nearest to screen center; Distance picks closest 3D enemy."));
        cy += 42.f;

        const wchar_t* parts[3] = {
            T(L"头部", L"頭部", L"Head"),
            T(L"胸部", L"胸部", L"Chest"),
            T(L"腿部", L"腿部", L"Legs")
        };
        SegmentedRow(g, cx, cy, colW, parts, 3, pPart, 36.f);
        cy += 42.f;

        Sec(T(L"触发条件 (按住生效)", L"觸發條件 (按住生效)", L"Trigger Condition (Hold)"));
        const wchar_t* modes1[3] = {
            T(L"开火", L"開火", L"Fire"),
            T(L"开镜", L"開鏡", L"ADS"),
            T(L"开火/开镜同时", L"開火/開鏡同時", L"Fire + ADS")
        };
        SegmentedRow(g, cx, cy, colW, modes1, 3, pMode, 36.f);
        cy += 42.f;

        // Row 2 of trigger modes: [任何 (mode=3)] [指定按键 (mode=4)] [按键绑定框]
        float bw3 = 132.f;
        for (int i = 0; i < 2; ++i) {
            int mv = (i == 0) ? 3 : 4;
            float bx = cx + i * (bw3 + 8.f);
            bool act = (*pMode == mv);
            bool hov = MouseIn(bx, cy, bw3, 36.f);
            FillRound(g, RectF(bx, cy, bw3, 36.f), 8, act ? Accent(255) : (hov ? Color(255, 52, 56, 80) : Color(255, 36, 40, 58)));
            StrokeRound(g, RectF(bx + 0.5f, cy + 0.5f, bw3 - 1.f, 35.f), 8, act ? TextC(230) : Color(100, 145, 150, 185), act ? 1.5f : 1.f);
            Text(g, i == 0 ? T(L"任何 (常驻)", L"任何 (常駐)", L"Always On") : T(L"指定按键", L"指定按鍵", L"Custom Key"),
                 RectF(bx + 4.f, cy, bw3 - 8.f, 36.f), TextC(), g_fontS, true);
            if (Clicked(bx, cy, bw3, 36.f)) *pMode = mv;
        }
        float kx = cx + 2.f * (bw3 + 8.f), kw = colW - 2.f * (bw3 + 8.f);
        wchar_t kbuf[48];
        if (*pBind) swprintf(kbuf, 48, T(L"请按下按键... (ESC取消)", L"請按下按鍵... (ESC取消)", L"Press key... (ESC cancel)"));
        else swprintf(kbuf, 48, T(L"按键: %ls", L"按鍵: %ls", L"Key: %ls"), VkDisplayName(*pKey));
        bool khov = MouseIn(kx, cy, kw, 36.f);
        FillRound(g, RectF(kx, cy, kw, 36.f), 8, *pBind ? Color(255, 190, 95, 45) : (khov ? Color(255, 58, 62, 88) : Color(255, 36, 40, 58)));
        StrokeRound(g, RectF(kx + 0.5f, cy + 0.5f, kw - 1.f, 35.f), 8, *pBind ? ValueC() : Color(140, 145, 165, 220), 1.2f);
        Text(g, kbuf, RectF(kx + 6.f, cy, kw - 12.f, 36.f), *pBind ? TextC() : ValueC(), g_fontS, true);
        if (Clicked(kx, cy, kw, 36.f)) {
            bool was = *pBind;
            g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false;
            *pBind = !was;
            *pMode = 4;
        }
        cy += 42.f;
    };

    if (g_tab == 0) {
        Sec(L"ESP");
        Tog(T(L"开启 ESP", L"開啟 ESP", L"Enable ESP"), &C.esp);
        Tog(T(L"2D 方框", L"2D 方框", L"2D Box"), &C.espBox);
        Tog(T(L"3D 方框", L"3D 方框", L"3D Box"), &C.espBox3D);
        Tog(T(L"掩体变色 (可见绿 / 掩体红)", L"掩體變色 (可見綠 / 掩體紅)", L"Visibility Color (Green / Red)"), &C.espVisColor);
        Tog(T(L"名称", L"名稱", L"Name"), &C.espName);
        Tog(T(L"距离", L"距離", L"Distance"), &C.espDist);
        Tog(T(L"血量文本", L"血量文字", L"Health Text"), &C.espHpText);
        Tog(T(L"血条", L"血條", L"Health Bar"), &C.espHp);
        Tog(T(L"头部标记", L"頭部標記", L"Head Dot"), &C.espHead);
        Tog(T(L"射线 (灵动岛底部出发)", L"射線 (靈動島底部出發)", L"Snaplines (From Island)"), &C.espRays);
        Tog(T(L"灵动岛 (剩余僵尸)", L"靈動島 (剩餘殭屍)", L"Dynamic Island (Zombies Left)"), &C.espIsland);
    } else if (g_tab == 1) {
        DrawLockTab(true);
    } else if (g_tab == 2) {
        DrawLockTab(false);
    } else if (g_tab == 3) {
        Sec(T(L"弹药", L"彈藥", L"Ammo"));
        Tog(T(L"无限弹夹", L"無限彈匣", L"Infinite Magazine"), &C.infMag);
        Tog(T(L"无限备弹", L"無限備彈", L"Infinite Reserve"), &C.infReserve);
        Sec(T(L"手感", L"手感", L"Weapon Tuning"));
        Tog(T(L"无后坐力", L"無後座力", L"No Recoil"), &C.noRecoil);
        Tog(T(L"无扩散", L"無擴散", L"No Spread"), &C.noSpread);
        Tog(T(L"强改全自动 (半自动/点射改连发)", L"強改全自動 (半自動/點射改連發)", L"Force Full-Auto"), &C.forceFullAuto);
        SldR(T(L"伤害倍率", L"傷害倍率", L"Damage Multiplier"), &C.weaponDamage, 0.1f, 50.f, L"x%.2f");
        SldR(T(L"射速倍率", L"射速倍率", L"Fire Rate Multiplier"), &C.weaponFireRate, 0.2f, 10.f, L"x%.2f");
        SldR(T(L"换弹速度", L"換彈速度", L"Reload Speed"), &C.weaponReload, 0.2f, 10.f, L"x%.2f");
        // Refill ammo button + custom global hotkey binder on the same row
        {
            float bw = colW - 188.f;
            Button(g, cx, cy, bw, T(L"立即补满弹药", L"立即補滿彈藥", L"Refill Ammo Now"), &C.wantRefill);
            float kx = cx + bw + 8.f, kw = 180.f, kh = 38.f;
            wchar_t kbuf[64];
            if (g_bindRefillKey) {
                swprintf(kbuf, 64, T(L"按任意键 (DEL清除)", L"按任意鍵 (DEL清除)", L"Press key (DEL clr)"));
            } else if (C.refillKey > 0) {
                swprintf(kbuf, 64, T(L"快捷键: %ls", L"快捷鍵: %ls", L"Hotkey: %ls"), VkDisplayName(C.refillKey));
            } else {
                swprintf(kbuf, 64, T(L"快捷键: 未绑定", L"快捷鍵: 未綁定", L"Hotkey: Unbound"));
            }
            bool khov = MouseIn(kx, cy, kw, kh);
            FillRound(g, RectF(kx, cy, kw, kh), 8, g_bindRefillKey ? Color(255, 190, 95, 45) : (khov ? Color(255, 58, 62, 88) : Color(255, 36, 40, 58)));
            StrokeRound(g, RectF(kx + 0.5f, cy + 0.5f, kw - 1.f, kh - 1.f), 8, g_bindRefillKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
            Text(g, kbuf, RectF(kx + 6.f, cy, kw - 12.f, kh), g_bindRefillKey ? TextC() : (C.refillKey > 0 ? ValueC() : DimC()), g_fontS, true);
            if (Clicked(kx, cy, kw, kh)) {
                bool was = g_bindRefillKey;
                g_bindAimKey = false; g_bindBtKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindRefillKey = !was;
            }
            cy += rowB;
        }
        Sec(T(L"元素", L"元素", L"Elements"));
        Tog(T(L"覆盖元素触发概率", L"覆蓋元素觸發機率", L"Override Element Proc Chance"), &C.elemOverride);
        Sld(T(L"元素触发概率", L"元素觸發機率", L"Element Proc Chance"), &C.elemChancePct, 0.f, 100.f, L"%.0f%%");
        // Right column: Melee Weapon & Melee Ability + Zero Cooldown
        {
            float rx = cx + 520.f;
            float rw = (x + mw - 22.f) - rx;
            if (rw > 200.f) {
                float ry = contentTop;
                FillRound(g, RectF(rx, ry, rw, 250.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 249.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"近战武器直选", L"近戰武器直選", L"Melee Weapon"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                static const wchar_t* kMwSC[4] = { L"小刀 (Knife)", L"砍刀 (Machete)", L"消防斧 (Fire Axe)", L"灭火器 (Extinguisher)" };
                static const wchar_t* kMwTC[4] = { L"小刀 (Knife)", L"砍刀 (Machete)", L"消防斧 (Fire Axe)", L"滅火器 (Extinguisher)" };
                static const wchar_t* kMwEN[4] = { L"Knife", L"Machete", L"Fire Axe", L"Extinguisher" };
                static bool s_mwSel[4] = {};
                float mcy = ry + 42.f;
                for (int i = 0; i < 4; ++i) {
                    SelectButton(g, rx + 14.f, mcy, rw - 28.f, T(kMwSC[i], kMwTC[i], kMwEN[i]), C.meleeWeaponSel == i, &s_mwSel[i]);
                    if (s_mwSel[i]) { s_mwSel[i] = false; C.meleeWeaponSel = i; }
                    mcy += 40.f;
                }
                Button(g, rx + 14.f, mcy + 2.f, rw - 28.f, T(L"装备选中近战武器", L"裝備選中近戰武器", L"Equip Melee Weapon"), &g_meleeWpnApply);

                float ay = ry + 262.f;
                FillRound(g, RectF(rx, ay, rw, 294.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ay + 0.5f, rw - 1.f, 293.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"近战技能与零冷却", L"近戰技能與零冷卻", L"Melee Ability & No CD"), RectF(rx + 14.f, ay + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                static const wchar_t* kMaSC[4] = { L"无技能 (None)", L"震地猛击 (Ground Slam)", L"疾风斩 (Wind Slash)", L"冰霜喷射 (Freeze Spray)" };
                static const wchar_t* kMaTC[4] = { L"無技能 (None)", L"震地猛擊 (Ground Slam)", L"疾風斬 (Wind Slash)", L"冰霜噴射 (Freeze Spray)" };
                static const wchar_t* kMaEN[4] = { L"None", L"Ground Slam", L"Wind Slash", L"Freeze Spray" };
                static bool s_maSel[4] = {};
                float acy = ay + 42.f;
                for (int i = 0; i < 4; ++i) {
                    SelectButton(g, rx + 14.f, acy, rw - 28.f, T(kMaSC[i], kMaTC[i], kMaEN[i]), C.meleeAbilitySel == i, &s_maSel[i]);
                    if (s_maSel[i]) { s_maSel[i] = false; C.meleeAbilitySel = i; }
                    acy += 40.f;
                }
                Button(g, rx + 14.f, acy + 2.f, rw - 28.f, T(L"应用选中近战技能", L"套用選中近戰技能", L"Apply Melee Ability"), &g_meleeAbilApply);
                acy += 44.f;
                Toggle(g, rx + 14.f, acy, rw - 28.f, T(L"近战挥刀 / 技能零冷却", L"近戰揮刀 / 技能零冷卻", L"Melee & Ability No CD"), &C.meleeNoCd);
            }
        }
    } else if (g_tab == 4) {
        Sec(T(L"敌人属性", L"敵人屬性", L"Enemy Stats"));
        NumRE(T(L"僵尸血量倍率 (上限9999999)", L"殭屍血量倍率 (上限9999999)", L"Zombie HP Mul (Max 9999999)"), &C.zombieHpMul, 0.1f, 9999999.f, 1.f);
        SldR(T(L"僵尸移速倍率", L"殭屍移速倍率", L"Zombie Speed Multiplier"), &C.zombieSpeedMul, 0.1f, 5.f, L"x%.2f");
        SldR(T(L"敌人伤害倍率", L"敵人傷害倍率", L"Enemy Damage Multiplier"), &C.enemyDmgMul, 0.f, 2.f, L"x%.2f", 1.f);
        Sec(T(L"行为", L"行為", L"Control"));
        bool lockedCtrl = (!g_mpIsHost && g_hostPolicyAntiCrash);
        if (lockedCtrl) {
            C.oneHitKill = false; C.freezeZombies = false; C.autoClear = false; C.killAll = false;
            DrawAntiCrashNotice(g, cx, cy, colW); cy += 42.f;
            LockedToggle(g, cx, cy, colW, T(L"一击必杀", L"一擊必殺", L"One-Hit Kill")); cy += rowT;
            LockedToggle(g, cx, cy, colW, T(L"定住僵尸 (冻结AI/可解除)", L"定住殭屍 (凍結AI/可解除)", L"Freeze Zombies (Reversible)")); cy += rowT;
            LockedToggle(g, cx, cy, colW, T(L"自动清场 (每 3 秒)", L"自動清場 (每 3 秒)", L"Auto Clear Wave (Every 3s)")); cy += rowT;
            LockedButton(g, cx, cy, colW, T(L"立即清光本回合僵尸", L"立即清光本回合殭屍", L"Kill All Zombies Now")); cy += rowB;
        } else {
            Tog(T(L"一击必杀", L"一擊必殺", L"One-Hit Kill"), &C.oneHitKill);
            Tog(T(L"定住僵尸 (冻结AI/可解除)", L"定住殭屍 (凍結AI/可解除)", L"Freeze Zombies (Reversible)"), &C.freezeZombies);
            Tog(T(L"自动清场 (每 3 秒)", L"自動清場 (每 3 秒)", L"Auto Clear Wave (Every 3s)"), &C.autoClear);
            Btn(T(L"立即清光本回合僵尸", L"立即清光本回合殭屍", L"Kill All Zombies Now"), &C.killAll);
        }
        Sec(T(L"战利品", L"戰利品", L"Drops"));
        Tog(T(L"覆盖僵尸 Buff 掉落概率", L"覆蓋殭屍 Buff 掉落機率", L"Override Power-Up Drop Rate"), &C.buffDropOverride);
        Sld(T(L"Buff 掉落概率", L"Buff 掉落機率", L"Power-Up Drop Chance"), &C.buffDropPct, 0.f, 100.f, L"%.0f%%");
        // Right column: Black Hole Magnet + Ghost Invisibility
        {
            float rx = cx + 520.f;
            float rw = (x + mw - 22.f) - rx;
            if (rw > 200.f) {
                float ry = contentTop;
                float mCardH = lockedCtrl ? 182.f : 316.f;
                FillRound(g, RectF(rx, ry, rw, mCardH), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, mCardH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"黑洞吸怪 (普怪 + 精英/Boss)", L"黑洞吸怪 (普怪 + 菁英/Boss)", L"Black Hole Magnet"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                float mcy = ry + 42.f;
                if (lockedCtrl) {
                    C.magnetOn = false;
                    DrawAntiCrashNotice(g, rx + 14.f, mcy, rw - 28.f); mcy += 42.f;
                    LockedToggle(g, rx + 14.f, mcy, rw - 28.f, T(L"开启黑洞吸怪", L"開啟黑洞吸怪", L"Enable Black Hole Magnet")); mcy += 44.f;
                    TextWrap(g, T(L"防崩溃已锁定黑洞吸怪功能。", L"防崩潰已鎖定黑洞吸怪功能。", L"Locked by Host Anti-Crash."),
                             RectF(rx + 14.f, mcy, rw - 28.f, 40.f), DimC(), g_fontS);
                } else {
                    Toggle(g, rx + 14.f, mcy, rw - 28.f, T(L"开启黑洞吸怪", L"開啟黑洞吸怪", L"Enable Magnet"), &C.magnetOn); mcy += rowT;
                    const wchar_t* mModes[2] = {
                        T(L"玩家正前方", L"玩家正前方", L"Player Front"),
                        T(L"准星落点(30m)", L"準星落點(30m)", L"Crosshair(30m)")
                    };
                    SegmentedRow(g, rx + 14.f, mcy, rw - 28.f, mModes, 2, &C.magnetMode, 36.f); mcy += 42.f;
                    SliderReset(g, rx + 14.f, mcy, rw - 28.f, T(L"吸怪距离", L"吸怪距離", L"Pull Distance"), &C.magnetDist, 3.f, 15.f, L"%.1fm", 6.f); mcy += rowS;
                    Toggle(g, rx + 14.f, mcy, rw - 28.f, T(L"吸怪时自动冻结 (防咬)", L"吸怪時自動凍結 (防咬)", L"Auto-Freeze While Pulling"), &C.magnetAutoFreeze); mcy += rowT;
                    // Optional hold hotkey
                    wchar_t mkbuf[64];
                    if (g_bindMagnetKey) {
                        swprintf(mkbuf, 64, T(L"按任意键 (DEL清除)...", L"按任意鍵 (DEL清除)...", L"Press key (DEL clear)..."));
                    } else if (C.magnetKey > 0) {
                        swprintf(mkbuf, 64, T(L"按住吸怪键: [%ls] (松开停)", L"按住吸怪鍵: [%ls] (鬆開停)", L"Hold Key: [%ls]"), VkDisplayName(C.magnetKey));
                    } else {
                        swprintf(mkbuf, 64, T(L"按住键: 未绑定 (开启即常驻)", L"按住鍵: 未綁定 (開啟即常駐)", L"Hold Key: Unbound (Always)"));
                    }
                    bool mkhov = MouseIn(rx + 14.f, mcy, rw - 28.f, 36.f);
                    FillRound(g, RectF(rx + 14.f, mcy, rw - 28.f, 36.f), 8.f, g_bindMagnetKey ? Color(255, 190, 95, 45) : (mkhov ? Color(255, 58, 62, 88) : Color(255, 34, 38, 54)));
                    StrokeRound(g, RectF(rx + 14.5f, mcy + 0.5f, rw - 29.f, 35.f), 8.f, g_bindMagnetKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
                    Text(g, mkbuf, RectF(rx + 20.f, mcy, rw - 40.f, 36.f), g_bindMagnetKey ? TextC() : (C.magnetKey > 0 ? ValueC() : DimC()), g_fontS, true);
                    if (Clicked(rx + 14.f, mcy, rw - 28.f, 36.f)) {
                        bool was = g_bindMagnetKey;
                        g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindDashKey = false;
                        g_bindMagnetKey = !was;
                    }
                    mcy += 42.f;
                    TextWrap(g, T(L"主线程安全拉取普通池僵尸与精英/Boss，关闭即自动解冻恢复。",
                                  L"主執行緒安全拉取普通池殭屍與菁英/Boss，關閉即自動解凍恢復。",
                                  L"Pulls swarm & elites safely on main thread; auto-restores on OFF."),
                             RectF(rx + 14.f, mcy, rw - 28.f, 44.f), DimC(), g_fontS);
                }

                float gy = ry + mCardH + 14.f;
                FillRound(g, RectF(rx, gy, rw, 154.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, gy + 0.5f, rw - 1.f, 153.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"僵尸隐身 (无仇恨 / Ghost)", L"殭屍隱身 (無仇恨 / Ghost)", L"Ghost Invisibility (No Aggro)"), RectF(rx + 14.f, gy + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                Toggle(g, rx + 14.f, gy + 44.f, rw - 28.f, T(L"开启僵尸隐身", L"開啟殭屍隱身", L"Enable Ghost Invisibility"), &C.ghostInvis);
                TextWrap(g, T(L"普通尸潮、精英怪与 Boss 均忽略本机玩家；关闭后立即恢复正常仇恨。",
                              L"普通屍潮、菁英怪與 Boss 均忽略本機玩家；關閉後立即恢復正常仇恨。",
                              L"Normal horde, elites & bosses ignore local player; restores cleanly on OFF."),
                         RectF(rx + 14.f, gy + 90.f, rw - 28.f, 54.f), DimC(), g_fontS);

                // Card 3: v3.7 Zombie Size Scaling (0.30x - 3.00x, locked by Host Anti-Crash)
                float sy3 = gy + 154.f + 14.f;
                float sCardH = lockedCtrl ? 156.f : 148.f;
                FillRound(g, RectF(rx, sy3, rw, sCardH), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, sy3 + 0.5f, rw - 1.f, sCardH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"僵尸体型缩放 (0.3x - 3.0x)", L"殭屍體型縮放 (0.3x - 3.0x)", L"Zombie Size Scaling (0.3x-3.0x)"), RectF(rx + 14.f, sy3 + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                if (lockedCtrl) {
                    C.zombieScaleMul = 1.0f;
                    DrawAntiCrashNotice(g, rx + 14.f, sy3 + 42.f, rw - 28.f);
                    TextWrap(g, T(L"房主防崩溃已锁定僵尸体型缩放。", L"房主防崩潰已鎖定殭屍體型縮放。", L"Locked by Host Anti-Crash."),
                             RectF(rx + 14.f, sy3 + 88.f, rw - 28.f, 44.f), DimC(), g_fontS);
                } else {
                    SliderReset(g, rx + 14.f, sy3 + 44.f, rw - 28.f, T(L"体型倍率 (巨人/迷你)", L"體型倍率 (巨人/迷你)", L"Scale Multiplier"), &C.zombieScaleMul, 0.30f, 3.00f, L"x%.2f", 1.0f);
                    TextWrap(g, T(L"实时缩放普通尸潮与精英/Boss 体型，重置为 1.00x 或按 END 卸载自动还原。",
                                  L"即時縮放普通屍潮與菁英/Boss 體型，重置為 1.00x 或按 END 卸載自動還原。",
                                  L"Scales horde & elite/boss models live; restores cleanly on 1.00x or END."),
                             RectF(rx + 14.f, sy3 + 98.f, rw - 28.f, 44.f), DimC(), g_fontS);
                }
            }
        }
    } else if (g_tab == 5) {
        Sec(T(L"波次", L"波次", L"Wave Settings"));
        Tog(T(L"覆盖波次参数", L"覆蓋波次參數", L"Override Wave Caps"), &C.waveCapOn);
        Sld(T(L"并发上限 (HardCap)", L"並發上限 (HardCap)", L"Concurrent HardCap"), &C.waveHardCap, 10.f, 2000.f, L"%.0f");
        Sld(T(L"并发比例", L"並發比例", L"Concurrent Fraction"), &C.waveConcurrent, 0.05f, 3.f, L"%.2f");
        SldR(T(L"刷怪速率倍率", L"刷怪速率倍率", L"Spawn Rate Multiplier"), &C.waveSpawnRateMul, 0.2f, 10.f, L"x%.2f", 1.f);
        Tog(T(L"覆盖每波僵尸数量", L"覆蓋每波殭屍數量", L"Override Wave Zombie Count"), &C.waveCountOn);
        Sld(T(L"每波僵尸数量", L"每波殭屍數量", L"Zombies Per Wave"), &C.waveZombieCount, 1.f, 500.f, L"%.0f");
        Tog(T(L"覆盖精英怪数量", L"覆蓋菁英怪數量", L"Override Elite Count"), &C.eliteCountOn);
        Sld(T(L"精英怪数量 (boj)", L"菁英怪數量 (boj)", L"Elite Count (boj)"), &C.eliteCount, 0.f, 50.f, L"%.0f");
        Sld(T(L"跳到回合", L"跳到回合", L"Jump to Round"), &C.jumpRound, 1.f, 100.f, L"%.0f");
        Btn(T(L"执行跳关", L"執行跳關", L"Apply Round Jump"), &g_jumpRoundFire);
        if (g_jumpRoundFire) {
            g_jumpRoundFire = false;
            int r = std::max(1, std::min(100, (int)roundf(C.jumpRound)));
            if (G.waves && UnityAlive(G.waves)) {
                if (g_mtTicks > 0) {
                    QueueMtJob(MT_JUMP_ROUND, "", G.waves, r);
                } else {
                    int cycles = (r > 25) ? (r - 1) / 25 : 0;
                    int realR = (r > 25) ? ((r - 1) % 25 + 1) : r;
                    if (r > 25 && !C.loopMode) C.loopMode = true;
                    if (G.mWaveKillAll) InvokeVoid(G.mWaveKillAll, G.waves, nullptr);
                    InterlockedExchange(&g_loopCycles, cycles);
                    g_loopLastAppliedRound = -1;
                    if (G.mWaveBeginRound) { void* argv[1] = { &realR }; InvokeVoid(G.mWaveBeginRound, G.waves, argv); }
                    L("jump [direct]: BeginRound(%d) want=%d cycles=%d", realR, r, cycles);
                }
            }
        }
        // Right column cards: Health Regen + Wave Elite Kind Selector
        {
            float rx = cx + 520.f;
            float rw = (x + mw - 22.f) - rx;
            if (rw > 200.f) {
                float ry = contentTop;
                FillRound(g, RectF(rx, ry, rw, 224.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 223.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"回血", L"回血", L"Health Regen"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                float rcy = ry + 44.f;
                Toggle(g, rx + 14.f, rcy, rw - 28.f, T(L"回血开启", L"回血開啟", L"Enable Regen"), &C.regenOn); rcy += rowT;
                Slider(g, rx + 14.f, rcy, rw - 28.f, T(L"回血延迟 (秒)", L"回血延遲 (秒)", L"Delay (s)"), &C.regenDelay, 0.f, 20.f, L"%.1f"); rcy += rowS;
                Slider(g, rx + 14.f, rcy, rw - 28.f, T(L"回血速度 (点/秒)", L"回血速度 (點/秒)", L"Rate (HP/s)"), &C.regenPerSec, 1.f, 500.f, L"%.0f");

                float ey = ry + 240.f;
                FillRound(g, RectF(rx, ey, rw, 270.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ey + 0.5f, rw - 1.f, 269.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"波次精英怪种类自选", L"波次菁英怪種類自選", L"Wave Elite Type"), RectF(rx + 14.f, ey + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                static const wchar_t* kEkSC[5] = { L"默认随机", L"LOPE (长臂精英)", L"SKITTER (高速爬行)", L"BLOATER (自爆胖子)", L"BOSS (巨兽每波必出)" };
                static const wchar_t* kEkTC[5] = { L"預設隨機", L"LOPE (長臂菁英)", L"SKITTER (高速爬行)", L"BLOATER (自爆胖子)", L"BOSS (巨獸每波必出)" };
                static const wchar_t* kEkEN[5] = { L"Default Random", L"LOPE (Leaper)", L"SKITTER (Crawler)", L"BLOATER (Exploder)", L"BOSS (Juggernaut)" };
                float ecy = ey + 44.f;
                static bool s_ekFire[5] = {};
                for (int k = 0; k < 5; ++k) {
                    SelectButton(g, rx + 14.f, ecy, rw - 28.f, T(kEkSC[k], kEkTC[k], kEkEN[k]), C.eliteKindSel == k, &s_ekFire[k]);
                    if (s_ekFire[k]) {
                        s_ekFire[k] = false;
                        C.eliteKindSel = k;
                    }
                    ecy += 42.f;
                }
            }
        }
    } else if (g_tab == 6) {
        Sec(T(L"状态", L"狀態", L"Player State"));
        Tog(T(L"无敌", L"無敵", L"God Mode"), &C.god);
        Tog(T(L"启用自定义最大血量", L"啟用自訂最大血量", L"Custom Max Health"), &C.customMaxHpOn);
        NumRE(T(L"最大血量上限 (10-999999)", L"最大血量上限 (10-999999)", L"Max Health (10-999999)"), &C.customMaxHp, 10.f, 999999.f, 100.f, L"");
        SldR(T(L"玩家速度倍率 (上限 x20)", L"玩家速度倍率 (上限 x20)", L"Player Speed (Max x20)"), &C.playerSpeedMul, 1.f, 20.f, L"x%.2f", 1.f);
        SldR(T(L"点数倍率", L"點數倍率", L"Points Multiplier"), &C.selfPointsMul, 0.1f, 100.f, L"x%.1f");
        Sec(T(L"点数", L"點數", L"Scoring"));
        Tog(T(L"无限点数 (HUD 显示无限)", L"無限點數 (HUD 顯示無限)", L"Infinite Points (HUD)"), &C.scoreBoost);
        SldR(T(L"命中得分", L"命中得分", L"Points Per Hit"), &C.scoreHit, 0.f, 100000.f, L"%.0f", 10.f);
        SldR(T(L"击杀得分", L"擊殺得分", L"Points Per Kill"), &C.scoreKill, 0.f, 1000000.f, L"%.0f", 60.f);
        SldR(T(L"爆头击杀得分", L"爆頭擊殺得分", L"Headshot Kill Points"), &C.scoreHead, 0.f, 1000000.f, L"%.0f", 100.f);
        // Right column card for Actions
        {
            float rx = cx + 520.f;
            float rw = (x + mw - 22.f) - rx;
            if (rw > 200.f) {
                float ry = contentTop;
                FillRound(g, RectF(rx, ry, rw, 198.f), 10.f, Color(255, 24, 27, 38));
                StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 197.f), 10.f, Color(140, 148, 128, 255), 1.2f);
                Text(g, T(L"行动", L"行動", L"Actions"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
                FillRound(g, RectF(rx + 14.f, ry + 40.f, rw - 28.f, 1.f), 0.5f, Color(75, 255, 255, 255));
                float rcy = ry + 50.f;
                Button(g, rx + 14.f, rcy, rw - 28.f, T(L"立即复活 / 回满血", L"立即復活 / 回滿血", L"Revive / Full Heal"), &C.wantRevive); rcy += rowB;
                Button(g, rx + 14.f, rcy, rw - 28.f, T(L"全图通电", L"全圖通電", L"Turn Power On"), &C.wantPower); rcy += rowB;
                Button(g, rx + 14.f, rcy, rw - 28.f, T(L"全部门打开", L"全部門打開", L"Open All Doors"), &C.wantDoors);
            }
        }
    } else if (g_tab == 7) {
        CardSnapshot snap;
        CopyCardSnapshot(&snap);
        auto RarityText = [](int r) -> const wchar_t* {
            switch (r) {
                case 0: return T(L"普通", L"普通", L"Common");
                case 1: return T(L"稀有", L"稀有", L"Rare");
                case 2: return T(L"史诗", L"史詩", L"Epic");
                default: return T(L"未知", L"未知", L"Unknown");
            }
        };
        auto ElemText = [](int e) -> const wchar_t* {
            switch (e) {
                case 0: return T(L"无", L"無", L"None");
                case 1: return T(L"雷电", L"雷電", L"Lightning");
                case 2: return T(L"机械", L"機械", L"Mechanical");
                case 3: return T(L"火焰", L"火焰", L"Fire");
                case 4: return T(L"寒冰", L"寒冰", L"Ice");
                case 5: return T(L"疾风", L"疾風", L"Wind");
                default: return T(L"未知", L"未知", L"Unknown");
            }
        };
        auto CardLocKind = [](const CardEntry& e) -> int {
            if (e.exKind == EX_NONE) return 0;
            if (e.exKind == EX_WPN_UPG) return 1;
            if (e.exKind == EX_MELEE_UPG) return 2;
            if (e.exKind == EX_PERK_MACHINE) return 3;
            if (e.exKind == EX_CANDY) return 4;
            if (e.exKind == EX_BOOST) return 5;
            if (e.exKind == EX_OPTIC) return 6;
            return 0;
        };

        Sec(T(L"强化牌库 (点击预览 / 右侧确认拿取)", L"強化牌庫 (點擊預覽 / 右側確認拿取)", L"Card Pool (Select to Preview, Confirm Right)"));
        // 3-category top row
        float catW = (colW - 12.f) / 3.f;
        wchar_t catLb[3][48];
        swprintf(catLb[0], 48, T(L"%ls内置牌(%d)", L"%ls內置牌(%d)", L"%lsBuilt-in(%d)"), g_cardCat == 0 ? L"● " : L"", (int)snap.builtin.size());
        swprintf(catLb[1], 48, T(L"%ls枪/近战(%d)", L"%ls槍/近戰(%d)", L"%lsGun/Melee(%d)"), g_cardCat == 1 ? L"● " : L"", (int)snap.wpnMelee.size());
        swprintf(catLb[2], 48, T(L"%ls特长/加成(%d)", L"%ls特長/加成(%d)", L"%lsPerks/Etc(%d)"), g_cardCat == 2 ? L"● " : L"", (int)snap.extra.size());
        for (int c = 0; c < 3; ++c) {
            Button(g, cx + c * (catW + 6.f), cy, catW, catLb[c], &g_cardCatBtn[c]);
            if (g_cardCatBtn[c]) { g_cardCatBtn[c] = false; g_cardCat = c; g_cardPage = 0; g_cardSel = 0; }
        }
        cy += rowB;

        const std::vector<CardEntry>& list =
            (g_cardCat == 0) ? snap.builtin : (g_cardCat == 1 ? snap.wpnMelee : snap.extra);
        int total = (int)list.size();
        const int per = 9;
        int pages = (total + per - 1) / per; if (pages < 1) pages = 1;
        if (g_cardPage >= pages) g_cardPage = 0;
        if (g_cardSel >= total) g_cardSel = 0;
        if (g_cardSel < 0) g_cardSel = 0;

        for (int i = 0; i < per; ++i) {
            int idx = g_cardPage * per + i;
            if (idx >= total) break;
            const auto& c = list[idx];
            bool isSel = (idx == g_cardSel);
            std::wstring locTitle = LocCardTitle(CardLocKind(c), c.id, Widen(c.title), C.uiLang);
            wchar_t tag[40] = {};
            if (c.exKind == EX_PERK_MACHINE) {
                swprintf(tag, 40, c.stacks > 0 ? T(L"[已有]", L"[已有]", L"[Owned]") : T(L"[未购]", L"[未購]", L"[New]"));
            } else if (c.exKind == EX_OPTIC) {
                swprintf(tag, 40, T(L"[装配]", L"[裝配]", L"[Equip]"));
            } else if (c.maxStacks > 0) {
                swprintf(tag, 40, c.stacks >= c.maxStacks ? T(L"[满 %d/%d]", L"[滿 %d/%d]", L"[MAX %d/%d]") : L"[%d/%d]", c.stacks, c.maxStacks);
            } else if (c.stacks > 0) {
                swprintf(tag, 40, L"[x%d]", c.stacks);
            } else {
                swprintf(tag, 40, T(L"[可叠]", L"[可疊]", L"[Stack]"));
            }
            wchar_t lb[220];
            swprintf(lb, 220, L"%ls%2d. %ls  %ls", isSel ? L"▸ " : L"", idx + 1, locTitle.c_str(), tag);
            SelectButton(g, cx, cy, colW, lb, isSel, &g_cardFire[i]);
            cy += rowB;
            // Click ONLY selects card for preview — never directly grants (prevents misclicks!)
            if (g_cardFire[i]) { g_cardFire[i] = false; g_cardSel = idx; }
        }
        {
            wchar_t pg[112];
            swprintf(pg, 112, T(L"第 %d / %d 页 (共 %d 张)  |  自带强化: %d 种 / %d 层",
                                L"第 %d / %d 頁 (共 %d 張)  |  自帶強化: %d 種 / %d 層",
                                L"Page %d / %d (%d)  |  Owned: %d / %d stacks"),
                     g_cardPage + 1, pages, total, snap.ownedUnique, snap.ownedTotal);
            Text(g, pg, RectF(cx, cy + 2, colW, 24.f), DimC(), g_fontS);
            cy += 28.f;
        }
        float halfW = (colW - 8.f) * 0.5f;
        Button(g, cx, cy, halfW, T(L"上一页", L"上一頁", L"Prev Page"), &g_cardPrev);
        if (g_cardPrev) { g_cardPrev = false; g_cardPage = (g_cardPage + pages - 1) % pages; }
        Button(g, cx + halfW + 8.f, cy, halfW, T(L"下一页", L"下一頁", L"Next Page"), &g_cardNext);
        if (g_cardNext) { g_cardNext = false; g_cardPage = (g_cardPage + 1) % pages; }
        cy += rowB;

        Button(g, cx, cy, halfW, T(L"随机拿一张内置牌", L"隨機拿一張內置牌", L"Give Random Card"), &g_cardRand);
        if (g_cardRand) { g_cardRand = false; GiveRandomCard(); }
        Button(g, cx + halfW + 8.f, cy, halfW, T(L"触发/重Roll抽卡", L"觸發/重Roll抽卡", L"Trigger / Reroll Draft"), &g_cardDraftTry);
        if (g_cardDraftTry) { g_cardDraftTry = false; TryStartDraft(); }
        cy += rowB;

        wchar_t allLb[112];
        if (!g_allQueue.empty()) swprintf(allLb, 112, T(L"停止批量发牌 (队列剩 %d 张)", L"停止批量發牌 (佇列剩 %d 張)", L"Stop Batch Grant (%d Left)"), (int)g_allQueue.size());
        else swprintf(allLb, 112, T(L"一键拿全卡 (全部 %d 张内置强化牌 / 拓扑安全队列)", L"一鍵拿全卡 (全部 %d 張內置強化牌 / 拓撲安全佇列)", L"Give All %d Built-in Cards (Safe Queue)"), (int)snap.builtin.size());
        Btn(allLb, &C.wantAllCards);

        // ---- right hand detail column ----
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 120.f) {
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 610.f), 10, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1, 609.f), 10, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"卡牌详情", L"卡牌詳情", L"Card Details"), RectF(rx + 16, ry + 14, rw - 32, 24), SecC(), g_fontSB);
            FillRound(g, RectF(rx + 16, ry + 44, rw - 32, 1), 0.5f, Color(75, 255, 255, 255));
            wchar_t info[220];
            if (total > 0 && g_cardSel < total) {
                const auto& cur = list[g_cardSel];
                int lk = CardLocKind(cur);
                std::wstring locTitle = LocCardTitle(lk, cur.id, Widen(cur.title), C.uiLang);
                std::wstring locDesc  = LocCardDesc(lk, cur.id, Widen(cur.desc), C.uiLang);
                Text(g, locTitle.c_str(), RectF(rx + 16, ry + 54, rw - 32, 34), TextC(), g_fontB);
                swprintf(info, 220, L"ID: %ls", Widen(cur.id).c_str());
                Text(g, info, RectF(rx + 16, ry + 92, rw - 32, 22), ValueC(), g_fontSB);
                swprintf(info, 220, T(L"稀有度: %ls   元素: %ls", L"稀有度: %ls   元素: %ls", L"Rarity: %ls   Elem: %ls"),
                         RarityText(cur.rarity), ElemText(cur.elem));
                Text(g, info, RectF(rx + 16, ry + 120, rw - 32, 24), DimC(), g_fontS);
                if (cur.maxStacks > 0) swprintf(info, 220, T(L"层数: %d / %d%ls", L"層數: %d / %d%ls", L"Stacks: %d / %d%ls"),
                    cur.stacks, cur.maxStacks, cur.isAbility ? T(L" (能力卡)", L" (能力卡)", L" (Ability)") : L"");
                else swprintf(info, 220, T(L"层数: %d / 无限可叠", L"層數: %d / 無限可疊", L"Stacks: %d / Unlimited"), cur.stacks);
                Text(g, info, RectF(rx + 16, ry + 148, rw - 32, 24), ValueC(), g_font);
                if (!cur.prereq.empty()) {
                    std::wstring preTitle = LocCardTitle(0, cur.prereq, Widen(cur.prereq), C.uiLang);
                    swprintf(info, 220, T(L"前置: %ls (拿取自动补发)", L"前置: %ls (拿取自動補發)", L"Requires: %ls (Auto-granted)"), preTitle.c_str());
                    Text(g, info, RectF(rx + 16, ry + 176, rw - 32, 24), Color(255, 255, 214, 120), g_fontS);
                } else {
                    swprintf(info, 220, T(L"索引: #%d / %d   状态: %ls", L"索引: #%d / %d   狀態: %ls", L"Index: #%d / %d   %ls"),
                             g_cardSel + 1, total, snap.inMatch ? T(L"局内就绪", L"局內就緒", L"In-Match Ready") : T(L"等待进局", L"等待進局", L"Lobby"));
                    Text(g, info, RectF(rx + 16, ry + 176, rw - 32, 24), DimC(), g_fontS);
                }
                Text(g, T(L"效果说明", L"效果說明", L"Effect"), RectF(rx + 16, ry + 208, rw - 32, 20), SecC(), g_fontS);
                TextWrap(g, locDesc.c_str(), RectF(rx + 16, ry + 234, rw - 32, 130), TextC(), g_fontS);
                Button(g, rx + 16, ry + 372, rw - 32, T(L"拿取这张牌 (+1)", L"拿取這張牌 (+1)", L"Take This Card (+1)"), &g_cardTake);
                if (g_cardTake) { g_cardTake = false; GiveCardEntry(cur); }
                Text(g, T(L"点击左侧仅预览，点上方按钮确认拿取", L"點擊左側僅預覽，點上方按鈕確認拿取", L"List clicks preview only; click above to take"),
                     RectF(rx + 16, ry + 414, rw - 32, 20), Color(255, 168, 174, 202), g_fontS, true);
            } else {
                Text(g, T(L"暂无卡牌数据", L"暫無卡牌資料", L"No card data"), RectF(rx + 16, ry + 60, rw - 32, 28), DimC(), g_font);
            }
            FillRound(g, RectF(rx + 16, ry + 444, rw - 32, 1), 0.5f, Color(65, 255, 255, 255));
            swprintf(info, 220, T(L"游戏内自带强化牌: %d 种 / %d 层", L"遊戲內自帶強化牌: %d 種 / %d 層", L"Built-in Upgrades: %d types / %d stacks"),
                     snap.ownedUnique, snap.ownedTotal);
            Text(g, info, RectF(rx + 16, ry + 456, rw - 32, 24), ValueC(), g_fontSB);
            swprintf(info, 220, T(L"当前抽卡候选: %d 张  |  MT=%ld", L"目前抽卡候選: %d 張  |  MT=%ld", L"Draft Offers: %d  |  MT=%ld"),
                     snap.draftOffers, g_mtTicks);
            Text(g, info, RectF(rx + 16, ry + 484, rw - 32, 22), DimC(), g_fontS);
            if (!g_allQueue.empty()) {
                swprintf(info, 220, T(L"批量发牌进行中: 剩余 %d / %d", L"批量發牌進行中: 剩餘 %d / %d", L"Batch Granting: %d / %d left"),
                         (int)g_allQueue.size(), g_allTotal);
                Text(g, info, RectF(rx + 16, ry + 514, rw - 32, 24), Color(255, 130, 245, 170), g_fontSB);
            } else {
                TextWrap(g, T(L"全流程主线程限速执行，防重复防闪退", L"全流程主執行緒限速執行，防重複防閃退", L"Main-thread paced execution, duplicate & crash safe"),
                         RectF(rx + 16, ry + 514, rw - 32, 46), DimC(), g_fontS);
            }
        }
    } else if (g_tab == 8) {
        GunSnapshot gsnap;
        CopyGunSnapshot(&gsnap);
        Sec(T(L"枪械库 (点击预览 / 右侧确认拿取)", L"槍械庫 (點擊預覽 / 右側確認拿取)", L"Weapons (Select to Preview, Confirm Right)"));
        // 3-category top row: Vanilla vs Modded vs Wonder Weapons
        float gCatW = (colW - 12.f) / 3.f;
        wchar_t gCatLb[3][64];
        swprintf(gCatLb[0], 64, T(L"%ls原版(%d)", L"%ls原版(%d)", L"%lsVanilla(%d)"), g_gunCat == 0 ? L"● " : L"", (int)gsnap.vanilla.size());
        swprintf(gCatLb[1], 64, T(L"%ls模组(%d)", L"%ls模組(%d)", L"%lsModded(%d)"),  g_gunCat == 1 ? L"● " : L"", (int)gsnap.modded.size());
        swprintf(gCatLb[2], 64, T(L"%ls奇迹(%d)", L"%ls奇蹟(%d)", L"%lsWonder(%d)"),  g_gunCat == 2 ? L"● " : L"", (int)gsnap.wonder.size());
        for (int c = 0; c < 3; ++c) {
            Button(g, cx + c * (gCatW + 6.f), cy, gCatW, gCatLb[c], &g_gunCatBtn[c]);
            if (g_gunCatBtn[c]) { g_gunCatBtn[c] = false; g_gunCat = c; g_gunPage = 0; g_gunSel = 0; }
        }
        cy += rowB;

        const std::vector<GunEntry>& glist = (g_gunCat == 0) ? gsnap.vanilla : ((g_gunCat == 1) ? gsnap.modded : gsnap.wonder);
        int gtotal = (int)glist.size();
        const int gper = 9;
        int gpages = (gtotal + gper - 1) / gper; if (gpages < 1) gpages = 1;
        if (g_gunPage >= gpages) g_gunPage = 0;
        if (g_gunSel >= gtotal) g_gunSel = 0;
        if (g_gunSel < 0) g_gunSel = 0;

        if (gtotal == 0) {
            Text(g, g_gunCat == 1
                    ? T(L"未检测到已安装的模组枪械 (订阅/放入模组后自动读取)", L"未偵測到已安裝的模組槍械 (訂閱/放入模組後自動讀取)", L"No modded guns detected (auto-discovered)")
                    : T(L"请进入对局以读取枪械列表", L"請進入對局以讀取槍械列表", L"Enter a match to load weapons"),
                 RectF(cx, cy + 10.f, colW, 30.f), DimC(), g_fontS);
            cy += 48.f;
        } else {
            for (int i = 0; i < gper; ++i) {
                int idx = g_gunPage * gper + i;
                if (idx >= gtotal) break;
                const auto& ge = glist[idx];
                bool isSel = (idx == g_gunSel);
                wchar_t lb[200];
                swprintf(lb, 200, L"%ls%2d. %ls  [%ls]", isSel ? L"▸ " : L"", idx + 1,
                         Widen(ge.name).c_str(), GunClassLabel(ge.gunClass));
                SelectButton(g, cx, cy, colW, lb, isSel, &g_gunFire[i]);
                cy += rowB;
                // Click ONLY selects for preview (same anti-misclick UX as Cards!)
                if (g_gunFire[i]) { g_gunFire[i] = false; g_gunSel = idx; }
            }
        }
        {
            wchar_t pg[96];
            swprintf(pg, 96, T(L"第 %d / %d 页  (当前分类 %d 把)", L"第 %d / %d 頁  (目前分類 %d 把)", L"Page %d / %d  (%d in category)"),
                     g_gunPage + 1, gpages, gtotal);
            Text(g, pg, RectF(cx, cy + 2, colW, 24.f), DimC(), g_fontS);
            cy += 28.f;
        }
        float halfW = (colW - 8.f) * 0.5f;
        Button(g, cx, cy, halfW, T(L"上一页", L"上一頁", L"Prev Page"), &g_gunPrev);
        if (g_gunPrev) { g_gunPrev = false; g_gunPage = (g_gunPage + gpages - 1) % gpages; }
        Button(g, cx + halfW + 8.f, cy, halfW, T(L"下一页", L"下一頁", L"Next Page"), &g_gunNext);
        if (g_gunNext) { g_gunNext = false; g_gunPage = (g_gunPage + 1) % gpages; }
        cy += rowB;

        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 140.f) {
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 420.f), 10, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1, 419.f), 10, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"枪械详情", L"槍械詳情", L"Weapon Details"), RectF(rx + 16, ry + 14, rw - 32, 24), SecC(), g_fontSB);
            FillRound(g, RectF(rx + 16, ry + 44, rw - 32, 1), 0.5f, Color(75, 255, 255, 255));
            if (gtotal > 0 && g_gunSel < gtotal) {
                const auto& cur = glist[g_gunSel];
                Text(g, Widen(cur.name).c_str(), RectF(rx + 16, ry + 54, rw - 32, 34), TextC(), g_fontB);
                Text(g, cur.isWonder ? T(L"来源    奇迹武器 (Wonder Weapon)", L"來源    奇蹟武器 (Wonder Weapon)", L"Source  Wonder Weapon")
                                     : (cur.isMod ? T(L"来源    模组枪械 (自动识别)", L"來源    模組槍械 (自動識別)", L"Source  Modded Gun (Auto)")
                                                  : T(L"来源    原版枪械", L"來源    原版槍械", L"Source  Vanilla Gun")),
                     RectF(rx + 16, ry + 94, rw - 32, 24), ValueC(), g_fontSB);
                wchar_t info[160];
                swprintf(info, 160, T(L"类型    %ls (%d)", L"類型    %ls (%d)", L"Class   %ls (%d)"), GunClassLabel(cur.gunClass), cur.gunClass);
                Text(g, info, RectF(rx + 16, ry + 124, rw - 32, 24), DimC(), g_font);
                if (cur.isMod) {
                    swprintf(info, 160, L"ID: %ls", Widen(cur.id.empty() ? "-" : cur.id).c_str());
                    Text(g, info, RectF(rx + 16, ry + 154, rw - 32, 22), DimC(), g_fontS);
                    swprintf(info, 160, T(L"射速 %d RPM  |  弹匣 %d", L"射速 %d RPM  |  彈匣 %d", L"RPM %d  |  Mag %d"), cur.rpm, cur.magSize);
                    Text(g, info, RectF(rx + 16, ry + 182, rw - 32, 24), ValueC(), g_fontS);
                    swprintf(info, 160, T(L"状态    %ls", L"狀態    %ls", L"Status  %ls"),
                             cur.xlIndex >= 0 ? T(L"已挂载至对局", L"已掛載至對局", L"Mounted in Match")
                                              : T(L"拿取时自动挂载", L"拿取時自動掛載", L"Auto-mount on Equip"));
                    Text(g, info, RectF(rx + 16, ry + 210, rw - 32, 24), DimC(), g_fontS);
                } else {
                    swprintf(info, 160, T(L"系列    %ls", L"系列    %ls", L"Family  %ls"), Widen(cur.family.empty() ? "-" : cur.family).c_str());
                    Text(g, info, RectF(rx + 16, ry + 154, rw - 32, 24), DimC(), g_fontS);
                    swprintf(info, 160, T(L"索引    #%d / %d", L"索引    #%d / %d", L"Index   #%d / %d"), g_gunSel + 1, gtotal);
                    Text(g, info, RectF(rx + 16, ry + 184, rw - 32, 24), DimC(), g_fontS);
                }
                Button(g, rx + 16, ry + 258, rw - 32, T(L"拿取这把枪", L"拿取這把槍", L"Equip This Gun"), &g_gunTake);
                if (g_gunTake) { g_gunTake = false; GiveGunEntry(cur); }
                Text(g, T(L"点击左侧仅预览，点上方按钮确认拿取", L"點擊左側僅預覽，點上方按鈕確認拿取", L"List previews only; click above to equip"),
                     RectF(rx + 16, ry + 306, rw - 32, 22), Color(255, 168, 174, 202), g_fontS, true);
            } else {
                Text(g, T(L"暂无枪械数据", L"暫無槍械資料", L"No weapon selected"), RectF(rx + 16, ry + 64, rw - 32, 28), DimC(), g_font);
            }
        }
    } else if (g_tab == 9) {
        Sec(T(L"配置管理", L"設定管理", L"Config Manager"));
        float halfW = (colW - 10.f) * 0.5f;
        Button(g, cx, cy, halfW, T(L"初始化配置", L"初始化設定", L"Reset Defaults"), &g_cfgInit);
        Button(g, cx + halfW + 10.f, cy, halfW, T(L"保存配置", L"保存設定", L"Save Config"), &g_cfgSave);
        cy += rowB;
        Button(g, cx, cy, halfW, T(L"读取配置", L"讀取設定", L"Load Config"), &g_cfgLoad);
        Button(g, cx + halfW + 10.f, cy, halfW, T(L"删除配置", L"刪除設定", L"Delete Config"), &g_cfgDel);
        cy += rowB;
        if (g_cfgInit) {
            g_cfgInit = false;
            int keepLang = C.uiLang;
            C = Config{};
            C.uiLang = keepLang;
            g_bindAimKey = false;
            g_bindBtKey = false;
            g_bindRefillKey = false;
            g_bindTpKey = false;
            g_bindMagnetKey = false;
            g_bindDashKey = false;
            g_colorPickIdx = -1;
            g_colorDragMode = 0;
            g_dragRow = -1;
            g_cfgStatusId = CFG_ST_RESET;
            L("cfg: reset all to defaults");
        }
        if (g_cfgSave) { g_cfgSave = false; SaveConfigFile(); }
        if (g_cfgLoad) { g_cfgLoad = false; LoadConfigFile(false); }
        if (g_cfgDel)  { g_cfgDel  = false; DeleteConfigFile(); }

        cy += 10.f;
        char cpath[MAX_PATH]{};
        ConfigFilePath(cpath, MAX_PATH);
        bool exists = ConfigFileExists();
        FillRound(g, RectF(cx, cy, colW, 130.f), 10.f, Color(255, 24, 27, 38));
        StrokeRound(g, RectF(cx + 0.5f, cy + 0.5f, colW - 1.f, 129.f), 10.f, Color(140, 148, 128, 255), 1.2f);
        Text(g, T(L"配置状态", L"設定狀態", L"Config Status"), RectF(cx + 16.f, cy + 12.f, colW - 32.f, 24.f), SecC(), g_fontSB);
        Text(g, exists ? T(L"本地文件: 已存在", L"本機檔案: 已存在", L"Local File: Exists")
                       : T(L"本地文件: 未创建 (使用默认)", L"本機檔案: 未建立 (使用預設)", L"Local File: Not created (defaults)"),
             RectF(cx + 16.f, cy + 40.f, colW - 32.f, 24.f), exists ? ValueC() : DimC(), g_font);
        Text(g, CfgStatusText(), RectF(cx + 16.f, cy + 68.f, colW - 32.f, 24.f), TextC(), g_fontS);
        Text(g, Widen(cpath).c_str(), RectF(cx + 16.f, cy + 94.f, colW - 32.f, 24.f), DimC(), g_fontS);
    } else if (g_tab == 11) {
        // ---- ESP Color Manager (dedicated sub-tab under Config) ----
        float halfW = (colW - 10.f) * 0.5f;
        struct EspColorItem {
            const wchar_t* sc; const wchar_t* tc; const wchar_t* en;
            int* ptr; int defRgb;
        };
        static const EspColorItem kEspColors[10] = {
            { L"2D 方框",  L"2D 方框",  L"2D Box",        &C.colEspBox2D,  0xFF4E68 },
            { L"3D 方框",  L"3D 方框",  L"3D Box",        &C.colEspBox3D,  0x38BDF8 },
            { L"名称",     L"名稱",     L"Name",          &C.colEspName,   0xFFFFFF },
            { L"距离",     L"距離",     L"Distance",      &C.colEspDist,   0x76EBFF },
            { L"血量文本", L"血量文字", L"Health Text",   &C.colEspHpText, 0x82FFA5 },
            { L"血条",     L"血條",     L"Health Bar",    &C.colEspHpBar,  0x60FF92 },
            { L"头部标记", L"頭部標記", L"Head Dot",      &C.colEspHead,   0xFF4E68 },
            { L"射线",     L"射線",     L"Snaplines",     &C.colEspRays,   0x8CEBFF },
            { L"掩体可见", L"掩體可見", L"Visible (LoS)", &C.colEspVis,    0x48FF8A },
            { L"掩体遮挡", L"掩體遮擋", L"Occluded",      &C.colEspHid,    0xFF4E5C },
        };
        Sec(T(L"ESP 颜色管理 (点击色块打开调色盘)", L"ESP 顏色管理 (點擊色塊開啟調色盤)", L"ESP Color Manager (Click to Open Picker)"));
        for (int i = 0; i < 10; ++i) {
            int col = i & 1;
            int row = i >> 1;
            float bx = cx + col * (halfW + 10.f);
            float by = cy + row * 46.f;
            float bh = 40.f;
            bool sel = (g_colorPickIdx == i);
            bool hov = MouseIn(bx, by, halfW, bh);
            FillRound(g, RectF(bx, by, halfW, bh), 8.f, sel ? Color(255, 52, 46, 86) : (hov ? Color(255, 42, 46, 66) : Color(255, 28, 31, 44)));
            StrokeRound(g, RectF(bx + 0.5f, by + 0.5f, halfW - 1.f, bh - 1.f), 8.f, sel ? ValueC() : Color(105, 140, 150, 195), sel ? 1.6f : 1.f);
            Text(g, T(kEspColors[i].sc, kEspColors[i].tc, kEspColors[i].en), RectF(bx + 12.f, by, halfW - 68.f, bh), TextC(), g_fontS);
            float swx = bx + halfW - 48.f, swy = by + 8.f, sww = 36.f, swh = 24.f;
            FillRound(g, RectF(swx, swy, sww, swh), 5.f, RgbColor(*kEspColors[i].ptr, 255));
            StrokeRound(g, RectF(swx + 0.5f, swy + 0.5f, sww - 1.f, swh - 1.f), 5.f, Color(210, 255, 255, 255), 1.f);
            if (Clicked(bx, by, halfW, bh)) {
                g_colorPickIdx = i;
                RgbToHsv(*kEspColors[i].ptr, g_colorHue, g_colorSat, g_colorVal);
                g_colorDragMode = 0;
            }
        }
        cy += 5 * 46.f + 8.f;
        static bool g_resetEspColors = false;
        Btn(T(L"重置全部 ESP 颜色", L"重置全部 ESP 顏色", L"Reset All ESP Colors"), &g_resetEspColors);
        if (g_resetEspColors) {
            g_resetEspColors = false;
            for (int i = 0; i < 10; ++i) *kEspColors[i].ptr = kEspColors[i].defRgb;
            if (g_colorPickIdx >= 0 && g_colorPickIdx < 10) {
                RgbToHsv(*kEspColors[g_colorPickIdx].ptr, g_colorHue, g_colorSat, g_colorVal);
            }
        }

        // ---- Right-pane Interactive HSV Color Picker Popup (调色盘) ----
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 180.f && g_colorPickIdx >= 0 && g_colorPickIdx < 10) {
            const auto& item = kEspColors[g_colorPickIdx];
            float ry = contentTop;
            float rh = 472.f;
            FillRound(g, RectF(rx, ry, rw, rh), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, rh - 1.f), 10.f, Color(165, 148, 128, 255), 1.4f);

            wchar_t hdr[96];
            swprintf(hdr, 96, T(L"调色盘 · %ls", L"調色盤 · %ls", L"Picker · %ls"), T(item.sc, item.tc, item.en));
            Text(g, hdr, RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            FillRound(g, RectF(rx + 14.f, ry + 40.f, rw - 28.f, 1.f), 0.5f, Color(75, 255, 255, 255));

            EnsureColorPickerBitmaps(g_colorHue);
            float padX = 14.f;
            float sqX = rx + padX, sqY = ry + 50.f, sqW = rw - padX * 2.f, sqH = 172.f;
            if (g_colorSvBmp) {
                g.DrawImage(g_colorSvBmp, RectF(sqX, sqY, sqW, sqH));
            }
            StrokeRound(g, RectF(sqX, sqY, sqW, sqH), 2.f, Color(180, 220, 225, 255), 1.f);
            bool svClick = Clicked(sqX, sqY, sqW, sqH);
            if (svClick) g_colorDragMode = 1;
            if (svClick || (g_colorDragMode == 1 && g_mdown)) {
                float pmx = svClick ? (float)g_clickX : (float)g_mx;
                float pmy = svClick ? (float)g_clickY : (float)g_my;
                g_colorSat = std::max(0.f, std::min(1.f, (pmx - sqX) / sqW));
                g_colorVal = std::max(0.f, std::min(1.f, 1.f - (pmy - sqY) / sqH));
                *item.ptr = HsvToRgb(g_colorHue, g_colorSat, g_colorVal);
                if (!g_mdown) g_colorDragMode = 0;
            }
            float hxPt = sqX + g_colorSat * sqW;
            float hyPt = sqY + (1.f - g_colorVal) * sqH;
            Pen pOut(Color(255, 0, 0, 0), 2.5f);
            Pen pIn(Color(255, 255, 255, 255), 1.8f);
            g.DrawEllipse(&pOut, hxPt - 6.f, hyPt - 6.f, 12.f, 12.f);
            g.DrawEllipse(&pIn,  hxPt - 5.f, hyPt - 5.f, 10.f, 10.f);

            float huX = sqX, huY = sqY + sqH + 14.f, huW = sqW, huH = 22.f;
            if (g_colorHueBmp) {
                g.DrawImage(g_colorHueBmp, RectF(huX, huY, huW, huH));
            }
            StrokeRound(g, RectF(huX, huY, huW, huH), 2.f, Color(180, 220, 225, 255), 1.f);
            bool huClick = Clicked(huX, huY - 4.f, huW, huH + 8.f);
            if (huClick) g_colorDragMode = 2;
            if (huClick || (g_colorDragMode == 2 && g_mdown)) {
                float pmx = huClick ? (float)g_clickX : (float)g_mx;
                g_colorHue = std::max(0.f, std::min(359.5f, ((pmx - huX) / huW) * 359.5f));
                *item.ptr = HsvToRgb(g_colorHue, g_colorSat, g_colorVal);
                if (!g_mdown) g_colorDragMode = 0;
            }
            float hKnob = huX + (g_colorHue / 360.f) * huW;
            FillRound(g, RectF(hKnob - 3.f, huY - 3.f, 6.f, huH + 6.f), 2.f, Color(255, 255, 255, 255));
            StrokeRound(g, RectF(hKnob - 3.f, huY - 3.f, 6.f, huH + 6.f), 2.f, Color(220, 0, 0, 0), 1.f);

            float pyPrev = huY + huH + 14.f;
            int curRgb = *item.ptr;
            FillRound(g, RectF(sqX, pyPrev, 54.f, 36.f), 6.f, RgbColor(curRgb, 255));
            StrokeRound(g, RectF(sqX + 0.5f, pyPrev + 0.5f, 53.f, 35.f), 6.f, Color(220, 255, 255, 255), 1.f);
            wchar_t hexBuf[64];
            swprintf(hexBuf, 64, L"#%06X   (%d, %d, %d)", curRgb & 0xFFFFFF,
                     (curRgb >> 16) & 0xFF, (curRgb >> 8) & 0xFF, curRgb & 0xFF);
            Text(g, hexBuf, RectF(sqX + 64.f, pyPrev, sqW - 64.f, 36.f), ValueC(), g_fontS);

            static const int kPresets[12] = {
                0xFF4E68, 0xFF8C32, 0xFFD84A, 0x48FF8A, 0x38F2C8, 0x38BDF8,
                0x5288FF, 0x9B6BFF, 0xE85DFF, 0xFF66B2, 0xFFFFFF, 0xB8C2E0
            };
            float psY = pyPrev + 46.f;
            float cellW = (sqW - 5.f * 6.f) / 6.f;
            for (int p = 0; p < 12; ++p) {
                float px = sqX + (p % 6) * (cellW + 6.f);
                float py2 = psY + (p / 6) * 32.f;
                bool pHov = MouseIn(px, py2, cellW, 26.f);
                FillRound(g, RectF(px, py2, cellW, 26.f), 5.f, RgbColor(kPresets[p], 255));
                StrokeRound(g, RectF(px + 0.5f, py2 + 0.5f, cellW - 1.f, 25.f), 5.f,
                            pHov ? Color(255, 255, 255, 255) : Color(150, 255, 255, 255), pHov ? 1.8f : 1.f);
                if (Clicked(px, py2, cellW, 26.f)) {
                    *item.ptr = kPresets[p];
                    RgbToHsv(*item.ptr, g_colorHue, g_colorSat, g_colorVal);
                    g_colorDragMode = 0;
                }
            }

            float btnY = psY + 72.f;
            float bw2 = (sqW - 8.f) * 0.5f;
            static bool g_rstOneCol = false, g_closeCol = false;
            Button(g, sqX, btnY, bw2, T(L"重置此项", L"重置此項", L"Reset"), &g_rstOneCol);
            Button(g, sqX + bw2 + 8.f, btnY, bw2, T(L"关闭", L"關閉", L"Close"), &g_closeCol);
            if (g_rstOneCol) {
                g_rstOneCol = false;
                *item.ptr = item.defRgb;
                RgbToHsv(*item.ptr, g_colorHue, g_colorSat, g_colorVal);
            }
            if (g_closeCol) {
                g_closeCol = false;
                g_colorPickIdx = -1;
                g_colorDragMode = 0;
            }
        }
    } else if (g_tab == 10) {
        Sec(T(L"循环模式 (自动继承连续血量与刷怪数)", L"循環模式 (自動繼承連續血量與刷怪數)", L"Endless Loop (Continuous HP & Count)"));
        Tog(T(L"循环模式 (第25回合后跳回第1回合)", L"循環模式 (第25回合後跳回第1回合)", L"Loop Mode (Wrap Round 25 -> 1)"), &C.loopMode);
        cy += 8.f;
        int curR = (G.waves && UnityAlive(G.waves) && !IsBadReadPtr(G.waves, 0x220)) ? Rd<int>(G.waves, OFF_W_CURROUND) : 0;
        int cyc = (int)g_loopCycles;
        int effR = curR + cyc * 25;
        float estHp = (effR <= 26) ? (270.f * powf(1.088f, (float)std::max(0, effR - 1))) : (2385.8f * powf(1.10f, (float)(effR - 26)));
        int estCnt = (effR <= 26) ? std::max(5, 5 + effR * 4) : std::min(500, (int)roundf(98.f * powf(1.045f, (float)(effR - 26))));
        FillRound(g, RectF(cx, cy, colW, 146.f), 10.f, Color(255, 24, 27, 38));
        StrokeRound(g, RectF(cx + 0.5f, cy + 0.5f, colW - 1.f, 145.f), 10.f, Color(140, 148, 128, 255), 1.2f);
        Text(g, T(L"循环状态与连续缩放", L"循環狀態與連續縮放", L"Loop Status & Scaling"), RectF(cx + 16.f, cy + 12.f, colW - 32.f, 24.f), SecC(), g_fontSB);
        Text(g, C.loopMode ? T(L"当前状态: 已开启 (无限循环 + 血量/刷怪数连续继承)", L"目前狀態: 已開啟 (無限循環 + 血量/刷怪數連續繼承)", L"Status: Active (Continuous HP & Count Scaling)")
                           : T(L"当前状态: 未开启", L"目前狀態: 未開啟", L"Status: Off"),
             RectF(cx + 16.f, cy + 40.f, colW - 32.f, 24.f), C.loopMode ? ValueC() : DimC(), g_fontS);
        wchar_t lbuf[160];
        swprintf(lbuf, 160, T(L"第 %d 回合  |  已循环 %d 轮 (等效 R%d)  |  预估血量 %.0f  数量 ~%d",
                              L"第 %d 回合  |  已循環 %d 輪 (等效 R%d)  |  預估血量 %.0f  數量 ~%d",
                              L"R%d | Cycles %d (Eff R%d) | Est HP %.0f | Cnt ~%d"), curR, cyc, effR, estHp, estCnt);
        Text(g, lbuf, RectF(cx + 16.f, cy + 68.f, colW - 32.f, 24.f), TextC(), g_fontS);
        Button(g, cx + 16.f, cy + 98.f, 180.f, T(L"重置循环轮数", L"重置循環輪數", L"Reset Cycles"), &g_resetLoopCyclesFire);
        cy += 160.f;
        Sec(T(L"飞天与穿墙", L"飛天與穿牆", L"Fly & Noclip"));
        if (!g_mpIsHost && g_hostPolicyAntiFly) {
            C.fly = false;
            DrawAntiFlyNotice(g, cx, cy, colW); cy += 42.f;
            LockedToggle(g, cx, cy, colW, T(L"飞天 (PgUp 上飞 / PgDn 下飞)", L"飛天 (PgUp 上飛 / PgDn 下飛)", L"Fly (PgUp Up / PgDn Down)")); cy += rowT;
        } else {
            Tog(T(L"飞天 (PgUp 上飞 / PgDn 下飞)", L"飛天 (PgUp 上飛 / PgDn 下飛)", L"Fly (PgUp Up / PgDn Down)"), &C.fly);
        }
        Tog(T(L"穿墙 (无视墙壁碰撞)", L"穿牆 (無視牆壁碰撞)", L"Noclip (Ignore Wall Collisions)"), &C.noclip);
        SldR(T(L"飞天速度", L"飛天速度", L"Fly Speed"), &C.flySpeed, 2.f, 40.f, L"%.0f", 12.f);
    } else if (g_tab == 12) {
        // ---- Tab 12: Enemy Summon (Normal vs Elite/Boss + Custom Quantity) ----
        Sec(T(L"敌人召唤 (区分普通怪与精英怪)", L"敵人召喚 (區分普通怪與菁英怪)", L"Enemy Summon (Normal & Elite)"));
        float catW = (colW - 8.f) * 0.5f;
        static bool g_sumCatBtn[2] = {};
        Button(g, cx, cy, catW, C.summonCat == 0 ? T(L"● 普通怪 (3)", L"● 普通怪 (3)", L"● Normal (3)") : T(L"普通怪 (3)", L"普通怪 (3)", L"Normal (3)"), &g_sumCatBtn[0]);
        Button(g, cx + catW + 8.f, cy, catW, C.summonCat == 1 ? T(L"● 精英怪 / BOSS (5)", L"● 菁英怪 / BOSS (5)", L"● Elite / Boss (5)") : T(L"精英怪 / BOSS (5)", L"菁英怪 / BOSS (5)", L"Elite / Boss (5)"), &g_sumCatBtn[1]);
        if (g_sumCatBtn[0]) { g_sumCatBtn[0] = false; C.summonCat = 0; C.summonType = 0; }
        if (g_sumCatBtn[1]) { g_sumCatBtn[1] = false; C.summonCat = 1; C.summonType = 0; }
        cy += rowB + 4.f;

        static const wchar_t* kNormSC[3] = { L"普通僵尸 (标准步行)", L"狂奔僵尸 (高速冲刺)", L"巨型普通僵尸 (1.45倍体型)" };
        static const wchar_t* kNormTC[3] = { L"普通殭屍 (標準步行)", L"狂奔殭屍 (高速衝刺)", L"巨型普通殭屍 (1.45倍體型)" };
        static const wchar_t* kNormEN[3] = { L"Standard Zombie", L"Sprinter Zombie (Fast)", L"Giant Zombie (1.45x Scale)" };
        static const wchar_t* kElSC[5] = { L"LOPE (长臂跳跃精英)", L"SKITTER (高速爬行精英)", L"BLOATER (自爆胖子精英)", L"COURIER (信使精英)", L"BOSS (巨兽 Juggernaut)" };
        static const wchar_t* kElTC[5] = { L"LOPE (長臂跳躍菁英)", L"SKITTER (高速爬行菁英)", L"BLOATER (自爆胖子菁英)", L"COURIER (信使菁英)", L"BOSS (巨獸 Juggernaut)" };
        static const wchar_t* kElEN[5] = { L"LOPE (Leaper Elite)", L"SKITTER (Crawler Elite)", L"BLOATER (Exploder Elite)", L"COURIER (Courier Elite)", L"BOSS (Juggernaut)" };

        int cntOpts = (C.summonCat == 0) ? 3 : 5;
        if (C.summonType < 0 || C.summonType >= cntOpts) C.summonType = 0;
        static bool s_sumFire[5] = {};
        for (int i = 0; i < cntOpts; ++i) {
            const wchar_t* lb = (C.summonCat == 0) ? T(kNormSC[i], kNormTC[i], kNormEN[i]) : T(kElSC[i], kElTC[i], kElEN[i]);
            SelectButton(g, cx, cy, colW, lb, C.summonType == i, &s_sumFire[i]);
            if (s_sumFire[i]) { s_sumFire[i] = false; C.summonType = i; }
            cy += rowB;
        }

        // Right card: quantity + summon button
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            bool lockedSum = (!g_mpIsHost && g_hostPolicyAntiCrash);
            FillRound(g, RectF(rx, ry, rw, lockedSum ? 336.f : 290.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, (lockedSum ? 335.f : 289.f)), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"召唤配置", L"召喚設定", L"Summon Settings"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            const wchar_t* selName = (C.summonCat == 0) ? T(kNormSC[C.summonType], kNormTC[C.summonType], kNormEN[C.summonType])
                                                        : T(kElSC[C.summonType], kElTC[C.summonType], kElEN[C.summonType]);
            Text(g, selName, RectF(rx + 14.f, ry + 42.f, rw - 28.f, 26.f), ValueC(), g_fontSB);
            float maxQty = (C.summonCat == 0) ? 50.f : 20.f;
            if (C.summonCount > maxQty) C.summonCount = maxQty;
            NumericInputReset(g, rx + 14.f, ry + 78.f, rw - 28.f,
                              (C.summonCat == 0) ? T(L"召唤数量 (1-50)", L"召喚數量 (1-50)", L"Count (1-50)")
                                                 : T(L"召唤数量 (1-20)", L"召喚數量 (1-20)", L"Count (1-20)"),
                              &C.summonCount, 1.f, maxQty, 1.f, L"");
            if (lockedSum) {
                DrawAntiCrashNotice(g, rx + 14.f, ry + 142.f, rw - 28.f);
                LockedButton(g, rx + 14.f, ry + 186.f, rw - 28.f, T(L"立即召唤到面前", L"立即召喚到面前", L"Summon In Front"));
            } else {
                Button(g, rx + 14.f, ry + 146.f, rw - 28.f, T(L"立即召唤到面前", L"立即召喚到面前", L"Summon In Front"), &g_summonFire);
            }
            TextWrap(g, T(L"怪物会在玩家正前方 5–8 米扇形位置安全生成（严格主线程执行），不会覆盖波次精英种类选项。",
                          L"怪物會在玩家正前方 5–8 公尺扇形位置安全生成（嚴格主執行緒執行），不會覆蓋波次菁英種類選項。",
                          L"Spawns safely 5-8m ahead of you on the main thread without altering wave elite settings."),
                     RectF(rx + 14.f, ry + (lockedSum ? 236.f : 202.f), rw - 28.f, 82.f), DimC(), g_fontS);
        }
    } else if (g_tab == 13) {
        // ---- Tab 13: Multiplayer -> Players (Bulk + Targeted Single-Player Controls + Clickable Room List) ----
        MpSnapshot ms; CopyMpSnapshot(&ms);
        if (ms.players.empty()) {
            g_mpSelPtr = nullptr; g_mpSelSteamId = 0; g_mpSelName.clear(); g_mpSelHasMod = false; g_mpSelIsMe = false; g_mpSelIdx = -1;
        } else {
            int foundIdx = -1;
            for (size_t i = 0; i < ms.players.size(); ++i) {
                if ((g_mpSelPtr && ms.players[i].npPtr == g_mpSelPtr) ||
                    (g_mpSelSteamId && ms.players[i].steamId == g_mpSelSteamId)) { foundIdx = (int)i; break; }
            }
            if (foundIdx < 0) {
                foundIdx = 0;
                for (size_t i = 0; i < ms.players.size(); ++i) {
                    if (!ms.players[i].isMe) { foundIdx = (int)i; break; }
                }
            }
            g_mpSelIdx = foundIdx;
            g_mpSelPtr = ms.players[foundIdx].npPtr;
            g_mpSelSteamId = ms.players[foundIdx].steamId;
            g_mpSelName = ms.players[foundIdx].name;
            g_mpSelHasMod = ms.players[foundIdx].hasMod;
            g_mpSelIsMe = ms.players[foundIdx].isMe;
        }
        bool hasSelPl = (g_mpSelIdx >= 0 && g_mpSelIdx < (int)ms.players.size());
        bool selIsMe = hasSelPl && ms.players[g_mpSelIdx].isMe;
        bool selFrozen = hasSelPl && ms.players[g_mpSelIdx].frozen;
        bool selSpec = hasSelPl && (g_spectateNp != nullptr && g_spectateNp == ms.players[g_mpSelIdx].npPtr);

        Sec(T(L"玩家批量控制 (联机)", L"玩家批次控制 (連線)", L"Bulk Player Controls (Co-op)"));
        bool lockedMp = (!g_mpIsHost && g_hostPolicyAntiCrash);
        if (lockedMp) {
            DrawAntiCrashNotice(g, cx, cy, colW); cy += 42.f;
            float hw = (colW - 8.f) * 0.5f;
            LockedButton(g, cx, cy, hw, T(L"所有人传送到我", L"所有人傳送到我", L"TP All To Me"));
            LockedButton(g, cx + hw + 8.f, cy, hw, T(L"冻结所有玩家", L"凍結所有玩家", L"Freeze All")); cy += rowB;
            LockedButton(g, cx, cy, hw, T(L"解冻所有玩家", L"解凍所有玩家", L"Unfreeze All"));
            LockedButton(g, cx + hw + 8.f, cy, hw, T(L"杀死所有玩家", L"殺死所有玩家", L"Kill All")); cy += rowB + 8.f;
        } else {
            float hw = (colW - 8.f) * 0.5f;
            Button(g, cx, cy, hw, T(L"所有人传送到我", L"所有人傳送到我", L"TP All To Me"), &g_mpTpAllFire);
            Button(g, cx + hw + 8.f, cy, hw, T(L"冻结所有玩家", L"凍結所有玩家", L"Freeze All"), &g_mpFreezeAllFire); cy += rowB;
            Button(g, cx, cy, hw, T(L"解冻所有玩家", L"解凍所有玩家", L"Unfreeze All"), &g_mpUnfreezeAllFire);
            Button(g, cx + hw + 8.f, cy, hw, T(L"杀死所有玩家", L"殺死所有玩家", L"Kill All"), &g_mpKillAllFire); cy += rowB + 8.f;
        }

        // Left Column Bottom Card: Targeted Single-Player Controls (Support ALWAYS allowed; Control guarded by AntiCrash)
        {
            float cardH = lockedMp ? 386.f : 344.f;
            FillRound(g, RectF(cx, cy, colW, cardH), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(cx + 0.5f, cy + 0.5f, colW - 1.f, cardH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"选中玩家定向操作 (右侧点选)", L"選中玩家定向操作 (右側點選)", L"Selected Player Actions (Click Right)"),
                 RectF(cx + 14.f, cy + 10.f, colW - 28.f, 24.f), SecC(), g_fontSB);
            float py = cy + 38.f;
            if (hasSelPl) {
                const auto& sp = ms.players[g_mpSelIdx];
                const wchar_t* stTxt = (sp.lifeState == 1) ? T(L"倒地!", L"倒地!", L"DOWNED!")
                    : ((sp.lifeState == 2 || !sp.alive) ? T(L"已死亡", L"已死亡", L"DEAD") : T(L"存活", L"存活", L"Alive"));
                wchar_t ib[160];
                float dist = sp.hasPos ? V3Len(V3Sub(sp.pos, g_camPos)) : 0.f;
                swprintf(ib, 160, L"%ls  |  HP %.0f/%.0f  |  %ls  |  %.0fm", Widen(sp.name).c_str(), sp.hp, sp.maxHp, stTxt, dist);
                Text(g, ib, RectF(cx + 14.f, py, colW - 28.f, 22.f), ValueC(), g_fontSB);
            } else {
                Text(g, T(L"暂无选中玩家 (联机进局后自动列出)", L"暫無選中玩家 (連線進局後自動列出)", L"No player selected (auto-listed in co-op)"),
                     RectF(cx + 14.f, py, colW - 28.f, 22.f), DimC(), g_fontS);
            }
            py += 28.f;
            Text(g, T(L"辅助操作 (非房主始终可用)", L"輔助操作 (非房主始終可用)", L"Support Ops (Always Available)"),
                 RectF(cx + 14.f, py, colW - 28.f, 20.f), Color(255, 118, 235, 255), g_fontS);
            py += 24.f;
            float hw = (colW - 36.f) * 0.5f;
            Button(g, cx + 14.f, py, hw, T(L"传送到他身边", L"傳送到他身邊", L"Teleport To Player"), &g_mpSingleTpToFire);
            Button(g, cx + 14.f + hw + 8.f, py, hw, T(L"单独复活 / 满血", L"單獨復活 / 滿血", L"Revive & Full Heal"), &g_mpSingleReviveFire);
            py += rowB;
            Button(g, cx + 14.f, py, hw, T(L"给队友加点 +5000", L"給隊友加點 +5000", L"Give +5000 Points"), &g_mpSinglePtsFire);
            const wchar_t* specLb = selSpec
                ? T(L"退出队友观战", L"退出隊友觀戰", L"Stop Spectating")
                : T(L"临时观战此玩家", L"臨時觀戰此玩家", L"Spectate Player");
            Button(g, cx + 14.f + hw + 8.f, py, hw, specLb, &g_mpSingleSpecFire);
            if (g_mpSingleSpecFire) {
                g_mpSingleSpecFire = false;
                if (selSpec) {
                    g_spectateNp = nullptr; g_spectateName.clear();
                    SetMpToast(T(L"已退出队友观战", L"已退出隊友觀戰", L"Stopped spectating"), 2500);
                } else if (hasSelPl && !selIsMe && ms.players[g_mpSelIdx].npPtr) {
                    C.freecamOn = false;
                    g_spectateNp = ms.players[g_mpSelIdx].npPtr;
                    g_spectateName = ms.players[g_mpSelIdx].name;
                    SetMpToast(T(L"已切换至队友观战视角（再点退出）", L"已切換至隊友觀戰視角（再點退出）", L"Spectating teammate (click again to exit)"), 3500);
                } else {
                    SetMpToast(T(L"请选择一名其他队友再开启观战", L"請選擇一名其他隊友再開啟觀戰", L"Select another teammate to spectate"), 2500);
                }
            }
            py += rowB + 4.f;
            FillRound(g, RectF(cx + 14.f, py, colW - 28.f, 1.f), 0.5f, Color(65, 255, 255, 255));
            py += 8.f;
            Text(g, T(L"控制操作 (受房主防崩溃策略约束)", L"控制操作 (受房主防崩潰策略約束)", L"Control Ops (Host Anti-Crash Guarded)"),
                 RectF(cx + 14.f, py, colW - 28.f, 20.f), DimC(), g_fontS);
            py += 24.f;
            const wchar_t* frzLb = selFrozen
                ? T(L"解除单人冻结", L"解除單人凍結", L"Unfreeze Player")
                : T(L"单人冻结定身", L"單人凍結定身", L"Freeze Player");
            if (lockedMp) {
                DrawAntiCrashNotice(g, cx + 14.f, py, colW - 28.f); py += 42.f;
                LockedButton(g, cx + 14.f, py, hw, T(L"拉他到我身边", L"拉他到我身邊", L"Pull To Me"));
                LockedButton(g, cx + 14.f + hw + 8.f, py, hw, frzLb); py += rowB;
                LockedButton(g, cx + 14.f, py, colW - 28.f, T(L"单人击杀选中玩家", L"單人擊殺選中玩家", L"Kill Selected Player"));
            } else {
                Button(g, cx + 14.f, py, hw, T(L"拉他到我身边", L"拉他到我身邊", L"Pull To Me"), &g_mpSinglePullFire);
                Button(g, cx + 14.f + hw + 8.f, py, hw, frzLb, &g_mpSingleFreezeFire); py += rowB;
                Button(g, cx + 14.f, py, colW - 28.f, T(L"单人击杀选中玩家", L"單人擊殺選中玩家", L"Kill Selected Player"), &g_mpSingleKillFire);
            }
            py += rowB + 2.f;
            std::wstring toast; DWORD until = 0;
            if (g_bmCsInit) { EnterCriticalSection(&g_bmCs); toast = g_mpToast; until = g_mpToastUntil; LeaveCriticalSection(&g_bmCs); }
            if (!toast.empty() && GetTickCount() < until) {
                Text(g, toast.c_str(), RectF(cx + 14.f, py, colW - 28.f, 24.f), ValueC(), g_fontS, true);
            }
        }

        // Right column: Clickable Live Room Player List + Status + MOD Detection
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            float rh = mh - hh - subH - 40.f;
            FillRound(g, RectF(rx, ry, rw, rh), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, rh - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"房间玩家列表 (点击选中目标)", L"房間玩家列表 (點擊選中目標)", L"Room Players (Click to Select)"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            wchar_t roleBuf[128];
            swprintf(roleBuf, 128, T(L"身份: %ls  |  大厅: %ls  |  人数: %d", L"身份: %ls  |  大廳: %ls  |  人數: %d", L"Role: %ls | Lobby: %ls | Count: %d"),
                     ms.isHost ? T(L"房主", L"房主", L"Host") : T(L"客机", L"客機", L"Client"),
                     ms.inLobby ? T(L"已连接", L"已連線", L"Online") : T(L"单人/离线", L"單人/離線", L"Solo"),
                     (int)ms.players.size());
            Text(g, roleBuf, RectF(rx + 14.f, ry + 40.f, rw - 28.f, 22.f), ValueC(), g_fontS);
            wchar_t polBuf[128];
            swprintf(polBuf, 128, T(L"当前策略: 防飞[%ls]  防崩溃[%ls]", L"目前策略: 防飛[%ls]  防崩潰[%ls]", L"Policy: AntiFly[%ls] AntiCrash[%ls]"),
                     ms.policyAntiFly ? T(L"开", L"開", L"ON") : T(L"关", L"關", L"OFF"),
                     ms.policyAntiCrash ? T(L"开", L"開", L"ON") : T(L"关", L"關", L"OFF"));
            Text(g, polBuf, RectF(rx + 14.f, ry + 64.f, rw - 28.f, 22.f), DimC(), g_fontS);
            FillRound(g, RectF(rx + 14.f, ry + 92.f, rw - 28.f, 1.f), 0.5f, Color(75, 255, 255, 255));

            float py = ry + 102.f;
            if (ms.players.empty()) {
                Text(g, T(L"暂无联机玩家 (加入或创建 Steam 房间后自动读取)", L"暫無連線玩家 (加入或建立 Steam 房間後自動讀取)", L"No co-op players yet (auto-reads in Steam lobby)"),
                     RectF(rx + 14.f, py, rw - 28.f, 44.f), DimC(), g_fontS);
            } else {
                for (size_t i = 0; i < ms.players.size() && py + 58.f < ry + rh - 10.f; ++i) {
                    const auto& p = ms.players[i];
                    bool isSel = ((int)i == g_mpSelIdx);
                    bool hov = MouseIn(rx + 12.f, py, rw - 24.f, 52.f);
                    Color bgCol = isSel ? Color(255, 48, 42, 86) : (hov ? Color(255, 36, 40, 58) : (p.hasMod ? Color(255, 26, 38, 52) : Color(255, 28, 31, 44)));
                    Color bdCol = isSel ? Accent(255) : (p.lifeState == 1 ? Color(235, 255, 76, 88) : (p.hasMod ? ValueC() : Color(70, 255, 255, 255)));
                    FillRound(g, RectF(rx + 12.f, py, rw - 24.f, 52.f), 8.f, bgCol);
                    StrokeRound(g, RectF(rx + 12.5f, py + 0.5f, rw - 25.f, 51.f), 8.f, bdCol, isSel ? 1.8f : 1.0f);
                    std::wstring wnm = isSel ? L"▸ " : L"";
                    wnm += Widen(p.name);
                    if (p.isHost) wnm += T(L" [房主]", L" [房主]", L" [Host]");
                    if (p.isMe)   wnm += T(L" (我)", L" (我)", L" (Me)");
                    Text(g, wnm.c_str(), RectF(rx + 20.f, py + 4.f, rw - 130.f, 22.f), TextC(), g_fontSB);
                    const wchar_t* badge = p.hasMod ? T(L"MOD ON", L"MOD ON", L"MOD ON") : T(L"原版", L"原版", L"Vanilla");
                    Text(g, badge, RectF(rx + rw - 114.f, py + 4.f, 96.f, 22.f), p.hasMod ? ValueC() : DimC(), g_fontS, false, true);

                    wchar_t sub[128];
                    const wchar_t* st = (p.lifeState == 1) ? T(L"倒地求救!", L"倒地求救!", L"DOWNED!")
                        : ((p.lifeState == 2 || !p.alive) ? T(L"已阵亡", L"已陣亡", L"BledOut") : T(L"正常", L"正常", L"Up"));
                    float dist = p.hasPos ? V3Len(V3Sub(p.pos, g_camPos)) : 0.f;
                    swprintf(sub, 128, L"HP %.0f  |  %ls%ls  |  %.0fm",
                             p.hp, st, p.frozen ? T(L" [冻结]", L" [凍結]", L" [FRZ]") : L"", dist);
                    Text(g, sub, RectF(rx + 20.f, py + 27.f, rw - 40.f, 20.f),
                         p.lifeState == 1 ? Color(255, 255, 110, 118) : DimC(), g_fontS);

                    if (Clicked(rx + 12.f, py, rw - 24.f, 52.f)) {
                        g_mpSelIdx = (int)i;
                        g_mpSelPtr = p.npPtr;
                        g_mpSelSteamId = p.steamId;
                        g_mpSelName = p.name;
                        g_mpSelHasMod = p.hasMod;
                        g_mpSelIsMe = p.isMe;
                    }
                    py += 58.f;
                }
            }
        }
    } else if (g_tab == 14) {
        // ---- Tab 14: Multiplayer -> Fun & Protections (Anti-Aim + Avatar Look + Host Protections + Third Person) ----
        Sec(T(L"反自瞄 (他人视角头朝地 + 360°旋转)", L"反自瞄 (他人視角頭朝地 + 360°旋轉)", L"Anti-Aim (Remote Spin & Pitch)"));
        Tog(T(L"反自瞄", L"反自瞄", L"Enable Anti-Aim"), &C.antiAim);
        SldR(T(L"Yaw 速度", L"Yaw 速度", L"Yaw Speed"), &C.aaYawSpeed, 0.f, 2000.f, L"%.0f", 500.f);
        SldR(T(L"基础 Yaw", L"基礎 Yaw", L"Base Yaw"),  &C.aaBaseYaw, -180.f, 180.f, L"%.0f", 0.f);
        SldR(T(L"最大 Yaw", L"最大 Yaw", L"Max Yaw"),   &C.aaMaxYaw,  -180.f, 180.f, L"%.0f", 180.f);
        SldR(T(L"最小 Yaw", L"最小 Yaw", L"Min Yaw"),   &C.aaMinYaw,  -180.f, 180.f, L"%.0f", -180.f);
        SldR(T(L"Pitch (-90 头朝地)", L"Pitch (-90 頭朝地)", L"Pitch (-90 Look Down)"), &C.aaPitch, -90.f, 90.f, L"%.0f", -90.f);

        // Left Column Bottom Card: v3.7 Avatar Look Customization (7 LookPiece toggles + 6 color presets + Apply/Reset)
        {
            float ly = cy + 6.f;
            float lCardH = 296.f;
            FillRound(g, RectF(cx, ly, colW, lCardH), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(cx + 0.5f, ly + 0.5f, colW - 1.f, lCardH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"角色外观换装 (联机 + 本地第三视角同步)", L"角色外觀換裝 (連線 + 本機第三視角同步)", L"Avatar Look Customizer (Co-op + 3rd Person)"),
                 RectF(cx + 14.f, ly + 10.f, colW - 28.f, 24.f), SecC(), g_fontSB);
            const wchar_t* kPieceLb[7] = {
                T(L"兜帽", L"兜帽", L"Hood"),
                T(L"护目镜", L"護目鏡", L"Goggles"),
                T(L"战术背心", L"戰術背心", L"Vest"),
                T(L"枪套", L"槍套", L"Holster"),
                T(L"护腕", L"護腕", L"Wraps"),
                T(L"臂带", L"臂帶", L"Bands"),
                T(L"围巾", L"圍巾", L"Scarf")
            };
            float pby = ly + 40.f;
            for (int r = 0; r < 2; ++r) {
                int cnt = (r == 0) ? 4 : 3;
                int start = (r == 0) ? 0 : 4;
                float bw = (colW - 28.f - (cnt - 1) * 6.f) / (float)cnt;
                for (int k = 0; k < cnt; ++k) {
                    int idx = start + k;
                    float bx = cx + 14.f + k * (bw + 6.f);
                    bool on = g_lookPieces[idx];
                    bool hov = MouseIn(bx, pby, bw, 32.f);
                    FillRound(g, RectF(bx, pby, bw, 32.f), 7.f, on ? Color(255, 58, 48, 108) : (hov ? Color(255, 40, 44, 62) : Color(255, 30, 33, 46)));
                    StrokeRound(g, RectF(bx + 0.5f, pby + 0.5f, bw - 1.f, 31.f), 7.f, on ? Accent(240) : Color(80, 145, 155, 190), 1.1f);
                    wchar_t pb[40]; swprintf(pb, 40, L"%ls %ls", on ? L"✓" : L"✕", kPieceLb[idx]);
                    Text(g, pb, RectF(bx, pby, bw, 32.f), on ? TextC() : DimC(), g_fontS, true);
                    if (Clicked(bx, pby, bw, 32.f)) g_lookPieces[idx] = !g_lookPieces[idx];
                }
                pby += 38.f;
            }
            Text(g, T(L"配色主题预设", L"配色主題預設", L"Color Theme Presets"), RectF(cx + 14.f, pby + 2.f, colW - 28.f, 20.f), DimC(), g_fontS);
            pby += 24.f;
            const wchar_t* kThemeLb[6] = {
                T(L"战术暗紫", L"戰術暗紫", L"Violet Ops"),
                T(L"绯红突击", L"緋紅突擊", L"Crimson"),
                T(L"极地幽灵", L"極地幽靈", L"Arctic"),
                T(L"特战橄榄", L"特戰橄欖", L"Olive"),
                T(L"黑金涂装", L"黑金塗裝", L"BlackGold"),
                T(L"赛博霓虹", L"賽博霓虹", L"CyberNeon")
            };
            for (int r = 0; r < 2; ++r) {
                float bw = (colW - 28.f - 12.f) / 3.f;
                for (int k = 0; k < 3; ++k) {
                    int idx = r * 3 + k;
                    float bx = cx + 14.f + k * (bw + 6.f);
                    bool act = (C.lookPreset == idx);
                    bool hov = MouseIn(bx, pby, bw, 32.f);
                    FillRound(g, RectF(bx, pby, bw, 32.f), 7.f, act ? Accent(215) : (hov ? Color(255, 42, 46, 66) : Color(255, 30, 33, 46)));
                    StrokeRound(g, RectF(bx + 0.5f, pby + 0.5f, bw - 1.f, 31.f), 7.f, act ? ValueC() : Color(80, 145, 155, 190), 1.1f);
                    Text(g, kThemeLb[idx], RectF(bx, pby, bw, 32.f), act ? TextC() : DimC(), g_fontS, true);
                    if (Clicked(bx, pby, bw, 32.f)) C.lookPreset = idx;
                }
                pby += 38.f;
            }
            pby += 6.f;
            float hw = (colW - 36.f) * 0.5f;
            Button(g, cx + 14.f, pby, hw, T(L"立即应用外观", L"立即套用外觀", L"Apply Look Now"), &g_lookApplyFire);
            Button(g, cx + 14.f + hw + 8.f, pby, hw, T(L"还原默认外观", L"還原預設外觀", L"Reset Look"), &g_lookResetFire);
            {
                std::wstring toast; DWORD until = 0;
                if (g_bmCsInit) { EnterCriticalSection(&g_bmCs); toast = g_mpToast; until = g_mpToastUntil; LeaveCriticalSection(&g_bmCs); }
                if (!toast.empty() && GetTickCount() < until) {
                    Text(g, toast.c_str(), RectF(cx + 14.f, pby + 42.f, colW - 28.f, 22.f), ValueC(), g_fontS, true);
                }
            }
        }

        // Right column Top: Host Protections (Anti-Fly & Anti-Crash)
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            bool showNonHostWarn = (!g_mpIsHost && g_nonHostWarnUntil > GetTickCount());
            float hpCardH = showNonHostWarn ? 306.f : 266.f;
            FillRound(g, RectF(rx, ry, rw, hpCardH), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, hpCardH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"房主防护 (仅房主生效)", L"房主防護 (僅房主生效)", L"Host Protections"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float pcy = ry + 42.f;
            bool prevAf = C.antiFly, prevAc = C.antiCrash;
            Toggle(g, rx + 14.f, pcy, rw - 28.f, T(L"防飞 (禁非房主起飞)", L"防飛 (禁非房主起飛)", L"Anti-Fly (Block Fly)"), &C.antiFly); pcy += rowT;
            Toggle(g, rx + 14.f, pcy, rw - 28.f, T(L"防崩溃 (禁召唤/控怪/玩家)", L"防崩潰 (禁召喚/控怪/玩家)", L"Anti-Crash (Block Abuse)"), &C.antiCrash); pcy += rowT + 2.f;
            if (!g_mpIsHost) {
                if (C.antiFly && !prevAf)   { C.antiFly = false;   g_nonHostWarnKind = 1; g_nonHostWarnUntil = GetTickCount() + 5000; showNonHostWarn = true; }
                if (C.antiCrash && !prevAc) { C.antiCrash = false; g_nonHostWarnKind = 2; g_nonHostWarnUntil = GetTickCount() + 5000; showNonHostWarn = true; }
                if (C.antiFly)   C.antiFly = false;
                if (C.antiCrash) C.antiCrash = false;
            }
            if (showNonHostWarn) {
                FillRound(g, RectF(rx + 14.f, pcy, rw - 28.f, 34.f), 7.f, Color(255, 76, 30, 34));
                StrokeRound(g, RectF(rx + 14.5f, pcy + 0.5f, rw - 29.f, 33.f), 7.f, Color(230, 255, 118, 108), 1.1f);
                const wchar_t* wmsg = (g_nonHostWarnKind == 1)
                    ? T(L"检测到非房主：开启「防飞」无效果", L"偵測到非房主：開啟「防飛」無效果", L"Non-Host: Anti-Fly has no effect")
                    : T(L"检测到非房主：开启「防崩溃」无效果", L"偵測到非房主：開啟「防崩潰」無效果", L"Non-Host: Anti-Crash has no effect");
                Text(g, wmsg, RectF(rx + 20.f, pcy, rw - 40.f, 34.f), Color(255, 255, 195, 180), g_fontS, true);
                pcy += 40.f;
            }
            TextWrap(g, T(L"通过 Steam 大厅实时下发：\n• 防飞：禁用非房主飞天、无限冲刺/多段跳、跳跃/重力与传送\n• 防崩溃：禁用非房主召唤、控怪/吸怪/体型、刷Buff、直通Boss、拉人/冻结/击杀与变速（保留救援/世界透视/HUD）",
                          L"透過 Steam 大廳即時下發：\n• 防飛：停用非房主飛天、無限衝刺/多段跳、跳躍/重力與傳送\n• 防崩潰：停用非房主召喚、控怪/吸怪/體型、刷Buff、直通Boss、拉人/凍結/擊殺與變速（保留救援/世界透視/HUD）",
                          L"Synced via Steam Lobby:\n• Anti-Fly: blocks fly, air-dash/multi-jump, jump/gravity & teleport\n• Anti-Crash: blocks Summon, Enemy/Scale, Buff Spawn, Boss, Pull/Freeze/Kill & TimeScale (keeps Rescue/World ESP/HUD)"),
                     RectF(rx + 14.f, pcy, rw - 28.f, 122.f), DimC(), g_fontS);

            // Right column Bottom: Third Person Camera + Local 3D Body + Distance + FOV + Custom Hotkey
            float ty = ry + hpCardH + 14.f;
            FillRound(g, RectF(rx, ty, rw, 276.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ty + 0.5f, rw - 1.f, 275.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"第三视角 (本地3D模型 + 过肩镜头)", L"第三視角 (本機3D模型 + 過肩鏡頭)", L"Third Person (3D Body + Cam)"), RectF(rx + 14.f, ty + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float tcy = ty + 44.f;
            Toggle(g, rx + 14.f, tcy, rw - 28.f, T(L"开启第三视角", L"開啟第三視角", L"Enable Third Person"), &C.thirdPerson); tcy += rowT;
            {
                wchar_t kbuf[64];
                if (g_bindTpKey) {
                    swprintf(kbuf, 64, T(L"快捷键: 请按键 (DEL清除)...", L"快捷鍵: 請按鍵 (DEL清除)...", L"Hotkey: Press key (DEL clear)..."));
                } else if (C.tpKey > 0) {
                    swprintf(kbuf, 64, T(L"第三视角快捷键: [%ls] (全局生效)", L"第三視角快捷鍵: [%ls] (全域生效)", L"TP Hotkey: [%ls] (Global)"), VkDisplayName(C.tpKey));
                } else {
                    swprintf(kbuf, 64, T(L"第三视角快捷键: 未绑定 (点击设置)", L"第三視角快捷鍵: 未綁定 (點擊設定)", L"TP Hotkey: Unbound (Click to bind)"));
                }
                bool khov = MouseIn(rx + 14.f, tcy, rw - 28.f, 36.f);
                FillRound(g, RectF(rx + 14.f, tcy, rw - 28.f, 36.f), 8.f, g_bindTpKey ? Color(255, 190, 95, 45) : (khov ? Color(255, 58, 62, 88) : Color(255, 34, 38, 54)));
                StrokeRound(g, RectF(rx + 14.5f, tcy + 0.5f, rw - 29.f, 35.f), 8.f, g_bindTpKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
                Text(g, kbuf, RectF(rx + 20.f, tcy, rw - 40.f, 36.f), g_bindTpKey ? TextC() : (C.tpKey > 0 ? ValueC() : DimC()), g_fontS, true);
                if (Clicked(rx + 14.f, tcy, rw - 28.f, 36.f)) {
                    bool was = g_bindTpKey;
                    g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindFreecamKey = false; g_bindTimeKey = false; g_bindTpKey = !was;
                }
                tcy += 44.f;
            }
            SliderReset(g, rx + 14.f, tcy, rw - 28.f, T(L"视角距离 (拉远/拉近)", L"視角距離 (拉遠/拉近)", L"Camera Distance"), &C.tpDist, 1.f, 12.f, L"%.1fm", 3.8f); tcy += rowS;
            SliderReset(g, rx + 14.f, tcy, rw - 28.f, T(L"第三视角 FOV", L"第三視角 FOV", L"Third-Person FOV"), &C.tpFov, 45.f, 120.f, L"%.0f°", 95.f);
        }
    } else if (g_tab == 15) {
        // ---- Tab 15: Active Buff Spawner (主动 Buff) ----
        Sec(T(L"选择主动 Buff (7 种原版 Power-Up)", L"選擇主動 Buff (7 種原版 Power-Up)", L"Select Power-Up (7 Types)"));
        if (C.buffSel < 0 || C.buffSel > 6) C.buffSel = 0;
        static bool s_buffSelBtn[7] = {};
        for (int i = 0; i < 7; ++i) {
            wchar_t lb[128];
            swprintf(lb, 128, L"%ls%d. %ls", C.buffSel == i ? L"▸ " : L"", i + 1, BuffKindLabel(i));
            SelectButton(g, cx, cy, colW, lb, C.buffSel == i, &s_buffSelBtn[i]);
            if (s_buffSelBtn[i]) { s_buffSelBtn[i] = false; C.buffSel = i; }
            cy += rowB;
        }
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            bool lockedAc = (!g_mpIsHost && g_hostPolicyAntiCrash);
            float card1H = lockedAc ? 270.f : 230.f;
            FillRound(g, RectF(rx, ry, rw, card1H), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, card1H - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"主动释放 Buff", L"主動釋放 Buff", L"Spawn / Trigger Buff"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            Text(g, BuffKindLabel(C.buffSel), RectF(rx + 14.f, ry + 42.f, rw - 28.f, 24.f), ValueC(), g_fontSB);
            float bcy = ry + 74.f;
            if (lockedAc) {
                DrawAntiCrashNotice(g, rx + 14.f, bcy, rw - 28.f); bcy += 42.f;
                LockedButton(g, rx + 14.f, bcy, rw - 28.f, T(L"在脚下生成掉落 Buff", L"在腳下生成掉落 Buff", L"Drop Buff at Feet")); bcy += rowB;
                LockedButton(g, rx + 14.f, bcy, rw - 28.f, T(L"直接生效此 Buff", L"直接生效此 Buff", L"Instant Trigger Buff")); bcy += rowB;
            } else {
                Button(g, rx + 14.f, bcy, rw - 28.f, T(L"在脚下生成掉落 Buff", L"在腳下生成掉落 Buff", L"Drop Buff at Feet"), &g_buffDropFire); bcy += rowB;
                Button(g, rx + 14.f, bcy, rw - 28.f, T(L"直接生效此 Buff", L"直接生效此 Buff", L"Instant Trigger Buff"), &g_buffInstantFire); bcy += rowB;
            }
            TextWrap(g, T(L"严格主线程调用原版生成/生效逻辑，联机房主防崩溃可拦截。",
                          L"嚴格主執行緒呼叫原版生成/生效邏輯，連線房主防崩潰可攔截。",
                          L"Runs safely on main thread via native APIs; guarded by Host Anti-Crash."),
                     RectF(rx + 14.f, bcy + 4.f, rw - 28.f, 52.f), DimC(), g_fontS);

            float my = ry + card1H + 14.f;
            FillRound(g, RectF(rx, my, rw, 142.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, my + 0.5f, rw - 1.f, 141.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"场上掉落 Buff 吸附", L"場上掉落 Buff 吸附", L"Ground Power-Up Magnet"), RectF(rx + 14.f, my + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            Button(g, rx + 14.f, my + 44.f, rw - 28.f, T(L"一键吸附场上所有掉落 Buff", L"一鍵吸附場上所有掉落 Buff", L"Pull All Ground Power-Ups"), &g_buffMagnetFire);
            TextWrap(g, T(L"将地图上当前全部存活的掉落 Buff 拉到脚下拾取。",
                          L"將地圖上目前全部存活的掉落 Buff 拉到腳下拾取。",
                          L"Pulls every active ground Power-Up drop right to your feet."),
                     RectF(rx + 14.f, my + 90.f, rw - 28.f, 44.f), DimC(), g_fontS);
        }
    } else if (g_tab == 16) {
        // ---- Tab 16: Parkour (机动强化) ----
        bool lockedFly = (!g_mpIsHost && g_hostPolicyAntiFly);
        Sec(T(L"空中机动与跳跃重力", L"空中機動與跳躍重力", L"Air Mobility & Gravity"));
        if (lockedFly) {
            C.infAirDash = false; C.infDoubleJump = false; C.jumpMul = 1.f; C.gravityMul = 1.f;
            DrawAntiFlyNotice(g, cx, cy, colW); cy += 42.f;
            LockedToggle(g, cx, cy, colW, T(L"无限空中冲刺 / 零冷却", L"無限空中衝刺 / 零冷卻", L"Infinite Air Dash / No CD")); cy += rowT;
            LockedToggle(g, cx, cy, colW, T(L"无限多段跳", L"無限多段跳", L"Infinite Multi-Jump")); cy += rowT;
            LockedSlider(g, cx, cy, colW, T(L"跳跃高度倍率", L"跳躍高度倍率", L"Jump Height Multiplier"), L"x1.00"); cy += rowS;
            LockedSlider(g, cx, cy, colW, T(L"重力倍率 (越低越飘)", L"重力倍率 (越低越飄)", L"Gravity Multiplier"), L"x1.00"); cy += rowS;
        } else {
            Tog(T(L"无限空中冲刺 / 零冷却", L"無限空中衝刺 / 零冷卻", L"Infinite Air Dash / No CD"), &C.infAirDash);
            // Dash activation keybind row (default V, works with menu closed)
            {
                wchar_t dbuf[64];
                if (g_bindDashKey) {
                    swprintf(dbuf, 64, T(L"冲刺触发键: 请按下按键 (ESC取消)...", L"衝刺觸發鍵: 請按下按鍵 (ESC取消)...", L"Dash Key: Press key (ESC cancel)..."));
                } else {
                    swprintf(dbuf, 64, T(L"冲刺触发键: [%ls] (关菜单按住/点按触发)", L"衝刺觸發鍵: [%ls] (關選單點按觸發)", L"Dash Hotkey: [%ls] (Press to Dash)"), VkDisplayName(C.dashKey));
                }
                bool dhov = MouseIn(cx, cy, colW, 36.f);
                FillRound(g, RectF(cx, cy, colW, 36.f), 8.f, g_bindDashKey ? Color(255, 190, 95, 45) : (dhov ? Color(255, 58, 62, 88) : Color(255, 34, 38, 54)));
                StrokeRound(g, RectF(cx + 0.5f, cy + 0.5f, colW - 1.f, 35.f), 8.f, g_bindDashKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
                Text(g, dbuf, RectF(cx + 12.f, cy, colW - 24.f, 36.f), g_bindDashKey ? TextC() : ValueC(), g_fontS, true);
                if (Clicked(cx, cy, colW, 36.f)) {
                    bool was = g_bindDashKey;
                    g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false;
                    g_bindDashKey = !was;
                }
                cy += 42.f;
            }
            Tog(T(L"无限多段跳 (无需拿卡牌立即生效)", L"無限多段跳 (無需拿卡牌立即生效)", L"Infinite Multi-Jump (No Card Needed)"), &C.infDoubleJump);
            SldR(T(L"跳跃高度倍率", L"跳躍高度倍率", L"Jump Height Multiplier"), &C.jumpMul, 0.5f, 5.f, L"x%.2f", 1.f);
            SldR(T(L"重力倍率 (越低越飘)", L"重力倍率 (越低越飄)", L"Gravity Multiplier"), &C.gravityMul, 0.1f, 2.f, L"x%.2f", 1.f);
        }
        Sec(T(L"跑酷动作解锁", L"跑酷動作解鎖", L"Parkour Moves"));
        Tog(T(L"解锁全跑酷动作 (滑铲 / 蹬墙跑 / 砸地)", L"解鎖全跑酷動作 (滑鏟 / 蹬牆跑 / 砸地)", L"Unlock All Parkour (Slide / WallRun / Slam)"), &C.unlockAllParkour);

        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 290.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 289.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"机动强化说明", L"機動強化說明", L"Parkour Notes"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            FillRound(g, RectF(rx + 14.f, ry + 40.f, rw - 28.f, 1.f), 0.5f, Color(75, 255, 255, 255));
            TextWrap(g, T(L"• 无限空中冲刺：动态挂载原版 Hamuno 冲刺组件，关菜单按冲刺触发键（默认 V）即可沿移动/视角方向空中连冲。\n• 无限多段跳 & 全跑酷解锁：直接激活 HamunoPlayer 根对象组件，无需抽到对应强化牌即可使用，关闭即按实际持卡还原。\n• 重力倍率与「飞天模式」完全兼容；卸载或关闭 100% 还原基线。",
                          L"• 無限空中衝刺：動態掛載原版 Hamuno 衝刺組件，關選單按衝刺觸發鍵（預設 V）即可沿移動/視角方向空中連衝。\n• 無限多段跳 & 全跑酷解鎖：直接啟動 HamunoPlayer 根物件組件，無需抽到對應強化牌即可使用，關閉即按實際持卡還原。\n• 重力倍率與「飛天模式」完全相容；卸載或關閉 100% 還原基線。",
                          L"• Infinite Air Dash attaches native Hamuno Dash on HamunoPlayer; press Dash key (default V) in-game to air-dash with zero CD.\n• Multi-Jump & Unlock All Parkour work immediately without owning cards and restore to owned card state on OFF.\n• Gravity multiplier is Fly-mode compatible and restores 100% on OFF / END."),
                     RectF(rx + 14.f, ry + 50.f, rw - 28.f, 228.f), DimC(), g_fontS);
        }
    } else if (g_tab == 17) {
        // ---- Tab 17: World ESP (世界透视 — non-hosts always keep!) ----
        Sec(T(L"世界透视总控", L"世界透視總控", L"World ESP Master"));
        Tog(T(L"开启世界透视 (纯 C++ 投影)", L"開啟世界透視 (純 C++ 投影)", L"Enable World ESP"), &C.wesp);
        Tog(T(L"显示距离 (米)", L"顯示距離 (公尺)", L"Show Distance (m)"), &C.wespDist);
        SldR(T(L"最大显示距离", L"最大顯示距離", L"Max Distance"), &C.wespMaxDist, 20.f, 300.f, L"%.0fm", 120.f);
        Sec(T(L"透视分类 (默认关闭墙枪/贩卖机防杂乱)", L"透視分類 (預設關閉牆槍/販賣機防雜亂)", L"Categories"));
        Tog(T(L"神秘箱 (Mystery Box)", L"神秘箱 (Mystery Box)", L"Mystery Box"), &C.wespMysteryBox);
        Tog(T(L"电闸 (Power Switch)", L"電閘 (Power Switch)", L"Power Switch"), &C.wespPower);
        Tog(T(L"特长机 (Perk Machine)", L"特長機 (Perk Machine)", L"Perk Machines"), &C.wespPerk);
        Tog(T(L"升级台 (Upgrade Station)", L"升級台 (Upgrade Station)", L"Upgrade Station"), &C.wespUpgrade);
        Tog(T(L"场上掉落 Buff (Power-Up)", L"場上掉落 Buff (Power-Up)", L"Ground Power-Ups"), &C.wespPowerUp);
        Tog(T(L"彩蛋任务道具 (电话/祭坛/Boss入口)", L"彩蛋任務道具 (電話/祭壇/Boss入口)", L"Quest / Phone / Altar / Boss"), &C.wespQuest);
        Tog(T(L"墙枪 (Wall Buy · 默认关)", L"牆槍 (Wall Buy · 預設關)", L"Wall Buys (Default Off)"), &C.wespWallBuy);
        Tog(T(L"贩卖机 (Vending · 默认关)", L"販賣機 (Vending · 預設關)", L"Vending Machines (Default Off)"), &C.wespVending);

        WorldSnapshot wsnap;
        CopyWorldSnapshot(&wsnap);
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            static const int kLegRgb[WC_COUNT] = { 0xFFD84A, 0xFF8C32, 0x38BDF8, 0xC68BFF, 0x48FF8A, 0xFF66B2, 0xB8C8E0, 0x38F2C8 };
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 430.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 429.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"当前地图扫描统计", L"目前地圖掃描統計", L"Live Map Scan Summary"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            FillRound(g, RectF(rx + 14.f, ry + 40.f, rw - 28.f, 1.f), 0.5f, Color(75, 255, 255, 255));
            float ly = ry + 50.f;
            for (int c = 0; c < WC_COUNT; ++c) {
                SolidBrush dotBr(RgbColor(kLegRgb[c], 255));
                g.FillEllipse(&dotBr, (REAL)(rx + 16.f), (REAL)(ly + 8.f), (REAL)10.f, (REAL)10.f);
                Text(g, WorldCatLabel(c), RectF(rx + 34.f, ly, rw - 110.f, 26.f), WorldCatEnabled(c) ? TextC() : DimC(), g_fontS);
                wchar_t cbuf[32]; swprintf(cbuf, 32, L"%d", wsnap.counts[c]);
                Text(g, cbuf, RectF(rx + rw - 74.f, ly, 58.f, 26.f), ValueC(), g_fontSB, false, true);
                ly += 32.f;
            }
            Button(g, rx + 14.f, ly + 10.f, rw - 28.f, T(L"立即重新扫描场景", L"立即重新掃描場景", L"Rescan World Now"), &g_worldRescanFire);
            TextWrap(g, T(L"复用 Seqlock VP 矩阵纯 C++ 投影，不掉 1% Low 帧；联机客机始终保留世界透视。",
                          L"複用 Seqlock VP 矩陣純 C++ 投影，不掉 1% Low 幀；連線客機始終保留世界透視。",
                          L"Pure C++ Seqlock VP projection (zero stutter). Always allowed for non-hosts."),
                     RectF(rx + 14.f, ly + 56.f, rw - 28.f, 60.f), DimC(), g_fontS);
        }
    } else if (g_tab == 18) {
        // ---- Tab 18: Teleport & Quests (传送与彩蛋) ----
        WorldSnapshot wsnap;
        CopyWorldSnapshot(&wsnap);
        Sec(T(L"场景目标列表 (左选目标 → 右侧传送/交互)", L"場景目標列表 (左選目標 → 右側傳送/互動)", L"World Targets (Select Left -> Action Right)"));
        float fW = (colW - 18.f) / 4.f;
        const wchar_t* fLb[4] = {
            T(L"全部", L"全部", L"All"),
            T(L"设施", L"設施", L"Machines"),
            T(L"任务", L"任務", L"Quest"),
            T(L"墙枪", L"牆槍", L"Wall/Vend")
        };
        for (int f = 0; f < 4; ++f) {
            wchar_t fb[40]; swprintf(fb, 40, L"%ls%ls", g_worldCatFilter == f ? L"● " : L"", fLb[f]);
            Button(g, cx + f * (fW + 6.f), cy, fW, fb, &g_worldCatBtn[f]);
            if (g_worldCatBtn[f]) { g_worldCatBtn[f] = false; g_worldCatFilter = f; g_worldPage = 0; g_worldSel = 0; }
        }
        cy += rowB;

        std::vector<WorldEntry> filtered;
        filtered.reserve(wsnap.items.size());
        for (const auto& it : wsnap.items) {
            if (!it.active) continue;
            bool ok = false;
            if (g_worldCatFilter == 0) ok = true;
            else if (g_worldCatFilter == 1) ok = (it.cat == WC_MYSTERY_BOX || it.cat == WC_POWER || it.cat == WC_PERK || it.cat == WC_UPGRADE || it.cat == WC_POWERUP);
            else if (g_worldCatFilter == 2) ok = (it.cat == WC_QUEST);
            else if (g_worldCatFilter == 3) ok = (it.cat == WC_WALLBUY || it.cat == WC_VENDING);
            if (ok) filtered.push_back(it);
        }
        int wtotal = (int)filtered.size();
        const int wper = 8;
        int wpages = (wtotal + wper - 1) / wper; if (wpages < 1) wpages = 1;
        if (g_worldSelObj) {
            for (int i = 0; i < wtotal; ++i) {
                if (filtered[i].obj == g_worldSelObj) { g_worldSel = i; break; }
            }
        }
        if (g_worldPage >= wpages) g_worldPage = 0;
        if (g_worldSel >= wtotal) g_worldSel = 0;
        if (g_worldSel < 0) g_worldSel = 0;
        if (wtotal > 0) g_worldSelObj = filtered[g_worldSel].obj;
        else g_worldSelObj = nullptr;

        if (wtotal == 0) {
            Text(g, T(L"当前分类暂无可定位目标 (进入对局后自动扫描)", L"目前分類暫無可定位目標 (進入對局後自動掃描)", L"No targets in category (enter match to scan)"),
                 RectF(cx, cy + 10.f, colW, 30.f), DimC(), g_fontS);
            cy += 48.f;
        } else {
            for (int i = 0; i < wper; ++i) {
                int idx = g_worldPage * wper + i;
                if (idx >= wtotal) break;
                const auto& e = filtered[idx];
                bool isSel = (idx == g_worldSel);
                float d = V3Len(V3Sub(e.pos, g_camPos));
                wchar_t lb[192];
                if (e.cat == WC_POWERUP && e.subKind >= 0 && e.subKind <= 6) {
                    swprintf(lb, 192, L"%ls%2d. [%ls] %ls (%.0fm)", isSel ? L"▸ " : L"", idx + 1, WorldCatLabel(e.cat), BuffKindLabel(e.subKind), d);
                } else if (!e.name.empty()) {
                    swprintf(lb, 192, L"%ls%2d. [%ls] %ls (%.0fm)", isSel ? L"▸ " : L"", idx + 1, WorldCatLabel(e.cat), Widen(e.name).c_str(), d);
                } else {
                    swprintf(lb, 192, L"%ls%2d. [%ls] (%.0fm)", isSel ? L"▸ " : L"", idx + 1, WorldCatLabel(e.cat), d);
                }
                SelectButton(g, cx, cy, colW, lb, isSel, &g_worldListFire[i]);
                if (g_worldListFire[i]) { g_worldListFire[i] = false; g_worldSel = idx; g_worldSelObj = e.obj; }
                cy += rowB;
            }
        }
        {
            wchar_t pg[96];
            swprintf(pg, 96, T(L"第 %d / %d 页  (共 %d 个目标)", L"第 %d / %d 頁  (共 %d 個目標)", L"Page %d / %d  (%d targets)"),
                     g_worldPage + 1, wpages, wtotal);
            Text(g, pg, RectF(cx, cy + 2.f, colW, 24.f), DimC(), g_fontS);
            cy += 28.f;
        }
        float w3 = (colW - 12.f) / 3.f;
        Button(g, cx, cy, w3, T(L"上一页", L"上一頁", L"Prev"), &g_worldPrev);
        if (g_worldPrev) { g_worldPrev = false; g_worldPage = (g_worldPage + wpages - 1) % wpages; }
        Button(g, cx + w3 + 6.f, cy, w3, T(L"下一页", L"下一頁", L"Next"), &g_worldNext);
        if (g_worldNext) { g_worldNext = false; g_worldPage = (g_worldPage + 1) % wpages; }
        Button(g, cx + 2.f * (w3 + 6.f), cy, w3, T(L"刷新列表", L"重新整理", L"Rescan"), &g_worldRescanFire);
        cy += rowB + 6.f;
        // Live status toast banner for Teleport / Bookmarks / Remote Interact feedback
        if (g_worldToastUntil > GetTickCount()) {
            std::wstring tmsg;
            if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
            tmsg = g_worldToast;
            if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
            if (!tmsg.empty()) {
                FillRound(g, RectF(cx, cy, colW, 38.f), 8.f, Color(255, 28, 46, 62));
                StrokeRound(g, RectF(cx + 0.5f, cy + 0.5f, colW - 1.f, 37.f), 8.f, ValueC(), 1.2f);
                Text(g, tmsg.c_str(), RectF(cx + 12.f, cy, colW - 24.f, 38.f), ValueC(), g_fontS, true);
            }
        }

        // Right column: Card 1 Target Actions, Card 2 Custom Bookmarks (1/2/3), Card 3 Quick Actions
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            bool lockedFly = (!g_mpIsHost && g_hostPolicyAntiFly);
            bool lockedAc  = (!g_mpIsHost && g_hostPolicyAntiCrash);
            float ry = contentTop;
            float c1H = lockedFly ? 256.f : 216.f;
            FillRound(g, RectF(rx, ry, rw, c1H), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, c1H - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"选中目标操作", L"選中目標操作", L"Selected Target"), RectF(rx + 14.f, ry + 10.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            bool hasSel = (wtotal > 0 && g_worldSel >= 0 && g_worldSel < wtotal);
            if (hasSel) {
                const auto& cur = filtered[g_worldSel];
                wchar_t nb[128];
                if (cur.cat == WC_POWERUP && cur.subKind >= 0 && cur.subKind <= 6) swprintf(nb, 128, L"%ls", BuffKindLabel(cur.subKind));
                else if (!cur.name.empty()) swprintf(nb, 128, L"[%ls] %ls", WorldCatLabel(cur.cat), Widen(cur.name).c_str());
                else swprintf(nb, 128, L"%ls", WorldCatLabel(cur.cat));
                Text(g, nb, RectF(rx + 14.f, ry + 38.f, rw - 28.f, 24.f), ValueC(), g_fontSB);
                wchar_t cb[96];
                swprintf(cb, 96, L"(%.1f, %.1f, %.1f)  %.0fm", cur.pos.x, cur.pos.y, cur.pos.z, V3Len(V3Sub(cur.pos, g_camPos)));
                Text(g, cb, RectF(rx + 14.f, ry + 64.f, rw - 28.f, 20.f), DimC(), g_fontS);
            } else {
                Text(g, T(L"未选中任何目标", L"未選中任何目標", L"No target selected"), RectF(rx + 14.f, ry + 42.f, rw - 28.f, 24.f), DimC(), g_fontS);
            }
            float acy = ry + 90.f;
            if (lockedFly) {
                DrawAntiFlyNotice(g, rx + 14.f, acy, rw - 28.f); acy += 42.f;
                LockedButton(g, rx + 14.f, acy, rw - 28.f, T(L"传送到选中目标", L"傳送到選中目標", L"Teleport to Target")); acy += rowB;
            } else {
                Button(g, rx + 14.f, acy, rw - 28.f, T(L"传送到选中目标", L"傳送到選中目標", L"Teleport to Target"), &g_worldTpFire); acy += rowB;
                if (g_worldTpFire) {
                    g_worldTpFire = false;
                    if (hasSel && g_mtTicks > 0) {
                        const auto& cur = filtered[g_worldSel];
                        QueueMtJob(MT_TELEPORT_POS, cur.name, cur.obj, 1, 0, cur.pos);
                    }
                }
            }
            bool canInteract = (hasSel && filtered[g_worldSel].interactable);
            if (canInteract) {
                Button(g, rx + 14.f, acy, rw - 28.f, T(L"远程交互选中目标", L"遠端互動選中目標", L"Remote Interact Target"), &g_worldInteractFire);
                if (g_worldInteractFire) {
                    g_worldInteractFire = false;
                    if (g_mtTicks > 0) {
                        const auto& cur = filtered[g_worldSel];
                        QueueMtJob(MT_REMOTE_INTERACT, cur.name, cur.obj, (int)cur.cat, cur.subKind, cur.pos);
                    }
                }
            } else {
                FillRound(g, RectF(rx + 14.f, acy, rw - 28.f, 38.f), 8.f, Color(255, 36, 38, 44));
                StrokeRound(g, RectF(rx + 14.5f, acy + 0.5f, rw - 29.f, 37.f), 8.f, Color(90, 120, 124, 134), 1.f);
                Text(g, T(L"远程交互 (当前目标不支持)", L"遠端互動 (目前目標不支援)", L"Remote Interact (N/A)"),
                     RectF(rx + 22.f, acy, rw - 44.f, 38.f), Color(255, 132, 136, 148), g_fontS, true);
            }

            // Card 2: 3 Custom Bookmarks
            float by = ry + c1H + 10.f;
            float c2H = 178.f;
            FillRound(g, RectF(rx, by, rw, c2H), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, by + 0.5f, rw - 1.f, c2H - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"自定义坐标书签 (1 / 2 / 3)", L"自訂座標書籤 (1 / 2 / 3)", L"Custom Bookmarks (1 / 2 / 3)"), RectF(rx + 14.f, by + 10.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float bmy = by + 40.f;
            float bmHalf = (rw - 34.f) * 0.5f;
            for (int b = 0; b < 3; ++b) {
                bool bmValid = false;
                if (g_bmCsInit) EnterCriticalSection(&g_bmCs);
                bmValid = g_bookmarks[b].valid;
                if (g_bmCsInit) LeaveCriticalSection(&g_bmCs);
                wchar_t sLb[48], tLb[48];
                swprintf(sLb, 48, T(L"保存位置 %d", L"保存位置 %d", L"Save Pos %d"), b + 1);
                swprintf(tLb, 48, bmValid
                    ? T(L"传送书签 %d ✓", L"傳送書籤 %d ✓", L"TP Slot %d ✓")
                    : T(L"传送书签 %d",   L"傳送書籤 %d",   L"TP Slot %d"), b + 1);
                Button(g, rx + 14.f, bmy, bmHalf, sLb, &g_bmSaveFire[b]);
                if (lockedFly) {
                    LockedButton(g, rx + 14.f + bmHalf + 6.f, bmy, bmHalf, tLb);
                } else {
                    Button(g, rx + 14.f + bmHalf + 6.f, bmy, bmHalf, tLb, &g_bmTpFire[b]);
                }
                bmy += 44.f;
            }

            // Card 3: Quick Quest/Map Actions
            float qy = by + c2H + 10.f;
            float c3H = lockedAc ? 174.f : 132.f;
            FillRound(g, RectF(rx, qy, rw, c3H), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, qy + 0.5f, rw - 1.f, c3H - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"彩蛋与快捷动作", L"彩蛋與快捷動作", L"Quest & Map Actions"), RectF(rx + 14.f, qy + 10.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float qcy = qy + 40.f;
            Button(g, rx + 14.f, qcy, rw - 28.f, T(L"一键远程修满全图窗障", L"一鍵遠端修滿全圖窗障", L"Repair All Barricades"), &g_repairBarricadesFire); qcy += rowB;
            if (lockedAc) {
                DrawAntiCrashNotice(g, rx + 14.f, qcy, rw - 28.f); qcy += 42.f;
                LockedButton(g, rx + 14.f, qcy, rw - 28.f, T(L"直通 Mother Boss 战", L"直通 Mother Boss 戰", L"Enter Mother Boss Fight"));
            } else {
                Button(g, rx + 14.f, qcy, rw - 28.f, T(L"直通 Mother Boss 战", L"直通 Mother Boss 戰", L"Enter Mother Boss Fight"), &g_enterMotherBossFire);
            }
        }
    } else if (g_tab == 19) {
        // ---- Tab 19: Combat -> Radar & HUD (2D Radar + Offscreen Arrows + Teammate ESP + Island + Crosshair/HitMarker) ----
        Sec(T(L"2D 旋转战术雷达", L"2D 旋轉戰術雷達", L"2D Rotating Tactical Radar"));
        Tog(T(L"开启 2D 战术雷达", L"開啟 2D 戰術雷達", L"Enable 2D Minimap Radar"), &C.radarOn);
        const wchar_t* rPosLb[4] = {
            T(L"左上角", L"左上角", L"Top-L"),
            T(L"右上角", L"右上角", L"Top-R"),
            T(L"左下角", L"左下角", L"Bot-L"),
            T(L"右下角", L"右下角", L"Bot-R")
        };
        SegmentedRow(g, cx, cy, colW, rPosLb, 4, &C.radarPos, 36.f); cy += 44.f;
        SldR(T(L"雷达尺寸 (px)", L"雷達尺寸 (px)", L"Radar Size (px)"), &C.radarSize, 120.f, 260.f, L"%.0f", 176.f);
        SldR(T(L"雷达扫描半径 (m)", L"雷達掃描半徑 (m)", L"Radar Range (m)"), &C.radarRange, 20.f, 120.f, L"%.0fm", 55.f);

        Sec(T(L"屏幕外敌人方向箭头", L"螢幕外敵人方向箭頭", L"Off-Screen Enemy Arrows"));
        Tog(T(L"开启屏幕外方向箭头", L"開啟螢幕外方向箭頭", L"Enable Off-Screen Arrows"), &C.offscreenArrows);
        SldR(T(L"预警最大距离 (m)", L"預警最大距離 (m)", L"Warning Range (m)"), &C.offscreenRange, 15.f, 120.f, L"%.0fm", 65.f);

        Sec(T(L"队友透视与倒地预警", L"隊友透視與倒地預警", L"Teammate ESP & Downed Alert"));
        Tog(T(L"开启队友 ESP (含倒地闪烁预警)", L"開啟隊友 ESP (含倒地閃爍預警)", L"Enable Teammate ESP (Downed Alert)"), &C.espTeammates);
        {
            static const int kMateCols[6] = { 0x38D9FF, 0x4DFF9E, 0x9B7BFF, 0xFFD84A, 0xFF72C6, 0xFFFFFF };
            float swb = (colW - 30.f) / 6.f;
            for (int i = 0; i < 6; ++i) {
                float bx = cx + i * (swb + 6.f);
                bool act = (C.colTeammate == kMateCols[i]);
                FillRound(g, RectF(bx, cy, swb, 26.f), 6.f, RgbColor(kMateCols[i], 235));
                StrokeRound(g, RectF(bx + 0.5f, cy + 0.5f, swb - 1.f, 25.f), 6.f, act ? TextC() : Color(120, 0, 0, 0), act ? 2.2f : 1.f);
                if (Clicked(bx, cy, swb, 26.f)) C.colTeammate = kMateCols[i];
            }
            cy += 34.f;
        }

        // Right Column: Extended Dynamic Island + Standalone Crosshair & HitMarker
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 152.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 151.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"顶部灵动岛扩展", L"頂部靈動島擴展", L"Dynamic Island Extensions"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            Toggle(g, rx + 14.f, ry + 42.f, rw - 28.f, T(L"显示实时 Buff 倒计时", L"顯示即時 Buff 倒數計時", L"Show Active Power-Up Timers"), &C.islandBuffs);
            Toggle(g, rx + 14.f, ry + 84.f, rw - 28.f, T(L"显示实时游戏帧率 (FPS)", L"顯示即時遊戲幀率 (FPS)", L"Show Live Game FPS"), &C.islandFps);
            Text(g, T(L"需开启顶部灵动岛 (ESP 页默认已开)", L"需開啟頂部靈動島 (ESP 頁預設已開)", L"Requires Top Island (enabled in ESP tab)"),
                 RectF(rx + 14.f, ry + 126.f, rw - 28.f, 20.f), DimC(), g_fontS);

            float chy = ry + 166.f;
            float chH = 406.f;
            FillRound(g, RectF(rx, chy, rw, chH), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, chy + 0.5f, rw - 1.f, chH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"独立自定义准星与命中反馈", L"獨立自訂準星與命中回饋", L"Custom Crosshair & Hit Feedback"), RectF(rx + 14.f, chy + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float ccy = chy + 42.f;
            Toggle(g, rx + 14.f, ccy, rw - 28.f, T(L"开启独立准星 (推荐第三视角)", L"開啟獨立準星 (推薦第三視角)", L"Enable Custom Crosshair"), &C.crosshairOn); ccy += rowT;
            const wchar_t* chStyleLb[3] = {
                T(L"十字", L"十字", L"Cross"),
                T(L"圆点", L"圓點", L"Dot"),
                T(L"十字+点", L"十字+點", L"Cross+Dot")
            };
            SegmentedRow(g, rx + 14.f, ccy, rw - 28.f, chStyleLb, 3, &C.crosshairStyle, 34.f); ccy += 42.f;
            SliderReset(g, rx + 14.f, ccy, rw - 28.f, T(L"准星长度", L"準星長度", L"Length"), &C.crosshairSize, 4.f, 24.f, L"%.0fpx", 10.f); ccy += rowS;
            SliderReset(g, rx + 14.f, ccy, rw - 28.f, T(L"中心间隙", L"中心間隙", L"Gap"), &C.crosshairGap, 0.f, 14.f, L"%.0fpx", 4.f); ccy += rowS;
            SliderReset(g, rx + 14.f, ccy, rw - 28.f, T(L"线条粗细", L"線條粗細", L"Thickness"), &C.crosshairThick, 1.f, 4.f, L"%.1fpx", 2.f); ccy += rowS;
            {
                static const int kChCols[6] = { 0x4DFF9E, 0x38D9FF, 0xFF4C60, 0xFFD84A, 0xFF66D9, 0xFFFFFF };
                float swb = (rw - 28.f - 30.f) / 6.f;
                for (int i = 0; i < 6; ++i) {
                    float bx = rx + 14.f + i * (swb + 6.f);
                    bool act = (C.colCrosshair == kChCols[i]);
                    FillRound(g, RectF(bx, ccy, swb, 24.f), 6.f, RgbColor(kChCols[i], 240));
                    StrokeRound(g, RectF(bx + 0.5f, ccy + 0.5f, swb - 1.f, 23.f), 6.f, act ? TextC() : Color(120, 0, 0, 0), act ? 2.2f : 1.f);
                    if (Clicked(bx, ccy, swb, 24.f)) C.colCrosshair = kChCols[i];
                }
                ccy += 34.f;
            }
            Toggle(g, rx + 14.f, ccy, rw - 28.f, T(L"命中 / 爆头屏幕脉冲提示 (零Hook)", L"命中 / 爆頭螢幕脈衝提示 (零Hook)", L"Hit & Headshot Screen Pulse"), &C.hitMarkerOn);
        }
    } else if (g_tab == 20) {
        // ---- Tab 20: World -> Env & Cam (No Fog + Fullbright + Weather + Art Style + Freecam + TimeScale) ----
        Sec(T(L"视觉去雾与夜视增强", L"視覺去霧與夜視增強", L"Visibility & Lighting"));
        Tog(T(L"去除全图迷雾与体积雾 (No Fog)", L"去除全圖迷霧與體積霧 (No Fog)", L"Disable Scene & Volumetric Fog"), &C.noFog);
        Tog(T(L"全亮夜视模式 (暗处提亮)", L"全亮夜視模式 (暗處提亮)", L"Fullbright Night Vision"), &C.fullbright);

        Sec(T(L"实时天气切换 (Weather)", L"即時天氣切換 (Weather)", L"Live Weather Control"));
        {
            const wchar_t* wLb[7] = {
                T(L"自动", L"自動", L"Auto"),
                T(L"晴朗", L"晴朗", L"Clear"),
                T(L"多云", L"多雲", L"Cloudy"),
                T(L"小雨", L"小雨", L"Rain"),
                T(L"暴风雨", L"暴風雨", L"Storm"),
                T(L"小雪", L"小雪", L"Snow"),
                T(L"暴风雪", L"暴風雪", L"Blizz")
            };
            for (int r = 0; r < 2; ++r) {
                int cnt = (r == 0) ? 4 : 3;
                int start = (r == 0) ? 0 : 4;
                float bw = (colW - (cnt - 1) * 6.f) / (float)cnt;
                for (int k = 0; k < cnt; ++k) {
                    int idx = start + k;
                    float bx = cx + k * (bw + 6.f);
                    bool act = (C.weatherSel == idx);
                    bool hov = MouseIn(bx, cy, bw, 34.f);
                    FillRound(g, RectF(bx, cy, bw, 34.f), 7.f, act ? Accent(215) : (hov ? Color(255, 42, 46, 66) : Color(255, 30, 33, 46)));
                    StrokeRound(g, RectF(bx + 0.5f, cy + 0.5f, bw - 1.f, 33.f), 7.f, act ? ValueC() : Color(80, 145, 155, 190), 1.1f);
                    Text(g, wLb[idx], RectF(bx, cy, bw, 34.f), act ? TextC() : DimC(), g_fontS, true);
                    if (Clicked(bx, cy, bw, 34.f)) C.weatherSel = idx;
                }
                cy += 40.f;
            }
            Btn(T(L"立即应用选中天气", L"立即套用選中天氣", L"Apply Selected Weather"), &g_weatherApplyFire);
        }

        // Right Column Top: Freecam; Bottom: Bullet Time / TimeScale (Solo/Host Only)
        float rx = cx + 520.f;
        float rw = (x + mw - 22.f) - rx;
        if (rw > 200.f) {
            float ry = contentTop;
            FillRound(g, RectF(rx, ry, rw, 272.f), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, ry + 0.5f, rw - 1.f, 271.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"自由视角 (Freecam / 灵魂出窍)", L"自由視角 (Freecam / 靈魂出竅)", L"Freecam (Detached Camera)"), RectF(rx + 14.f, ry + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float fcy = ry + 42.f;
            Toggle(g, rx + 14.f, fcy, rw - 28.f, T(L"开启自由视角 (与观战互斥)", L"開啟自由視角 (與觀戰互斥)", L"Enable Freecam"), &C.freecamOn); fcy += rowT;
            SliderReset(g, rx + 14.f, fcy, rw - 28.f, T(L"镜头飞行速度", L"鏡頭飛行速度", L"Camera Speed"), &C.freecamSpeed, 2.f, 50.f, L"%.0f", 14.f); fcy += rowS;
            {
                wchar_t kbuf[64];
                if (g_bindFreecamKey) swprintf(kbuf, 64, T(L"快捷键: 请按键 (DEL清除)...", L"快捷鍵: 請按鍵 (DEL清除)...", L"Hotkey: Press key (DEL clear)..."));
                else if (C.freecamKey > 0) swprintf(kbuf, 64, T(L"自由视角快捷键: [%ls]", L"自由視角快捷鍵: [%ls]", L"Freecam Hotkey: [%ls]"), VkDisplayName(C.freecamKey));
                else swprintf(kbuf, 64, T(L"自由视角快捷键: 未绑定 (点击设置)", L"自由視角快捷鍵: 未綁定 (點擊設定)", L"Freecam Hotkey: Unbound (Click)"));
                bool khov = MouseIn(rx + 14.f, fcy, rw - 28.f, 36.f);
                FillRound(g, RectF(rx + 14.f, fcy, rw - 28.f, 36.f), 8.f, g_bindFreecamKey ? Color(255, 190, 95, 45) : (khov ? Color(255, 58, 62, 88) : Color(255, 34, 38, 54)));
                StrokeRound(g, RectF(rx + 14.5f, fcy + 0.5f, rw - 29.f, 35.f), 8.f, g_bindFreecamKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
                Text(g, kbuf, RectF(rx + 20.f, fcy, rw - 40.f, 36.f), g_bindFreecamKey ? TextC() : (C.freecamKey > 0 ? ValueC() : DimC()), g_fontS, true);
                if (Clicked(rx + 14.f, fcy, rw - 28.f, 36.f)) {
                    bool was = g_bindFreecamKey;
                    g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindTimeKey = false;
                    g_bindFreecamKey = !was;
                }
                fcy += 44.f;
            }
            TextWrap(g, T(L"关菜单后：WASD 移动，Space/E 上升，Ctrl/Q 下降，Shift 2.5x 加速，鼠标环顾。关闭/回主菜单/END 自动还原。",
                          L"關選單後：WASD 移動，Space/E 上升，Ctrl/Q 下降，Shift 2.5x 加速，滑鼠環顧。關閉/回主選單/END 自動還原。",
                          L"Close menu: WASD move, Space/E up, Ctrl/Q down, Shift 2.5x, Mouse look. Auto-restores on OFF/Menu/END."),
                     RectF(rx + 14.f, fcy, rw - 28.f, 64.f), DimC(), g_fontS);

            float tsy = ry + 286.f;
            bool tsLocked = (!g_mpIsHost);
            float tsH = tsLocked ? 220.f : 272.f;
            FillRound(g, RectF(rx, tsy, rw, tsH), 10.f, Color(255, 24, 27, 38));
            StrokeRound(g, RectF(rx + 0.5f, tsy + 0.5f, rw - 1.f, tsH - 1.f), 10.f, Color(140, 148, 128, 255), 1.2f);
            Text(g, T(L"子弹时间 / 全局变速 (仅单人/房主)", L"子彈時間 / 全域變速 (僅單人/房主)", L"Bullet Time / TimeScale (Host Only)"), RectF(rx + 14.f, tsy + 12.f, rw - 28.f, 24.f), SecC(), g_fontSB);
            float tcy = tsy + 42.f;
            if (tsLocked) {
                C.timeScaleOn = false;
                if (g_hostPolicyAntiCrash) { DrawAntiCrashNotice(g, rx + 14.f, tcy, rw - 28.f); tcy += 42.f; }
                LockedToggle(g, rx + 14.f, tcy, rw - 28.f, T(L"开启全局时间倍率", L"開啟全域時間倍率", L"Enable TimeScale")); tcy += rowT + 6.f;
                TextWrap(g, T(L"当前为联机客机身份：为避免联机同步异常，全局变速仅限单人或房主开启。",
                              L"目前為連線客機身份：為避免連線同步異常，全域變速僅限單人或房主開啟。",
                              L"Client detected: Global TimeScale is restricted to Solo / Host to prevent desync."),
                         RectF(rx + 14.f, tcy, rw - 28.f, 58.f), DimC(), g_fontS);
            } else {
                Toggle(g, rx + 14.f, tcy, rw - 28.f, T(L"开启子弹时间 / 全局变速", L"開啟子彈時間 / 全域變速", L"Enable TimeScale"), &C.timeScaleOn); tcy += rowT;
                SliderReset(g, rx + 14.f, tcy, rw - 28.f, T(L"时间倍率 (0.10x - 5.00x)", L"時間倍率 (0.10x - 5.00x)", L"Time Scale"), &C.timeScale, 0.10f, 5.00f, L"x%.2f", 1.0f); tcy += rowS;
                {
                    wchar_t kbuf[64];
                    if (g_bindTimeKey) swprintf(kbuf, 64, T(L"快捷键: 请按键 (DEL清除)...", L"快捷鍵: 請按鍵 (DEL清除)...", L"Hotkey: Press key (DEL clear)..."));
                    else if (C.timeScaleKey > 0) swprintf(kbuf, 64, T(L"子弹时间快捷键: [%ls]", L"子彈時間快捷鍵: [%ls]", L"TimeScale Hotkey: [%ls]"), VkDisplayName(C.timeScaleKey));
                    else swprintf(kbuf, 64, T(L"子弹时间快捷键: 未绑定 (点击设置)", L"子彈時間快捷鍵: 未綁定 (點擊設定)", L"TimeScale Hotkey: Unbound (Click)"));
                    bool khov = MouseIn(rx + 14.f, tcy, rw - 28.f, 36.f);
                    FillRound(g, RectF(rx + 14.f, tcy, rw - 28.f, 36.f), 8.f, g_bindTimeKey ? Color(255, 190, 95, 45) : (khov ? Color(255, 58, 62, 88) : Color(255, 34, 38, 54)));
                    StrokeRound(g, RectF(rx + 14.5f, tcy + 0.5f, rw - 29.f, 35.f), 8.f, g_bindTimeKey ? ValueC() : Color(140, 145, 165, 220), 1.2f);
                    Text(g, kbuf, RectF(rx + 20.f, tcy, rw - 40.f, 36.f), g_bindTimeKey ? TextC() : (C.timeScaleKey > 0 ? ValueC() : DimC()), g_fontS, true);
                    if (Clicked(rx + 14.f, tcy, rw - 28.f, 36.f)) {
                        bool was = g_bindTimeKey;
                        g_bindAimKey = false; g_bindBtKey = false; g_bindRefillKey = false; g_bindTpKey = false; g_bindMagnetKey = false; g_bindDashKey = false; g_bindFreecamKey = false;
                        g_bindTimeKey = !was;
                    }
                    tcy += 44.f;
                }
                TextWrap(g, T(L"同步缩放物理步长，慢动作丝滑不卡顿；回主菜单或按 END 卸载自动还原 1.00x。",
                              L"同步縮放物理步長，慢動作絲滑不卡頓；回主選單或按 END 卸載自動還原 1.00x。",
                              L"Scales fixedDeltaTime for silky slow-mo; auto-restores 1.00x on Menu/END."),
                         RectF(rx + 14.f, tcy, rw - 28.f, 54.f), DimC(), g_fontS);
            }
        }
    }
    if (!g_tooltipText.empty()) {
        float tw = 310.f, th = 78.f;
        float tx = std::min(g_tooltipX, (float)w - tw - 16.f);
        float ty = std::min(g_tooltipY, (float)h - th - 16.f);
        FillRound(g, RectF(tx, ty, tw, th), 10.f, Color(252, 18, 20, 30));
        StrokeRound(g, RectF(tx + 0.5f, ty + 0.5f, tw - 1.f, th - 1.f), 10.f, Accent(230), 1.3f);
        StringFormat tsf;
        tsf.SetAlignment(StringAlignmentNear);
        tsf.SetLineAlignment(StringAlignmentCenter);
        SolidBrush tb(TextC());
        g.DrawString(g_tooltipText.c_str(), -1, g_fontS, RectF(tx + 12.f, ty + 8.f, tw - 24.f, th - 16.f), &tsf, &tb);
        g_tooltipText.clear();
    }
    g_clickLatch = false;
}

static LRESULT CALLBACK OverlayProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, wp, lp);
}

// Offscreen pixel cache for zero-lag menu dragging (avoids full GDI+ redraw every drag frame)
static std::vector<uint32_t> g_dragCache;
static int  g_dragCacheW = 0, g_dragCacheH = 0;
static bool g_dragCacheValid = false;

static void RenderFrame() {
    if (!g_ov || !g_game) return;
    RECT cr{}; GetClientRect(g_game, &cr);
    POINT tl{ 0, 0 }; ClientToScreen(g_game, &tl);
    int w = cr.right - cr.left, h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;

    static int s_ovX = -99999, s_ovY = -99999, s_ovW = 0, s_ovH = 0;
    static ULONGLONG s_lastZTick = 0;
    ULONGLONG zNow = (ULONGLONG)GetTickCount();
    if (tl.x != s_ovX || tl.y != s_ovY || w != s_ovW || h != s_ovH || zNow - s_lastZTick >= 2000) {
        SetWindowPos(g_ov, HWND_TOPMOST, tl.x, tl.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        s_ovX = tl.x; s_ovY = tl.y; s_ovW = w; s_ovH = h; s_lastZTick = zNow;
    }
    if (!EnsureSurface(w, h)) return;
    if (g_bits) memset(g_bits, 0, (size_t)w * (size_t)h * 4);

    Graphics g(g_mdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetCompositingMode(CompositingModeSourceOver);

    RECT client{ 0, 0, w, h };
#ifdef CALIB2
    {   // ESP mapping probe: cyan = per-axis stretch, magenta = aspect-fit letterbox
        float sx = (float)w / (float)G.pixW, sy = (float)h / (float)G.pixH;
        float fit = sx; float fitOff = (h - G.pixH * fit) * 0.5f;
        int idx = 0;
        for (auto& t : g_targets) {
            V3 p{};
            if (!WorldToScreen(t.world, &p)) continue;
            if (++idx > 8) break;
            float ax = p.x * sx, ay = p.y * sy;
            Pen pc(Color(255, 0, 255, 255), 2.5f);
            g.DrawLine(&pc, (REAL)(ax - 18), (REAL)ay, (REAL)(ax + 18), (REAL)ay);
            g.DrawLine(&pc, (REAL)ax, (REAL)(ay - 18), (REAL)ax, (REAL)(ay + 18));
            float bx = p.x * fit, by = p.y * fit + fitOff;
            Pen pm(Color(255, 255, 0, 255), 2.5f);
            g.DrawEllipse(&pm, (REAL)(bx - 12), (REAL)(by - 12), (REAL)24, (REAL)24);
            wchar_t lb[64]; swprintf(lb, 64, L"%d", idx);
            Text(g, lb, RectF(ax + 6, ay + 4, 40, 16), Color(255, 255, 255, 255), g_fontS);
        }
        wchar_t hb[160];
        swprintf(hb, 160, L"stretch sx=%.3f sy=%.3f | fit=%.3f off=%.1f", sx, sy, fit, fitOff);
        Text(g, hb, RectF(30, 30, 900, 30), Color(255, 255, 0, 255), g_fontB);
    }
#endif
#ifdef CALIB
    {   // calibration marks: frame + center crosshair + corner dots
        Pen fr(Color(255, 255, 0, 255), 3.f);
        g.DrawRectangle(&fr, (REAL)2, (REAL)2, (REAL)(w - 4), (REAL)(h - 4));
        Pen cy(Color(0, 255, 255, 255), 3.f);
        g.DrawLine(&cy, (REAL)(w / 2), (REAL)(h / 2 - 40), (REAL)(w / 2), (REAL)(h / 2 + 40));
        g.DrawLine(&cy, (REAL)(w / 2 - 40), (REAL)(h / 2), (REAL)(w / 2 + 40), (REAL)(h / 2));
        SolidBrush mb(Color(255, 0, 0, 255));
        g.FillEllipse(&mb, (REAL)246, (REAL)246, (REAL)20, (REAL)20);
        SolidBrush gb(Color(0, 255, 0, 255));
        g.FillEllipse(&gb, (REAL)(w - 266), (REAL)(h - 266), (REAL)20, (REAL)20);
        wchar_t cb[160];
        swprintf(cb, 160, L"SURFACE %dx%d  cam %dx%d", w, h, G.pixW, G.pixH);
        Text(g, cb, RectF(30, 30, 900, 40), Color(255, 255, 0, 255), g_fontB);
    }
#endif
    float rScale = (float)(client.right - client.left) / (float)G.pixW;
    float rVScale = (float)(client.bottom - client.top) / (float)G.pixH;
    DrawRays(g, w, h, rScale, rVScale);
    DrawWorldESP(g, client);
    DrawTeammateESP(g, client);
    DrawESP(g, client);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    DrawAimAndBtVisuals(g, w, h, rScale, rVScale);
    DrawOffscreenArrows(g, w, h);
    DrawRadar(g, w, h);
    DrawCustomCrosshairAndHitMarker(g, w, h);
    DrawIsland(g, w, h);
    float mw = std::min(1040.f, (float)w - 60.f);
    float mh = std::min(900.f,  (float)h - 60.f);
    int cacheW = (int)mw + 16;
    int cacheH = (int)mh + 16;
    bool useDragBlit = (g_menuOpen && g_menuDragging && g_mdown && g_dragCacheValid &&
                        g_dragCacheW == cacheW && g_dragCacheH == cacheH);
    if (!g_menuOpen || !g_menuDragging || !g_mdown) {
        g_dragCacheValid = false;
    }

    if (g_menuOpen) {
        if (useDragBlit) {
            g_menuX = std::max(8.f, std::min((float)w - mw - 8.f, (float)g_mx - g_menuDragOffX));
            g_menuY = std::max(8.f, std::min((float)h - mh - 8.f, (float)g_my - g_menuDragOffY));
        } else {
            DrawMenu(g, w, h);
            ApplyKeyboard();
        }
    }

    POINT dst{ tl.x, tl.y };
    SIZE sz{ w, h };
    POINT src{ 0, 0 };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    // GDI+ leaves alpha at 0 for shape/text pixels on a 32bpp DIB -> force opaque
    // where anything was drawn so UpdateLayeredWindow(ULW_ALPHA) actually shows it.
    if (g_bits) {
        uint64_t* p64 = (uint64_t*)g_bits;
        int totalPx = w * h;
        int n64 = totalPx / 2;
        for (int i = 0; i < n64; ++i) {
            uint64_t v = p64[i];
            if (v == 0) continue;
            if (v & 0x00FFFFFFULL) v |= 0xFF000000ULL;
            if (v & 0x00FFFFFF00000000ULL) v |= 0xFF00000000000000ULL;
            p64[i] = v;
        }
        if (totalPx & 1) {
            unsigned int* p32 = (unsigned int*)g_bits;
            if (p32[totalPx - 1] & 0x00FFFFFFu) p32[totalPx - 1] |= 0xFF000000u;
        }

        // Capture menu pixels on drag start, or fast-blit cached menu while dragging
        if (g_menuOpen && g_menuDragging && g_mdown) {
            int bx = (int)g_menuX - 8;
            int by = (int)g_menuY - 8;
            int x0 = std::max(0, bx), y0 = std::max(0, by);
            int x1 = std::min(w, bx + cacheW), y1 = std::min(h, by + cacheH);
            auto* fb = reinterpret_cast<uint32_t*>(g_bits);
            if (!useDragBlit) {
                g_dragCache.assign((size_t)cacheW * (size_t)cacheH, 0u);
                g_dragCacheW = cacheW;
                g_dragCacheH = cacheH;
                for (int yy = y0; yy < y1; ++yy) {
                    memcpy(g_dragCache.data() + (size_t)(yy - by) * (size_t)cacheW + (size_t)(x0 - bx),
                           fb + (size_t)yy * (size_t)w + (size_t)x0,
                           (size_t)(x1 - x0) * sizeof(uint32_t));
                }
                g_dragCacheValid = true;
            } else if (x1 > x0 && y1 > y0) {
                for (int yy = y0; yy < y1; ++yy) {
                    const uint32_t* srcRow = g_dragCache.data() + (size_t)(yy - by) * (size_t)cacheW + (size_t)(x0 - bx);
                    uint32_t* dstRow = fb + (size_t)yy * (size_t)w + (size_t)x0;
                    int cnt = x1 - x0;
                    for (int xx = 0; xx < cnt; ++xx) {
                        uint32_t px = srcRow[xx];
                        if (px) dstRow[xx] = px;
                    }
                }
            }
        }
    }
    ULONGLONG u0 = GetTickCount();
    BOOL ulw = UpdateLayeredWindow(g_ov, nullptr, &dst, &sz, g_mdc, &src, 0, &bf, ULW_ALPHA);
    { static long sum = 0; static int cnt = 0; sum += (long)(GetTickCount() - u0); ++cnt;
      if (cnt >= 60) { if (sum / cnt > 4) L("ulw: avg=%ldms over %d frames", sum / cnt, cnt); sum = 0; cnt = 0; } }
    if (!ulw) {
        static int fails = 0;
        if (fails++ < 3) L("UpdateLayeredWindow failed err=%lu size=%dx%d", GetLastError(), w, h);
    }
}

// ------------------------------------------------------------------ loop
static void SaveAndRestore() {
    if (S.haveDev) {
        SetStB(G.cDev, "GodMode", S.devGod);
        SetStB(G.cDev, "OneHitKill", S.devOneHit);
        SetStF(G.cDev, "DamageMultiplier", S.devDmg);
        SetStF(G.cDev, "PointsMultiplier", S.devPts);
        SetStF(G.cDev, "SpeedMultiplier", S.devSpd);
    }
    // GunDebug is never modified so nothing to restore there
    if (S.haveWaves && G.waves && UnityAlive(G.waves)) {
        Wr<int>(G.waves, OFF_W_HARDCAP, S.wHardCap);
        Wr<float>(G.waves, OFF_W_CONCURRENT, S.wConcurrent);
        Wr<float>(G.waves, OFF_W_SPAWNRATE, S.wSpawn);
        Wr<unsigned char>(G.waves, OFF_W_REGEN_ON, S.wRegen);
        Wr<float>(G.waves, OFF_W_REGEN_DELAY, S.wRegenDelay);
        Wr<float>(G.waves, OFF_W_REGEN_PER_SEC, S.wRegenPerSec);
    }
    if (g_waveSaved && G.waves && UnityAlive(G.waves)) {
        Wr<float>(G.waves, OFF_W_WALK, S.wWalk);
        Wr<float>(G.waves, OFF_W_RUN, S.wRun);
        Wr<float>(G.waves, OFF_W_SPRINT, S.wSprint);
    }
    for (auto& kv : g_baseZSpeed) {
        if (UnityAlive(kv.first) && !IsBadReadPtr(kv.first, 0x44)) Wr<float>(kv.first, OFF_STATS_MOVESPEED, kv.second);
    }
    RestoreRecoilState(GunStateInst());
    RestoreFireModeState();
    RestoreParkourState();
    RestoreMeleeCooldownState();
    if (g_activeGun && UnityAlive(g_activeGun) && !IsBadReadPtr(g_activeGun, 0x180)) {
        Wr<unsigned char>(g_activeGun, OFF_GUN_INFMAG, 0);
    }
    g_activeGun = nullptr;
    if (S.haveBmt && G.cBmt) {
        SetStB(G.cBmt, "bxjv", S.bmtV);
        SetStB(G.cBmt, "bxjw", S.bmtW);
        SetStB(G.cBmt, "bxjx", S.bmtX);
    }
    if (S.haveBnbElem && G.cPool) {
        FieldInfo* fb = g_api.class_get_field_from_name(G.cPool, "bxxc");
        if (fb) {
            Il2CppObject* arr = nullptr;
            g_api.field_static_get_value(fb, &arr);
            if (arr && g_api.array_length(arr) >= 6) {
                memcpy((unsigned char*)arr + 0x20, S.bnbElem, 6);
            }
        }
    }
    for (auto& kv : g_baseZHpMul) {
        if (!UnityAlive(kv.first) || IsBadReadPtr(kv.first, 0x90)) continue;
        if (Rd<unsigned char>(kv.first, OFF_ZOMBIE_DEAD)) continue;
        Wr<float>(kv.first, OFF_ZOMBIE_HP2, kv.second);
        auto itOh = g_savedOneHitHp.find(kv.first);
        if (itOh != g_savedOneHitHp.end()) {
            Wr<float>(kv.first, OFF_ZOMBIE_HP, itOh->second);
        } else {
            auto itSc = g_lastZHpScale.find(kv.first);
            if (itSc != g_lastZHpScale.end() && itSc->second > 0.01f && fabsf(itSc->second - 1.f) > 0.001f) {
                float hp = Rd<float>(kv.first, OFF_ZOMBIE_HP);
                if (hp > 0.f && hp < 1e13f) Wr<float>(kv.first, OFF_ZOMBIE_HP, std::min(1e13f, hp / itSc->second));
            }
        }
    }
    if (G.bvv && UnityAlive(G.bvv)) {
        Wr<unsigned char>(G.bvv, OFF_BVV_INVULN, 0);
        if (S.haveBaseMaxHp && S.baseMaxHp > 1.f) {
            Wr<float>(G.bvv, OFF_BVV_MAXHP, S.baseMaxHp);
            if (Rd<float>(G.bvv, OFF_BVV_HP) > S.baseMaxHp) Wr<float>(G.bvv, OFF_BVV_HP, S.baseMaxHp);
        }
    }
    if (G.bz && UnityAlive(G.bz) && !IsBadReadPtr(G.bz, 0x110)) {
        if (S.haveBz) Wr<V3>(G.bz, OFF_BZ_GRAVITY, S.bzGravity);
        void* motor = Rd<void*>(G.bz, OFF_BZ_MOTOR);
        if (motor && UnityAlive(motor) && !IsBadReadPtr(motor, 0x240)) {
            Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_COLL, 1);
            Wr<unsigned char>(motor, OFF_MOTOR_SOLVE_GROUND, 1);
        }
    }
    RestoreScoreState(true, false);
    L("restore: all saved values written back");
}

// Runs once on Unity's main thread (first hooked Update). All IL2CPP resolution happens here.
static bool MainThreadInit() {
    g_gameMainThreadId = (LONG)GetCurrentThreadId();
    if (!ResolveAll(true)) { L("resolve failed"); return false; }
    L("screen: Screen=%dx%d cam=%dx%d", G.scrW, G.scrH, G.pixW, G.pixH);
    if (ConfigFileExists()) LoadConfigFile(true);
    RefreshCamera();
    g_camPos = CameraPos();
    L("main-thread init: cam=%p pix=%dx%d camPos=(%.1f,%.1f,%.1f)",
      (void*)G.cam, G.pixW, G.pixH, g_camPos.x, g_camPos.y, g_camPos.z);
    return true;
}

// Game-state work originally done by Worker. Called from HookMainTick so every IL2CPP
// runtime_invoke / FindAll / field write stays on the Unity main thread.
static void MainThreadWorkerTick() {
    ULONGLONG now = (ULONGLONG)GetTickCount();
    static ULONGLONG lastCam = 0, lastScan = 0, lastApply = 0, lastCombat = 0;
    static bool lastFreezeCfg = false;

    if (now - lastCam >= 100) {
        lastCam = now;
        RefreshCamera();
        g_camPos = CameraPos();
    }
    if (now - lastScan >= 400) {
        lastScan = now;
        ULONGLONG s0 = GetTickCount();
        ScanTargets();
        if (fabsf(C.zombieHpMul - 1.f) > 0.001f || C.oneHitKill) ApplyZombieHealth();
        long scanMs = (long)(GetTickCount() - s0);
        if (scanMs > 8) L("scan: slow %ldms n=%zu", scanMs, g_targets.size());
    }
    if (now - lastApply >= 250) {
        lastApply = now;
        if (!G.waves || !UnityAlive(G.waves)) {
            G.waves = nullptr;
            auto v = FindAll(G.cWaves);
            if (!v.empty() && UnityAlive(v[0])) { G.waves = (Il2CppObject*)v[0]; L("waves instance %p", G.waves); }
        }
        ApplyDevCheats(); ApplyGod(); ApplyGunDebug(); ApplyAmmo(); ApplyWeaponTune();
        ApplyElementChance(); ApplyBuffDrop(); ApplySelfPointsMul(); ApplyBulletTrackHook();
        ApplyScoreBoost(); ApplyWaves(); ApplyLoopMode(); ApplyAntiAimHook(); ApplyGhostInvisibility(); ApplyEnvironmentHook(); ApplyFlyNoclip(); FireActions();
        ScanWorldTargets(false);
    }
    if (C.freezeZombies != lastFreezeCfg || now - lastCombat > 250) {
        lastFreezeCfg = C.freezeZombies;
        lastCombat = now;
        ApplyZombieSpeed();
        ApplyZombieHealth();
        ApplyFreeze();
    }
    if (C.esp || C.wesp || C.aim || C.bt || C.radarOn || C.offscreenArrows || C.espTeammates) {
        g_camPos = CameraPos();
        if (C.esp || C.aim || C.bt || C.radarOn || C.offscreenArrows) UpdateTargetsFast();
    }
    float hp = (G.bvv && UnityAlive(G.bvv)) ? Rd<float>(G.bvv, OFF_BVV_HP) : -1.f;
    LONG bits = 0; memcpy(&bits, &hp, 4);
    InterlockedExchange(&g_hbPlayerHpBits, bits);
}

static DWORD WINAPI FreezeThread(LPVOID) {
    g_api.thread_attach(g_api.domain_get());
    while (g_running) {
        if (C.freezeZombies || C.freezeLockHard) {
            ApplyZombieSpeed();
            ApplyFreeze();
        }
        Sleep(1);
    }
    return 0;
}
// ------------------------------------------------------- main-thread tick (hooked)
static void TickWork() {
    ++g_ticks;
    DWORD now = GetTickCount();
    static DWORD lastCam = 0, lastScan = 0, lastApply = 0;
    if (now - lastCam > 500) { lastCam = now; RefreshCamera(); g_camPos = CameraPos(); }
    if (now - lastScan > 150) { lastScan = now; ScanTargets(); }
    if (C.freezeZombies || C.freezeLockHard) { ApplyZombieSpeed(); ApplyFreeze(); }
    if (now - lastApply > 250) {
        lastApply = now;
        if (!G.waves) { auto v = FindAll(G.cWaves); if (!v.empty()) { G.waves = (Il2CppObject*)v[0]; L("waves instance %p", G.waves); } }
        ApplyDevCheats();
        ApplyGod();
        ApplyGunDebug();
        ApplyWaves();
        FireActions();
    }
    static RECT s_dummy{};
    DoAimbot(s_dummy);
}

static void HookTick(void* self, const MethodInfo* m) {
    TickWork();
    ((void(*)(void*, const MethodInfo*))g_origTick)(self, m);
}

static bool InstallTickHook() {
    Il2CppClass* k = FindClass("Brutalist.Interaction", "Interactor");
    const MethodInfo* upd = k ? FindMethod(k, "Update", 0) : nullptr;
    if (!upd) { L("tick hook: Interactor.Update not found"); return false; }
    void** slot = (void**)upd;
    g_origTick = *slot;
    DWORD old = 0;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) { L("tick hook: VirtualProtect failed %lu", GetLastError()); return false; }
    *slot = (void*)&HookTick;
    VirtualProtect(slot, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), slot, 8);
    L("tick hook installed: Interactor.Update=%p orig=%p", (void*)upd, g_origTick);
    return true;
}

static DWORD WINAPI Worker(LPVOID) {
    // Singleton guard & named unload event (compatible with ModHub precise unload/reload)
    HANDLE hUnloadEv = CreateEventW(nullptr, TRUE, FALSE, L"Local\\MortuusMod_Unload");
    HANDLE hAliveMtx = CreateMutexW(nullptr, TRUE, L"Local\\MortuusMod_Alive");
    if (hAliveMtx && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hUnloadEv) SetEvent(hUnloadEv);
        WaitForSingleObject(hAliveMtx, 2500);
    }
    if (hUnloadEv) ResetEvent(hUnloadEv);
    auto releaseSync = [&]() {
        if (hAliveMtx) { ReleaseMutex(hAliveMtx); CloseHandle(hAliveMtx); hAliveMtx = nullptr; }
        if (hUnloadEv) { CloseHandle(hUnloadEv); hUnloadEv = nullptr; }
    };

    L("== MortuusMod init ==");
    for (int w = 0; w < 80; ++w) {
        if (hUnloadEv && WaitForSingleObject(hUnloadEv, 0) == WAIT_OBJECT_0) { releaseSync(); FreeLibraryAndExitThread(g_self, 0); return 0; }
        if (GetModuleHandleA("GameAssembly.dll") && FindWindowW(L"UnityWndClass", nullptr)) break;
        Sleep(250);
    }
    if (!Il2CppBind()) { L("bind failed (%d missing) — aborting", g_bindMissing); releaseSync(); return 1; }
    for (int w = 0; w < 20 && !g_api.domain_get(); ++w) Sleep(250);
    if (!g_api.domain_get()) { Sleep(1500); }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok, domain=%p", (void*)g_api.domain_get());
    // Install the hook first, then let the very first Unity Update run ResolveAll/LoadConfigFile
    // on the real main thread. Calling IL2CPP runtime_invoke from this Worker thread caused
    // il2cpp_runtime_class_init crashes during weapon/scene transitions.
    if (!InstallMainTickHook()) { L("tick hook install failed — aborting"); releaseSync(); return 1; }
    for (int w = 0; w < 300 && (g_mainInitState == 0 || g_mainInitState == 1); ++w) Sleep(10);
    if (g_mainInitState == 2) L("resolve ok (main thread)");
    else L("main-thread init pending/failed (state=%ld) — overlay continues", g_mainInitState);

    // GDI+
    GdiplusStartupInput si; GdiplusStartup(&g_gdiplus, &si, nullptr);
    g_ff = new FontFamily(L"Microsoft YaHei");
    g_font = new Font(g_ff, 16.5f, FontStyleBold, UnitPixel);
    g_fontB = new Font(g_ff, 23.5f, FontStyleBold, UnitPixel);
    g_fontSB = new Font(g_ff, 15.5f, FontStyleBold, UnitPixel);
    g_fontS = new Font(g_ff, 14.5f, FontStyleBold, UnitPixel);

    // overlay window
    {   // make this thread per-monitor DPI aware so overlay pixels == physical pixels
        typedef HANDLE(WINAPI* pfnSetCtx)(HANDLE);
        pfnSetCtx setCtx = (pfnSetCtx)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
        if (setCtx) { HANDLE prev = setCtx((HANDLE)-4); L("dpi: set per-monitor-v2, prev=%p", (void*)prev); }
        else L("dpi: SetThreadDpiAwarenessContext unavailable");
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = 0;
    wc.lpfnWndProc = OverlayProc;
    wc.hInstance = g_self;
    wc.lpszClassName = L"MortuusModOverlay";
    RegisterClassExW(&wc);
    g_ov = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                           L"MortuusModOverlay", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, g_self, nullptr);
    L("overlay hwnd=%p err=%lu", (void*)g_ov, GetLastError());
    { HWND gw = FindWindowW(L"UnityWndClass", nullptr); RECT wr{}, cr{}; GetWindowRect(gw, &wr); GetClientRect(gw, &cr); wchar_t cn[128]{}; GetClassNameW(gw, cn, 128); L("game hwnd=%p class=%ls win=%ld,%ld,%ld,%ld client=%ldx%ld", (void*)gw, cn, wr.left, wr.top, wr.right, wr.bottom, cr.right, cr.bottom); }
    ShowWindow(g_ov, SW_SHOWNOACTIVATE);

    ULONGLONG lastLog = 0;
    int frames = 0;
    long renderMsSum = 0; int renderFrames = 0;
    ULONGLONG lastCombat = 0;
    while (g_running) {
        if (hUnloadEv && WaitForSingleObject(hUnloadEv, 0) == WAIT_OBJECT_0) {
            L("Unload event signaled — unloading");
            g_running = false;
            break;
        }
        ULONGLONG now = (ULONGLONG)GetTickCount();
        g_game = FindWindowW(L"UnityWndClass", nullptr);
        if (!g_game) g_game = (HWND)0;
        if (!g_game) {
            // fall back: main window of our own process
            g_game = FindWindowW(nullptr, L"Mortuus");
        }
        if (!g_game) { Sleep(200); continue; }

        // input (latched on every 4ms tick so quick clicks and key taps are never dropped)
        POINT pt{}; GetCursorPos(&pt);
        RECT wr{}; GetWindowRect(g_ov, &wr);
        g_mx = pt.x - wr.left; g_my = pt.y - wr.top;
        g_mprev = g_mdown;
        SHORT lbtn = GetAsyncKeyState(VK_LBUTTON);
        g_mdown = (lbtn & 0x8000) != 0;
        if (!g_mdown) { g_dragRow = -1; g_colorDragMode = 0; g_menuDragging = false; }

        SHORT sIns = GetAsyncKeyState(VK_INSERT);
        SHORT sEnd = GetAsyncKeyState(VK_END);
        int kIns = (sIns & 0x8000) != 0;
        int kEnd = (sEnd & 0x8000) != 0;
        if ((kIns && !g_hotkeyPrev[VK_INSERT]) || ((sIns & 1) && !kIns && !g_hotkeyPrev[VK_INSERT])) {
            g_menuOpen = !g_menuOpen;
            if (!g_menuOpen) { CommitNumericEdit(); g_menuDragging = false; }
            g_clickLatch = false;
            g_dragRow = -1;
            memset(g_keyLatch, 0, sizeof(g_keyLatch));
            const int flushKeys[] = { VK_LBUTTON, VK_TAB, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_SPACE, VK_RETURN, VK_F8 };
            for (int vk : flushKeys) {
                SHORT ks = GetAsyncKeyState(vk);
                g_keyPrev[vk] = (ks & 0x8000) != 0;
            }
            // NOTE: never drop WS_EX_TRANSPARENT. Making this huge layered window
            // hit-testable makes the fullscreen Unity window lose focus/device
            // (white screen, then crash). Menu clicks are read via GetAsyncKeyState.
            // NOTE: do NOT touch ClipCursor / ShowCursor / Cursor.lockState here.
            // Vanilla Mortuus keeps Cursor.lockState = None and reads plain mouse
            // deltas; any forced Locked (or a clip change) freezes the camera.
            L("menu=%s (click-through)", g_menuOpen ? "open" : "closed");
        }
        if ((kEnd && !g_hotkeyPrev[VK_END]) || ((sEnd & 1) && !kEnd && !g_hotkeyPrev[VK_END])) {
            L("END pressed — unloading");
            g_running = false;
        }
        g_hotkeyPrev[VK_INSERT] = kIns;
        g_hotkeyPrev[VK_END] = kEnd;

        // Global custom hotkey for Instant Refill Ammo (works even when UI is closed!)
        bool anyBind = g_bindRefillKey || g_bindTpKey || g_bindAimKey || g_bindBtKey || g_bindMagnetKey || g_bindDashKey || g_bindFreecamKey || g_bindTimeKey;
        if (C.refillKey > 0 && C.refillKey < 255 && !anyBind && !g_editFloatPtr) {
            SHORT sr = GetAsyncKeyState(C.refillKey);
            int kr = (sr & 0x8000) != 0;
            if ((kr && !g_hotkeyPrev[C.refillKey]) || ((sr & 1) && !kr && !g_hotkeyPrev[C.refillKey])) {
                if (g_mtTicks > 0) QueueMtJob(MT_REFILL_AMMO);
                else C.wantRefill = true;
                L("hotkey: refill ammo vk=%d", C.refillKey);
            }
            g_hotkeyPrev[C.refillKey] = kr;
        }
        // Global custom hotkey for Third Person toggle (works even when UI is closed!)
        if (C.tpKey > 0 && C.tpKey < 255 && !anyBind && !g_editFloatPtr) {
            SHORT st = GetAsyncKeyState(C.tpKey);
            int kt = (st & 0x8000) != 0;
            if ((kt && !g_hotkeyPrev[C.tpKey]) || ((st & 1) && !kt && !g_hotkeyPrev[C.tpKey])) {
                C.thirdPerson = !C.thirdPerson;
                L("hotkey: thirdPerson -> %d (vk=%d)", C.thirdPerson ? 1 : 0, C.tpKey);
            }
            g_hotkeyPrev[C.tpKey] = kt;
        }
        // Global custom hotkey for Freecam toggle
        if (C.freecamKey > 0 && C.freecamKey < 255 && !anyBind && !g_editFloatPtr) {
            SHORT sf = GetAsyncKeyState(C.freecamKey);
            int kf = (sf & 0x8000) != 0;
            if ((kf && !g_hotkeyPrev[C.freecamKey]) || ((sf & 1) && !kf && !g_hotkeyPrev[C.freecamKey])) {
                C.freecamOn = !C.freecamOn;
                if (C.freecamOn) { g_spectateNp = nullptr; g_spectateName.clear(); }
                L("hotkey: freecam -> %d (vk=%d)", C.freecamOn ? 1 : 0, C.freecamKey);
            }
            g_hotkeyPrev[C.freecamKey] = kf;
        }
        // Global custom hotkey for Bullet Time / TimeScale toggle (Solo/Host only)
        if (C.timeScaleKey > 0 && C.timeScaleKey < 255 && !anyBind && !g_editFloatPtr) {
            SHORT sts = GetAsyncKeyState(C.timeScaleKey);
            int kts = (sts & 0x8000) != 0;
            if ((kts && !g_hotkeyPrev[C.timeScaleKey]) || ((sts & 1) && !kts && !g_hotkeyPrev[C.timeScaleKey])) {
                if (g_mpIsHost) {
                    C.timeScaleOn = !C.timeScaleOn;
                    L("hotkey: timeScaleOn -> %d (vk=%d)", C.timeScaleOn ? 1 : 0, C.timeScaleKey);
                }
            }
            g_hotkeyPrev[C.timeScaleKey] = kts;
        }

        bool forceRender = false;
        static int s_lastDragMx = -99999, s_lastDragMy = -99999;
        if (g_menuOpen) {
            if (g_colorDragMode != 0 && g_mdown) forceRender = true;
            if (g_menuDragging && g_mdown && (g_mx != s_lastDragMx || g_my != s_lastDragMy)) {
                s_lastDragMx = g_mx; s_lastDragMy = g_my;
                forceRender = true;
            }
            if (anyBind && !g_mdown) {
                for (int vk = 2; vk < 254; ++vk) {
                    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) continue;
                    SHORT ks = GetAsyncKeyState(vk);
                    if (ks & 0x8000) {
                        if (vk != VK_ESCAPE) {
                            if (g_bindAimKey) C.aimKey = vk;
                            if (g_bindBtKey) C.btKey = vk;
                            if (g_bindRefillKey) {
                                if (vk == VK_DELETE || vk == VK_BACK) C.refillKey = 0;
                                else C.refillKey = vk;
                            }
                            if (g_bindTpKey) {
                                if (vk == VK_DELETE || vk == VK_BACK) C.tpKey = 0;
                                else C.tpKey = vk;
                            }
                            if (g_bindMagnetKey) {
                                if (vk == VK_DELETE || vk == VK_BACK) C.magnetKey = 0;
                                else C.magnetKey = vk;
                            }
                            if (g_bindDashKey) {
                                if (vk != VK_DELETE && vk != VK_BACK) C.dashKey = vk;
                            }
                            if (g_bindFreecamKey) {
                                if (vk == VK_DELETE || vk == VK_BACK) C.freecamKey = 0;
                                else C.freecamKey = vk;
                            }
                            if (g_bindTimeKey) {
                                if (vk == VK_DELETE || vk == VK_BACK) C.timeScaleKey = 0;
                                else C.timeScaleKey = vk;
                            }
                        }
                        g_bindAimKey = false;
                        g_bindBtKey = false;
                        g_bindRefillKey = false;
                        g_bindTpKey = false;
                        g_bindMagnetKey = false;
                        g_bindDashKey = false;
                        g_bindFreecamKey = false;
                        g_bindTimeKey = false;
                        g_keyLatch[vk] = false;
                        g_keyPrev[vk] = true;
                        g_hotkeyPrev[vk] = 1;
                        forceRender = true;
                        break;
                    }
                }
            }
            if ((g_mdown && !g_mprev) || ((lbtn & 1) && !g_mdown && !g_mprev)) {
                g_clickLatch = true;
                g_clickX = g_mx;
                g_clickY = g_my;
                forceRender = true;
            }
            if (g_editFloatPtr) {
                auto edgeDown = [&](int vk) -> bool {
                    SHORT ks = GetAsyncKeyState(vk);
                    bool nowK = (ks & 0x8000) != 0;
                    bool fire = (nowK && !g_keyPrev[vk]) || ((ks & 1) && !nowK && !g_keyPrev[vk]);
                    g_keyPrev[vk] = nowK;
                    return fire;
                };
                for (int d = 0; d <= 9; ++d) {
                    if (edgeDown('0' + d) || edgeDown(VK_NUMPAD0 + d)) {
                        if (g_editBuf.size() < 12) { g_editBuf.push_back((char)('0' + d)); forceRender = true; }
                    }
                }
                if (edgeDown(VK_OEM_PERIOD) || edgeDown(VK_DECIMAL)) {
                    if (g_editBuf.find('.') == std::string::npos && g_editBuf.size() < 12) { g_editBuf.push_back('.'); forceRender = true; }
                }
                if (edgeDown(VK_BACK)) {
                    if (!g_editBuf.empty()) { g_editBuf.pop_back(); forceRender = true; }
                }
                if (edgeDown(VK_RETURN)) { CommitNumericEdit(); forceRender = true; }
                if (edgeDown(VK_ESCAPE)) { CancelNumericEdit(); forceRender = true; }
            } else {
                const int mkeys[] = { VK_TAB, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_SPACE, VK_RETURN, VK_F8 };
                for (int vk : mkeys) {
                    SHORT ks = GetAsyncKeyState(vk);
                    bool nowK = (ks & 0x8000) != 0;
                    if ((nowK && !g_keyPrev[vk]) || ((ks & 1) && !nowK && !g_keyPrev[vk])) {
                        g_keyLatch[vk] = true;
                        forceRender = true;
                    }
                    g_keyPrev[vk] = nowK;
                }
            }
        }

        // Cursor state is left entirely to the game (see menu-close comment above).

        // Worker only reads snapshots (g_targets / g_camPos) and sends input. RefreshCamera,
        // ScanTargets, UpdateTargetsFast, waves lookup and every Apply* run on the main thread.
        if (C.aim || C.bt) {
            static ULONGLONG lastLockMs = 0;
            if (now - lastLockMs >= 8) {
                lastLockMs = now;
                RECT cr{}; GetClientRect(g_game, &cr);
                if (C.aim) DoAimbot(cr); else { g_aimHave = false; g_aimHasLock = false; }
                if (C.bt) DoBulletTrack(); else { g_btHasLock = false; InterlockedExchange(&g_btLockReady, 0); }
            }
        } else {
            g_aimHave = false; g_aimHasLock = false;
            g_btHasLock = false; InterlockedExchange(&g_btLockReady, 0);
        }
        SendAim();

        {   // frame pacing: 16 MB surface + UpdateLayeredWindow is expensive, cap at ~60 fps,
            // but wake early (>=6ms) on UI click/keypress so clicks feel instant.
            static ULONGLONG lastRender = 0;
            static bool wasRendering = false;
            bool hitActive = C.hitMarkerOn && (GetTickCount() < g_hitMarkerUntil);
            bool any = g_menuOpen || (C.esp && C.espIsland) || (C.espIsland && (C.islandBuffs || C.islandFps)) ||
                       C.radarOn || C.offscreenArrows || C.espTeammates || C.crosshairOn || hitActive ||
                       C.freecamOn || (g_spectateNp != nullptr) ||
                       (C.aim && (C.aimDrawFov || C.aimDrawLine)) || (C.bt && (C.btDrawFov || C.btDrawLine));
            if (!any && C.esp) { TargGuard g; for (auto& t : g_targets) { if (t.onOk) { any = true; break; } } }
            if (!any && C.wesp && g_worldCsInit) {
                EnterCriticalSection(&g_worldCs);
                any = !g_worldSnap.items.empty();
                LeaveCriticalSection(&g_worldCs);
            }
            ULONGLONG minFrameMs = forceRender ? 8 : ((g_menuOpen || C.aim || C.bt || C.radarOn || C.offscreenArrows || hitActive) ? 16 : 22);
            bool due = (now - lastRender >= minFrameMs);
            if (any && !C.pauseOverlay && due) {
                lastRender = now;
                ULONGLONG t0 = GetTickCount();
                RenderFrame();
                renderMsSum += (long)(GetTickCount() - t0);
                ++renderFrames;
                wasRendering = true;
            }
            else if ((!any || C.pauseOverlay) && wasRendering) { lastRender = now; RenderFrame(); wasRendering = false; }
        }
        ++frames;
        if (now - lastLog > 5000) {
            lastLog = now;
            int onscreen = 0;
            char first[128] = "-";
            std::vector<Target> snapD; { TargGuard g; snapD = g_targets; }
            for (auto& t : snapD) {
                if (t.onOk) {
                    if (onscreen == 0) sprintf(first, "w=(%.1f,%.1f,%.1f) d=%.1fm s=(%.0f,%.0f)", t.world.x, t.world.y, t.world.z, t.dist, t.sh.x, t.sh.y);
                    ++onscreen;
                }
            }
            LONG hpBits = InterlockedCompareExchange(&g_hbPlayerHpBits, 0, 0);
            float pHp = -1.f; memcpy(&pHp, &hpBits, 4);
            if (renderFrames > 0) { L("render: n=%d avg=%ldms", renderFrames, renderMsSum / renderFrames); renderMsSum = 0; renderFrames = 0; }
            L("heartbeat frames=%d ticks=%ld targets=%zu onscreen=%d hp=%.0f camPos=(%.1f,%.1f,%.1f) first=%s cam=%p pix=%dx%d menu=%d esp=%d aim=%d",
              frames, g_mtTicks, snapD.size(), onscreen, pHp, g_camPos.x, g_camPos.y, g_camPos.z, first, (void*)G.cam, G.pixW, G.pixH, (int)g_menuOpen, (int)C.esp, (int)C.aim);
        }
        Sleep(4);
    }

    // Unfreeze & restore player speed / third-person / parkour / melee / magnet / ghost on main thread BEFORE uninstalling HookMainTick
    C.freezeZombies = false;
    C.freezeLockHard = false;
    C.zombieSpeedMul = 1.f;
    C.playerSpeedMul = 1.f;
    C.thirdPerson = false;
    C.antiAim = false;
    C.infAirDash = false;
    C.infDoubleJump = false;
    C.unlockAllParkour = false;
    C.jumpMul = 1.f;
    C.gravityMul = 1.f;
    C.meleeNoCd = false;
    C.magnetOn = false;
    C.ghostInvis = false;
    C.forceFullAuto = false;
    C.wesp = false;
    C.zombieScaleMul = 1.f;
    C.noFog = false;
    C.fullbright = false;
    C.freecamOn = false;
    C.timeScaleOn = false;
    C.timeScale = 1.f;
    if (C.weatherSel != 0 && g_mtTicks > 0) QueueMtJob(MT_APPLY_WEATHER, "", nullptr, 0);
    g_spectateNp = nullptr;
    g_spectateName.clear();
    g_mpSingleFrozen.clear();
    InterlockedExchange(&g_mtSpeedSync, 1);
    Sleep(160);

    // RestoreFreeze + SaveAndRestore run inside HookMainTick (main thread). Keep the hook
    // installed until that handshake completes, otherwise IL2CPP would be called off-thread.
    if (g_mainInitState == 2) {
        InterlockedExchange(&g_finalRestoreReq, 1);
        ULONGLONG t0 = GetTickCount();
        while (g_finalRestoreDone == 0 && GetTickCount() - t0 < 1500) Sleep(10);
        if (g_finalRestoreDone == 0) L("final restore: main-thread timeout (game not ticking?)");
    }
    UninstallMainTickHook();
    Sleep(120);
    RestoreAllPatches();
    Sleep(40);
    if (g_cavePage) { VirtualFree(g_cavePage, 0, MEM_RELEASE); g_cavePage = nullptr; }
    if (g_ov) { DestroyWindow(g_ov); g_ov = nullptr; }
    UnregisterClassW(L"MortuusModOverlay", g_self);
    DestroySurface();
    if (g_colorSvBmp) { delete g_colorSvBmp; g_colorSvBmp = nullptr; }
    if (g_colorHueBmp) { delete g_colorHueBmp; g_colorHueBmp = nullptr; }
    if (g_font) { delete g_font; g_font = nullptr; }
    if (g_fontB) { delete g_fontB; g_fontB = nullptr; }
    if (g_fontSB) { delete g_fontSB; g_fontSB = nullptr; }
    if (g_fontS) { delete g_fontS; g_fontS = nullptr; }
    if (g_ff) { delete g_ff; g_ff = nullptr; }
    GdiplusShutdown(g_gdiplus);
    L("== MortuusMod unloaded cleanly ==");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    releaseSync();
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        {
            char base[MAX_PATH] = {};
            if (GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH - 40) > 0) {
                char dir[MAX_PATH] = {};
                wsprintfA(dir, "%s\\MortuusMod", base);
                CreateDirectoryA(dir, nullptr);
                char lp[MAX_PATH] = {};
                wsprintfA(lp, "%s\\mod.log", dir);
                LogInit(lp);
            }
        }
        L("DllMain attach, hmod=%p", (void*)h);
        InitializeCriticalSection(&g_targLock); g_targLockInit = true;
        InitializeCriticalSection(&g_visLock); g_visLockInit = true;
        InitializeCriticalSection(&g_mtCs); g_mtCsInit = true;
        InitializeCriticalSection(&g_cardCs); g_cardCsInit = true;
        InitializeCriticalSection(&g_btCs); g_btCsInit = true;
        InitializeCriticalSection(&g_worldCs); g_worldCsInit = true;
        InitializeCriticalSection(&g_bmCs); g_bmCsInit = true;
        InitializeCriticalSection(&g_mateCs); g_mateCsInit = true;
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}