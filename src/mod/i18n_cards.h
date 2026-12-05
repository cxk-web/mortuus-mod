#pragma once
#include <string>
#include <cstring>

// Language IDs: 0 = 简体中文 (default), 1 = 繁體中文, 2 = English
struct CardLocEntry {
    int kind;              // 0=builtin, 1=wpn, 2=melee, 3=perk, 4=candy, 5=boost, 6=optic
    const char* id;
    const wchar_t* titleSC;
    const wchar_t* titleTC;
    const wchar_t* titleEN;
    const wchar_t* descSC;
    const wchar_t* descTC;
    const wchar_t* descEN;
};

static const CardLocEntry kCardLocTable[] = {
    // ---- 41 Built-in Roguelike Upgrade Cards (bve.bxrr) ----
    { 0, "doublejump",
      L"二段跳", L"二段跳", L"Double Jump",
      L"在空中再次跳跃，进行第二次跳跃。",
      L"在空中再次跳躍，進行第二次跳躍。",
      L"Jump again in the air for a second jump." },
    { 0, "slide",
      L"滑铲", L"滑鏟", L"Slide",
      L"冲刺时按蹲下即可高速滑铲。滑铲中起跳可触发滑跳加速。",
      L"衝刺時按蹲下即可高速滑鏟。滑鏟中起跳可觸發滑跳加速。",
      L"Crouch while sprinting to slide at speed. Jump out of it to slide-hop." },
    { 0, "wallrun",
      L"蹬墙跑", L"蹬牆跑", L"Wall Run",
      L"沿墙壁奔跑并借力蹬跳，无需落地即可跨越房间。",
      L"沿牆壁奔跑並借力蹬跳，無需落地即可跨越房間。",
      L"Run along walls and jump off them to cross rooms without touching the floor." },
    { 0, "slam",
      L"落地砸地", L"落地砸地", L"Ground Slam",
      L"在空中按蹲下高速下砸，冲击波对 3 米内僵尸造成 1,200 点伤害。",
      L"在空中按蹲下高速下砸，衝擊波對 3 公尺內殭屍造成 1,200 點傷害。",
      L"Crouch in the air to slam down. Shockwave deals 1,200 damage within 3 m." },
    { 0, "carpenter",
      L"木匠", L"木匠", L"Carpenter",
      L"2 倍路障修复速度\n2 倍修复得分",
      L"2 倍路障修復速度\n2 倍修復得分",
      L"2x Barricade Repair Speed\n2x Repair Points" },
    { 0, "meleeexpert",
      L"近战专家", L"近戰專家", L"Melee Expert",
      L"3 倍近战伤害\n2 倍近战攻速",
      L"3 倍近戰傷害\n2 倍近戰攻速",
      L"3x Melee Damage\n2x Melee Speed" },
    { 0, "fleet",
      L"疾步", L"疾步", L"Fleet Foot",
      L"+5% 步行移动速度",
      L"+5% 步行移動速度",
      L"+5% Walk Speed" },
    { 0, "sprintspeed",
      L"大步流星", L"大步流星", L"Long Stride",
      L"+6% 冲刺移动速度",
      L"+6% 衝刺移動速度",
      L"+6% Sprint Speed" },
    { 0, "slidespeed",
      L"滑润护膝", L"滑潤護膝", L"Greased Knees",
      L"+8% 滑铲速度",
      L"+8% 滑鏟速度",
      L"+8% Slide Speed" },
    { 0, "slidedistance",
      L"长距滑铲", L"長距滑鏟", L"Long Slide",
      L"+15% 滑铲距离",
      L"+15% 滑鏟距離",
      L"+15% Slide Distance" },
    { 0, "iron",
      L"钢铁之躯", L"鋼鐵之軀", L"Iron Hide",
      L"+5% 最大生命值",
      L"+5% 最大生命值",
      L"+5% Max Health" },
    { 0, "hollow",
      L"空尖弹", L"空尖彈", L"Hollow Points",
      L"+5% 枪械伤害",
      L"+5% 槍械傷害",
      L"+5% Gun Damage" },
    { 0, "interest",
      L"复利生息", L"複利生息", L"Compound Interest",
      L"+25% 点数获取量",
      L"+25% 點數獲取量",
      L"+25% Points Earned" },
    { 0, "mags",
      L"极速装弹", L"極速裝彈", L"Speed Loader",
      L"+8% 换弹速度",
      L"+8% 換彈速度",
      L"+8% Reload Speed" },
    { 0, "pockets",
      L"扩容弹袋", L"擴容彈袋", L"Deep Pockets",
      L"+15% 备弹上限\n每回合返还 25% 弹药\n最多叠 3 层",
      L"+15% 備彈上限\n每回合返還 25% 彈藥\n最多疊 3 層",
      L"+15% Reserve Ammo\n+25% Ammo Back Each Round\nMax 3" },
    { 0, "butcher",
      L"屠夫", L"屠夫", L"Butcher",
      L"肢体破坏阈值降低 8%\n更容易打出爬行僵尸",
      L"肢體破壞門檻降低 8%\n更容易打出爬行殭屍",
      L"Limbs Break 8% Sooner\nMore Crawlers" },
    { 0, "secondwind",
      L"战地医疗", L"戰地醫療", L"Medic",
      L"+15% 生命恢复速度\n回血延迟提前 0.3 秒",
      L"+15% 生命恢復速度\n回血延遲提前 0.3 秒",
      L"+15% Health Regen Speed\nRegen Starts 0.3s Sooner" },
    { 0, "headhunter",
      L"猎头者", L"獵頭者", L"Headhunter",
      L"+10% 爆头伤害",
      L"+10% 爆頭傷害",
      L"+10% Headshot Damage" },
    { 0, "leech",
      L"生命汲取", L"生命汲取", L"Leech",
      L"每次击杀回复 +1 点生命值",
      L"每次擊殺回復 +1 點生命值",
      L"+1 Health per Kill" },
    { 0, "adrenaline",
      L"肾上腺素", L"腎上腺素", L"Adrenaline",
      L"每次击杀 +4% 移速\n持续 5 秒，最高叠加 +30%",
      L"每次擊殺 +4% 移速\n持續 5 秒，最高疊加 +30%",
      L"+4% Speed per Kill\nLasts 5s, up to +30%" },
    { 0, "seismic",
      L"震地重击", L"震地重擊", L"Seismic Slam",
      L"+1 米砸地冲击波半径\n+15% 砸地伤害",
      L"+1 公尺砸地衝擊波半徑\n+15% 砸地傷害",
      L"+1 m Slam Radius\n+15% Slam Damage" },
    { 0, "conductor",
      L"高压导体", L"高壓導體", L"Conductor",
      L"雷电会向附近僵尸弹射电弧\n每层 +1 条电弧、+10% 电弧伤害",
      L"雷電會向附近殭屍彈射電弧\n每層 +1 條電弧、+10% 電弧傷害",
      L"Lightning Arcs to Nearby Zombies\n+1 Arc and +10% Arc Damage per Stack" },
    { 0, "overcharge",
      L"过载雷击", L"過載雷擊", L"Overcharge",
      L"雷电打击造成更高伤害",
      L"雷電打擊造成更高傷害",
      L"Lightning Strikes Harder" },
    { 0, "staticshock",
      L"静电震荡", L"靜電震盪", L"Static Shock",
      L"雷电命中时有概率眩晕目标周围的僵尸",
      L"雷電命中時有機率眩暈目標周圍的殭屍",
      L"Lightning Can Stun the Zombies Around the One It Strikes" },
    { 0, "chainshot",
      L"连锁贯穿", L"連鎖貫穿", L"Chain Shot",
      L"强力射击可连锁贯穿更多僵尸\n每层 +1 次连锁",
      L"強力射擊可連鎖貫穿更多殭屍\n每層 +1 次連鎖",
      L"Power Shots Chain Through More Zombies\n+1 Chain per Stack" },
    { 0, "piercingshot",
      L"穿甲弹头", L"穿甲彈頭", L"Piercing Shot",
      L"每发子弹获得 +1 穿透",
      L"每發子彈獲得 +1 穿透",
      L"+1 Pierce on Every Bullet" },
    { 0, "salvage",
      L"战地搜刮", L"戰地搜刮", L"Salvage",
      L"+10% 增益 Buff 掉落概率",
      L"+10% 增益 Buff 掉落機率",
      L"+10% Power-Up Drop Chance" },
    { 0, "wildfire",
      L"野火燎原", L"野火燎原", L"Wildfire",
      L"火焰会向周围僵尸蔓延\n燃烧中的僵尸死亡时会传染给更多目标",
      L"火焰會向周圍殭屍蔓延\n燃燒中的殭屍死亡時會傳染給更多目標",
      L"Fire Spreads to Nearby Zombies\nJumps to More When a Burning Zombie Dies" },
    { 0, "scorch",
      L"烈焰易伤", L"烈焰易傷", L"Scorch",
      L"处于燃烧状态的敌人受到所有来源的伤害提高",
      L"處於燃燒狀態的敵人受到所有來源的傷害提高",
      L"Burning Enemies Take More Damage\nFrom All Sources" },
    { 0, "slowburn",
      L"持久灼烧", L"持久灼燒", L"Slow Burn",
      L"火焰在精英怪与 Boss 身上持续更长时间",
      L"火焰在菁英怪與 Boss 身上持續更長時間",
      L"Fire Lasts Longer on Elites and Bosses" },
    { 0, "coldfront",
      L"寒潮力场", L"寒潮力場", L"Cold Front",
      L"3 米范围内的僵尸移速降低 10%\n每层范围 +3 米",
      L"3 公尺範圍內的殭屍移速降低 10%\n每層範圍 +3 公尺",
      L"Zombies within 3 m move 10% slower.\n+3 m per stack." },
    { 0, "shatterburst",
      L"冰晶爆裂", L"冰晶爆裂", L"Shatter Burst",
      L"僵尸碎裂时迸射冰片\n对周围僵尸造成伤害并施加冰霜",
      L"殭屍碎裂時迸射冰片\n對周圍殭屍造成傷害並施加冰霜",
      L"Shattered Zombies Throw Ice Shards\nNearby Zombies Take Damage and Frost" },
    { 0, "hypothermia",
      L"低温失能", L"低溫失能", L"Hypothermia",
      L"寒冷状态的僵尸造成更低伤害\n（减速、冻结或身处寒潮力场内）",
      L"寒冷狀態的殭屍造成更低傷害\n（減速、凍結或身處寒潮力場內）",
      L"Cold Zombies Deal Less Damage\nSlowed, Frozen or Inside a Cold Front" },
    { 0, "launch",
      L"飓风抛射", L"颶風拋射", L"Launch",
      L"狂风可将僵尸吹飞\n落地时目标及落点周围僵尸均受伤害",
      L"狂風可將殭屍吹飛\n落地時目標及落點周圍殭屍均受傷害",
      L"Gusts Can Throw a Zombie\nDeals Damage Where It Lands and Nearby" },
    { 0, "shockwave",
      L"疾风冲击", L"疾風衝擊", L"Shockwave",
      L"狂风会继续穿透后方的僵尸",
      L"狂風會繼續穿透後方的殭屍",
      L"Gusts Carry On Through the Zombies Behind" },
    { 0, "singularity",
      L"奇点坍缩", L"奇點坍縮", L"Singularity",
      L"命中时有 1% 概率产生奇点：持续 1.1 秒将 4.5 米内全部敌人吸附到中心并禁锢",
      L"命中時有 1% 機率產生奇點：持續 1.1 秒將 4.5 公尺內全部敵人吸附到中心並禁錮",
      L"Hits have a 1% chance to collapse air into a singularity for 1.1s, pulling everything within 4.5 m." },
    { 0, "volatile",
      L"爆裂之血", L"爆裂之血", L"Volatile Blood",
      L"+3.5% 击杀爆炸概率\n3.5 米爆炸范围\n最高叠加至 37.5%",
      L"+3.5% 擊殺爆炸機率\n3.5 公尺爆炸範圍\n最高疊加至 37.5%",
      L"+3.5% Chance Kills Explode\n3.5 m Blast\nMax 37.5%" },
    { 0, "finalrounds",
      L"末弹增伤", L"末彈增傷", L"Final Rounds",
      L"弹匣最后 25% 子弹 +15% 伤害\n每层额外 +5%，最多叠 6 层",
      L"彈匣最後 25% 子彈 +15% 傷害\n每層額外 +5%，最多疊 6 層",
      L"+15% Damage on Last 25% of Magazine\n+5% per Stack, Max 6" },
    { 0, "skullshrapnel",
      L"碎颅弹片", L"碎顱彈片", L"Skull Shrapnel",
      L"爆头击杀炸裂头骨\n附近僵尸损失 10% 生命值\n每层 +10%，最高 50%",
      L"爆頭擊殺炸裂頭骨\n附近殭屍損失 10% 生命值\n每層 +10%，最高 50%",
      L"Headshot Kills Burst the Skull\nNearby Zombies Lose 10% Health\n+10% per Stack, Max 50%" },
    { 0, "fieldstrip",
      L"战地快换", L"戰地快換", L"Field Strip",
      L"近战击杀自动装满当前枪械弹匣",
      L"近戰擊殺自動裝滿當前槍械彈匣",
      L"Melee Kills Reload Your Gun" },
    { 0, "powerhungry",
      L"贪婪猎手", L"貪婪獵手", L"Power Hungry",
      L"+25% 增益 Buff 掉落概率",
      L"+25% 增益 Buff 掉落機率",
      L"+25% Power-Up Drop Chance" },

    // ---- 6 Weapon Upgrade Cards (brz.buqe) ----
    { 1, "damage",
      L"[枪械] 致命精准", L"[槍械] 致命精準", L"[Gun] Deadeye",
      L"+35% 枪械伤害\n+40% 爆头伤害",
      L"+35% 槍械傷害\n+40% 爆頭傷害",
      L"+35% Damage\n+40% Headshot Damage" },
    { 1, "firerate",
      L"[枪械] 狂热倾泻", L"[槍械] 狂熱傾瀉", L"[Gun] Maniac",
      L"+35% 射速\n+35% 弹匣容量",
      L"+35% 射速\n+35% 彈匣容量",
      L"+35% Fire Rate\n+35% Magazine Size" },
    { 1, "catalyst",
      L"[枪械] 元素催化", L"[槍械] 元素催化", L"[Gun] Catalyst",
      L"+25% 元素触发概率\n+15% 元素伤害\n元素伤害上限 2 倍",
      L"+25% 元素觸發機率\n+15% 元素傷害\n元素傷害上限 2 倍",
      L"+25% Element Proc Chance\n+15% Element Damage\nCapped at 2x Max Damage" },
    { 1, "pierce",
      L"[枪械] 穿甲锐锋", L"[槍械] 穿甲銳鋒", L"[Gun] Piercer",
      L"+1 子弹穿透\n+50% 穿透连带伤害",
      L"+1 子彈穿透\n+50% 穿透連帶傷害",
      L"+1 Pierce\n+50% Collateral Damage" },
    { 1, "mag",
      L"[枪械] 快速装填", L"[槍械] 快速裝填", L"[Gun] Lock & Load",
      L"+40% 弹匣容量\n+40% 换弹速度\n+25% 备弹上限",
      L"+40% 彈匣容量\n+40% 換彈速度\n+25% 備彈上限",
      L"+40% Magazine Size\n+40% Reload Speed\n+25% Reserve Size" },
    { 1, "reaper",
      L"[枪械] 死神收割", L"[槍械] 死神收割", L"[Gun] Reaper",
      L"每次命中使敌人易伤 +5%，最高 +50%\n5 秒未命中后消退，全队共享增益",
      L"每次命中使敵人易傷 +5%，最高 +50%\n5 秒未命中後消退，全隊共享增益",
      L"Enemy Takes +5% Damage per Hit, up to +50%\nFades After 5s Without a Hit\nWhole Team Benefits" },

    // ---- 3 Melee Upgrade Cards (bsd.busm) ----
    { 2, "speed",
      L"[近战] 狂乱挥砍", L"[近戰] 狂亂揮砍", L"[Melee] Frenzy",
      L"+25% 近战攻击速度\n最高叠加至 2 倍攻速",
      L"+25% 近戰攻擊速度\n最高疊加至 2 倍攻速",
      L"+25% Attack Speed\nCapped at 2x Attack Speed" },
    { 2, "damage",
      L"[近战] 嗜血屠戮", L"[近戰] 嗜血屠戮", L"[Melee] Butcher",
      L"+35% 近战攻击伤害",
      L"+35% 近戰攻擊傷害",
      L"+35% Attack Damage" },
    { 2, "power",
      L"[近战] 能量导管", L"[近戰] 能量導管", L"[Melee] Conduit",
      L"+40% 技能伤害\n+15% 技能范围\n-15% 技能冷却（最高 -60%）",
      L"+40% 技能傷害\n+15% 技能範圍\n-15% 技能冷卻（最高 -60%）",
      L"+40% Ability Damage\n+15% Ability Size\n-15% Ability Cooldown (Capped at -60%)" },

    // ---- 8 Perk Machines (btd 0..7) ----
    { 3, "perk_0",
      L"特长: 生命上限 125", L"特長: 生命上限 125", L"Perk: 125 Max Health",
      L"最大生命值提升至 125 点。",
      L"最大生命值提升至 125 點。",
      L"125 max health." },
    { 3, "perk_1",
      L"特长: 双倍换弹", L"特長: 雙倍換彈", L"Perk: 2x Reload Speed",
      L"换弹速度翻倍（2 倍换弹速度）。",
      L"換彈速度翻倍（2 倍換彈速度）。",
      L"Reload twice as fast." },
    { 3, "perk_2",
      L"特长: 极速射击", L"特長: 極速射擊", L"Perk: +20% Fire Rate",
      L"武器射速提升 20%。",
      L"武器射速提升 20%。",
      L"20% faster fire rate." },
    { 3, "perk_3",
      L"特长: 疾行步法", L"特長: 疾行步法", L"Perk: +22% Move Speed",
      L"角色移动速度提升 22%。",
      L"角色移動速度提升 22%。",
      L"Move 22% faster." },
    { 3, "perk_4",
      L"特长: 濒死核爆", L"特長: 瀕死核爆", L"Perk: Dying Wish Burst",
      L"一次性：濒死倒地时改为炸飞周围僵尸并恢复至 100 生命值。",
      L"一次性：瀕死倒地時改為炸飛周圍殭屍並恢復至 100 生命值。",
      L"Once, instead of going down: nearby zombies burst and you are back at 100 health." },
    { 3, "perk_5",
      L"特长: 倒地自救", L"特長: 倒地自救", L"Perk: Self-Revive",
      L"倒地时可自我复活一次。",
      L"倒地時可自我復活一次。",
      L"Revive yourself once when you go down." },
    { 3, "perk_6",
      L"特长: 弹药搜寻", L"特長: 彈藥搜尋", L"Perk: Ammo Drop",
      L"击杀有 10% 概率掉落弹药箱（补充半个弹匣）。",
      L"擊殺有 10% 機率掉落彈藥箱（補充半個彈匣）。",
      L"Kills have a 10% chance to drop an ammo box worth half a magazine." },
    { 3, "perk_7",
      L"特长: 倒地保特长", L"特長: 倒地保特長", L"Perk: Tombstone Save",
      L"倒地不会丢失已有特长；流血耗尽重生时保留全部枪械与特长（消耗此特长）。",
      L"倒地不會遺失已有特長；流血耗盡重生時保留全部槍械與特長（消耗此特長）。",
      L"Going down costs no perks. On bleed-out respawn, keeps your guns and perks (consumed)." },

    // ---- 6 CandyStat (bve.uuy) ----
    { 4, "candy_firerate",
      L"糖果: 射速强化", L"糖果: 射速強化", L"Candy: Fire Rate",
      L"自动售货机永久糖果：提升武器射速（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升武器射速（bve.CandyStat）。",
      L"Permanent vending candy boost: Fire Rate." },
    { 4, "candy_walk",
      L"糖果: 步行速度", L"糖果: 步行速度", L"Candy: Walk Speed",
      L"自动售货机永久糖果：提升步行移动速度（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升步行移動速度（bve.CandyStat）。",
      L"Permanent vending candy boost: Walk Speed." },
    { 4, "candy_sprint",
      L"糖果: 冲刺速度", L"糖果: 衝刺速度", L"Candy: Sprint Speed",
      L"自动售货机永久糖果：提升冲刺移动速度（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升衝刺移動速度（bve.CandyStat）。",
      L"Permanent vending candy boost: Sprint Speed." },
    { 4, "candy_health",
      L"糖果: 生命上限", L"糖果: 生命上限", L"Candy: Max Health",
      L"自动售货机永久糖果：提升最大生命值（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升最大生命值（bve.CandyStat）。",
      L"Permanent vending candy boost: Max Health." },
    { 4, "candy_reserve",
      L"糖果: 备弹上限", L"糖果: 備彈上限", L"Candy: Reserve Ammo",
      L"自动售货机永久糖果：提升备弹上限（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升備彈上限（bve.CandyStat）。",
      L"Permanent vending candy boost: Reserve Ammo." },
    { 4, "candy_reload",
      L"糖果: 换弹速度", L"糖果: 換彈速度", L"Candy: Reload Speed",
      L"自动售货机永久糖果：提升换弹速度（bve.CandyStat）。",
      L"自動販賣機永久糖果：提升換彈速度（bve.CandyStat）。",
      L"Permanent vending candy boost: Reload Speed." },

    // ---- 6 BoostStat (bve.uvc) ----
    { 5, "boost_damage",
      L"永久加成: 伤害", L"永久加成: 傷害", L"Boost: Damage",
      L"永久属性增益：提升全部武器伤害（bve.BoostStat）。",
      L"永久屬性增益：提升全部武器傷害（bve.BoostStat）。",
      L"Permanent stat boost: Damage." },
    { 5, "boost_firerate",
      L"永久加成: 射速", L"永久加成: 射速", L"Boost: Fire Rate",
      L"永久属性增益：提升武器射速（bve.BoostStat）。",
      L"永久屬性增益：提升武器射速（bve.BoostStat）。",
      L"Permanent stat boost: Fire Rate." },
    { 5, "boost_reload",
      L"永久加成: 换弹", L"永久加成: 換彈", L"Boost: Reload Speed",
      L"永久属性增益：提升换弹速度（bve.BoostStat）。",
      L"永久屬性增益：提升換彈速度（bve.BoostStat）。",
      L"Permanent stat boost: Reload Speed." },
    { 5, "boost_move",
      L"永久加成: 移速", L"永久加成: 移速", L"Boost: Move Speed",
      L"永久属性增益：提升角色移动速度（bve.BoostStat）。",
      L"永久屬性增益：提升角色移動速度（bve.BoostStat）。",
      L"Permanent stat boost: Move Speed." },
    { 5, "boost_maxhp",
      L"永久加成: 生命上限", L"永久加成: 生命上限", L"Boost: Max Health",
      L"永久属性增益：提升最大生命值（bve.BoostStat）。",
      L"永久屬性增益：提升最大生命值（bve.BoostStat）。",
      L"Permanent stat boost: Max Health." },
    { 5, "boost_headshot",
      L"永久加成: 爆头伤害", L"永久加成: 爆頭傷害", L"Boost: Headshot Damage",
      L"永久属性增益：提升爆头伤害（bve.BoostStat）。",
      L"永久屬性增益：提升爆頭傷害（bve.BoostStat）。",
      L"Permanent stat boost: Headshot Damage." },

    // ---- 8 Optics (xs.bkhd) ----
    { 6, "reflex",
      L"[瞄具] 反射红点 (RFX)", L"[瞄具] 反射紅點 (RFX)", L"[Optic] Reflex (RFX)",
      L"为当前武器直接装配反射红点瞄具。",
      L"為當前武器直接裝配反射紅點瞄具。",
      L"Equip Reflex optic onto your current weapon." },
    { 6, "microdot",
      L"[瞄具] 微型红点 (T1)", L"[瞄具] 微型紅點 (T1)", L"[Optic] Micro Dot (T1)",
      L"为当前武器直接装配 T1 微型红点瞄具。",
      L"為當前武器直接裝配 T1 微型紅點瞄具。",
      L"Equip Micro Dot (T1) optic onto your current weapon." },
    { 6, "holo",
      L"[瞄具] 全息瞄具 (HOL)", L"[瞄具] 全息瞄具 (HOL)", L"[Optic] Holo (HOL)",
      L"为当前武器直接装配全息瞄具。",
      L"為當前武器直接裝配全息瞄具。",
      L"Equip Holo optic onto your current weapon." },
    { 6, "thermal",
      L"[瞄具] 热成像瞄具 (THR)", L"[瞄具] 熱成像瞄具 (THR)", L"[Optic] Thermal (THR)",
      L"为当前武器直接装配热成像瞄具。",
      L"為當前武器直接裝配熱成像瞄具。",
      L"Equip Thermal optic onto your current weapon." },
    { 6, "prism",
      L"[瞄具] 棱镜 1.5x", L"[瞄具] 稜鏡 1.5x", L"[Optic] Prism 1.5x",
      L"为当前武器直接装配 1.5 倍棱镜瞄具。",
      L"為當前武器直接裝配 1.5 倍稜鏡瞄具。",
      L"Equip Prism 1.5x optic onto your current weapon." },
    { 6, "acog",
      L"[瞄具] 战术 2.5x", L"[瞄具] 戰術 2.5x", L"[Optic] Combat 2.5x",
      L"为当前武器直接装配 2.5 倍战术瞄具。",
      L"為當前武器直接裝配 2.5 倍戰術瞄具。",
      L"Equip Combat 2.5x optic onto your current weapon." },
    { 6, "variable",
      L"[瞄具] 变倍 1.5-6x", L"[瞄具] 變倍 1.5-6x", L"[Optic] Variable 1.5-6x",
      L"为当前武器直接装配 1.5-6 倍可调变倍镜。",
      L"為當前武器直接裝配 1.5-6 倍可調變倍鏡。",
      L"Equip Variable 1.5-6x optic onto your current weapon." },
    { 6, "marksman",
      L"[瞄具] 精准射手 4x", L"[瞄具] 精準射手 4x", L"[Optic] Marksman 4x",
      L"为当前武器直接装配 4 倍精准射手瞄具。",
      L"為當前武器直接裝配 4 倍精準射手瞄具。",
      L"Equip Marksman 4x optic onto your current weapon." },
};

static inline void ReplaceAllW(std::wstring& s, const wchar_t* from, const wchar_t* to) {
    size_t flen = wcslen(from), tlen = wcslen(to);
    if (flen == 0) return;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, flen, to);
        pos += tlen;
    }
}

// Fallback phrase translator for any newly added future cards not yet in kCardLocTable
static inline std::wstring FallbackTranslateCardDesc(const std::wstring& raw, int lang) {
    if (lang == 2) return raw; // English: keep original
    std::wstring s = raw;
    if (lang == 0) {
        ReplaceAllW(s, L"Magazine Size", L"弹匣容量");
        ReplaceAllW(s, L"Reload Speed", L"换弹速度");
        ReplaceAllW(s, L"Reserve Size", L"备弹上限");
        ReplaceAllW(s, L"Reserve Ammo", L"备弹上限");
        ReplaceAllW(s, L"Headshot Damage", L"爆头伤害");
        ReplaceAllW(s, L"Element Proc Chance", L"元素触发概率");
        ReplaceAllW(s, L"Element Damage", L"元素伤害");
        ReplaceAllW(s, L"Collateral Damage", L"穿透连带伤害");
        ReplaceAllW(s, L"Attack Speed", L"攻击速度");
        ReplaceAllW(s, L"Attack Damage", L"攻击伤害");
        ReplaceAllW(s, L"Ability Damage", L"技能伤害");
        ReplaceAllW(s, L"Ability Size", L"技能范围");
        ReplaceAllW(s, L"Ability Cooldown", L"技能冷却");
        ReplaceAllW(s, L"Fire Rate", L"射速");
        ReplaceAllW(s, L"Walk Speed", L"步速");
        ReplaceAllW(s, L"Sprint Speed", L"冲刺速度");
        ReplaceAllW(s, L"Move Speed", L"移动速度");
        ReplaceAllW(s, L"Max Health", L"最大生命值");
        ReplaceAllW(s, L"Gun Damage", L"枪械伤害");
        ReplaceAllW(s, L"Damage", L"伤害");
        ReplaceAllW(s, L"Pierce", L"穿透");
        ReplaceAllW(s, L"per Stack", L"每层");
        ReplaceAllW(s, L"per Kill", L"每次击杀");
        ReplaceAllW(s, L"Max ", L"上限 ");
    } else {
        ReplaceAllW(s, L"Magazine Size", L"彈匣容量");
        ReplaceAllW(s, L"Reload Speed", L"換彈速度");
        ReplaceAllW(s, L"Reserve Size", L"備彈上限");
        ReplaceAllW(s, L"Reserve Ammo", L"備彈上限");
        ReplaceAllW(s, L"Headshot Damage", L"爆頭傷害");
        ReplaceAllW(s, L"Element Proc Chance", L"元素觸發機率");
        ReplaceAllW(s, L"Element Damage", L"元素傷害");
        ReplaceAllW(s, L"Collateral Damage", L"穿透連帶傷害");
        ReplaceAllW(s, L"Attack Speed", L"攻擊速度");
        ReplaceAllW(s, L"Attack Damage", L"攻擊傷害");
        ReplaceAllW(s, L"Ability Damage", L"技能傷害");
        ReplaceAllW(s, L"Ability Size", L"技能範圍");
        ReplaceAllW(s, L"Ability Cooldown", L"技能冷卻");
        ReplaceAllW(s, L"Fire Rate", L"射速");
        ReplaceAllW(s, L"Walk Speed", L"步速");
        ReplaceAllW(s, L"Sprint Speed", L"衝刺速度");
        ReplaceAllW(s, L"Move Speed", L"移動速度");
        ReplaceAllW(s, L"Max Health", L"最大生命值");
        ReplaceAllW(s, L"Gun Damage", L"槍械傷害");
        ReplaceAllW(s, L"Damage", L"傷害");
        ReplaceAllW(s, L"Pierce", L"穿透");
        ReplaceAllW(s, L"per Stack", L"每層");
        ReplaceAllW(s, L"per Kill", L"每次擊殺");
        ReplaceAllW(s, L"Max ", L"上限 ");
    }
    return s;
}

static inline const CardLocEntry* FindCardLoc(int kind, const std::string& id) {
    for (const auto& e : kCardLocTable) {
        if (e.kind == kind && strcmp(e.id, id.c_str()) == 0) return &e;
    }
    return nullptr;
}

static inline std::wstring LocCardTitle(int kind, const std::string& id, const std::wstring& fallbackW, int lang) {
    if (const CardLocEntry* e = FindCardLoc(kind, id)) {
        return (lang == 1) ? e->titleTC : ((lang == 2) ? e->titleEN : e->titleSC);
    }
    return fallbackW;
}

static inline std::wstring LocCardDesc(int kind, const std::string& id, const std::wstring& fallbackW, int lang) {
    if (const CardLocEntry* e = FindCardLoc(kind, id)) {
        return (lang == 1) ? e->descTC : ((lang == 2) ? e->descEN : e->descSC);
    }
    return FallbackTranslateCardDesc(fallbackW, lang);
}
