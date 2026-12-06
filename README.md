# Mortuus Mod — 注入式内挂（本机实测版）

目标进程：`D:\steam\steamapps\common\Mortuus Demo\Mortuus.exe`（Unity **IL2CPP**，非 UE）
产物：`build\MortuusMod.dll`（自绘 D3D 无关的 GDI+ 分层窗口叠加层 + IL2CPP 运行时改值）
注入器：`build\injector.exe`、`tools\injector\injector.cpp`

## 为什么不是 Mortuus-Win64-Shipping.exe

游戏目录里是伪装：

- `UnrealEngineInstaller.dll`（36.5 MB）= 改名后的 **UnityPlayer**
- `GameMakerStudioEngineFiles\` = Unity 数据目录（`data.unity3d`、`boot.config`、`ScriptingAssemblies.json`）
- `UnrealShaderCache\D3D12Core.dll` 同样是伪装

真实结构是 `GameAssembly.dll`（109 MB，导出 242 个 `il2cpp_*`）+ 托管程序集
（`Assembly-CSharp`、`Game.Logic`、`Game.Shared`、`GUPS.Obfuscator` 混淆器）。

## 编译 / 注入 / 卸载

```powershell
& "D:\Program Files\mingw64\bin\g++.exe" -std=c++17 -O2 -shared -static `
  -o build\MortuusMod.dll src\mod\mod.cpp -lgdiplus -lgdi32 -luser32

Copy-Item build\MortuusMod.dll "$env:LOCALAPPDATA\Temp\mortuus\" -Force
& "$env:LOCALAPPDATA\Temp\mortuus\injector.exe" "$env:LOCALAPPDATA\Temp\mortuus\MortuusMod.dll" --name Mortuus.exe
```

- 注入器与 DLL 必须放在 `%LOCALAPPDATA%\Temp\mortuus\`：从 workspace 路径运行时 `OpenProcess` 恒返回 5。
- 进程名过滤要用 `--name Mortuus.exe`（写 `Mortuus` 匹配不到）。
- `INSERT` 开关菜单，`END` 卸载并还原所有改动。
- 日志：`out\mod_<模块基址>_<tick>.log`（每次构建独立文件，避免多实例互相覆写）。

## 快捷键与菜单

暗色玻璃风面板，主色 `#7C5CFF`，12 px 圆角，132 px 侧栏，6 页签：视觉 / 自瞄 / 武器 / 敌人 / 波次 / 玩家。
Toggle、Slider、Button 全部自绘（机器上没有 imgui.h，MinHook 也没有，所以叠加层用 GDI+ 分层窗口，不 hook Present）。

### 双窗口 + 鼠标操作（v1.2）

菜单不是画在全屏叠加层上，而是一个独立的 760×520 分层小窗口（可命中、`WS_EX_NOACTIVATE`）。
原因：全屏叠加层一旦变成可命中窗口，Windows 会把整块当不透明面（背景全黑），并且全屏 Unity 窗口被压住后会丢设备（白屏 → 崩溃）。
所以全屏叠加层永远 `WS_EX_TRANSPARENT` + `WM_NCHITTEST → HTTRANSPARENT`，菜单单独开窗。

游戏（全屏 FPS）会 `SetCapture` 抢鼠标，常规 `WM_MOUSEMOVE` / `WM_LBUTTONDOWN` 到不了菜单窗口，所以：

- 菜单开着时每帧 `PostMessageW(g_game, WM_CANCELMODE, 0, 0)` 让游戏放掉捕获；
- 注册 `RegisterRawInputDevices(RIDEV_INPUTSINK, hwndTarget = 菜单窗口)`，把 `RAWMOUSE.lLastX/lLastY` 累积成虚拟光标 `g_vx/g_vy`，并在面板里画一个自制箭头；
- `WM_INPUT` 是队列消息，工作线程必须自己 `PeekMessage/DispatchMessage` 消息泵，否则一个 delta 都收不到；
- 左键用 `RI_MOUSE_LEFT_BUTTON_DOWN` 置 `g_clickLatch`，`Clicked()` 读完即清，保证一次按下只触发一次；
- 命中边沿必须在覆盖 `g_mprev` **之前**判断，否则 `MenuProc` 写进来的按下状态会被同帧吞掉（这个 bug 让点击"能悬停不能点"）。

键盘仍可全程操作（鼠标不可用时兜底）：`↑↓` 选行、`空格/回车` 切换、`←→` 调滑条、`TAB` 换页、`INSERT` 开关、`END` 卸载。

## 关键地址与字段（全部实测，非编造）

| 用途 | 类 / 成员 | 地址或偏移 |
|---|---|---|
| 玩家受击 | `bvv`（Game.Logic, 0x88） | `Invulnerable` +0x48、`MaxHealth` +0x20、HP `+0x58`、静态单例 `<bvca>k__BackingField` +0x0 |
| 玩家伤害入口 | `bvv.vkp(DamageInfo)` | RVA `0x22F89C0`（打 `ret` 补丁） |
| 玩家伤害入口 2 | `bvv.vkj(DamageInfo)` | RVA `0x22F87F0`（打 `ret` 补丁） |
| 僵尸基类 | `bvz`（0xF0） | Stats +0x20、EyeHeight +0x28、HP +0x78、+0x7C、IsDead +0x88、静态 `All` +0x18、`IncomingScale` +0x20 |
| 僵尸运行时子类 | `blb/bvy/bwk/bwl/bwm/bwn/bwo` | 用 `Object.FindObjectsOfTypeAll(bvz)` 才能枚举到 |
| 镜头 | `Camera` | 投影空间只认 `pixelRect`（2560×1600），`pixelWidth` 谎报 1920×1080 |
| 波次 | `Brutalist.Dungeon.DungeonWaves` | WalkSpeed +0x13C、RunSpeed +0x140、SprintSpeed +0x144、HardCap +0x12C、ConcurrentFraction +0x130、HealthRegen +0x150、RegenPerSecond +0x158 |
| 开发者作弊 | `Brutalist.Dungeon.DevCheats` | 静态字段 +0x0..+0x10，方法 RVA `AddPoints 0xAA73B0`、`KillAllZombies 0xAA7470`、`GiveAllPerks 0xAA7420` |
| 枪械调试 | `Brutalist.Guns.GunDebug` | `InfiniteMagazine +0x0`、`InfiniteReserve +0x1`、`NoRecoil +0x2`、`NoSpread +0x3`、`FireRateMultiplier +0x4` |

## 功能状态（只写实测结论）

| 功能 | 状态 | 证据 |
|---|---|---|
| ESP 方框 / 血条 / 距离 / 头部标记 | 正常 | 方框精准套住僵尸，投影空间 `pix=2560x1600`、`scale=1.0`、Y 轴翻转 |
| 无敌 | 正常 | `player bvv=... Invulnerable=1 MaxHealth=100.0 HP=100.0` + `vkp/vkj` ret 补丁，HP 长时间不掉 |
| 自瞄（头/胸/脚、FOV、平滑、提前量） | 已实现，可用 | 主线程算偏移，叠加层 `SendInput(MOUSEEVENTF_MOVE)` |
| 弹匣 / 备弹 / 后坐力 / 射速 / 扩散 | 正常 | 走 `GunDebug` 静态字段，游戏真的读（备弹不再减少） |
| 僵尸移速归零 | 部分 | `DungeonWaves` walk/run/sprint = 0 + `EnemyStats.MoveSpeed` = 0，残速约 0.1 m/s |
| 僵尸硬定身 | 失败 | 非主线程写 `Transform` 会让游戏卡死/崩溃；托管层 `set_position` 钩子命中数为 0（位移由 Burst Job 直接写） |
| 一击必杀 / 自动清场 | 失败 | `DevCheats.KillAllZombies()` 返回 0（纯桩）；直写僵尸 HP 到 0 后 `before=0.00 after=0.00 deadFlag=0`，死亡判定不吃这个字段 |
| 点数 / 强化牌 / 波次跳关 | 取决于 DevCheats | `DevCheats.GodMode=1` 都挡不住伤害，说明该套作弊在 Demo 里是空实现；不能拿它交差 |

## 菜单不再吃鼠标（v1.1 修复）

`INSERT` 打开菜单时曾经把 `WS_EX_TRANSPARENT` 去掉让窗口可点击 → 这个 2560×1600 的最顶层窗口一旦可命中，
全屏的 Unity 窗口就失去焦点/设备（白屏 → 崩溃），同时叠加层被 Windows 用不透明黑填充（背景全黑）。

修复：**永远保持 `WS_EX_TRANSPARENT`**，并给窗口过程加 `WM_NCHITTEST → HTTRANSPARENT`、`WM_MOUSEACTIVATE → MA_NOACTIVATE`。
菜单的点击状态改由 `GetAsyncKeyState(VK_LBUTTON)` + `GetCursorPos` 读取（原本就是这么做的），所以功能不变。
代价：菜单打开时点击也会被游戏收到（会开枪）。日志标记为 `menu=open (click-through)`。

## 已知崩溃教训（别再走）

- `il2cpp_gc_foreach_heap` 带 `class_get_name` 会直接崩游戏。
- 对未初始化类调 `il2cpp_class_get_type` + `il2cpp_type_get_object` 会触发 `runtime_class_init` 崩溃。
- `Component.GetComponent(string)` 同样崩（scan8 实证）。
- 在 `MethodInfo::methodPointer` 交换出来的 tick 回调里跑 `FindObjectsOfTypeAll` / `runtime_invoke` 会崩；主线程钩子只适合做极轻量的记账。
- 叠加层 32bpp DIB 用 GDI+ 画完必须做 alpha 归一化（`v | 0xFF000000`），否则 `UpdateLayeredWindow(ULW_ALPHA)` 全透明。
- 截图必须用 DPI-aware 进程，否则 2560×1600 会被缩成 1707×1067 并误导坐标换算。



## 菜单操作（键盘，鼠标不可用是有原因的）

叠加层永远保持 `WS_EX_TRANSPARENT`（去掉可命中会让全屏 Unity 窗口丢设备 → 白屏崩溃），
而全屏 FPS 会把鼠标捕获/隐藏，`GetCursorPos` 拿不到真实位置，所以菜单用键盘驱动：

| 键 | 作用 |
|---|---|
| `INSERT` | 开/关菜单 |
| `↑` / `↓` | 在当前页的行之间选择（选中的行有紫色描边） |
| `SPACE` / `Enter` | 切换 Toggle、触发 Button |
| `←` / `→` | 调整 Slider（步长 = 范围/20） |
| `TAB` | 切下一页（视觉 → 自瞄 → 武器 → 敌人 → 波次 → 玩家） |
| `END` | 卸载并还原所有改动 |

实测：`out\kbd4.png`（选中第 1 行）、`out\kbd5.png`（TAB 切到自瞄页）、`out\kbd6.png`（FOV 从 520 px 调到 637 px）。

## 备份与回退（每次改动前必做）

改任何东西之前先落一个快照，出问题一条命令回去：

```powershell
python tools\snapshot.py -m "这次要改什么"      # 改动前快照（src\mod\mod.cpp、il2cpp_api.h、build DLL、dist exe）
python tools\snapshot.py --list                 # 看历史快照
python tools\snapshot.py --restore 20261125_005252   # 恢复到指定快照（可写前缀）
python tools\snapshot.py --restore-last         # 回到上一个快照
```

- 快照存放在 `backups\<id>\`，每个文件都记 SHA-256 前缀，恢复后日志会打印恢复后的 sha，便于核对。
- 回退只覆盖源码与产物，不动 `out\`（日志/截图证据）和 `backups\`。
- 已验证：把 `build\MortuusMod.dll` 写坏（sha `63b6…`）后 `--restore 20261125_005252`，sha 回到 `6f100d0c…`、大小 604,557 B。

## 目录

```
src\mod\mod.cpp          主模组（叠加层 + 功能）
src\probe\il2cpp_api.h   手写 IL2CPP API 绑定
src\probe\scan*.cpp      运行时探针（实例/字段/单例发现）
src\probe\hitprobe*.cpp  受击入口探针（进行中）
tools\injector\          注入器
tools\analyze_dump.py    dump 检索（ns/find/show/fieldtype/named）
out\                     日志与截图证据
```

## 热键（v1.3，修正 INSERT 关不掉 / 小鼠标定住）

`INSERT` / `END` 改为 **`RegisterHotKey(g_menuWnd, id, MOD_NOREPEAT, vk)`**，不再轮询 `GetAsyncKeyState`：

- 轮询与 hotkey 两条路并存时会**各自触发一次**，日志表现为 `menu=open (hotkey)` 后 5 ms 立刻 `menu=closed`，看起来就是"按 INSERT 没反应"。
- `WM_HOTKEY` 同时在工作线程的消息泵里手动拦截（`msg.hwnd == NULL` 的线程队列消息 `DispatchMessage` 不会转给窗口过程），所以即使菜单窗口创建失败也能开合。
- 窗口类名改为 `MortuusModMenu_%p_%lu`（模块基址 + `GetTickCount()`）：卸载再注入时模块基址相同，旧类名已被上一个实例注册，`CreateWindowExW` 会返回 `ERROR_CLASS_ALREADY_EXISTS (1410)`，菜单窗口建不出来 → 虚拟光标停在中心不动、点击全部落空。
- 命中测试坐标统一在 `RenderMenuWindow()` 里 `g_mx = g_vx; g_my = g_vy;`（绘制与命中必须用同一套坐标，否则 `Clicked()` 永远拿到上一帧的 0,0）。
- 删除 `Transform.set_position` / `set_localPosition` 的 MethodInfo 交换钩子：`pinHits` 一直是 0（位移由 Burst Job 直接写 transform），而这个钩子会写热路径 Unity API 的方法槽，是多次崩溃的可疑源。

## 武器数值（v1.5，真实字段，已实测）

`ProceduralGuns.ccb`（824 B，MonoBehaviour，`blq+0x30` 持有，全局 1 个实例，`FindObjectsOfTypeAll` 可取到）是**实时武器状态**，布局实测：

| 偏移 | 字段 | 含义 |
| --- | --- | --- |
| `+0x20` | `profile` | `ProceduralGuns.WeaponFeelProfile` 指针 |
| `+0x64` | `reloadSpeedMultiplier` | 换弹速度倍率 |
| `+0x68` | `damageMultiplier` | 伤害倍率 |
| `+0x80` | `fireRateMultiplier` | 射速倍率 |
| `+0x88` | `magazineMultiplier` | 弹夹容量倍率 |
| `+0x8C` | `reserveMultiplier` | 备弹倍率 |
| `+0x98` | `gunSpreadMultiplier` | 扩散倍率 |
| `+0xB0` | `infiniteMagazine` (bool) | 无限弹夹开关 |
| `+0xB4` | `recoilMultiplier` | 后坐力倍率 |
| `+0x15C` | `<bwfj>k__BackingField` (Int32) | **当前弹夹** |
| `+0x160` | `<bwfk>k__BackingField` (Int32) | **当前备弹** |

弹夹/备弹的权威上限在 `ccb+0x20` 指向的 `WeaponFeelProfile`：`+0x30 magazineSize`、`+0x34 startingReserve`。

实测日志（`out\mod_*.log`）：

```
ammo: magazine 5 -> 8 (cap)          # 用户 HUD 实测值就是 5/72，补到 profile 上限 8
ammo: reserve 72 -> 80 (cap)
ammo: state w=000001947fd87a80 mag=8/8 reserve=80/80
weapon: dmg=25.95 fire=6.20 reload=1.00 recoil=1.00 spread=1.00    # 滑块写入后读回
```

`Brutalist.Guns.GunDebug` 的 `InfiniteMagazine/InfiniteReserve/NoRecoil/NoSpread/FireRateMultiplier` **全是空壳**（写进去没有任何效果），所以武器页的开关/slider 现在直接写 `ccb` 的真实倍率，GunDebug 只作为兼容保留。

## 强化牌：`bnb.crz(string cardId)` 才是发牌入口

`bnb`（全静态卡池类）里与卡牌有关的三个方法，实测区别：

- `czq(bmy) -> bool` —— 判定"有没有这张卡"，不是发牌（返回 0，无效果）
- `rhl(int) -> void` —— 抽卡界面里"选中第几张"，非抽卡状态调用无效（`offers_now=1` 但游戏不认）
- **`crz(string id) -> void`** —— 真正的"按 id 发牌"

证据（读 `bnb.bros` = `Dictionary<string,int>` 持有卡表，count 在 `+0x20`）：

```
bros count=1
after crz('iron'):   exc=0 count=2
after crz('hollow'): exc=0 count=3
after crz('mags'):   exc=0 count=4
```

属性侧同步生效：`crz('mags')` → `reloadMul 1.000 -> 1.080`；`crz('pockets')` → `reserve 80 -> 92`。

41 张卡的 id 全部是 `卡牌的 +0x10`（小写英文，如 `doublejump` / `mags` / `iron` / `finalrounds`），显示名在 `+0x18`。模组第 7 个页签「卡牌」按页列出这 41 张，选中回车即发牌，**回合中途随时可用，不需要抽卡界面**，回合结束的正常抽牌不受影响。

> 踩坑：`swprintf(wchar_t*, L"%2d. %s", ...)` 在 MinGW 下 `%s` 按窄字符处理，宽字符串只会打出第一个字母（卡牌名显示成 `1. D`）。宽字符必须写 `%ls`。

## v1.6 卡牌页 / 定身 / 移速 三处修复（2026-11-25 14:5x）

### 1. 卡牌页补上侧栏入口 + 右侧详情栏
- 侧栏以前写死 `for (int i = 0; i < 6; ++i)`，`kTabs` 已有 7 项，所以「卡牌」页只能用 TAB 翻到、鼠标点不到。改成 `sizeof(kTabs)/sizeof(kTabs[0])`。
- 卡牌页右侧新增详情栏（`cx + 392` 起，宽 `(x + mw - 18) - rx`）：显示选中卡的显示名、`id`、稀有度（`+0x28`）、数值（`+0x2C`）、元素（`+0x40`）、`#序号 / 总数`，并有「拿取这张牌」按钮；底部显示「已发放 N / 剩 M」。

### 2. 「拿卡没有效果」的真因：武器数值被每 tick 冲掉
- `ApplyWeaponTune()` 原来每 250 ms 把 `ccb+0x68/0x80/0x64/0xB4/0x98` 无条件写回滑块值，`crz('mags')` 刚把 `reloadSpeedMultiplier` 写成 1.08，下一 tick 就被写回 1.00 → 看起来“拿卡没用”。
- 改为「只在用户改值时写」：记住 `lastW`（换枪即重置）与 `lDmg/lFire/lReload/lRecoil/lSpread`，`fabsf(v - lX) > 0.001f` 才写。
- 实测：`crz('mags')` → `weapon: reload=1.08`，5 秒后仍是 1.08；`crz('pockets')` → `reserve 80 → 92`。卡牌加成现在留得住。

### 3. 「一键拿全部卡牌」崩溃
- 现象：同帧连发 41 次 `bnb.crz(id)` → Unity 侧原生崩溃（`latestLog.txt` 栈全在 UnrealEngineInstaller/UnityPlayer）。
- 现在：批次队列，**每按一次只发 1 张、间隔 900 ms**，并跳过已经发过的 id（重复发放同样会崩），另外黑名单跳过三张实测会拖死/崩掉游戏的卡：`carpenter`、`slam`、`meleeexpert`。
- 实测连续发 13 张（跨 4 次按键）游戏存活；个别组合仍可能被游戏自身崩掉，逐张按钮（每张卡一行）是 100% 稳定的路径。

### 4. 定身可逆 + 移速滑条真正生效
- 活体僵尸的速度**不是** `EnemyStats.MoveSpeed`（那是同物种共享的 ScriptableObject 资产，`zstats` 探针实测 37 只僵尸指针完全相同：`stats=000002050b78a0b0 moveSpeed=2.000`），所以写它不会让僵尸停下来。
- 定身改为「禁用僵尸自身的 MonoBehaviour」：`InvokeVoid(G.mSetEnabled, obj, {0})`，日志 `freeze: disabled N zombie components`；解除时 `RestoreFreeze()` 逐个 `set_enabled(1)` 并写回缓存的原速，日志 `freeze: re-enabled 5 zombies` / `freeze: restored 4 zombie move speeds`。
- 移速滑条改为写 `DungeonWaves.WalkSpeed/RunSpeed/SprintSpeed`（`+0x13C/+0x140/+0x144`）× 倍率，实测：
  `speed: wave multiplier -> 1.00 (walk=1.70 run=3.90 sprint=5.40)`
  `speed: wave multiplier -> 0.10 (walk=0.17 run=0.39 sprint=0.54)`
- 弹夹/备弹仍然只“补不削”：卡牌把备弹抬到 92 时不会被上限 80 压回去（日志 `ammo: state mag=8/8 reserve=92/80`）。

## v1.7 拿卡后跳跃崩溃的排查记录

- 复现实验（每次都是干净重启 + 单实例注入）：
  - 发 `doublejump` + `slide` + `wallrun` 三张移动卡，再跳 4 次：进程存活。
  - 发 `slam`（Ground Slam，落地砸地）一张，再跳 3 次：进程存活。
  - 一发 41 张 `crz`：必崩（UnityPlayer 侧原生崩溃，栈里没有可读符号）。
- `bnb.czq(card)` 实测语义（`cardchk.cpp`）：
  - 已经发放过的**被动数值卡**（`fleet`/`sprintspeed`/`iron`/`hollow`）返回 1；
  - **能力卡**（`doublejump`/`slide`/`wallrun`）发放后仍返回 0。
  - 说明 `czq` 只能当“被动卡已拥有”的判据，不能拦能力卡重复发放。
- 现有防护：`crz` 调用前先问 `czq`，返回 1 就跳过（防被动卡重复叠层）；再加 `g_granted` 去重 + 黑名单 `carpenter`/`meleeexpert` + 每次按键只发 1 张。
- 疑点：`crz` 只走“按 id 加数值”的捷径，能力卡需要的运行时对象（二段跳/滑铲/蹬墙跑的 state）没有被注册，玩家真正做出该动作时才解引用空对象 → 崩溃。要根治需要找到游戏自己抽卡时调用的能力注册入口（候选：`er`（MovementState 驱动器）与 `bnb` 上 11 个吃 `bmy` 参数的静态方法）。

## v2.0 第二阶段实测收口（2026-11-26）

1. **安全主线程动作队列（`Interactor.Update` 钩子）**
   - `HookMainTick` 仅做队列消费（绝不调用 `FindAll` / `class_get_type` / `type_get_object`），每帧最多执行 1 次 `bnb.crz` / `DungeonRoguelike.riq`，或最多 8 次 `bvz.vnu()`；`END` 卸载时先还原 `MethodInfo` 槽位并 `Sleep(120)` 再还原字节补丁。
   - 修复 `DrawMenu` / `FireActions` 在调用前提前写入 `g_granted` 的 bug；修复 `GiveRandomCard` 错调 `czq` 的 bug；`wantAllCards` 改为两轮拓扑排序（先无前置 `+0x38 == null`，再有前置），经主线程连续发完 41 张卡（25 实发 + 16 `czq=1` 跳过），随后四连跳 + 二段跳存活无崩溃。
   - 新增 `DungeonRoguelike.riq(3)` 重 roll 抽卡入口，实测：`draft reroll [MT]: riq(3) exc=0000000000000000 offers=3`。

2. **真实清场 / 一击必杀 / 逐只僵尸血量倍率**
   - `KillAllViaVnu()` 遍历活体 `bvz` 入队主线程调用 `bvz.vnu()`（`RVA 0x2308900`），实测：`killall: queued 12 zombies for bvz.vnu()` 后第 3 回合 12 只僵尸立刻清零并触发回合结束抽卡界面。
   - `ApplyZombieHealth()` 直接读写逐只 `bvz+0x7C` 血量系数与 `bvz+0x78` 当前血量（支持 0.1x–20x 与恢复），去掉原来 `DevCheats.DamageMultiplier` 的反向折算；`oneHitKill` 将活体 `bvz+0x78` 压到 `0.01f` 并保存原值，关闭可还原，实测：`zhp: applied mul=2.99 to 12 zombies (sample hp=1473.6 mul=9.82)`、`onehit: clamped 12 zombies to 0.01 HP` → `onehit: restored 12 zombies`。

3. **真实元素触发概率（0%–100%）**
   - 静态设置 `bmt.brfv`/`brfw`/`brfx`（`+0x68/+0x69/+0x6A`）及 `bnb.brtc[1..5]` 为 1 并保存基线，同时通过 keyed patch 表对 `bjw.pki(a,b,c) -> float`（`RVA 0x1F4A200`）写 `mov eax, imm32; movd xmm0, eax; ret`，实测：`elem: override=1 chance=100% pki=00007fffeb72a200(1)`。

4. **真实波次僵尸总数与精英怪数量**
   - 对 `DungeonWaves.lcy(a,b) -> int`（`RVA 0x1776780`）与 `boj.sfj(a,b,c,d) -> int`（`RVA 0xA05A30`）打 `mov eax, imm32; ret` 补丁，并同步 `DungeonWaves+0x174`（`biwn`）。实测：`waves: lcy patched -> 30`、`elite: sfj patched -> 8` 后，第 4 回合 HUD 直接显示 `30 只僵尸 第 4 回合` / `剩余 38 只僵尸`（30+8），日志 `waves: round=4 total=30 bojLeft=8 bniLeft=0`。

5. **切枪保持 + 启动竞态修复**
   - `GunStateInst()` 缓存缩至 250 ms，`ApplyWeaponTune()` 检测 `ccb` 实例或 `ccb+0x20` `WeaponFeelProfile` 变化，仅重放非默认的用户覆盖项，不冲掉强化牌加成（`mag=41/8 reserve=225/80`、`fire=1.35 reload=2.00 spread=0.02`）。
   - `Worker()` 启动先轮询等待 `GameAssembly.dll` + `UnityWndClass` + `il2cpp_domain_get()`，`launcher.cpp` `--launch` 同步等待窗口就绪后再注入，避免早期注入崩在 `il2cpp_runtime_class_init`。
   - 截图：`out\p2_tab2.png`、`out\p2_tab3.png`、`out\p2_tab4.png`、`out\p2_tab6.png`、`out\p2_tab6_after.png`（2560×1600，`760×700` 面板无遮挡溢出）。

## v2.1 第三阶段修复（崩溃根治 / 真无后坐力 / 高对比放大 UI，2026-11-26）

1. **崩溃根治（`Mortuus.exe.10344.dmp`）**
   - 事后分析转储：`Exception 0xC0000005` 于 `UnrealEngineInstaller.dll+0x66891F`（`RCX=0x3100000001`），调用栈 `Mod` -> `GameAssembly.dll+0x4BB14AE`（`UnityEngine.Transform.get_position`），由 `Worker()` 每 5 秒诊断块解引用已销毁僵尸的缓存 `Target::tr` 及多处未校验原生销毁状态的 `UnityEngine.Object*` 引起。
   - 新增 `UnityAlive(void* obj)` 校验可读性及原生 `m_CachedPtr`（`+0x10`）非空，守卫所有实体、Transform、相机、枪械及波次读取与写入；移除 `g_trCache`/`Target::tr` 缓存与 5 秒 `mGetPosition` 诊断块，`ScanTargets()` 刷新间隔从 `2500 ms` 缩至 `800 ms`。
   - 实测 PID `5524` 连续运行超 2 万帧（含切枪、开火与 `END` 卸载还原再注入）零崩溃。

2. **真·无后坐力 & 无扩散（`cbf` 相机刚体 + `WeaponFeelProfile` + `ccb`）**
   - 仅写 `ccb+0xB4 recoilMultiplier` 无法阻止相机后坐力上抬与枪身 Kick。反编译 `ProceduralGuns` 补齐三层控制：
     - 枪械运行时：`ccb+0xB4` (`recoilMultiplier`) 归零，`noSpread` 强制 `ccb+0x98/+0xB8/+0xC0` 归零；
     - 相机后坐力类 `cbf`（`ccb+0x28`）：补丁 `cbf.xol`（RVA `0x43B64E0`）与 `cbf.xop`（RVA `0x43B7FD0`）为 `ret`（`PATCH_RECOIL_XOL` / `PATCH_RECOIL_XOP`），并将 `+0x54/+0x58`（`maxRecoilPitch/Yaw`）及 `+0x78` active recoil `Vector3` 清零；
     - 枪械配置资产 `WeaponFeelProfile`（`ccb+0x20`）：将 `+0x12C` (`adsGunKickMultiplier`)、`+0x130` (`adsCameraRecoilMultiplier`)、`+0x2DC` (`hipCameraRecoilMultiplier`)、`+0x334` (`hipGunKickMultiplier`) 清零并记录基线；关闭开关或 `END` 卸载时完整还原。
   - 日志实测（`out\mod_0000000069600000_3173187.log`）：
     `recoil: noRecoil=1 xol=00007ffff0b464e0(1) xop=00007ffff0b47fd0(1) rig=000001c1919d4d00 prof=000001c1919a4000`
     `weapon: dmg=1.00 fire=1.00 reload=2.02 recoil=0.00 spread=0.00`
     切枪检测：`[wpn] switch detected w=000001c1919d7a80 prof=000001c1919a4000 -> 000001c1919a4a80`。

3. **UI 优化（2560×1600 高对比度大号布局）**
   - 面板扩大至 `min(1040, w-60) × min(920, h-60)`，侧栏 `184 px`（行高 `50 px`），内容卡片宽 `500 px`（开关 `38 px`、滑条 `48 px` 带圆钮），卡牌详情框宽 `282 px`。
   - 四档清晰字体：`g_fontB=23 px`、`g_font=16.5 px`、`g_fontSB=15 px`（粗体值/分区标题/ESP）、`g_fontS=14 px`；新增亮青数值色 `#76EBFF`（`ValueC`）与亮紫分区色 `#C6B2FF`（`SecC`），ESP 标签背景加深为 `Color(200,8,10,14)` 并用 `MeasureString` 动态计算底框宽度避免远距离数字截断。
   - 实测截图：`out\p3_tab2.png`、`out\p3_tab4.png`、`out\p3_tab6.png`、`out\p3_hud.png`。

4. **最新产物大小**
   - `build\MortuusMod.dll`：`671,491 B`
   - `dist\MortuusMod.exe`：`777,012 B`

## v2.2 第四阶段修复（定身/解除还原、无幽灵框快速 ESP 与真距离、灵动岛与射线、防漏触 UI 输入，2026-11-26）

1. **定住僵尸取消定身必恢复（主线程 `blz` 池 + `EnemyStats*` 键值修复）**
   - 原 `g_baseZSpeed` 错以僵尸对象指针作键导致无法准确恢复，且 `DungeonWaves` 速度曾被清零、`Behaviour.set_enabled(0)` 对池化 `blb` 解除异常。
   - 改为 `freezeZombies = false` 默认关闭；保持 `DungeonWaves` 基础移速不断档（`0.00` 时兜底 `1.70/3.90/5.40`），主线程 `HookMainTick` 调用 `SyncBlzFreezeOnMainThread()` 在 `blz.bqse == 0` 时直接对 `blz.bqqs`（`NativeArray<ZombieState>`，步长 `0xA4`）写 `Frozen (+0x99)` / `Speed (+0x30)` / `Vel (+0x10)` 并在解除或调速时精确回写 `baseSpeed * mul`；非 `blb` 精英走主线程 `MT_SET_ENABLED` 队列开关，卸载时先主线程解冻再撤钩子。
   - 实测（`out\mod_0000000069600000_4919796.log`）：
     `freeze: ON` -> `blz sync [MT]: freeze=1 slots=23 mul=1.00 (bqse=0)` -> `freeze: OFF restored (blz sync=1, waves walk=1.70, stats=0, elites=0)` -> `blz sync [MT]: freeze=0 slots=23`；解除后僵尸坐标从 `(210.8, 1.6, -25.4) d=9.7m` 恢复推进至 `(211.4, 1.6, -23.6) d=7.8m`。

2. **无幽灵框 + 真实距离 + ESP 性能优化**
   - `CollectActiveZombies()` 优先读取静态活跃表 `bvz.All`（回退 `FindAll`），并以 `IsZombieActive()` 校验 `UnityAlive`、`IsDead == 0`、`HP > 0`、`blb` 池活跃数组 `blz+0x6D8`、`ZombieState.State != Dead (7)` 与 `GameObject.activeInHierarchy`，彻底消除死亡/回池僵尸残留幽灵框。
   - `Worker()` 每次 `ScanTargets()` 与渲染前更新 `g_camPos = CameraPos()`，修复此前 `g_camPos = (0,0,0)` 导致的虚假 ~232m 距离，恢复真实相机距离（如 `d=10.7m`、`28m–51m`）。
   - `RefreshCamera()` 缓存 `camTr` 并将 `get_pixelRect` 降频至 1 Hz；`WorldToScreen(ft)` 增加视口裁剪跳过；`DrawESP()` 在循环外复用画笔/`StringFormat` 并将 `UpdateLayeredWindow` alpha 修正循环向量化为 64-bit `uint64_t`（实测 `ulw avg=5ms`、游戏内 ~101 FPS）。

3. **灵动岛、灵动岛底部射线与独立 ESP 开关**
   - 「视觉」页现提供 9 个互不干扰的独立开关：`开启 ESP`、`方框`、`名称`、`距离`、`血量文本`、`血条`、`头部标记`、`灵动岛 (剩余僵尸)`、`射线 (灵动岛底部出发)`，其中「距离」与「血量文本」彻底拆分独立控制。
   - 灵动岛默认显示顶部居中胶囊与精确剩余僵尸数（与 HUD「第 12 回合 剩余 23 只僵尸」一致）；射线从灵动岛正底部边缘 `(w/2, 58px)` 射向可见目标。
   - 实测截图：`out\p4_tab0.png`、`out\p4_esp_all.png`、`out\p4_esp_hponly.png`。

4. **UI 防漏按 / 滑条跟手**
   - 在每 4 ms 主循环中对左键及导航按键做上升沿 + `GetAsyncKeyState & 1` 短按锁存（`g_clickLatch` / `g_keyLatch`）并在点击/按键触发时以最小 6 ms 间隔提前重绘；新增 `g_dragRow` 支持滑条拖动；「波次」页「执行跳关」改用持久 `g_jumpRoundFire`。

5. **最新产物大小**
   - `build\MortuusMod.dll`：`682,896 B`
   - `dist\MortuusMod.exe`：`788,417 B`

## v2.3 第五阶段升级（Buff 掉落率 / 倍率重置 / 掩体判断与变色 / 重写自瞄+扳机 / 独立静默子弹追踪，2026-11-26）

1. **僵尸 Buff 掉落概率覆盖（`bnh.rph` Call-Site Hook）**
   - 通过 `EnsureCave()` 在 `GameAssembly.dll` `±1.5 GB` 范围内分配可执行代码页，对 `bnh.rph`（RVA `0x9B1790`）内调用 `UnityEngine.Random.get_value()` 的 `call rel32`（`+0x11B`）挂载蹦床，按 `C.buffDropPct`（`0%–100%`）实时返回 `0.0f`（必掉）或 `1.0f`（不掉）。
   - 实测日志：`buffdrop: override=1 chance=100% site=00007fffed1418ab(1) orig=00007ffff13069f0`。

2. **全倍率滑条右侧新增「重置」按钮**
   - `SliderReset()` 在右侧绘制 `64×48 px` 的 `重置` 按钮，点击直接恢复 `1.0x`，覆盖「武器」（伤害倍率 / 射速倍率 / 换弹速度）、「敌人」（僵尸血量倍率 / 僵尸移速倍率）与「玩家」（伤害倍率 / 点数倍率）。实测截图：`out\p5_tab3_wpn.png`、`out\p5_tab4_enemy.png`。

3. **主线程掩体判断（`Physics.Linecast`）+ ESP 掩体变色 + 漏打**
   - `UpdateVisibilityOnMainThread()` 在主线程以分片轮询（每帧最多 8 只）调用 `Physics.Linecast(start, end, layerMask, QueryTriggerInteraction.Ignore)`（忽略层 `2` 与 `ccb.ShotThroughLayers=0x4`），结果存入受 `g_visLock` 保护的 `g_visCache`。
   - 「视觉」页新增 `掩体变色 (可见绿 / 掩体红)` 独立开关；「自瞄」「子弹追踪」的 `漏打` 开关仅在目标无掩体遮挡时允许锁定与扳机触发。

4. **自瞄与子弹追踪彻底拆分为两个独立页签（8 页签 UI）**
   - **自瞄（Tab 1）**：支持 `开启自瞄`、`漏打`、`自动扳机`（可见且在范围圈内自动触发左键点射）、`显示范围圈`、`自瞄准线`（中心射线指向锁定部位）、`范围圈大小`（20–800 px）、`自瞄强度`（0.0–10.0，10.0 为强锁，右侧带 `?` 悬停说明气泡）、判断优先（`准星最近` / `距离最近` + `?` 参考说明）、三部位（`头部` / `胸部` / `腿部`）、五种按住触发条件（`开火` / `开镜` / `开火/开镜同时` / `任何` / `指定按键` + 实时按键捕获）。
   - **子弹追踪（Tab 2）**：独立一套完整面板，底层在 `ccb.xvm` 内定位并勾取 `call ccb.xvn(origin, dir, out hit)`（RVA `0x43E07B0`），开火且满足触发条件时将命中射线方向按 `btStrength` 朝锁定部位世界坐标修正，无需强拉镜头即可静默命中。实测日志：`bt: hooked ccb.xvm->xvn callSite=00007ffff0b704fe orig=00007ffff0b707b0(1)`。
   - 实测截图：`out\p5_tab0.png`、`out\p5_tab1_aim.png`、`out\p5_tab2_bt.png`、`out\p5_tab3_wpn.png`、`out\p5_tab4_enemy.png`、`out\p5_hud.png`。

5. **最新产物大小**
   - `build\MortuusMod.dll`：`713,671 B`
   - `dist\MortuusMod.exe`：`819,192 B`

## v2.4 第六阶段修复（分精英怪 Collider AABB 坐标重置 + 子追概率 0–100%，2026-11-26）

1. **分精英怪子类型识别与 Collider AABB 坐标校准（`src\mod\mod.cpp`）**
   - 补齐 `bvz` 全部子类与成员识别：`blb`（普通僵尸）、`boj`（`+0x119 RoundEnemyKind` 细分 `LOPE=0 / SKITTER=1 / BLOATER=2`，读取碰撞体 `bsoq +0x148` 与 `bsor +0x150`）、`bni`（巨型 Boss，读取 `brxp +0x258` / `brwc +0x160` 躯干、`brwd +0x168` 头部碰撞体与 `brxy +0x288 Renderer`）、`bvy`（Drone）、`bwk`（Ram）、`bwl`（Sentry）、`bwm`/`bwn`/`bwo`（均合并基类 `bvz.bvep +0xD0 Collider[]`）。
   - 主线程 `HookMainTick()` 调用 `UpdateEliteBoundsOnMainThread()` 通过 `UnityEngine.Collider.get_bounds()` / `Renderer.get_bounds()` 提取精确世界 AABB（`Bounds.center` `+0x10` / `extents` `+0x1C`）存入受 `g_visLock` 保护的 `g_eliteBounds`。
   - `ComputeTargetGeometry()` 对精英怪做 8 角点投影紧致包络框，并按子类型重置 `headPos` / `chestPos` / `legPos` 三部位坐标（同时对尚无碰撞体缓存的首帧精英提供分体型兜底比例），ESP 显示精确物种名（`LOPE [精英]`、`SKITTER [精英]`、`BLOATER [精英]`、`BOSS`、`DRONE [精英]`、`RAM [精英]`、`SENTRY [精英]` 等）。
   - 实测解析日志（`out\mod_0000000069600000_10081953.log`）：`elites=(000001bfa1bee490,000001bfa1b50820,000001bfa1b59d40,000001bfa1ab5190,000001bfa1ab6540,000001bfa1a0bba0) ... col=000001bfa186b840(000001c0608eca10) rnd=000001bfa063e840(000001bfa13bfcb8)`。

2. **子弹追踪「子追强度」改为「子追概率 (0–100%，默认 100% 满锁定)」**
   - 「子弹追踪」页移除原 `子追强度 (0.0–10.0)`，替换为 `子追概率 (0%–100%)`（默认 `100%`，带 `?` 说明提示）。
   - `HookBulletTrackXvn()` 按 `C.btChancePct` 在每发开火时以 xorshift32 随机判定：命中概率阈值后直接执行 100% 满分无衰减的静默射线方向锁定 `localDir = normalize(targetPart - origin)`。
   - 实测开火命中日志（`out\mod_0000000069600000_10081953.log`）：`bt [MT]: redirected shot -> target (194.0,1.6,-30.0) prob=100%`，截图：`out\p6_tab1_aim.png`（子弹追踪页签）、`out\p6_hud.png`。

3. **最新产物大小**
   - `build\MortuusMod.dll`：`725,267 B`
   - `dist\MortuusMod.exe`：`830,788 B`

## v2.5 第七阶段修复（修复僵尸 Buff 掉落真实入口 `bmq.reo` + 解除单回合 6 个上限，2026-11-26）

1. **改挂真实 Buff 掉落控制器 `bmq.reo(a)` 并解除每回合 6 个上限（`src\mod\mod.cpp`）**
   - 原 `bnh.rph` 仅控制弹夹小补给掉落，实际 7 种全局 Buff（`MaxAmmo`、`Implosion`、`DoubleDamage`、`DoubleFireRate`、`InfiniteAmmo`、`ElementSurge`、`PermanentBoost`）均由 `bmq.reo`（RVA `0x8ED530`）控制。
   - `ApplyBuffDrop()` 改为勾取 `bmq.reo + 0x34E` 的 `call Random.get_value`：命中设定概率（`0%–100%`）返回 `-1.0f` 使 `comiss xmm6, xmm0; seta r14b` 必为 `1`，未命中返回 `2.0f` 必为 `0`（`0%` 时同步清零保底标记 `bmq.brdy`）。
   - 同步以 `PATCH_BUFF_CAP` 将 `bmq.reo + 0x28A` 的单回合 `6` 个掉落上限 `jge`（6 字节）清为空指令（`NOP`），取消后与卸载时完整还原。
   - 实测日志（`out\mod_0000000069600000_11323046.log`）：
     `resolve p2: ... bmq=000001bfa2389ac0 reo=000001bfa49aefe8`
     `buffdrop: override=1 chance=100% bmq.reo site=00007fffed07d87e(1) cap=00007fffed07d7ba(1) orig=00007ffff13069f0`
   - 实测截图：`out\p7_tab4_enemy.png`。

2. **最新产物大小**
   - `build\MortuusMod.dll`：`725,873 B`
   - `dist\MortuusMod.exe`：`831,394 B`

## v2.6 第八阶段升级（全配置重置默认关闭 + 新增「配置」页签，2026-11-26）

1. **全功能默认配置重置为初始干净状态（`src\mod\mod.cpp`）**
   - 所有主动改写型功能默认重置为关闭（`esp`、`espIsland`、`espRays`、`aim`、`bt`、`infMag`、`infReserve`、`noRecoil`、`noSpread`、`scoreBoost`、`elemOverride`、`oneHitKill`、`autoClear`、`freezeZombies`、`buffDropOverride`、`waveCapOn`、`waveCountOn`、`eliteCountOn`、`regenOn`、`god`、`freeBuy`、`autoPickCards` 均默认 `false`；全部倍率默认 `1.0x`，概率参数保留 `100%`）。

2. **左侧新增第 9 页签「配置」（初始化 / 保存 / 读取 / 删除）**
   - 左侧栏扩充至 9 项：`视觉 / 自瞄 / 子弹追踪 / 武器 / 敌人 / 波次 / 玩家 / 卡牌 / 配置`。
   - 功能页提供 4 个独立操作按钮及实时状态面板：
     - `初始化配置`：立即将全部功能开关、触发方式与倍率参数还原为初始默认值。
     - `保存配置`：将当前全套设置写入 `%LOCALAPPDATA%\MortuusMod\config.ini`。
     - `读取配置`：从本地 `config.ini` 加载配置并校验范围（若存在，下次注入启动也会自动读取）。
     - `删除配置`：删除本地 `config.ini` 文件。

3. **最新产物与一键包大小**
   - `build\stub.exe`：`112,914 B`（支持自动 `%TEMP%\mortuus\` 迁移与 UAC 提权重试）
   - `build\MortuusMod.dll`：`736,291 B`
   - `dist\MortuusMod.exe`：`849,234 B`

## v2.7 第九阶段修复（多人联机相机/武器锁定修复、无限点数还原、本人/全体点数倍率拆分、僵尸血量上限 9999999，2026-11-26）

1. **多人联机 ESP / 自瞄 / 子弹追踪相机与武器筛选修复（`src\mod\mod.cpp`）**
   - 原 `RefreshCamera()` 在进入对局前 `Camera.get_main()` 为空时缓存 `FindObjectsOfTypeAll(Camera)[0]`（大厅/副相机）后不再刷新，导致联机全程锁定错误相机（`onscreen=0`）；现每 `350 ms` 持续轮询 `Camera.get_main()`，并通过 `IsCameraValidMain()`（检查 `enabled`、`activeInHierarchy`、`targetTexture == null`）自动剔除并重选真实主视口相机（实测日志 `camera invalid/disabled/RT (0000028cf620ff00) -> clearing` -> `camera via FindAll(active/no-RT) -> 0000028d1df58270 (count=2)`）。
   - `RefreshPlayerBvv()` 每秒复核静态本地玩家 `<bvca>k__BackingField`；`GunStateInst()` 在多玩家多 `ccb` 实例下过滤启用且距离主相机最近的本机武器。
   - 一键启动器 [launcher.cpp](file:///c:/Users/cxk/Desktop/mortuus/src/launcher/launcher.cpp) `HasExistingOverlay()` 修正为检测 `L"MortuusModOverlay"`，重复启动自动发送 `END` 卸载旧实例防止多实例重叠。

2. **取消「无限点数」后彻底恢复点数与 HUD 显示**
   - `ApplyScoreBoost()` 与 `RestoreScoreState()` 首次开启前记录 `bfi` 原始 `InfinitePoints (+0x20)` 与命中/击杀/爆头分，关闭或卸载时完整回写，并在主线程队列 `MT_REFRESH_SCORE` 调用 `bfi.nqb(pts, earned)` 立即刷新 HUD，并移除 `Worker()` 内旧版启动强制改 `NetPlayer+0xAC = 999999` 的诊断写入。
   - 实测日志（`out\mod_0000000000640000_23781640.log`）：`score: infinite ON` -> `score: restored inf=0 pts=1290 earned=790` -> `score refresh [MT]: nqb(1290, 790) exc=0000000000000000`。

3. **点数倍率拆分为「本人点数倍率 (仅自己)」与「全体点数倍率 (联机全员)」**
   - **本人点数倍率**：在本地加分路径 `bfi.eie + 0x46` 与 `bfi.nqf + 0x46` 勾取 `bnb.rlk()` 调用结果并乘以 `C.selfPointsMul`（与局内强化卡叠乘，不影响队友）；实测日志：`selfPtsMul: patched mul=x6.0 eie=00007fffee3d6b76(1) nqf=00007fffee3d7b96(1)`，重置回 `1.0` 时日志 `selfPtsMul: restored x1.0`。
   - **全体点数倍率**：沿用房主/全局 `DevCheats.PointsMultiplier`（`1.0` 时还原原始默认值），截图：`out\p9_tab6_player.png`。

4. **僵尸血量倍率支持自定义输入上限 `9999999`**
   - `ApplyZombieHealth()` 上限从 `20.f` 放宽至 `9999999.f`（`hp < 1e13f`）；菜单新增 `SliderResetEdit()` 可点击数字框（`0–9`、小数点、退格、回车确认、`ESC` 取消），「敌人」页「僵尸血量 (点框输入上限9999999)」与本地配置表同步支持至 `9999999`。

5. **最新产物大小**
   - `build\stub.exe`：`112,871 B`
   - `build\MortuusMod.dll`：`746,014 B`
   - `dist\MortuusMod.exe`：`858,914 B`

## v2.8 第十阶段修复（命中/击杀/爆头得分独立生效 + 僵尸血量改纯倍率输入框，2026-11-26）

1. **命中 / 击杀 / 爆头得分脱离「无限点数」独立生效（`src\mod\mod.cpp`）**
   - 此前 `ApplyScoreBoost()` 仅在开启 `无限点数` 时才写入 `bfi+0x30/0x34/0x38`，导致关闭 `无限点数` 时调整分数无效。
   - 现将 `scoreHit`、`scoreKill`、`scoreHead`（默认值恢复原版 `10 / 60 / 100`，滑条右侧均配 `重置` 按钮）拆出，无论是否开启 `无限点数` 均实时写入游戏计分配置，`END` 卸载时完整还原。
   - 实测日志（`out\mod_0000000000FB0000_25375734.log`）：`score: rates hit=10 kill=60 head=100` -> `score: rates hit=260 kill=2560 head=2600`，截图：`out\p10_tab6_player.png`。

2. **「僵尸血量倍率」移除滑动条改为纯数字输入框**
   - 新增 `NumericInputReset()`，去除原先的滑动条，仅保留清晰标题 `僵尸血量倍率 (上限9999999)`、可点击数字输入框（支持 `0.1–9999999` 键盘直接键入、`Backspace`、`Enter`/失焦确认）与右侧 `重置` 按钮，截图：`out\p10_tab4_enemy.png`。

3. **最新产物大小**
   - `build\stub.exe`：`112,871 B`
   - `build\MortuusMod.dll`：`747,746 B`
   - `dist\MortuusMod.exe`：`860,646 B`

## v2.9 游戏更新适配（2026-12-05 `GameAssembly.dll` 114,983,936 B）

1. **混淆符号全量重映射（`src\mod\mod.cpp`）**
   - 僵尸体系：`bvz -> cdz`（`vnq/vne/vnu -> yqn/yqb/yqr`）、`blb -> bte`、`bni -> bvl`、`boj -> bwl`（`sfj -> vlz`）、`bvy/bwk/bwl/bwm/bwn/bwo -> cdy/cek/cel/cem/cen/ceo`、`blz -> bub`、`EnemyStats` 命名空间修正为空 `""`。
   - 玩家 / 武器 / 计分：`bvv -> cdv`（`<bvca> -> <cbfj>`、`vkp/vkj -> ynn/yni`）、`blq -> bts`、`ccb -> cjy`（`xvm/xvn -> baxf/baxg`，`call baxg` 位于 `+0x117E`）、`cbf -> cjc`（`xol/xop -> baqd/Shake`）、`fh -> xl`（`<baxu> -> <bjxs>`、`dya/dzg/dza/dzv -> jix/jke/jjx/Equip`）、`bfi -> bnl`（`<blhf> -> <brki>`、`nqb/eie/nqf -> qzw/Add/dpm`）。
   - 卡牌 / 元素 / 波次 / 掉落：`bnb -> bve`（`bror/brtb/brtc -> bxrr/bxwb/bxwc`、`czq/crz/rlk -> uum/uuv/usu`）、`DungeonRoguelike`（`rhj/rhl/riq -> uou/uqd/upz`）、`bmt -> buw`（`brfv/brfw/brfx -> bxiv/bxiw/bxix`）、`bjw -> brz`（`pki -> ssu`）、`bnh -> bvk`（`rph -> uwn`）、`bmq -> but`（`brdy -> bxgy`、`reo -> umc`）、`DungeonWaves`（`lcy/lct -> odj/ode`）、`cq.czl -> cq.dhd`。

2. **结构偏移与机器码特征更新**
   - `DungeonWaves` 自 `RunWaves` 起整体后移 `+0x10`（`0x110..0x200 -> 0x120..0x210`，同步修正 `SyncBlzFreezeOnMainThread` 硬编码偏移）。
   - `cjy` 新增 3 个 perk 倍率字段，`OFF_GUN_HIPSPREAD/ADSSPREAD` 移至 `0xC4/0xCC`，`OFF_GUN_MAG/RESERVE` 移至 `0x16C/0x170`。
   - `ApplyBuffDrop()` 适配 `but.umc` 新版机器码：`+0x149` 6 掉落上限 `cmp [rax+0x28], 6; jge`（`+0x14D`）与 `+0x155` `call Random.get_value; comiss xmm0, [rip+disp32]; jae`。

3. **实测日志证据与产物**
   - 注入日志 `out\mod_0000000069600000_6083859.log`：全量类/方法解析非空、`Interactor.Update` 主线程钩子 `ticks=309`、`player bvv` HP=100、`score` 10/60/100、`waves` hardCap=520 walk=1.70/run=3.90/sprint=5.40。
   - 活体内存校验 `out\verify_20261205.log`：`bve.bxrr count=41`、`xl count=16`、`cjy mag=8/8 res=80/80`、`but.umc callSite+0x155=1 capSite+0x14D=1`、`cjy.baxf->baxg +0x117E`、`bnl.Add->bve.usu +0x46` 全项通过。
   - 最新产物：`build\MortuusMod.dll`（775,081 B）、`dist\MortuusMod.exe`（887,981 B）。

## v3.0 卡牌系统彻底重写（全量保留 / 官方自带强化牌管线 / 主线程防闪退，2026-12-05）

1. **根治旧版拿牌失效与闪退隐患（`src\mod\mod.cpp`）**
   - **修复反逻辑 Bug**：反汇编 `bve.uum(bvb)`（RVA `0xB36C40`）证实其语义是 `CanTake(card)`（返回 `1` 代表可拿、返回 `0` 代表已满/缺前置/缺元素），旧版误把 `uum==1` 当“已拥有”直接跳过，导致 41 张中 38 张被跳过；同时修复过时方法名 `riu`/`riw`。
   - **全流程主线程化 + 线程安全快照（`g_cardSnap` + `g_cardCs`）**：取消所有 Worker 线程调用 `bve.uum`/`bve.uuv`/`DungeonRoguelike.uqd` 与裸读 `bve.bxrr` 的行为；主线程 `HookMainTick` 内定期 `RefreshCardSnapshotOnMainThread()` 动态读取卡池与实时层数，`MT_GIVE_CARD`/`MT_PICK_DRAFT`/`MT_GIVE_EXTRA_CARD` 强制仅在主线程且 `g_liveRogue` 有效局内执行，单帧最多 1 张并带 `60 ms` 限速冷却，避免 `bva`/`Scoreboard` 跨线程 UI 重建闪退。
   - **官方管线真实生效 & 算入自带强化牌**：内置强化牌走 `bve.uuv(id)`（RVA `0xB37600`），写入官方 `bve.bxrs` 层数字典与 `bve.bxru` 持有列表，并自动触发 `bve.bxrv` 回调刷新 `DungeonRoguelike.upi()`（二段跳/滑铲/蹬墙跑/砸地/血量/回血/`btd.tgs()`/`brz.sta()`/`xl.jkp()`）、`bva` 抽卡面板与 `Brutalist.UI.Scoreboard` 计分板自带强化牌。
   - **自动前置补发 + 五系多元素解锁 + 精确叠层上限守卫**：拿取带前置牌（`slidespeed`/`slidedistance` -> `slide`、`seismic` -> `slam`）自动先发前置牌；拿取元素牌自动置 `bve.bxwb = 0` 并调用 `bve.uuo(element)` 写入 `bve.bxrt`/`bxwc`；依据游戏真实 `bve.Stacks(id)` 与 `bvb+0x2C maxStacks` 精准防能力卡重复发放，同时放开可叠层/无限叠层牌并移除会跨局卡死的本地 `g_granted` 集合。
   - **全量保留 + 扩展新版升级牌（Tab 7 三分类共 78 项）**：
     - `内置牌 (41)`：动态遍历 `bve.bxrr` 全部内置强化牌（无黑名单，未来游戏加牌自动显示），支持 3 阶段拓扑排序安全「一键拿全卡」（220ms 间隔，离局自动停止）。
     - `枪/近战 (9)`：`brz.buqe` 6 张武器强化牌（`brz.ssz(id, true)` 免费生效）+ `bsd.busm` 3 张近战强化牌（`bsd.suk(id, true)` 免费生效）。
     - `特长/加成 (28)`：`btd` 8 项饮料机特长（`btd.tgm(id)` 防重复）+ `bve` 6 项糖果强化（`bve.uuy`）+ 6 项永久加成（`bve.uvc`）+ `xs.bkhd` 8 张光学瞄具卡（`PlayerOptic.Equip`）。

2. **实测日志证据与产物（`out\verify_cards_20261205.log`、`out\mod_0000000069600000_9515515.log`）**
   - 解析全通过：`resolve card pool bve=... canTake=... find=... stacks=... give=... unlockElem=... candy=... boost=...`、`resolve extra cards wpn=... melee=... perks=... optics=...`。
   - 活体主线程 41 张全拿实测（PID `12868` 全程 `Responding=True` 零崩溃）：
     - `mags` -> `reload=1.000 -> 1.080`（二层 `1.160`）、`iron` -> `maxHp=100.0 -> 105.0`；
     - `slidespeed` 自动补发 `slide=1, slidespeed=1`；
     - 全部 41 张拿取后 `bxru=41`、`elems=(1,1,1,1,1)`、`doublejump_dup_blocked=1(stacks=1)`。
   - 最新产物：`build\MortuusMod.dll`（806,962 B）、`dist\MortuusMod.exe`（919,862 B）。

## v3.1 防误触选牌交互 + 78 项卡牌多语言翻译 + 顶部全局三语切换（2026-12-05）

1. **卡牌防误触交互（`src\mod\mod.cpp` Tab 7）**
   - 左侧卡牌列表改用 `SelectButton()`，点击仅切换选中并高亮（`▸ ` 标志 + 亮青指示条），**不再直接拿取**；仅点击右侧详情栏的「拿取这张牌 (+1)」按钮才会入队发放，避免误点。
   - 修复详情栏总层数显示为真实 `bve.Stacks` 累加值，并新增 `TextWrap()` 自动换行绘制多行卡牌效果说明。
2. **卡牌标题与效果全量三语翻译（`src\mod\i18n_cards.h`）**
   - 完整覆盖全部 41 张内置强化牌（`bve.bxrr`）、6 张武器强化牌（`brz.buqe`，含 `Lock & Load` 弹匣/换弹/备弹效果）、3 张近战强化牌（`bsd.busm`）、8 项饮料机特长（`btd`）、6 项糖果（`CandyStat`）、6 项永久加成（`BoostStat`）及 8 张光学瞄具卡（`xs.bkhd`）的简中 / 繁中 / 英文标题与效果翻译，并附带未知新卡短语回退翻译。
3. **顶部 `[ 简 | 繁 | EN ]` 分段胶囊切换器与全局 UI 多语言**
   - 菜单顶部栏新增三段圆角胶囊语言开关（默认简中 `uiLang=0`，持久化写入 `config.ini`），点击即时切换全局 UI（顶部栏、11 个侧栏页签、快捷键提示、全部 11 页控件与悬停提示、重置按钮、灵动岛、ESP 精英标签、枪械分类、卡牌详情与配置状态）。
4. **实测与产物**
   - 注入日志 `out\mod_0000000000B40000_10520546.log`：第 4 回合活体运行 `frames=6379 ticks=3591` 零崩溃。
   - 最新产物：`build\MortuusMod.dll`（860,245 B）、`dist\MortuusMod.exe`（973,145 B）。

## v3.2 全局字体加粗 + 清理玩家页冗余强化牌 + 真正生效的主线程复活与通电（2026-12-05）

1. **全局字体加粗（`src\mod\mod.cpp`）**
   - 将正文字体 `g_font`（`16.5px`）与辅助/描述字体 `g_fontS`（`14.5px`）全部从 `FontStyleRegular` 升级为 `FontStyleBold`，并将 `g_fontB`（`23.5px`）与 `g_fontSB`（`15.5px`）同步微调，全面提升暗色面板文字清晰度。
2. **删除 Tab 6「玩家」无用「强化牌」分区**
   - 移除「玩家」页签中的 `强化牌` 标题、`自动拿牌 (候选一出现就拿)` 开关与 `立刻拿取当前候选牌` 按钮（以及 `FireActions` / `kCfgFields` 中的冗余轮询）；卡牌功能统一收敛在 Tab 7「卡牌」。
3. **修复并独立拆分「立即复活 / 回满血」与「全图通电」（严格主线程执行）**
   - 原 `DevCheats.ReviveAll()` / `DevCheats.TurnPowerOn()` 均为空壳且按钮仅绑定 `wantRevive`；反汇编游戏真实实现后改为独立按钮 + 主线程作业队列：
     - **全图通电（`MT_POWER_ON`）**：1:1 复刻 `DungeonPowerSwitch.dyk()`，联机客机先调 `bbx.lqz()` 发 RPC，单人/房主调 `bnm.raj()`（置 `bnm.<brks>=1` 并触发 `bnm.brkt` 事件，联动全图开关、饮料机、电源门与灯光）；同时接入 `全部门打开` 动作。
     - **立即复活 / 回满血（`MT_REVIVE`）**：主线程读取局部 `cdv` 与 `bsk.buvr` / `bsk.svv()`——处于倒地（`Downed=1`）或流血阵亡（`BledOut=2`）/`IsDead=1` 时调用 `cdv.ynl(2.5f)`（满血 + 清 `IsDead` + 2.5s 无敌保护 + 触发 `cbfp`）并调用 `bsk.sww(LifeState.Up)`（恢复移动/枪械/视角并退出倒地与观战状态，**不清空武器、特长与强化牌**）；存活状态下调用 `cdv.Heal(99999.f)` 立即回满血。
4. **活体实测日志证据与产物**
   - 活体探针 `out\verify_revive_power_20261205.log`（PID `28716` 全程 `Responding=True`）：
     - `[POWER] bnm.raf 0 -> 1 netRpc=0 exc=(0000000000000000,0000000000000000)`
     - `[HEAL] 81.0 -> 106.0 (max=106.0) exc=0000000000000000`
     - `[REVIVE_DOWNED] down(life=1,dead=1,exc=0000000000000000) -> up(life=0,dead=0,hp=106.0,exc=(0000000000000000,0000000000000000))`
   - 注入日志 `out\mod_0000000069600000_11920046.log`：`resolve revive/power` 全部 12 项指针非空，心跳 `targets=11 onscreen=11 hp=106` 正常运行。
   - 最新产物：`build\MortuusMod.dll`（862,204 B）、`dist\MortuusMod.exe`（975,104 B）。

## v3.3 敌人伤害倍率 / 无限弹药附魔修复 / 补弹全局快捷键 / 真 3D 方框 / ESP 调色盘（2026-12-05）

1. **移除无效「免费购买」与 `GunDebug` 假类写入**
   - 删除 Tab 6「玩家」中的 `免费购买` 开关与对应配置/应用代码；反汇编扫描整库确认 `Brutalist.Guns.GunDebug` 仅被检测类引用，已彻底停止对其写入与调用。
2. **新增「敌人伤害倍率」（`0.00x–2.00x`）与无敌统一跳板（`cdv.yni`）**
   - Tab 4「敌人属性」新增 `敌人伤害倍率`（`0.00–2.00`，默认 `1.00`，带重置键与配置保存）。
   - 在 `cdv.yni`（RVA `0x2704E70`）无 RIP 相对指令的前 13 字节构建 `EnsureCave()` 跳板 `HookCdvYni`，统一处理无敌与 `0.00x–2.00x` 来伤缩放，覆盖全部普怪、精英与 Boss 攻击。
3. **点数得分上限提升（Tab 6「点数」）**
   - `命中得分` 上限提升至 `100,000`，`击杀得分` 与 `爆头击杀得分` 上限均提升至 `1,000,000`（同步更新 `kCfgFields`）。
4. **修复「无限弹夹 / 无限备弹」导致武器附魔失效 + 真补满弹药与全局快捷键**
   - 停止修改假类 `GunDebug`，将弹药维持逻辑全部收归主线程 `TickAmmoOnMainThread()` 并直接读取权威 `xl+0x20` 当前武器；多发弹匣枪械不再强制锁死 `cjy+0xB0=1`，保留原生开火与附魔触发链，并在每帧通过 `cjy.batz()` / `xl.jko()` / `cjy.bawn()` 精准补满。
   - `立即补满弹药` 改为走主线程 `MT_REFILL_AMMO` 调用官方 `xl.jkr()`（满弹匣+满备弹+刷新 HUD），并在右侧新增自定义快捷键绑定（`DEL`/`BACKSPACE` 清除），**未呼出菜单时全局生效**。
5. **ESP 布局重构 + 真 3D 方框（Tab 0「视觉」）**
   - 取消 `灵动岛与射线` 独立分区，将 `射线` 直接置于 `头部标记` 下方、`灵动岛` 置于 `射线` 下方。
   - 原「方框」改名 `2D 方框`，新增独立 `3D 方框`：基于精英 `Collider/Renderer` 真实三维包围盒与普怪三维世界坐标投影 8 顶点绘制 12 条立体边线。
6. **配置页新增「ESP 颜色管理」与交互式 HSV 调色盘（Tab 9「配置」）**
   - 支持自定义除灵动岛外的全部 10 项 ESP 颜色（2D 方框、3D 方框、名称、距离、血量文本、血条、头部标记、射线、掩体可见、掩体遮挡）并随 `config.ini` 持久化。
   - 点击任意颜色行即在右侧展开内置 GDI+ HSV 调色盘（缓存 2D 饱和度/明度方框 + 彩虹色相条 + 实时 `#RRGGBB` 预览 + 12 快捷色块 + 单项/全部重置），支持点选与拖拽且绝不抢占游戏焦点。
7. **活体实测证据与产物**
   - 活体探针 `out\verify_v33_20261205.log`（PID `28716` 全程 `Responding=True`）：
     - `[REFILL] fh=00000295cb5c1b80 w=00000295cc8e5a80 orig=(172,169) caps=(172,189) after_jkr=(172,189) exc=0000000000000000`
     - `[ENEMY_DMG_SCALE] base=10.0 -> 0.00x=0.0 0.50x=5.0 2.00x=20.0 (restored hp=126.2)`
   - 最新产物：`build\MortuusMod.dll`（870,198 B）、`dist\MortuusMod.exe`（983,098 B）。

## v3.4 两级可拖动 UI / 模组枪械自动发现与防误触拿取 / 自定义最大血量 / 3D 血条优化 / ESP 总控（2026-12-05）

1. **3D 方框血条自适应样式（`src\mod\mod.cpp` `DrawESP`）**
   - 修复开启 3D 方框时左侧出现多余竖线的问题：当 `3D 方框` 开启时，血条自动切换为位于 3D 立体方框正下方的居中横向血条（带背景底槽与圆角边框）；关闭 3D 方框（仅开 2D 方框或无方框模式）时保持原有的左侧竖向血条样式。
2. **灵动岛与射线归属 ESP 总开关**
   - `DrawIsland()`、`DrawRays()` 及主渲染门控均严格受 `开启 ESP`（`C.esp`）约束：未开启 ESP 时，射线与灵动岛不会渲染，且菜单中「视觉 → ESP 透视」页内两项清晰归属 ESP 子项，与距离/名称/血条逻辑完全一致。
3. **枪械库重构：原版/模组双分类 + 自动发现 + 防误触拿取（`RefreshGunSnapshotOnMainThread` / `MT_GIVE_MOD_GUN`）**
   - 主线程定期扫描 `xl.guns` 并通过 `zk.bllx.ContainsKey(xx)` 自动区分原版枪械与已挂载模组枪械，同时合并本地模组库 `yt.All()` 与联机同步列表 `ModdedSync.bfha`（新增模组枪自动出现，无需硬编码）。
   - 交互全面对齐卡牌页：顶部提供 `原版枪械` / `模组枪械` 双分类切换，左侧列表改用 `SelectButton()` 点击仅预览，点击右侧详情卡的「拿取这把枪」才正式入队发放。
   - **关键底层修复**：实机反汇编 `xl.jjr` / `xj.jiu` 证实 `xl.jke` 匹配键为 `UnityEngine.Object.get_name(xx)`（模组枪为 `Custom_<id>` 而非 `displayName`）。现 `MT_GIVE_MOD_GUN` 在主线程先通过 `zk.kij(xl, cg, false)` 挂载模组枪，再读取 `Object.get_name(xx)` 调用 `xl.jke(objName, false)` 正式入槽并装备，全程零异常；`MT_GIVE_GUN` 同步优先使用 `Object.get_name(xx)`。
4. **玩家状态新增「自定义最大血量」（与无敌 100% 兼容）**
   - 玩家状态页新增 `启用自定义最大血量` 开关与 `自定义最大血量` 纯数字输入框（范围 `10–999999`，带重置键并持久化写入 `config.ini`）。
   - 在 `ApplyGod()` 中记录原始 `S.baseMaxHp`（关闭或 `END` 卸载时完整还原）并在写入 `cdv+0x20`（`MaxHealth`）后同步维护 `cdv+0x58`（`HP`）与 `cdv+0x48`（`Invulnerable`）及 `cdv.yni` 无敌跳板，确保开启自定义血量时无敌绝不失效。
5. **全新两级导航 UI + 顶部栏自由拖动（排除语言胶囊）**
   - 自动将全部 12 个功能页重划分为 **5 大左侧主分类 + 顶部横向二级子页签（带底部高亮下划线）**：
     - `透视战斗`：`ESP 透视` / `自瞄` / `子弹追踪`
     - `武器装备`：`武器调校` / `强化卡牌` / `枪械库`
     - `敌人波次`：`敌人属性` / `波次与回血`
     - `玩家状态`：`状态与行动` / `移动与循环`
     - `配置颜色`：`配置管理` / `ESP 颜色`
   - 同步更新 `TAB` 键盘循环遍历全部 12 个两级页面，并将「回血」与「行动」卡片移至右栏避免竖向溢出。
   - 整个顶部标题栏（`MORTUUS MOD ... v3.4`）支持鼠标按住自由拖动并自动约束在游戏窗口内；中间 `[ 简 | 繁 | EN ]` 语言胶囊区域显式排除在拖动判定之外，点击只切换语言绝不误拖。
6. **活体实测证据与产物**
   - 活体探针 `out\verify_v34_20261205.log`（PID `28716` 全程 `Responding=True`）：
     - `[DISCOVERY] fh=00000295cb5c1b80 prevIdx=11('SVD') vanilla=16 mountedMod=1 ytAll=1 modSync=0 firstMod=('414bb09afa3c41a1','longpan lmg')`
     - `[MOD_GUN_GIVE] mount xx=00000296592d32e0 disp='longpan lmg' objName='Custom_414bb09afa3c41a1' excMount=0000000000000000 guns:17->17 inBllx=1 | equip ret=1 excEquip=0000000000000000 prof:00000295cc8eca80->0000029658fdaa80 idx:11->16('longpan lmg')`
     - `[MOD_GUN_RESTORE] prevIdx=11 excRest=0000000000000000 curIdx=11`
     - `[CUSTOM_MAXHP] orig=(max=126.2,hp=92.6,inv=0) -> set=(max=500.0,hp=500.0,inv=1) -> restored=(max=126.2,hp=92.6,inv=0)`
   - 最新产物：`build\MortuusMod.dll`（895,739 B）、`dist\MortuusMod.exe`（1,008,639 B）。

## v3.5 22:29 热更全量同步 / 循环波次持续成长 / 精英自选与刷怪速率 / 敌人召唤 / 玩家速度×20 / 联机管理与整活 / 第三视角（2026-12-05）

1. **2026-12-05 22:29:02 游戏更新全量符号同步**
   - 检测到 `GameAssembly.dll` 更新至 `114,993,664 B`（`2026/12/5 22:29:02`），已通过活体元数据导出（`out\dump_new.txt`）完成全部混淆方法/字段（整体后移 `+2/+3`）的全量重映射（`cdv`、`cdz`、`DungeonWaves`、`bwl`、`bvl`、`bub`、`bz`、`NetPlayer`、`bdn`、`bdf`、`cjy`、`cjc`、`xl`、`zk`、`yt`、`ModdedSync`、`bve`、`brz`、`bsd`、`btd`、`xs`、`bnl`、`bnm`、`bbx`、`bsk`、`but`、`bvk`、`buw`、`DungeonRoguelike`）。
2. **循环模式血量与刷怪数无缝持续成长（`HookDwOdm` / `HookDwOdl`）**
   - 跳板钩子接管 `DungeonWaves.odm(int)`（僵尸血量）与 `DungeonWaves.odl(int, int)`（波次总怪数），在循环模式下按有效累计回合 `effR = cycleCount * loopAt + round` 自动延续游戏曲线（26 回合后严格延续 `xe.jfk` 的 `×1.075/回合` 血量成长与 `+4.5%/回合` 刷怪数成长），彻底解决回跳第 1 回合后血量与刷怪数跌回初始值的问题。
3. **波次精英怪种类自选 + 刷怪速率调节（`HookBwlSpawnQ` / `HookDwOdv`）**
   - 波次页新增 `波次刷怪速率倍率`（`0.2x–10.0x`，钩子缩减 `DungeonWaves.odv` 刷怪间隔）与 `波次精英怪种类自选`（`默认随机 / LOPE / SKITTER / BLOATER / BOSS 巨兽每波必出`）。
4. **敌人波次新增二级子页「敌人召唤」（`MT_SUMMON_ENEMY`）**
   - 区分 **普通怪**（标准步行 / 狂奔冲刺 / 巨型普通僵尸，通过 `bub.Spawn` 生成）与 **精英怪 / BOSS**（LOPE / SKITTER / BLOATER / COURIER / BOSS 巨兽，通过 `bwl.Spawn` / `bwl.vlg` / `bvl.uyn` 生成），支持自定义召唤数量并在主线程安全生成于玩家前方 5–8 米扇形位置；手动召唤期间通过 `g_inManualSummon` 标志隔离，不会串改波次精英自选。
5. **玩家状态新增「玩家速度」（上限 `×20`）**
   - `TickPlayerSpeedOnMainThread()` 调用 `bz.cxj(key, C.playerSpeedMul)`（`1.0x–20.0x`），关闭或 `END` 卸载时完整恢复原速。
6. **新增一级分类「联机功能」（位于「玩家状态」下方），含「玩家」与「整活」两页**
   - **玩家页**：批量按钮（`所有人传送到我`、`冻结所有玩家`、`解冻所有玩家`、`杀死所有玩家`；不含踢出/删除）+ 右侧 **实时房间玩家列表与本 MOD 检测**（通过 Steam Lobby `SetMemberData("mm_v","35")` / `GetMemberData` 与 `NetPlayer.All` 联动，自动标注房主、自己及房间内其他玩家是否开启本 MOD）。
   - **整活页**：
     - **反自瞄**：`HookNpSync` 后置钩子接管 `NetPlayer.mmo` 同步包，仅改对外广播的 `Pitch`（默认 `-90` 头朝地）与 `360° Yaw` 旋转（`Yaw 速度 / 基础 / 最大 / 最小 / Pitch` 全可调），本地第一人称视角完全不受影响。
     - **房主防护（默认关闭）**：`防飞`（禁止非房主使用起飞并实时监测压回）与 `防崩溃`（禁止非房主使用「敌人召唤」以及「一击必杀 / 定住僵尸 / 自动清场 / 立即清光本回合僵尸」全部 4 项功能），通过 Steam Lobby `SetData("mm_pol", ...)` 实时下发并锁死客机端入口与菜单控件。
     - **第三视角**：支持开关、视角距离拉远/拉近（`1.0m–12.0m`）、第三视角 FOV（`45°–120°`）及**全局自定义快捷键**（菜单关闭时照常生效）；通过主线程操控 `ca` 相机距离/FOV 与本地角色模型可见性，关闭或 `END` 卸载时无缝恢复第一人称。
7. **校验与产物**
   - 22:29 活体前置探针 `out\verify_v35_pre.log` 与 `out\audit_v35_20261205.log` 已实测确认全部新符号、波次公式、玩家移速、相机结构与 Steam Lobby API：
     - `[FORMULA] R 1: hp=270.0 cnt(1p)=5 cnt(2p)=9` / `R25: hp=2231.0 cnt(1p)=94` / `R26: hp=2385.8 cnt(1p)=98`
     - `[BZ_SPEED] orig=0.700 -> x3=2.100(exc=0000000000000000) -> x1=0.700(exc=0000000000000000)`
     - `ca: ucam=000001bb15922ea0 def=0.00 min=0.00 max=0.00 tgt=0.00 cur=0.00 allowTog=0 fov=100.0`
   - 编译与打包零警告通过：`build\MortuusMod.dll`（960,093 B）、`dist\MortuusMod.exe`（1,072,993 B）。

### v3.5.1 补充优化（2026-12-05）
1. **循环模式 26 回合后血量成长上调至 `×1.10/回合`**（`HookDwOdm` 与 Tab 10 预估面板同步更新）。
2. **第三视角重构（本地真实 3D 角色模型 + 过肩镜头 + 自动隐藏悬浮第一人称手臂/枪模）**：
   - 在主线程直接通过游戏原生 `bcy.Create(tpTr, 0, 5)`（`ReconBlocky`）于玩家本体坐标 `bz.transform.position` 生成完整可动 3D 角色模型（单人/联机均生效），实时同步朝向、武器模型（`bcy.msz(NetPlayer.mmq())`）与完整跑/走/跳/蹲/瞄准动画（`bcy.Animate(...)`），若同时开启反自瞄也会同步展示自身 360° 旋转与低头效果。
   - 通过 `Renderer.set_forceRenderingOff(true)` 隐藏随相机悬浮的第一人称手臂与枪模（不禁用组件、不缩放节点，射击/换弹/开镜 100% 正常），并将 `ca.ObstructionLayers`（`+0x68`）收敛为仅检测 `Default` 墙体层（避免命中玩家自身碰撞体把镜头卡死在 0m），关闭第三视角或 `END` 卸载时全部还原。
   - 活体探针 `out\verify_tp.log` 实测（`Mortuus.exe` PID `35860`）：`bcy.Create`、`bcy.msz('Pistol2_01')`、`bcy.Animate`、`bcy.Destroy` 均返回 `exc=0`，`xl.gun`（129 个 Renderer）与 `xl.arms`（8 个 Renderer）识别完整。
3. **「房主防护」卡片布局加高并精简开关文案**：修复「防崩溃」按钮文字被截断与底部说明末行被裁切的问题。
   - 最新产物：`build\MortuusMod.dll`（967,697 B）、`dist\MortuusMod.exe`（1,080,597 B）。

### v3.5.2 第三视角回主菜单闪退根治 / 防崩溃全量灰化与连点彩蛋惩罚（2026-12-06）
1. **根治开启第三人称返回主菜单闪退（`TickThirdPersonOnMainThread`）**：
   - 绑定 `il2cpp_gchandle_new / il2cpp_gchandle_get_target / il2cpp_gchandle_free`，对本地创建的 `MortuusModTPBody`（`GameObject`、`Transform`）和 `bcy` 托管对象全程 GC Pin，杜绝场景卸载触发 `GC.Collect()` 后访问悬挂对象。
   - 增加严格局内状态守卫（`bz / ca / bvv / waves` 全部存活），检测到退出对局返回主菜单时仅释放 GC 句柄并重置状态，不再在场景销毁中途调用 `bcy.Destroy`、`Object.Destroy` 或 `SetViewmodelHiddenOnMainThread(false)`；局内手动关闭第三视角或 `END` 卸载时仍完整销毁并还原镜头与第一人称模型。
2. **防崩溃范围扩展至「联机功能 → 玩家」全部 4 项功能 + 非房主开启拦截提示**：
   - 房主开启「防崩溃」后，除「敌人召唤」和「敌人属性 → 行为（一击必杀/定住/自动清场/立即清光）」外，「玩家」页的 `所有人传送到我`、`冻结所有玩家`、`解冻所有玩家`、`杀死所有玩家` 在 UI 与主线程执行层同步锁定。
   - 非房主在「房主防护」尝试开启「防飞」或「防崩溃」时自动保持关闭并弹出醒目提示：`检测到非房主：开启「防飞 / 防崩溃」无效果`。
3. **非房主变灰功能 + 悬停 `?` 惊喜提示 + 10 秒内连点 >3 次扣 20 血（房主完全免疫）**：
   - 房主开启防崩溃后，非房主端上述全部 9 项受限功能以**灰色禁用按钮/开关**展示，上方提示「房主打开了防崩溃功能」，每项右侧附带 `?` 悬停小提示：`连续点击灰色按钮3次有惊喜!!!`。
   - 检测非房主点击处于灰色的按钮：10 秒滑动窗口内点击超过 3 次自动入队 `MT_SELF_PENALTY_DMG` 在主线程扣除点击者 **20 点生命值**（超过 10 秒自动重新计数），房主不受任何影响。
   - 最新产物：`build\MortuusMod.dll`（974,432 B）、`dist\MortuusMod.exe`（1,087,332 B）。





