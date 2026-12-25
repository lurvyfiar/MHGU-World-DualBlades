# MHGU 1.4.0 双刀（w11）与通用战斗 Hook 偏移实证表

> 基址说明：MHGURecomp / `ref/main_image.bin` 静态虚拟地址基址为 `MHGU_MAIN_BASE = 0x00200000`。  
> 换算公式：`VA = 0x00200000 + MainTextOffset`；运行时地址：`main_text + MainTextOffset`。

## 一、已二进制反汇编实证的双刀 M2 核心函数地址

| 符号 / 用途 | `MainTextOffset` | 静态 VA (`base 0x200000`) | 前两条指令码 (`op0` / `op1`) | 签名与用途 |
| :--- | :--- | :--- | :--- | :--- |
| `getHunterArtSlotCount` | `0x002778AC` | `0x004778AC` | `0xE3510005` / `0x83A00000` | `u32 (void *mgr, u32 style_id)` 查询全局表 `0x01828430` (`{2,3,1,1,3,1}`)，全游戏 8 处道具箱/HUD/任务统一调用 |
| `getStickWorldYaw` | `0x0027F5D0` | `0x0047F5D0` | `0xE92D4010` / `0xE1A04000` | `u32 (void *pl)` 返回结合相机朝向的左摇杆世界角 `0..65535` |
| `playerDispatch` | `0x00282DA8` | `0x00482DA8` | `0xE3A01C25` / `0xE1A02000` | `u32 (void *pl)` 玩家每逻辑帧主调度入口（与 `0-mhgu-sdk` 同款链式 Hook） |
| `setAction` (仅台阶跌落) | `0x002831E0` | `0x004831E0` | `0xE92D4800` / `0xE3A0CC25` | 底层低阶切换，不重置接触/历史/联机状态，常规切招请改用 `0x004AB670` |
| `changeAction` | `0x002AB670` | `0x004AB670` | `0xE92D47F0` / `0xE24DD018` | `u32 (void *pl, u32 grp, u32 act, u32 flags)` GU 标准切招入口（与 `mhgu-sdk` 一致） |
| `isWeaponDrawn` (`vt[0x178]`) | `0x002A2444` | `0x004A2444` | `0xE3021749` / `0xE7F01001` | 读取 `*(u8*)(pl + 0x2749) & 1`（持刀/拔刀状态位，非鬼人化位） |
| `setWeaponDrawn` (`vt[0x46C]`) | `0x002A2560` | `0x004A2560` | `0xE302274A` / `0xE7F0C002` | `void (void *pl, u32 on)` 切换拔/收刀状态位 |
| `w11_isDemonMode` (`vt[0x4C4]`) | `0x011C1624` | `0x013C1624` | — | 读取 `*(u8*)(pl + 0x3370) & 1`（真正鬼人化位） |
| `w11_isArchdemon` (`vt[0x4C8]`) | `0x011C1664` | `0x013C1664` | — | 读取 `*(u8*)(pl + 0x3370) & 2`（真正鬼人强化位） |
| `w11_enterDemon` (`vt[0x734]`) | `0x011C16A4` | `0x013C16A4` | 运行时虚表 | `void (void *pl, u32 mode)` 双刀进入鬼人化 (`mode=1`) / 强化 (`mode=2`) |
| `w11_exitDemon` (`vt[0x738]`) | `0x011C1774` | `0x013C1774` | 运行时虚表 | `void (void *pl, u32 mode)` 双刀平滑退出鬼人化 (`mode=1`) / 强化 (`mode=2`) |
| `setArchdemonBits` | `0x002A25A8` | `0x004A25A8` | `0xE302274A` / `0xE7F0C002` | 设置 `pl + 0x2749` bits 1..2 |
| `clrArchdemonBits` | `0x002A25F0` | `0x004A25F0` | `0xE302274A` / `0xE1E01001` | 清除 `pl + 0x2749` bits 1..2 |
| `addStamina` | `0x002A5CE4` | `0x004A5CE4` | `0xE92D4830` / `0xED2D8B06` | `void (void *pl, float delta)`（硬浮点 `s0` 传参，softfp 插件勿直接调） |
| `setEvadeInvincible` | `0x002A6844` | `0x004A6844` | `0xE92D48F0` / `0xE1A04000` | `void (void *pl, u32 evade_type)` 设置回避/滑步无敌帧 |
| `execCmdTable` | `0x002E9D54` | `0x004E9D54` | `0xE92D4FF0` / `0xE28DB01C` | `void (void *pl)` 玩家每帧派生/命令表主入口（链式 Hook） |
| `getWeaponRMask` | `0x0065F93C` | `0x0085F93C` | `0xE59F001C` / `0xE304146E` | `u32 (void)` 返回原生 `R` 键掩码（默认 `0x0040`，肩键互换 `0x0800`） |
| `hitCheck` | `0x002EE508` | `0x004EE508` | `0xE92D4FF0` / `0xE28DB01C` | 受击判定总入口 |
| `w11_updateDemon` | `0x011C11D0` | `0x013C11D0` | `0xE92D4830` / `0xE1A04000` | `void (void *pl)` 双刀每帧鬼人耐力扣除与鬼人槽衰减更新 |
| `w11_demonDash` (`vt[0x790]`) | `0x011C17DC` | `0x013C17DC` | `0xE92D41F0` / `0xED2D8B08` | `void (void *pl, u32 dir, u32 mode)` 鬼人滑步运动学初速/加速度积分 |
| `w11_vtable[0x738]` | 运行时虚表 | — | — | `void (void *pl, u32 reason)` 双刀平滑退出鬼人化 |
| `sPlayerMgr` | `0x01885B58` | `0x01A85B58` | 全局指针 | 玩家管理器（`+0x1C + slot*4` 为 `uPlayer*`） |
| `sPadSingleton` | `0x0188C670` | `0x01A8C670` | 全局指针 | 原生手柄状态（`+0x6BF4` held, `+0x6BFC` trig） |
| `LocalSlotMgr` | `0x0188CA48` | `0x01A8CA48` | 全局指针 | 本地玩家槽位（`+0x30` 为 slot 0..3） |

## 二、已实证锁定的 `uPlayer` 双刀（w11）字段偏移

| 字段 | 偏移 | 类型 | 说明（实证来源） |
| :--- | :--- | :--- | :--- |
| `act_phase` | `+0x0005` | `uint8_t` | 动作阶段（`0→1` 为 `w11_demonDash` 初始化写入速度/加速度帧） |
| `model_yaw` | `+0x0FEC` | `uint16_t` | 角色模型当前实际朝向角（`0..65535`，转向时须与 `+0x14A0` 同步写入） |
| `dash_vel/acc` | `+0x1010/18/20/28` | `float[4]` | 世界坐标速度 `[vx,vy,vz]` 与加速度 `[ax,ay,az]`（`w11_demonDash` 初始化帧同步乘 `1.5f` 即精确 1.5 倍距离且不穿墙） |
| `equip_info_ptr` | `+0x13C4` | `void*` | `+0x04D4` 武器类型（`11`=双刀）；`+0x04D9` 狩猎风格（`0..5`） |
| `weapon_flags` | `+0x13CC` | `uint32_t` | `& 1` 任务/武器初始化有效位（`0x0047BCD0`） |
| `hp` | `+0x13D6` | `int16_t` | 当前体力值 |
| `stamina` | `+0x13E0` | `float` | 当前耐力（上限 `150.0f`，实证自 `0x004A5CE4` / `0x013C1244`） |
| `pad_held/trig` | `+0x13F4` / `+0x13F8` | `uint16_t` | 经过 `0x005A5ED0` 菜单屏蔽后的原生战斗按键（`Y=0x10, X=0x20, R=0x40, B=0x80, A=0x100, ZR=0x800`） |
| `stick_mag` | `+0x1410` | `uint16_t` | 左摇杆推力幅度（有效推杆阈值 `>= 0x32`，实证自 `0x0047FD94`） |
| `weapon_cmd_bank` | `+0x1424` | `uint32_t[4]` | 解析后武器指令位图（bit 11 = `X+A` 组合指令） |
| `item_sel_a / b` | `+0x1434` / `+0x2770` | `uint8_t` | 原生道具栏门禁（`+0x1434 & 0x40` 或 `+0x2770 & 0x01` 为真时屏蔽战斗拦截） |
| `combo_state` | `+0x1444` | `uint32_t` | 组合键宽容窗口状态（bit 0 = `COMBO_PENDING`，`0x400` = 肩键组合） |
| `target_yaw` | `+0x14A0` | `uint32_t` | 目标转向角（`0..65535` = `360°`，须与 `+0x0FEC` 配合） |
| `action_forced` | `+0x2515` | `uint8_t` | bit 2 (`0x04`) = 强制动作门禁（如受击/骑乘/特殊脚本期间） |
| `cmd_tbl_id` | `+0x24AC` | `uint32_t` | 当前生效命令表 ID（`0x07D0` = `plcmd_w11_guild` Group 0 自由站立/移动） |
| `cmd_latch` | `+0x24B0` | `uint8_t[0x30]` | `execCmdTable` 预输入锁存数组（`0x004E9D40` 清零 `0x30` 字节） |
| `airborne` | `+0x2505` | `uint8_t` | 滞空状态字节 |
| `action_group` | `+0x2506` | `uint16_t` | `0x01`=通用，`0x10`=武器攻击，`0x40`=受击/异常 |
| `action_id` | `+0x250A` | `uint16_t` | 当前动作编号（双刀 `0x00..0x5E` 见 `0x013BB124` 跳转表） |
| `action_flags` | `+0x2510` | `uint32_t` | 动作状态标志位 |
| `weapon_drawn` | `+0x2749` | `uint8_t` | bit0=持刀/拔刀状态位（`vt[0x178]`），bit1=鬼人光效/HUD 联动标志 |
| `demon_gauge` | `+0x2780` | `int32_t` | 鬼人槽当前值（`0..100`，实证自 `0x013C128C`） |
| `invincible_timer` | `+0x2B40` | `float` | 30fps 回避无敌帧倒计时 |
| `w11_arch_decay_timer` | `+0x3350` | `float` | 鬼人强化衰减计时器（每 `120.0f` 调 `vt[0x474](pl,0,6)` 扣 2 点，炼金扣 1 点） |
| `w11_demon_flags` | `+0x3370` | `uint8_t` | bit0=鬼人化（`vt[0x4C4]`），bit1=鬼人强化（`vt[0x4C8]`） |

## 三、原版双刀（w11）动作分发表关键索引（实证自 `0x013BB124` 与 `w11_m0.arc`）

| `(grp, act)` | 对应处理函数 | 实证特征 |
| :--- | :--- | :--- |
| `(0x01, 0x40..0x42)` | `vt[0x790]` (`0x013C17DC`) | 鬼人滑步（前 `0x40` / 左 `0x41` / 右 `0x42`，无敌帧 type 4） |
| `(0x01, 0x06/0x0D/0x0E)` | `0x004CD284` / `0x004CCD10` | 常态翻滚（前 `0x06` / 左 `0x0D` / 右 `0x0E`） |
| `(0x10, 0x0D/0x0E/0x44)` | `0x013BC390` | 进入鬼人化（第 20 帧调 `vt[0x734](1)`，无 `addStamina`） |
| `(0x10, 0x0F)` | `0x013BC4E0` | 退出鬼人化（第 6 帧调 `vt[0x738](1)`，无 `addStamina`） |
| `(0x10, 0x3B/0x3C)` | `0x013BDB64` (`0x013BDDE0`) | 鬼人/鬼人强化突进连斩（小陀螺，动画 `0x1401`，0 鬼人槽消耗；`0x3B` 起手 / `0x3C` 连段） |
| `(0x10, 0x15)` | `0x013BB44C` (`0x13F6`) | 翻滚/滑步后上挑斩（`flags=0x1000`） |
| `(0x10, 0x10/0x11)` | `0x013BBF04` | 鬼人左/右回旋斩 |
| `(0x10, 0x12)` → `0x13` | `0x013BC5F4` | 鬼人乱舞（`0x12` 自动衔接 `0x13`） |
| `(0x10, 0x16/0x17)` | `0x013BC88C` / `0x013BC9B8` | 鬼人反手斩 (`0x16`) → 鬼人二连/六连斩 (`0x17`) |
| `(0x10, 0x18..0x1A/0x1C..0x1D)` | `0x013BBB84` 等 | 鬼人强化 X 连段 (`0x18..0x1A`) 与 A 连段 (`0x1C..0x1D`) |
| `(0x10, 0x1B)` | `0x013BECE8` | 鬼人强化连斩（原版 X+A，调 `vt[0x474](0,2)` 扣 20 鬼人槽） |
| `(0x10, 0x4D..0x50)` | `0x013BE61C` | 持续扣耐力的鬼人疾跑/冲刺（非回避滑步） |
