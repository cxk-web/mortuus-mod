// scan2: validate runtime paths needed by the mod:
//  - GC heap singleton discovery (DungeonWaves, DungeonRoguelike, DevCheats class refs)
//  - Camera.get_main + WorldToScreenPoint + pixelWidth/Height
//  - zombie eye world pos -> screen projection for every live Zombie
//  - player (NetPlayer.All[0]) position / points
//  - static field read/write round-trip on GunDebug / DevCheats
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>
#include <map>
#include <math.h>

Il2CppApi g_api{};

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

template <typename T>
static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return false;
    fn = (T)GetProcAddress(ga, name);
    return fn != nullptr;
}

#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); missing++; } } while (0)

bool Il2CppBind() {
    int missing = 0;
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(image_get_name); BIND(image_get_class_count); BIND(image_get_class);
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_get_parent);
    BIND(class_get_image); BIND(class_get_flags); BIND(class_instance_size);
    BIND(class_get_type_token); BIND(class_get_fields); BIND(class_get_methods);
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(class_is_valuetype); BIND(class_is_enum); BIND(class_from_name);
    BIND(object_get_class); BIND(field_get_offset); BIND(field_get_name);
    BIND(field_get_type); BIND(field_get_flags); BIND(method_get_name);
    BIND(method_get_param_count); BIND(method_get_return_type);
    BIND(method_get_flags); BIND(method_is_instance);
    BIND(type_get_name); BIND(type_get_type); BIND(class_from_il2cpp_type);
    BIND(thread_attach); BIND(object_new); BIND(runtime_class_init);
    BIND(runtime_invoke); BIND(string_new); BIND(string_length); BIND(string_chars);
    BIND(gc_foreach_heap); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(array_length);
    return missing == 0;
}

// ---------------- class lookup ----------------
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        Il2CppClass* c = g_api.class_from_name(img, ns, name);
        if (c) return c;
    }
    return nullptr;
}

static FieldInfo* FindField(Il2CppClass* k, const char* name) {
    if (!k) return nullptr;
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        FieldInfo* f = g_api.class_get_field_from_name(c, name);
        if (f) return f;
    }
    return nullptr;
}

static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    if (!k) return nullptr;
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc);
        if (m) return m;
    }
    return nullptr;
}

static float SGet(Il2CppClass* k, const char* name) {
    FieldInfo* f = FindField(k, name);
    if (!f) return -99999.f;
    float v = 0; g_api.field_static_get_value(f, &v); return v;
}
static unsigned char BGet(Il2CppClass* k, const char* name) {
    FieldInfo* f = FindField(k, name);
    if (!f) return 0;
    unsigned char v = 0; g_api.field_static_get_value(f, &v); return v;
}
static void BSet(Il2CppClass* k, const char* name, unsigned char v) {
    FieldInfo* f = FindField(k, name);
    if (f) g_api.field_static_set_value(f, &v);
}
static void SSet(Il2CppClass* k, const char* name, float v) {
    FieldInfo* f = FindField(k, name);
    if (f) g_api.field_static_set_value(f, &v);
}

// ---------------- heap scan ----------------
struct HeapHit { Il2CppClass* want; Il2CppObject* found; int count; };
static void HeapCb(Il2CppObject* obj, void* ud) {
    HeapHit* h = (HeapHit*)ud;
    if (!obj) return;
    Il2CppClass* k = g_api.object_get_class(obj);
    if (k == h->want) {
        h->count++;
        if (!h->found) h->found = obj;
    }
}

static Il2CppObject* FindLiveInstance(Il2CppClass* k, int* outCount) {
    HeapHit h{ k, nullptr, 0 };
    g_api.gc_foreach_heap(HeapCb, &h);
    if (outCount) *outCount = h.count;
    return h.found;
}

struct V3 { float x, y, z; };

static std::string ObjName(Il2CppObject* o) {
    if (!o) return "null";
    Il2CppClass* k = g_api.object_get_class(o);
    const char* n = g_api.class_get_name(k);
    const char* ns = g_api.class_get_namespace(k);
    std::string s = ns && *ns ? std::string(ns) + "." + n : std::string(n);
    return s;
}

// read list elements
static int ListCount(Il2CppObject* list) {
    if (!list) return 0;
    int32_t n = 0;
    memcpy(&n, (char*)list + 0x18, 4);
    return n;
}
static Il2CppObject* ListItem(Il2CppObject* list, int i) {
    Il2CppObject* arr = nullptr;
    memcpy(&arr, (char*)list + 0x10, 8);
    if (!arr) return nullptr;
    Il2CppObject* item = nullptr;
    memcpy(&item, (char*)arr + 0x20 + (size_t)i * 8, 8);
    return item;
}

static bool InvokeV3Out(const MethodInfo* m, void* obj, const void* arg, V3* out) {
    void* argv[1] = { (void*)arg };
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, obj, argv, &exc);
    if (!r) return false;
    memcpy(out, (char*)r + 0x10, 12);
    return true;
}

static DWORD WINAPI Worker(LPVOID) {
    CreateDirectoryA("D:\\deepseek\\other\\mortuus_mod\\out", nullptr);
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan2.log", "w");
    if (!g_log) return 1;
    L("== scan2 start ==");
    if (!Il2CppBind()) { L("bind failed"); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* kZombie = FindClass("", "bvz");
    Il2CppClass* kCam = FindClass("UnityEngine", "Camera");
    Il2CppClass* kWaves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    Il2CppClass* kRogue = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    Il2CppClass* kDev = FindClass("Brutalist.Dungeon", "DevCheats");
    Il2CppClass* kGun = FindClass("Brutalist.Guns", "GunDebug");
    Il2CppClass* kNetP = FindClass("Brutalist.Net", "NetPlayer");
    L("classes: zombie=%p cam=%p waves=%p rogue=%p dev=%p gun=%p netp=%p",
      (void*)kZombie, (void*)kCam, (void*)kWaves, (void*)kRogue, (void*)kDev, (void*)kGun, (void*)kNetP);
    if (!kZombie || !kCam) { L("core class missing"); return 1; }

    // ---- DevCheats static round trip ----
    if (kDev) {
        L("dev.GodMode=%d dev.DamageMultiplier=%.3f dev.PointsMultiplier=%.3f dev.SpeedMultiplier=%.3f",
          BGet(kDev, "GodMode"), SGet(kDev, "DamageMultiplier"), SGet(kDev, "PointsMultiplier"), SGet(kDev, "SpeedMultiplier"));
        const MethodInfo* mKill = FindMethod(kDev, "KillAllZombies", 0);
        L("dev.KillAllZombies=%p (not called)", (void*)mKill);
    }
    if (kGun) {
        L("gun.InfiniteMagazine=%d InfiniteReserve=%d NoRecoil=%d NoSpread=%d FireRateMultiplier=%.3f",
          BGet(kGun, "InfiniteMagazine"), BGet(kGun, "InfiniteReserve"),
          BGet(kGun, "NoRecoil"), BGet(kGun, "NoSpread"), SGet(kGun, "FireRateMultiplier"));
    }

    // ---- camera ----
    const MethodInfo* mCamMain = FindMethod(kCam, "get_main", 0);
    const MethodInfo* mW2S = FindMethod(kCam, "WorldToScreenPoint", 1);
    const MethodInfo* mPW = FindMethod(kCam, "get_pixelWidth", 0);
    const MethodInfo* mPH = FindMethod(kCam, "get_pixelHeight", 0);
    L("cam methods main=%p w2s=%p pw=%p ph=%p", (void*)mCamMain, (void*)mW2S, (void*)mPW, (void*)mPH);
    Il2CppObject* cam = mCamMain ? g_api.runtime_invoke(mCamMain, nullptr, nullptr, nullptr) : nullptr;
    L("camera.main=%p (%s)", (void*)cam, ObjName(cam).c_str());
    int pw = 0, ph = 0;
    if (cam && mPW) { Il2CppObject* r = g_api.runtime_invoke(mPW, cam, nullptr, nullptr); if (r) memcpy(&pw, (char*)r + 0x10, 4); }
    if (cam && mPH) { Il2CppObject* r = g_api.runtime_invoke(mPH, cam, nullptr, nullptr); if (r) memcpy(&ph, (char*)r + 0x10, 4); }
    L("camera pixel=%dx%d", pw, ph);

    // ---- camera world transform via Transform.get_position ----
    Il2CppClass* kComp = FindClass("UnityEngine", "Component");
    Il2CppClass* kTr = FindClass("UnityEngine", "Transform");
    const MethodInfo* mGetTr = FindMethod(kComp, "get_transform", 0);
    const MethodInfo* mGetPos = FindMethod(kTr, "get_position", 0);
    const MethodInfo* mGetFwd = FindMethod(kTr, "get_forward", 0);
    L("comp.get_transform=%p tr.get_position=%p tr.get_forward=%p", (void*)mGetTr, (void*)mGetPos, (void*)mGetFwd);
    if (cam && mGetTr && mGetPos) {
        Il2CppObject* tr = g_api.runtime_invoke(mGetTr, cam, nullptr, nullptr);
        V3 p{}; if (tr && InvokeV3Out(mGetPos, tr, nullptr, &p)) L("camera pos %.2f %.2f %.2f", p.x, p.y, p.z);
        V3 f{}; if (tr && mGetFwd && InvokeV3Out(mGetFwd, tr, nullptr, &f)) L("camera fwd %.3f %.3f %.3f", f.x, f.y, f.z);
    }

    // ---- zombies ----
    FieldInfo* fAll = FindField(kZombie, "All");
    Il2CppObject* list = nullptr;
    if (fAll) { g_api.field_static_get_value(fAll, &list); }
    L("zombie.All=%p count=%d", (void*)list, ListCount(list));
    const MethodInfo* mEye = FindMethod(kZombie, "vnq", 0);
    const MethodInfo* mMaxHp = FindMethod(kZombie, "vne", 0);
    L("zombie.V3getter(vnq)=%p maxHpgetter(vne)=%p", (void*)mEye, (void*)mMaxHp);
    for (int i = 0; i < ListCount(list) && i < 12; ++i) {
        Il2CppObject* z = ListItem(list, i);
        if (!z) continue;
        V3 eye{}; bool ok = mEye && InvokeV3Out(mEye, z, nullptr, &eye);
        float hp = 0; memcpy(&hp, (char*)z + 0x78, 4);
        float maxhp = 0;
        if (mMaxHp) { Il2CppObject* r = g_api.runtime_invoke(mMaxHp, z, nullptr, nullptr); if (r) memcpy(&maxhp, (char*)r + 0x10, 4); }
        int alive = 0; memcpy(&alive, (char*)z + 0x88, 1);
        V3 sp{}, w{}; bool proj = false;
        if (ok && cam && mW2S) {
            w = eye;
            V3 out{}; if (InvokeV3Out(mW2S, cam, &w, &out)) { sp = out; proj = out.z > 0.f; }
        }
        float dist = 0;
        if (ok) {
            V3 c{}; if (cam && mGetTr && mGetPos) { Il2CppObject* tr = g_api.runtime_invoke(mGetTr, cam, nullptr, nullptr); if (tr) InvokeV3Out(mGetPos, tr, nullptr, &c); }
            float dx = eye.x - c.x, dy = eye.y - c.y, dz = eye.z - c.z;
            dist = (float)sqrt(dx * dx + dy * dy + dz * dz);
        }
        L("z[%d] %s eye=(%.2f,%.2f,%.2f) hp=%.2f max=%.2f dead=%d screen=(%.1f,%.1f,z=%.2f) proj=%d dist=%.1f",
          i, ObjName(z).c_str(), eye.x, eye.y, eye.z, hp, maxhp, alive, sp.x, sp.y, sp.z, proj ? 1 : 0, dist);
    }

    // ---- NetPlayer ----
    if (kNetP) {
        FieldInfo* fN = FindField(kNetP, "All");
        Il2CppObject* nl = nullptr; if (fN) g_api.field_static_get_value(fN, &nl);
        L("netplayer.All count=%d", ListCount(nl));
        Il2CppObject* np = ListItem(nl, 0);
        if (np) {
            int pts = 0; memcpy(&pts, (char*)np + 0xAC, 4);
            unsigned char life = 0; memcpy(&life, (char*)np + 0x72, 1);
            Il2CppObject* avatar = nullptr; memcpy(&avatar, (char*)np + 0x100, 8);
            L("netplayer[0] points=%d life=%d avatar=%s", pts, life, ObjName(avatar).c_str());
        }
    }

    // ---- wave/roguelike singletons via heap ----
    if (kWaves) {
        int cnt = 0; Il2CppObject* inst = FindLiveInstance(kWaves, &cnt);
        L("DungeonWaves instances=%d first=%p", cnt, (void*)inst);
        if (inst) {
            float regen = 0, delay = 0; unsigned char hr = 0;
            memcpy(&regen, (char*)inst + 0x158, 4);
            memcpy(&delay, (char*)inst + 0x154, 4);
            memcpy(&hr, (char*)inst + 0x150, 1);
            int round = 0; memcpy(&round, (char*)inst + 0x114, 4);
            int cap = 0; memcpy(&cap, (char*)inst + 0x12C, 4);
            float conc = 0; memcpy(&conc, (char*)inst + 0x130, 4);
            L("waves round=%d hardCap=%d concurrent=%.3f healthRegen=%d regenDelay=%.2f regenPerSec=%.3f",
              round, cap, conc, hr, delay, regen);
        }
    }
    if (kRogue) {
        int cnt = 0; Il2CppObject* inst = FindLiveInstance(kRogue, &cnt);
        L("DungeonRoguelike instances=%d first=%p", cnt, (void*)inst);
        if (inst) {
            int draftLeft = 0; memcpy(&draftLeft, (char*)inst + 0x4, 4); // static area is shared; instance dump:
            int cards = 0; memcpy(&cards, (char*)inst + 0x24, 4);
            Il2CppObject* offers = nullptr; memcpy(&offers, (char*)inst + 0x68, 8);
            L("rogue staticDraftLeft=%d cards=%d offers=%p", draftLeft, cards, (void*)offers);
            int n2 = ListCount(offers);
            L("rogue offers count=%d", n2);
            for (int i = 0; i < n2 && i < 8; ++i) {
                Il2CppObject* c = ListItem(offers, i);
                if (!c) continue;
                char* s1 = nullptr; memcpy(&s1, (char*)c + 0x10, 8);
                L("  offer[%d] %s str=%p", i, ObjName(c).c_str(), (void*)s1);
                if (s1) {
                    int32_t len = 0; memcpy(&len, (char*)s1 + 0x10, 4);
                    char buf[128]{}; int cp = len > 60 ? 60 : len;
                    memcpy(buf, (char*)s1 + 0x14, cp * 2);
                    char out[128]{}; for (int q = 0; q < cp; ++q) out[q] = buf[q * 2];
                    L("    text='%s'", out);
                }
            }
        }
    }

    L("== scan2 done ==");
    fclose(g_log);
    g_log = nullptr;
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
