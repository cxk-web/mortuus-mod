# Mortuus Mod 完整交接与同类型游戏开发蓝图（HANDOFF · v3.5.3）

> **定位**：本文既是 `MortuusMod` 当前最新稳定版（**v3.5.3**）的权威交接文档，也是一份可直接复制给新会话 / 工程师用于开发**同类型游戏（FPS 射击 / 僵尸波次 / 肉鸽构筑 / 合作联机）Mod** 的完整架构与功能模板。
> **项目根目录**：`C:\Users\cxk\Desktop\fanzhongli\mortuus`
> **最后更新**：2026-12-12（v3.5.3，适配 `GameAssembly.dll` `115,182,080 B` / `2026-12-10 14:39:17`）
> **配套全局技能**：`C:\Users\cxk\.gemini\config\skills\game-mod-dev\SKILL.md`（跨游戏通用实战手册 + UI 基准）

---

## 0. 五分钟上手（构建 / 打包 / 快照 / 注入）

### 当前最新产物（全部零警告编译验证）
| 文件 | 大小 | 说明 |
| :--- | :--- | :--- |
| `src\mod\mod.cpp` | `441,829 B`（8,679 行） | 主模组源码（叠加层 + UI + IL2CPP Hook/逻辑） |
| `src\mod\i18n_cards.h` | `26,255 B` | 78 项卡牌/特长/加成/瞄具 简/繁/EN 三语翻译表 |
| `build\stub.exe` | `112,871 B` | 单文件启动器宿主（自动 `%TEMP%` 迁移 + 单实例防重叠） |
| `build\MortuusMod.dll` | `975,492 B` | 模组核心 DLL |
| `dist\MortuusMod.exe` | `1,088,392 B` | **最终单文件交付物**（`[stub][marker][u64 size][dll]`） |
| `backups\20261206_001508` | 4 files | 最新版本备份快照 |

### 标准命令（改前先备份 → 改码 → 编译打包 → 改后备份）
```powershell
cd c:\Users\cxk\Desktop\mortuus

# 1) 改动前自动备份
python tools\snapshot.py -m "改前快照：说明本次改动"

# 2) 编译 DLL（MinGW 8.1.0，必须带 -shared -static）
& "D:\Program Files\mingw64\bin\g++.exe" -std=c++17 -O2 -shared -static `
  -o build\MortuusMod.dll src\mod\mod.cpp -lgdiplus -lgdi32 -luser32

# 3) 自动打包单文件 EXE（输出 dist\MortuusMod.exe）
python .tmp\pack2.py

# 4) 调试注入（DLL 与注入器务必放 %LOCALAPPDATA%\Temp\mortuus\ 且使用随机文件名）
$d="$env:LOCALAPPDATA\Temp\mortuus"; $n="Mod_$(Get-Random).dll"
Copy-Item build\MortuusMod.dll "$d\$n" -Force
& "$d\injector.exe" "$d\$n" --name Mortuus.exe

# 5) 改动后保存快照（支持 --list / --restore <id> / --restore-last）
python tools\snapshot.py -m "v3.x 说明"
```

---

## 1. 同类型游戏复用架构（80% 直接复用 + 20% 游戏适配）

开发下一款同类型游戏 Mod 时，将工程严格拆为两层：

| 层次 | 可直接复用的通用能力（~80%） | 换游戏仅需重写的适配层（~20%） |
| :--- | :--- | :--- |
| **启动与交付层** | 单文件 `stub.exe + payload` 打包器（`.tmp\pack2.py` + `launcher.cpp`）、Temp 目录防权限注入、防多实例旧窗口检测与自动 `END` 卸载、`tools\snapshot.py` 快照回退 | 目标进程名、窗口类名 |
| **UI 与渲染层** | 暗色玻璃两级导航框架（6 大类 + 横向子页签 + 双栏卡片）、整栏拖动 + 排除拖动的三语胶囊 `[ 简 \| 繁 \| EN ]`、全档加粗 `Microsoft YaHei` 字体、RawInput 虚拟鼠标 + 防漏按锁存、Seqlock 4×4 VP 矩阵纯 C++ 投影、内置 HSV 调色盘、`config.ini` 持久化、防误触 `SelectButton`、直输框 `NumericInputReset`、全局快捷键绑定、灰化禁用控件 + `?` 悬停提示 | 页签文案与本地化词表 |
| **运行与钩子层** | 后台低频循环 + 主线程安全作业队列（`ProcessMtJobs`）+ `UnityAlive()` / `il2cpp_gchandle` GC Pin 守卫 + `EnsureCave()` ±1.5GB 代码页跳板管理器 + 有序卸载流程 | 主线程 Tick 挂点（如 `Interactor.Update` / `bz.Update`）、游戏类/字段偏移/方法签名与 Hook 点 |

---

## 2. 现有完整功能清单 & 同类型游戏底层抓手模板

### 2.1 全局交互与 UI 规范（MortuusMod v3.5 基准）
- **面板与配色**：`min(1040, w-60) × min(900, h-60)`，`12px` 圆角；主底 `#12141D`、侧栏 `#0C0D14`、二级页签栏 `#10121B`、卡片 `#181B26`、主题紫 `#8B6CFF`、亮青值色 `#76EBFF`、分区紫 `#C6B2FF`、灰化禁用 `#24262C`。
- **字体**：`Microsoft YaHei` 全加粗（`23.5 / 16.5 / 15.5 / 14.5 px`）。
- **顶部栏**：`62px` 渐变标题栏整栏可拖动并钳位在画面内，中间 `[ 简 | 繁 | EN ]` 胶囊（默认简中）显式排除拖动。
- **键鼠双操**：`INSERT` 开关菜单、`END` 卸载并全量还原、`TAB` 遍历子页、`↑↓` 选择、`←→` 调值、`SPACE` 确认。

### 2.2 六大功能模块（功能矩阵 + 通用实现抓手）

#### 模块一：透视战斗（Combat / Visuals）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **ESP 透视** | 总开关 `开启 ESP`（统管全部子项）、`2D 方框`、`3D 方框`、`掩体变色 (可见绿/遮挡红)`、`名称`、`距离`、`血量文本`、`血条`（3D 下底部居中横条 / 2D 下左侧竖条）、`头部标记`、`射线`、`灵动岛 (剩余僵尸)` | 读实体基类表 + 存活双校验（原生存活 + `IsDead==0` + `HP>0` + 对象池活跃 + `activeInHierarchy`）；主线程读 1 次 `worldToCameraMatrix` + `projectionMatrix` 经 Seqlock 发布 VP 矩阵，纯 C++ 投影；主线程节流 `Linecast`（40ms/4次）与 `Collider/Renderer.bounds`（50ms） |
| **自瞄** | `开启自瞄`、`漏打`、`自动扳机`、`显示范围圈`、`自瞄准线`、`范围圈大小 (20–800px)`、`自瞄强度 (0–10)`、优先（准星/距离）、部位（头/胸/腿）、5 触发模式（开火/开镜/同时/常驻/自定义按键） | 屏幕投影目标点 + 相对鼠标输入（`SendInput`）；精英部位由真实 `Collider.bounds` 校准 |
| **子弹追踪** | 独立页签：`开启子弹追踪 (静默弹道)`、`漏打`、`范围圈`、`子追准线`、`范围圈大小`、`子追概率 (0–100%)`、优先级、三部位、5 触发模式 | 勾取开火射线检测调用点（如 `cjy.baxh -> call cjy.baxi`），命中概率阈值时无衰减重定向弹道方向向量 |

#### 模块二：武器装备（Loadout / Roguelike）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **武器调校** | `无限弹夹`、`无限备弹`（保留附魔触发链）、`无后坐力`、`无扩散`、`伤害 (0.1–50x)` / `射速 (0.2–10x)` / `换弹 (0.2–10x)`（配重置）、`立即补满弹药` + **全局快捷键**、`元素触发概率 (0–100%)` | 三层控制：**运行时武器状态 + 相机震动/后坐力刚体 + 武器配置资产**，逐层记录基线并在切枪时自动重放非默认项；补弹与弹药维持收归主线程调用官方补弹方法（不写空壳 `GunDebug`） |
| **强化卡牌** | 3 分类共 78 项动态读取：`内置牌 (41)` / `枪与近战 (9)` / `特长与加成 (28)`；全量三语翻译；**两步防误触拿取**（左预览 + 右确认）；自动补发前置与解锁元素、叠层上限守卫、`随机拿牌`、`触发/重Roll抽卡`、`一键拿全卡`（主线程拓扑安全队列） | 走游戏**官方发放管线**（同步写入计分板、能力状态机与 UI，避免直接写裸字典）；读取游戏真实层数与 `maxStacks` 防能力卡重复崩溃；主线程单帧限速消费 |
| **枪械库** | 自动发现并划分 **`原版枪械`** 与 **`模组枪械`**；两步防误触预览/拿取，模组枪拿取时自动挂载入槽并切换 | 遍历武器列表 + 模组挂载字典 + 本地/联机模组库；装备匹配键优先使用 `UnityEngine.Object.get_name()`（如 `Custom_<id>`）而非 UI `displayName` |

#### 模块三：敌人波次（Enemies / Waves）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **敌人属性** | `僵尸血量倍率`（纯数字直输，上限 `9999999`）、`僵尸移速倍率 (0.1–5x)`、`敌人伤害倍率 (0.00–2.00x)`；`一击必杀`、`定住僵尸 (可彻底解除)`、`自动清场 (每3秒)`、`立即清光本回合`；`Buff 掉落概率 (0–100%)` 并解除单回合上限 | 避开同物种共享的 `EnemyStats` 资产，直接改活体实例 / 原生状态数组；伤害倍率与无敌统一在受击入口（`cdv.ynk`）跳板处理；Buff 掉落勾取真实控制器内 `Random.get_value` 调用点并 NOP 数量上限分支 |
| **波次与回血** | `波次并发上限 (10–2000)`、`并发比例 (0.05–3.0)`、`刷怪速率倍率 (0.2–10x)`、`每波僵尸数 (1–500)`、`精英怪数 (0–50)`、`跳到回合 (1–100)`；右栏 `回血开启 / 延迟 / 速度` + `波次精英怪种类自选`（默认随机 / LOPE / SKITTER / BLOATER / BOSS 每波必出） | Inline 跳板接管波次总数、刷怪间隔与精英种类生成函数；通过手动召唤隔离标志位防止波次设置与手动召唤互相覆盖 |
| **敌人召唤** | 区分 **普通怪 (3)** 与 **精英怪 / BOSS (5)**，自定义数量（普怪 `1–50` / 精英 `1–20`），主线程于玩家正前方 5–8m 扇形安全生成 | 主线程直接调用原版刷怪入口（普通池 `bub.Spawn`、精英 `bwl.Spawn`/`bwl.vlg`、Boss `bvl.uyn`），受房主防崩溃策略控制 |

#### 模块四：玩家状态（Player / Loop）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **状态与行动** | `无敌`、`自定义最大血量 (10–999999)`（与无敌完全兼容）、`玩家速度倍率 (1–20x)`、`伤害倍率 (0.1–50x)`、`本人点数倍率 (0.1–100x)`、`全体点数倍率 (0.1–100x)`、`无限点数 (可还原刷新 HUD)`、`命中/击杀/爆头得分`（上限 `100k / 1M / 1M`）；右栏 `立即复活/回满血`、`全图通电`、`全部门打开` | 移速调原生速度倍率字典（`bz.cxj`）；本人点数倍率勾取本地加分路径，全体倍率写全局倍率；复活/通电 1:1 复刻原版状态机与联机 RPC，拒绝空壳 `DevCheats` |
| **移动与循环** | `循环模式 (第25回合后回跳第1回合)`：自动累计轮数并按等效回合无缝延续血量（`>26` 回合 **`×1.10/回合`**）与刷怪数（`+4.5%/回合`）成长，带状态预览与 `重置循环轮数`；`飞天 (PgUp/PgDn)`、`穿墙`、`飞天速度 (2–40)` | 跳板接管波次血量/数量计算函数，以 `effR = cycles * capRound + curRound` 覆盖回跳重置；飞天/穿墙操作角色控制器重力、垂直速度与碰撞开关 |

#### 模块五：联机功能（Co-op / Fun & Protections）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **玩家** | 左侧批量控制：`所有人传送到我`、`冻结所有玩家`、`解冻所有玩家`、`杀死所有玩家`；右侧实时显示身份（房主/客机）、大厅状态、在线人数、当前策略与 **房间玩家列表 + 同 MOD 检测标识** | 遍历 `NetPlayer.All` 调原生传送/伤害方法；利用 Steamworks `Lobby.SetMemberData` / `GetMemberData` 广播同 Mod 信标（`mm_v`）与扫描全房成员 |
| **整活** | **反自瞄**（他人视角头朝地 + 360° 旋转，不影响本地第一人称；`Yaw 速度/基础/最大/最小/Pitch` 全可调）；**房主防护（默认关）**：`防飞` + `防崩溃`（覆盖召唤、敌人行为 4 项、玩家页 4 项共 9 项，非房主点击防飞/防崩溃提示无效果，开启后非房主端控件**变灰 + 提示横幅 + `?` 惊喜提示 + 10 秒连点超 3 次扣 20 血**，房主完全免疫）；**第三视角**（本地 3D 角色本体模型 + 过肩镜头距离 `1–12m` + FOV `45°–120°` + 全局快捷键 + 自动隐藏悬浮第一人称枪模 + 回主菜单防崩） | 反自瞄在 `NetPlayer` 同步函数后置 Hook 改对外 Pitch 与代理 Yaw；房主策略通过 Lobby `SetData("mm_pol", ...)` 实时下发并 UI+主线程双端拦截；第三视角调用原生 `bcy.Create` 生成本地 3D 躯体并 `il2cpp_gchandle_new` GC Pin、`Renderer.set_forceRenderingOff(true)` 隐藏第一人称枪模、收敛 `ObstructionLayers` 仅检测墙体层 |

#### 模块六：配置颜色（Config / Colors）
| 二级子页 | 现有功能 | 同类型游戏通用底层抓手 |
| :--- | :--- | :--- |
| **配置管理** | `初始化配置`、`保存配置`、`读取配置`、`删除配置`（持久化 `%LOCALAPPDATA%\MortuusMod\config.ini`，启动有文件自动加载，所有主动修改项默认关闭） | 静态字段元数据表驱动 `kCfgFields[]`（key / 类型 / 指针 / 上下界），新增配置项只需加一行表项 |
| **ESP 颜色** | 自定义除灵动岛外全部 10 项 ESP 颜色；点击色块在右栏展开内置 **HSV 调色盘**（2D SV 块 + 彩虹色相条 + `#RRGGBB` 预览 + 12 预设色块 + 单项/全部重置） | 纯 GDI+ 离屏缓存 SV/Hue 位图，不弹系统模态框、不抢游戏焦点 |

---

## 3. Mortuus 当前版本（2026-12-10 14:39）关键符号速查

> 目标文件：`D:\steam\steamapps\common\Mortuus Demo\GameAssembly.dll`（`115,182,080 B`，`2026/12/10 14:39:17`）；完整元数据转储：`out\dump_20261210.txt`。
> 游戏更新时 GUPS.Obfuscator 往往只将混淆名顺移，类名与字段偏移大多不变；先检查 `GameAssembly.dll` 大小/时间，变动时用 `build\dump_live_20261210.dll` 重导对比即可。

| 子系统 | 类 / 关键字段与方法（2026-12-10 已验证） |
| :--- | :--- |
| **玩家血量/无敌/伤害缩放** | `cdx`（静态 `<cbgj>k__BackingField`，`+0x20 MaxHealth`，`+0x48 Invulnerable`，`+0x58 HP`，`ynz` 受击 Hook，`yoe`/`yoc`/`Revive`/`Heal`）；倒地状态 `bsm`（`buwr`/`swm`/`sxn`） |
| **敌人与精英** | `ceb`（`All`/`yre`/`yqs`/`yri`）、普通池 `bud`（`Spawn(10)`）、精英 `bwn`（`vmq`/`vlv`/`Spawn(7)`）、Boss `bvn`（`uzc`/`vac`）、其余精英 `cea`/`cem`/`cen`/`ceo`/`cep`/`ceq` |
| **波次/循环/刷怪速率** | `Brutalist.Dungeon.DungeonWaves`（`oea` 总数、`odv` 伤害、`oeb` 血量、`oek` 刷怪间隔、`BeginRound`/`KillAll`） |
| **武器与模组枪械** | `cka`（`baxw`/`baxx` 子追、`bauq`/`baxe` 弹药）、`cje`（`baqu`/`Shake` 后坐力）、`xm`（`<bjyo>`、`jjg`/`jla`/`jkx`/`jkn`/`jkg`/`Equip`）、模组枪 `zl`（`blmu`/`kix`）、`yu`（`All`/`kdw`）、`ModdedSync`（`bfhw`） |
| **卡牌/强化/通电/计分** | `bvg`（`bxsr`/`bxsu`/`bxxe`/`bxxg`/`bxxb`/`bxxc`、`uvd`/`usy`/`Stacks`/`uvn`/`uvf`/`uvp`/`uvu`/`uvm`/`utl`）、`DungeonRoguelike`（`upl`/`uqu`/`uqq`/`upz`）、`bsb`（`bure`/`stl`/`stq`/`ste`/`str`）、`bsf`（`butm`/`svc`）、`btf`（`thd`/`tgx`/`thc`）、`xt`（`bkhz`）、`PlayerOptic`（`<bkkr>`）、`bnn`（`<brli>`/`rao`/`Add`）、`bno`（`rax`/`rbb`）、`bbz`（`lrq`）、`buv`（`bxhy`/`umt`）、`bvm`（`uxe`）、`buy`（`bxjv/w/x`） |
| **移动/相机/第三视角** | `bz`（`cxl` 速度倍率、`+0x28 ca` 相机、`+0x74 CrouchT`）、`ca`（`+0x20 Camera`、`+0x28/+0x2C Framing`、`+0x34..0x3C/0x44/0x9C/0xA0/0xA4` 距离、`+0x68 ObstructionLayers`）、`bda`（`Create`/`Destroy`/`mto`/`mus`/`Animate`） |
| **联机与 Steam 大厅** | `Brutalist.Net.NetPlayer`（`All`/`<bmny>`/`mnd` 同步/`mon` Pitch/`moi` 伤害/`mnl` 传送/`mnf` 当前枪）、`bdp.mzr()`（Lobby）、`bdh.mww()`（isHost）、`Steamworks.Data.Lobby` & `Steamworks.Friend` |

---

## 4. 高频崩溃、性能与避坑红线（跨游戏通用）

1. **托管对象跨帧必须 GC Pin + 回主菜单防崩**：C++ 静态变量跨帧保存的托管对象（如 `bcy`/`GameObject`/`Transform`）必须用 `il2cpp_gchandle_new` Pin 住；切场景/回主菜单检测到 `bz/ca/bvv/waves` 任意失效时，**只调用 `il2cpp_gchandle_free` 与清零状态，严禁调用 `Destroy()` 或 `GetComponentsInChildren()`**。
2. **禁止高危 API**：绝不调 `il2cpp_gc_foreach_heap`、未初始化类的 `GetComponent`/`class_get_type`、主线程钩子内的 `FindObjectsOfTypeAll`、以及任何会锁死 FPS 视角的 `Cursor.lockState`/`ClipCursor`/`ShowCursor`。
3. **ESP 1% Low 帧四件套**：主线程每帧只读 1 次矩阵经 Seqlock 发布 VP 矩阵做纯 C++ 投影；节流 `Linecast`（40ms）与 `Collider.bounds`（50ms）；绘制循环内零 GDI+ 对象分配；64 位向量化 DIB Alpha 归一化。
4. **叠加层与录屏避坑**：全屏叠加层永久保持 `WS_EX_TRANSPARENT` + `HTTRANSPARENT`；核对 `Camera.pixelRect` 与 Per-Monitor-V2 DPI；**避免默认使用 `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)`**（会触发 ShadowPlay 等录屏软件阻止弹窗）。
5. **隐藏第一人称枪模**：用 `Renderer.set_forceRenderingOff(true)`，勿用 `SetActive(false)` 或 `localScale = 0`。
6. **多人联机相机与武器**：持续校验主相机 `enabled && activeInHierarchy && targetTexture == null` 剔除大厅/副相机，联机多武器下按「已启用 + 距主相机最近」选本机武器。
7. **活体探针先行 + 有序卸载**：新功能先用自卸载主线程探针验证零异常（`exc == 0`）再写 UI；`END` 卸载严格按「主线程状态还原 → 撤主线程钩子 `Sleep(120)` → 还原代码补丁 `Sleep(40)` → 释放跳板页与窗口」顺序执行。

---

## 5. 同类型新游戏推荐开发排期（M0 → M5）

- **M0 侦察与骨架**：验证真实引擎（查 PE 导出不信伪装文件名）→ 元数据 dump → 接入通用暗色玻璃叠加层 + RawInput + 主线程队列 + 快照脚本 + 单文件打包器。
- **M1 透视战斗 MVP**：VP 矩阵纯 C++ ESP（2D/3D/掩体变色/自适应血条/灵动岛）→ 独立自瞄与静默子追页签。
- **M2 武器与肉鸽构筑**：三层无后坐力/弹药/倍率 → 活体探针验证官方发牌与装备 API → 两步防误触 UI + 模组武器自动发现 + 三语翻译。
- **M3 敌人、波次与玩家闭环**：受击统一跳板（无敌 + 敌人伤害倍率）→ 全局血量/移速/可逆定身/清场 → 波次公式 Hook（无尽循环持续成长、刷怪速率、精英自选、敌人召唤）→ 原生复活/通电/开门/飞天穿墙/自定义最大血量。
- **M4 联机与整活扩展**：大厅元数据接入（同 Mod 检测 + 房主防飞/防崩溃双端拦截与变灰惩罚）→ 反自瞄同步 Hook → 本地 3D 第三视角（GC Pin + 隐藏第一人称枪模 + 回主菜单防崩压测）。
- **M5 配置、调色盘与收口**：`config.ini` 持久化 + 内置 HSV 调色盘 + 1% Low 帧压测 + 切图/回主菜单/`END` 卸载全流程实测 + 最终快照。

> 详细历史迭代日志与各版本实测探针原文见 [README.md](file:///c:/Users/cxk/Desktop/mortuus/README.md)。
