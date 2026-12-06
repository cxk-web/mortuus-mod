# Mortuus 全功能 Mod 开发提示词 v1.1（可直接投喂给编程 Agent）

> 复制整段给具备文件读写 / 编译 / 调试能力的 Agent，替换 `<>` 占位符。
> 产物：单文件 `MortuusMod.exe`（内嵌 DLL + 注入器），注入后 `INSERT` 弹出暗色玻璃风精美菜单。
> 功能：ESP、自瞄（可选部位）、子弹追踪、波次数量、**强化牌任意拿取、点数、人物血量、僵尸血量、
> 精英怪数量、射速、弹夹、伤害、备弹（切枪保持）、僵尸移速、元素触发概率、后坐力、回血速度**。

---

## 角色与铁律

你是 Windows x64 游戏逆向 + 内挂开发工程师，工作于本地沙箱、目标是你自己的测试实例。

**必须**：所有地址来自运行时 AOB 扫描 + 指针链解析，日志打印命中结果；每项写入都有 baseline 备份，可一键还原。
**禁止**：编造偏移、写死绝对地址、用假数据冒充已实现、把仿真演示说成已接通游戏、静默失败（未命中签名必须在 UI 显示红色不可用状态）。

---

## 功能矩阵（共 17 项，逐项都要真实实现）

| # | 功能 | 实现方式 | 页签 |
|---|---|---|---|
| 1 | ESP 僵尸（框/骨骼/渐变血条/名字/距离/头点） | 采集 + 绘制 | 视觉 |
| 2 | 自瞄（头/颈/胸/骨盆/最近骨骼、FOV、平滑、按键） | 角度计算 + 鼠标/写视角 | 战斗 |
| 3 | 子弹追踪（改弹丸初速，或射线强制命中） | Hook 弹丸生成 | 战斗 |
| 4 | 下一波僵尸数量（set/multiply/add + 钳制） | Hook 波次生成 | 世界 |
| 5 | **强化牌任意拿取 / 全拿 / 重 roll** | Hook 发牌 + 选择 | 强化 |
| 6 | 点数（技能点/货币，可冻结） | 字段写 + 冻结 | 强化 |
| 7 | 当前人物血量 / 上限 / 无敌 | 字段写 + 每帧锁 | 战斗 |
| 8 | 僵尸血量倍率（新生成的也生效） | Hook 僵尸初始化 | 世界 |
| 9 | 精英怪出现数量 / 概率 | Hook 波次精英配额 | 世界 |
| 10 | 当前武器射速 | 字段写 + 武器绑定 | 武器 |
| 11 | 弹夹子弹数 | 字段写 + 武器绑定 | 武器 |
| 12 | 伤害 | 字段写 + 武器绑定 | 武器 |
| 13 | 备弹数 | 字段写 + 武器绑定 | 武器 |
| 14 | 僵尸移动速度 | 全局倍率 / Hook 速度计算 | 世界 |
| 15 | 元素发生概率（燃烧/冰冻/电击…） | 字段数组写 / Hook 判定 | 战斗 |
| 16 | 武器后坐力 | Hook 后坐力施加 / 参数写 0 | 武器 |
| 17 | 回血速度 | 字段写 + 冻结 / Hook regen | 战斗 |

> 10–13 的硬要求：**切到别的武器再切回来，修改值必须还在**（见"持久化覆盖引擎"）。

---

## 阶段 0：环境与骨架

1. 读 PE 头确认 x64；识别渲染后端：D3D11 → Hook `IDXGISwapChain::Present`（vtable 第 8 项）+ `ResizeBuffers`；D3D12/OpenGL/Vulkan/Unity-IL2CPP 按对应方案。
2. 工程：`src/`（dll）、`injector/`（exe）、`assets/`（字体/图标）、`mod.rc`。编译用 MinGW-w64 g++（本机 `D:\Program Files\mingw64\bin`）或 MSVC，依赖仅 ImGui + MinHook 源码内联。
3. DLL 在独立线程初始化（加载器锁内禁止 D3D/MinHook）；`END` 键走"还原全部 baseline → 卸载 Hook → FreeLibraryAndExitThread"。

---

## 阶段 0.5：增量交付协议（强制，防止"全部写完才发现全废"）

**核心原则：一次只点亮一个功能，每点亮一个立刻给出可验证证据，通过门禁才写下一个；全部通过后在 M10 一次性收口打包。**

### 每个里程碑必须提交"证据三件套"

1. **跑得起来**：编译日志 `0 error 0 warning(致命级)`，产物路径与实际文件大小。
2. **真的生效**：`mod.log` 里对应关键行（签名命中、拦截数值、re-apply、覆盖项计数），原文粘贴，不许总结。
3. **看得见**：界面/游戏内截图（ESP 方框、菜单对应页签、强化卡牌网格、切枪后数值）。

### 展示格式（每完成一个里程碑就发一次）

```
[M3 通过] 实体采集 + ESP
采集: 23 个实体 / 绘制 23 框 / 剔除 5 个超距
日志: [scan] entity_list hit=1 addr=0x7FF6A1C40B20 | [wld] ents=23 local=0x2A1F...
证据: esp_m3.png（游戏内截图）  scan_report.txt:12
风险: 无 | 下一步: M4 自瞄
```

失败就这样报，不许粉饰：

```
[M3 失败] 实体数量 0
现象: 框一个都不显示；[wld] ents=0 count=0
怀疑: countOffset 取错 / entityListChain 少一级
下一步: 对 count 字段下写入断点重取偏移（预计 20 分钟）
```

### 防"整个程序无效"的硬约束

- 每完成一个里程碑，游戏必须仍可正常游玩；做不到就回退该里程碑而不是继续叠加。
- 任何 Hook 安装失败 → 该功能在 UI 置灰 + 红字原因，**不阻塞其他功能、不崩溃**。
- 功能线程用 SEH（`__try/__except`）或顶层 try/catch 包裹；单次异常 = 关闭该功能 + 还原它的 baseline + 写日志，主进程继续跑。
- 写内存前先校验地址可读（`VirtualQuery`）+ 值在合理范围，异常值直接丢弃并日志，绝不盲写。
- 看门狗线程：每 500ms 检查采集/绘制/自瞄线程心跳，卡死则重启该线程（最多 3 次，之后置灰）。
- 每步开始前 `git commit`（或目录快照），失败可一键回到上一个可用状态。

---

## 阶段 1：抓函数与偏移（核心，不可跳过）

每个目标按"定位 → 取签名 → 解析指针链 → 写 profile.json"四步走。

### 1.1 定位手法

| 目标 | 手法 |
|---|---|
| 波次生成函数 | CE 搜僵尸总数/待生成数 → 写入断点 → 回溯到生成入口 |
| 精英配额 | 同上，在生成函数内找"精英数量/精英概率"参数或全局配置结构 |
| 弹丸生成 | 开枪瞬间对弹丸数组 size 或速度字段下写入断点 |
| 僵尸初始化 | 僵尸出现瞬间对 `hp` 下写入断点，取写入方函数（改血量倍率用） |
| 实体列表 | 搜血量/坐标特征 → 找指向实体指针数组的静态指针 → 逐级回溯 2–4 级 |
| 摄像机/ViewMatrix | 搜 pitch/yaw 相邻浮点，或 RenderDoc 抓 cbuffer |
| 玩家属性块 | 搜当前血量 → 回溯 player 对象；点数、回血速率通常在同结构附近 |
| 强化牌系统 | 回合结束弹卡时对"卡牌数量"下断点 → 发牌函数；再对玩家选中回调下断点 → 选择函数；卡牌结构 `{id, name, rarity, stacks}` |
| 武器对象 | 搜弹夹剩余数 → 回溯 weapon 结构；射速/伤害/备弹/后坐力通常同结构或指向的 weaponDef |
| 换枪函数 | 切枪瞬间对"当前武器指针"下写入断点 → `EquipWeapon(id)` |
| 元素概率 | 搜 0–1 浮点数组（燃烧/冰冻/电击…连续排列），或对元素触发分支下断点 |

### 1.2 取签名

- 复制入口 16–32 字节，变化部分替 `??`；每功能 **≥2 组候选**。
- CE AOB 全模块扫描需**唯一命中**；记录 `occurrence / instructionOffset / relativeOffset / instructionLength`。

### 1.3 profile.json（所有 `0x0` 必须换成实测值）

```json
{
  "exeName": "Mortuus-Win64-Shipping.exe",
  "entity": { "health": 0, "maxHealth": 0, "position": 0, "velocity": 0, "team": 0,
              "isZombie": 0, "alive": 0, "nameOffset": 0, "boneCount": 4, "bones": [0,0,0,0] },
  "player": { "health": 0, "maxHealth": 0, "points": 0, "regenRate": 0,
              "elementChances": 0, "elementCount": 4, "statChain": [0,0,0,0] },
  "zombie": { "hpOffset": 0, "hpMaxOffset": 0, "speedOffset": 0,
              "hpMultiplier": 1.0, "speedMultiplier": 1.0, "eliteCount": 0, "eliteChance": 0.0 },
  "weapon": { "currentWeaponOffset": 0, "clip": 0, "reserve": 0, "damage": 0, "fireRate": 0,
              "recoil": 0, "recoilCurve": 0, "defPtrOffset": 0,
              "fireRateMode": "rpm", "damageMode": "flat" },
  "perk":   { "offerFn": "perk_offer", "selectFn": "perk_select", "rerollFn": "perk_reroll",
              "cardsArrayOffset": 0, "cardsCountOffset": 0, "cardStride": 0x20,
              "cardIdOffset": 0, "cardRarityOffset": 8, "cardStacksOffset": 0x10,
              "allowDuplicate": true, "freeReroll": true },
  "wave":  { "signature": "wave_spawn", "mode": "multiply", "argIndex": 1, "value": 3,
             "clampMax": true, "maxZombies": 200, "eliteArgIndex": -1 },
  "magic": { "signature": "bullet_spawn", "mode": "velocity", "velocityOffset": 0,
             "speedOffset": 0, "speed": 3000, "leadTarget": true },
  "aim":   { "hitbox": 0, "fovDeg": 12, "smooth": 6, "mode": 0, "maxDistance": 300,
             "aimKey": 6, "visibleOnly": false },
  "esp":   { "box": true, "skeleton": true, "healthBar": true, "names": true,
             "distance": true, "headDot": true, "maxDistance": 400 },
  "world": { "entityListMode": "ptr_array", "arrayOffset": 0, "countOffset": 0, "stride": 8,
             "listBaseChain": [0,0,0,0], "localPlayerChain": [0,0,0,0],
             "cameraChain": [0,0,0,0], "viewMatrixOffset": 0, "camPosOffset": 0,
             "viewAnglesOffset": 0, "viewMatrixColumnMajor": true },
  "signatures": []
}
```

---

## 阶段 2：通用基础设施

### 2.1 内存层
AOB 8MB 分块流式扫描（尾部保留 `len-1` 跨块）；指针链前 n-1 步解引用、末步加偏移；`target = site + instrLen + *(int32*)(site+relOffset)`；写入先 `VirtualProtectEx(RWX)`，写完恢复 + `FlushInstructionCache`。

### 2.2 Inline Hook
14 字节 `FF 25 00 00 00 00` + imm64；反汇编 prologue 凑够 14 字节（支持 push/mov/sub rsp/lea/test/cmp/xor/endbr64），遇 rel8 短跳转换挂点；跳板修正 `mod==00&&rm==101` 的 rip 相对 disp32；卸载按备份还原。

### 2.3 持久化覆盖引擎（所有"改数值"功能的地基）

```cpp
struct Override {
    uintptr_t addr;            // 目标字段
    size_t    size;            // 4 / 8 / N
    std::vector<uint8_t> baseline;  // 首次写入前快照
    std::vector<uint8_t> value;     // 期望值
    bool frozen;               // true = 每 tick 强制写回
    std::string key;           // 例: "wpn:17:clip"
};
```

- 首次写入必存 baseline；**关闭开关 = 写回 baseline**，不是写 0。
- 冻结型（血量/点数/回血/元素概率）：每 50ms 检查并写回，游戏自己改了也拉回来。
- 武器型：值随 `weaponId` 分桶缓存 `map<int, WeaponOverrideSet>`，**换枪后自动重放**（见 2.7）。
- 所有 override 登记进全局表，`END` 卸载时整体还原。

### 2.4 签名未命中处理
对应开关置灰 + 红色提示"签名未命中：<name>"，并在 `mod.log` 打印已尝试的全部 pattern 与命中数，禁止假装可用。

---

## 阶段 3：功能实现规范

### 3.1 ESP
`clip = M*(x,y,z,1)`，`w<=0.001` 剔除，`sx=W/2*(1+x/w)`，`sy=H/2*(1-y/w)`；列/行主序按 `viewMatrixColumnMajor` 切换并两种都实测。方框 `boxW=boxH*0.42`（≥6px）、骨骼连线、左侧 3px 渐变血条（<35% 转红）、名称 + `%.0fm`、头点。采集 8ms 一次写快照，绘制按刷新率加锁读。

### 3.2 自瞄
`pitch=atan2(dz,len(dx,dy))`、`yaw=atan2(dy,dx)`；`Δ=sqrt(Δyaw²+Δpitch²) <= fovDeg` 取最小；`mode 0` 鼠标相对位移，`mode 1` 写 `camera+viewAnglesOffset` 的 `Vec2{pitch,yaw}`；平滑按 `deltaTime*smooth` 收敛；仅按键按住生效，松键立即停。

### 3.3 子弹追踪
调用原函数拿 RAX 弹丸指针 → 写 `dir*speed` 到 `proj+velocityOffset` 与 `proj+speedOffset`；方向 = 摄像机 → 锁定命中点，提前量 `tof=dist/speed`；`trace` 模式 Hook 射线判定强制命中。目标选择与自瞄共用同一函数。

### 3.4 波次数量 / 精英数量
```cpp
int64_t DetourWave(int64_t a1,int64_t a2,int64_t a3,int64_t a4){
    int64_t* args[4]={&a1,&a2,&a3,&a4};
    int64_t nv = (mode==0)?v:(mode==1? *args[argIndex]*v : *args[argIndex]+v);
    if (clampMax) nv = min(nv,(int64_t)maxZombies);
    *args[argIndex] = max<int64_t>(nv,0);
    if (eliteArgIndex>=0 && eliteCountSet) *args[eliteArgIndex] = eliteCount;
    return origWave(a1,a2,a3,a4);
}
```
- 参数是 `float`（xmm0）时改用汇编壳保存/改写 xmm0，别用 int 签名硬套。
- 精英怪：优先写波次配置里的 `eliteCount / eliteChance` 字段（若为概率 float，钳制 0–1）；退路才是 Hook 配额参数。

### 3.5 强化牌任意拿取（新增重点）
1. **发牌**：Hook `perk_offer`，在调用原函数后读卡牌数组（`cardsArrayOffset`/`cardsCountOffset`/`cardStride`），把候选项**补满到 N 张**（从全卡池按 id 抽），并保证稀有度可选。
2. **选择**：Hook `perk_select(cardIndex/cardId)`，绕过"已选过 / 次数限制"判断：直接调用原函数前把"已选标记/可选次数"清零或置为允许。
3. **全拿**：遍历当前候选数组，逐张以 1 帧间隔调用 `perk_select`，避免同帧重复触发结算。
4. **重 roll**：调用 `perk_reroll`（或重新触发 offer）后刷新 UI 网格。
5. **卡池直取**：提供"指定卡 id 直接获得"输入框，调用 `perk_select(id)` 走正常结算（保证 buff 真正生效）。
6. 安全：每次操作前后校验 `cardsCount <= 64`，越界即中止并日志；不允许无限递归（全拿时加 `inProgress` 互斥）。

### 3.6 点数 / 人物血量 / 回血速度
- 点数：写 `player+points`，可选冻结；若为多货币结构，按 `points+4*k` 排列提供下拉选择。
- 血量：写 `health`（可超上限，上限同时改 `maxHealth` 避免被夹取），God 模式每帧写回。
- 回血速度：写 `regenRate`（float）；若游戏是"每 tick 加固定值"则 Hook regen 函数改返回值倍率。
- 三者都走 2.3 冻结机制，关闭即还原。

### 3.7 僵尸血量 / 移速（新生成的也生效）
- 血量：Hook 僵尸初始化函数，在调用原函数后写 `hp = hpBase * mult`、`hpMax = hpMaxBase * mult`；同时提供"存量僵尸立即生效"循环（遍历实体列表写一次）。
- 移速：全局 `speedMultiplier` 字段写 + 冻结；无该字段时 Hook 速度计算函数（`movss xmm0,[...]` 处）乘倍率返回。
- 范围钳制：血量倍率 0.1–20、移速 0.1–10，UI 越界即夹取并提示。

### 3.8 武器：射速 / 弹夹 / 伤害 / 备弹（切枪保持）
```cpp
struct WeaponOverrideSet { int fireRate; int clip; int reserve; float damage; bool on[4]; };
static std::map<int, WeaponOverrideSet> g_wpnCache;   // key = weaponId

void ApplyWeapon(int weaponId, uintptr_t wpn) {
    auto& o = g_wpnCache[weaponId];
    if (o.on[0]) { writeRate(wpn, o.fireRate);  }   // fireRateMode: rpm | interval
    if (o.on[1]) { writeInt(wpn + clip, o.clip); }
    if (o.on[2]) { writeInt(wpn + reserve, o.reserve); }
    if (o.on[3]) { writeFloat(wpn + damage, o.damage); }
}

// 换枪 Hook：原函数执行完立刻重放
void* DetourEquip(void* self, int id, ...) {
    void* r = origEquip(self, id, ...);
    uintptr_t wpn = readPtr(self + currentWeaponOffset);
    ApplyWeapon(id, wpn);
    return r;
}
```
- **三重保险**保证"切回还在"：① Equip Hook 后立即重放；② 100ms 巡检 `currentWeapon` 变化 → 重放；③ 若游戏每次切枪从 `weaponDef` 重新拷贝属性（可观察到修改被冲掉），则 Hook 属性拷贝函数，在其后重放。
- 诊断要求：日志打印 `[wpn] id=17 clip 30->999 applied=1`，切枪后打印 `[wpn] re-apply id=17`，便于确认三重保险哪层生效。
- 关闭开关 → 写回该武器 baseline（不是写 0）。
- 弹夹写值需 ≤ 游戏内部 `clipMax` 校验上限，否则会被夹；如被夹取，同时改 `clipMax`。

### 3.9 后坐力
优先 Hook 施加后坐力函数直接 `return`（最稳，不动数据结构）；无函数可挂时写 `recoil` 参数与 `recoilCurve` 为 0。UI 提供 0–100% 抑制滑杆（乘系数）。

### 3.10 元素发生概率
- 若为玩家统计上的 float 数组（燃烧/冰冻/电击/中毒…），按 `elementChances + 4*k` 写值并冻结，UI 每元素一条滑杆（0–100%）。
- 若为命中时 `rand() < chance` 判定，Hook 判定函数在 `element` 命中时返回 true，实现"必定触发"；两种模式都实现，UI 可切。

---

## 阶段 4：UI（精美硬指标）

技术栈 ImGui + D3D11，Present Hook 内渲染。禁止 Win32 原生控件拼菜单。

| 项目 | 规范 |
|---|---|
| 主色 | `#7C5CFF`，hover `#9A80FF`，active `#6A4AF0` |
| 辅色 | `#00E5A0` 成功 / `#FF4D5E` 危险 / `#FFC53D` 警告 |
| 背景 | 窗口 `rgba(14,15,20,0.92)`，卡片 `rgba(22,24,32,0.85)`，描边 `rgba(255,255,255,0.07)` |
| 圆角 | 窗口 12px，控件 7px，滑块手柄 8px |
| 字体 | 中文 PingFang SC/微软雅黑 + JetBrains Mono 数字 + FontAwesome 图标，DPI 缩放 96→1.0 / 144→1.5 |
| 动效 | 页签切换 0.15s ease-out，开关 0.12s，折叠 0.18s，悬停 0.10s；禁止弹跳 |
| ESP | 1px 主色 + 1px 黑描边，3px 渐变血条，1.5px 骨骼线，13px 白字 + 1px 黑阴影 |

左侧 132px 侧边栏，选中项 3px 主色竖条 + 背景渐变；页签顺序：

```
视觉 ESP │ 战斗 自瞄/子弹/血量/元素/回血 │ 武器 射速/弹夹/伤害/备弹/后坐力
世界 波次/精英/僵尸血量/僵尸移速 │ 强化 卡牌/点数 │ 配置 保存/还原/热键
```

- 卡片式：标题行（名称 + 开关）、分割线、参数区，卡片间距 12px。
- 顶部状态胶囊：绿"已注入 · PID"、黄"仿真模式"、红"签名未命中"。
- 底部遥测：`ESP 42 次/秒 · 8.6ms · 覆盖项 12 · 已接管武器 3`。
- 强化页：卡牌以 3×N 网格展示（稀有度色边 + 名称 + 叠层数），点击即拿；按钮"全拿 / 重 roll / 指定卡 id"。
- `INSERT` 开关菜单（0.15s 淡入 + 上移 8px），`END` 卸载并还原，`F1–F4` 切换 ESP/自瞄/子弹/波次，操作有 1.2s toast。
- 改动 300ms 防抖自动写 profile.json，底栏提示"配置已保存"。

---

## 阶段 5：注入与打包

`OpenProcess(PROCESS_ALL_ACCESS)` → `VirtualAllocEx` 写路径 → `CreateRemoteThread(LoadLibraryW)` → `WaitForSingleObject` → 校验 `GetExitCodeThread`。DLL 经 `windres` 内嵌为 `RCDATA 1001`，exe 释放到 `%TEMP%\MortuusMod\<hash>\` 后注入。参数：无参自动找进程、`--pid`、`--name`、`--dll`、`--eject`、`--sim`。产物 `dist/`：`MortuusMod.exe`、`mortuus_mod.dll`、`profile.json`、`README.md`。

---

## 阶段 6：里程碑门禁（M0–M10，逐关通过才许进下一关）

每一关都必须能独立跑起来、能在游戏里看见效果。**禁止把 10 个功能一起写完再一次性调试**。每关结束后按阶段 0.5 的"证据三件套"格式输出一次。

| 关 | 交付内容 | 通过门禁（硬条件） | 常见失败点 |
|---|---|---|---|
| **M0** | 注入器 + 空 DLL + Overlay + 菜单外壳 | 进程注入成功、日志打印 base、INSERT 能开关面板、游戏不崩 | D3D11 Present Hook 崩溃、UTF-8 中文乱码 |
| **M1** | 内存层 + AOB 扫描器 | `scan_report.txt` 列出每条签名 `hit=1/0 + addr`；实体/玩家/波次三条核心签名唯一命中 | 签名跨指令截断、模块体积判断错 |
| **M2** | Overlay + ESP（**先用仿真数据**） | 屏幕出现假人方框/血条/名字，W2S 在转身、跳跃、不同分辨率下不漂移 | 矩阵行列序错、$w\le0$ 未剔除导致鬼影 |
| **M3** | 真实实体采集 + ESP | 游戏内僵尸数量 = ESP 框数量（±0），隔墙可见，超距消失 | 实体列表链少一级、血量偏移取到 maxHp |
| **M4** | 自瞄（部位可选 + FOV + 平滑） | 切换头/胸/腿，落点肉眼可见变化；FOV 圈与实际锁定一致 | 角度写错层（局部/世界）、平滑导致追不上 |
| **M5** | 子弹追踪 | 偏轴 60° 开枪，弹道明显拐向目标；关闭后立刻恢复直线 | 写速度而非方向、提前量没算导致打背后 |
| **M6** | 波次数量 + 精英数量 | 日志 `拦截: 12 -> 36`，下一波真出 36 只；精英设 8 就出 8 | 参数索引错、float 参数没走 xmm 壳 |
| **M7** | 强化牌 + 点数 | 候选项补满、点击即拿、全拿后属性面板数值全涨、reroll 换一批、指定 id 必出 | 选择函数有多处调用只 Hook 了一处 |
| **M8** | 武器四项 + 后坐力 | **A 枪→B 枪→A 枪，射速/弹夹/伤害/备弹四项仍是修改值**；关开关恢复原值 | 属性从 weaponDef 重拷，缺第三重 Hook |
| **M9** | 血量 / 僵尸血量 / 移速 / 元素 / 回血 | 改僵尸血量倍率后**场上老怪立即变肉**；其余逐项滑杆立刻生效 | 只 Hook 初始化漏了存量遍历 |
| **M10** | 打包 + 全量回归 | 18 项验收表逐条打勾并贴日志；`dist/MortuusMod.exe` 干净目录双击可用 | 临时目录释放权限、杀软拦截释放 |

**门禁纪律**：某关连续 2 次不通过 → **停下扩展**，先修基础（签名 / 结构偏移 / 调用约定），不允许带着已知红灯进入下一关。M2 的仿真数据关卡是故意的：它把"绘制链路"和"数据采集"拆开，出问题时能立刻判断是画错还是读错。

---

## 阶段 7：最终验收清单（逐条实测，贴日志；失败就改到通过）

1. 注入日志：`已附加 PID / base / 签名命中 x/y`。
2. 波次 ×3：日志 `拦截: 12 -> 36`，游戏内数量一致。
3. 精英怪：设置数量 8，下一波实际出现 8 只精英（截图）。
4. 子弹追踪：开启后弹道拐向目标，关闭即恢复。
5. 自瞄：切换命中部位，落点随之变化（打头/打胸对比截图）。
6. ESP：隔墙可见、超距消失、切分辨率不偏移。
7. **强化牌**：回合结束后候选项被补满，点击即可拿；"全拿"后 buff 全部生效（属性面板确认）；指定 id 拿取生效；无崩溃、无卡死。
8. 点数：改为 9999 后购买不减少（冻结开启时）。
9. 人物血量：设置 5000/5000 不被夹取，God 模式下不掉血。
10. 僵尸血量 ×5：新一波僵尸明显更肉，**已存在的僵尸也立即生效**。
11. 武器射速/弹夹/伤害/备弹：当前武器生效；**A 枪→B 枪→A 枪，四项修改值仍在**（关键验收）；关闭开关后恢复原始值。
12. 僵尸移速 ×0.2：移动明显变慢，关闭恢复。
13. 元素概率 100%：每次命中必触发对应元素。
14. 后坐力 0%：连续射击准星不抬。
15. 回血速度 ×10：脱战后血量快速回满。
16. UI：INSERT 动画流畅、页签无闪烁、DPI 150% 不糊不越界、无 ImGui 断言。
17. 稳定性：连续 10 分钟无崩溃；`END` 卸载后所有 baseline 已还原、游戏正常运行。
18. 打包：`dist/MortuusMod.exe` 拷到干净目录双击即注入。

---

## 交付物

```
dist/MortuusMod.exe      # 单文件（DLL+注入器+默认 profile）
dist/mortuus_mod.dll     # 排错用
dist/profile.json        # 实测签名与偏移
dist/README.md           # 热键、注入、游戏更新后重扫签名的 5 步流程、故障排查
src/  injector/          # 源码
```

---

## 精简版（可前置）

> 在本地沙箱为 Mortuus（x64）写注入式 Mod：先用 x64dbg/CE 实测抓出波次生成、精英配额、弹丸生成、僵尸初始化、
> 实体列表指针链、摄像机矩阵、玩家属性块、强化牌发牌/选择、武器对象、换枪函数、元素概率数组的 AOB 签名与偏移，
> 写入 profile.json（禁止编造）；再实现 AOB 扫描 + 指针链 + 14 字节 inline hook + baseline 覆盖引擎；
> 做出 ESP、自瞄（头/颈/胸/骨盆可选）、子弹追踪、波次/精英数量、强化牌任意拿取与全拿、点数、人物血量、
> 僵尸血量与移速、射速/弹夹/伤害/备弹（换枪后三重保险重放，必须保持）、后坐力消除、元素 100% 触发、回血速度；
> UI 用 ImGui+D3D11 Present Hook 做暗色玻璃风（#7C5CFF、12px 圆角、0.15s 动效、DPI 自适应、卡片式 6 页签、
> 强化页卡牌网格、底部遥测）；DLL 以 RCDATA 内嵌注入器，输出单文件 dist/MortuusMod.exe。
> **执行方式：按 M0–M10 逐关推进，每关只点亮一个功能，交"编译通过 + mod.log 关键行原文 + 游戏内截图"三件套，
> 通过门禁再进下一关，任一项 2 次不过就停下修基础；M10 一次性收口打包，逐条跑完 18 项验收。**
