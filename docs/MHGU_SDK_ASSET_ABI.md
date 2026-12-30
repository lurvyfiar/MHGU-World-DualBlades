# `0-mhgu-sdk` 资产挂载与自定义动作播放 C ABI 实证文档

> 逆向样本：
> - `d:\Games\V0.20.0\mods\0-mhgu-sdk\romfs\nativeNX\plugins\mhgu-sdk.nro`（NRO0，`.text = 0x0..0x1b3000`，`.rodata = 0x1b3000..0x1c6000`，`.data = 0x1c6000..0x1d5000`）
> - `d:\Games\V0.20.0\mods\1-frontier-weapons\romfs\nativeNX\plugins\dual_blades_extreme.nro`（NRO0，`.text = 0x0..0x22000`，`.rodata = 0x22000..0x30000`，`.data = 0x30000..0x32000`）
>
> 目标游戏：MHGU 1.4.0（ARM32 EABI，`-mfloat-abi=softfp`，所有引擎偏移均相对 `main_text`）。

---

## 1. 关键实证勘误（必读）

**`mhgu::ResourceArchiveV1` 的 32 位魔数是 `ARV1`（`0x31565241`），不是 `RAV1`！**

- `mhgu-sdk.nro` 服务发布点 `@0x1a2ff0..0x1a3008`：
  ```asm
  001a2ff0: ldr  r0, [pc, #-0x404]      ; pc-rel -> 0x1b654d "mhgu::ResourceArchiveV1"
  001a2ff4: movw r2, #0x5241            ; 'A','R'
  001a2ff8: ldr  r3, [pc, #-0x408]      ; pc-rel -> 0x1d47f4 (struct MhguResourceArchiveV1)
  001a2ffc: movt r2, #0x3156            ; 'V','1' -> r2 = 0x31565241 ("ARV1")
  001a3008: bl   0x1b5a0                ; sdk_publish_service(name, ..., magic, table)
  ```
- `dual_blades_extreme.nro` 服务查询点 `@0x1a970..0x1a984`：
  ```asm
  0001a970: ldr  r0, [pc, #0x30]        ; pc-rel -> 0x22874 "mhgu::ResourceArchiveV1"
  0001a974: movw r2, #0x5241
  0001a978: mov  r1, #0x18              ; sizeof("mhgu::ResourceArchiveV1") = 24
  0001a980: movt r2, #0x3156            ; r2 = 0x31565241 ("ARV1")
  0001a984: bl   0x194f4                ; sdk_find_service
  ```
若在 C 代码中传入 `"RAV1"`（`0x31564152`），`sdk_find_service` 的魔数校验将直接失败并返回 `NULL`。

---

## 2. 三个核心服务总览（经 `mhgu-sdk.nro` `.data` 表边界实证）

通过扫描 `mhgu-sdk.nro` 全部 `bl 0x1b5a0` 服务发布调用并按 `r3` 结构体地址排序，证实三个服务均为 **单函数指针结构体（`sizeof == 4`）**，其紧邻后继地址即属于其他独立服务：

| 服务名 | 32 位 Magic (LE) | `mhgu-sdk.nro` 发布地址 | 服务表地址 & 紧邻后继服务 | 大小 | 函数指针签名 |
| :--- | :--- | :--- | :--- | ---: | :--- |
| `"mhgu::ResourceArchiveV1"` | `0x31565241` (`"ARV1"`) | `0x1a3008` | `0x1d47f4`（`+0x04` 为 `NativeCommandFilterV1`） | 4 B | `uint32_t (*register_archive)(const MhguResourceArchiveDescV1 *desc)` |
| `"mhgu::StylePreloadV1"` | `0x314C5053` (`"SPL1"`) | `0x1a31d0` | `0x1cab44`（`+0x04` 为 `.rodata` panic 字符串） | 4 B | `uint32_t (*bind_preload)(uint32_t style_id, MhguStylePreloadFn fn)` |
| `"mhgu::StylePlaybackV1"` | `0x31425053` (`"SPB1"`) | `0x1a321c`（注：`r5="STA1"` + `0xFC00` = `"SPB1"`） | `0x1cb400`（`+0x04` 为 `StyleRemoteSheatheV1` `SRS1`） | 4 B | `uint32_t (*bind_playback)(uint32_t style_id, const MhguStylePlaybackDescV1 *desc)` |

---

## 3. 各服务 C ABI 逐字段与汇编实证

### 3.1 `mhgu::ResourceArchiveV1`（`ARV1`，`0x31565241`）

- **服务实现**：`mhgu-sdk.nro @0x1575d8`
- **底层钩子**（`0x1a3014..0x1a3058`）：
  - `main_text + 0x00B39F58` → `0x18b938`（资源加载器挂载钩子）
  - `main_text + 0x00BCAD18` → `0x18be10`（资源路径拦截器，命中命名空间段后自动加载对应 `.arc`）
- **描述符结构体 `MhguResourceArchiveDescV1`（24 字节，`0x18`）**：
  对照 `dual_blades_extreme.nro @0x754c..0x7564` → `0x18d38..0x18d58` 与 `mhgu-sdk.nro @0x1575e4..0x157778`：
  ```c
  typedef struct MhguResourceArchiveDescV1 {
      const char *namespace_prefix;     /* +0x00: 单段目录名（严禁包含 '\\'），如 "world_db" */
      uint32_t    namespace_prefix_len; /* +0x04: 含 NUL 字节长度（sizeof("world_db") == 9，必须 >= 2） */
      const char *primary_arc;          /* +0x08: 主 ARC 路径（不含 .arc 后缀、用反斜杠），如 "arc\\forge\\world_db_mot" */
      uint32_t    primary_arc_len;      /* +0x0C: 含 NUL 字节长度 */
      const char *fallback_arc;         /* +0x10: 可选第二/公共 ARC 路径（可为 NULL；非空时不得与 primary_arc 相同） */
      uint32_t    fallback_arc_len;     /* +0x14: 含 NUL 字节长度（fallback_arc == NULL 时填 0） */
  } MhguResourceArchiveDescV1;
  ```
- **行为与约束实证**：
  1. `0x1575ec..0x15765c`：`len - 1` 必须 `> 0`，且 `namespace_prefix[0 .. len-2]` 中 **不得包含 `'\\'`**（`0x5c`）。
  2. `0x157660..0x15769c`：`primary_arc[0]` 必须非 0；若 `fallback_arc != NULL`，则 `fallback_arc[0]` 非 0 且不得与 `primary_arc` 字节相等。
  3. `0x1576a0`：校验 `bl 0x1e240`（**必须在游戏主线程调用**）。
  4. `0x157758..0x157768`：**SDK 仅保存三个字符串指针，不深拷贝字符串内容**，因此调用方传入的所有字符串 **必须是 `static const` 永久生命周期**！
  5. **幂等性**（`0x1576c4..0x1577e0`）：若相同 `namespace_prefix` 已注册且 `primary_arc`/`fallback_arc` 完全一致则返回 `1`（成功），若映射冲突则返回 `0`（失败）。
  6. **运行时路径匹配机制**（`0x18bed0..0x18c138`）：当游戏通过 `sResourceMgr` 请求资源（如 `"player\\mot\\world_db\\0"`）时，SDK 按 `'\\'` 逆向切分路径的每一段目录名（`"world_db"` → `"mot"` → `"player"`），与注册表 `0x1d582c` 中的 `namespace_prefix`（比较长度 `namespace_prefix_len - 1`）做精确 `memcmp`；命中后自动先尝试挂载 `fallback_arc`（若有）再挂载 `primary_arc`（`"arc\\forge\\world_db_mot"`，即 `romfs/nativeNX/arc/forge/world_db_mot.arc`）。

---

### 3.2 `mhgu::StylePreloadV1`（`SPL1`，`0x314C5053`）

- **服务实现**：`mhgu-sdk.nro @0x10f08c`
- **底层钩子**（`0x1a31dc..0x1a31fc`）：`main_text + 0x0029B7D4` → `0x151f54`（玩家进入任务/加载武器阶段触发）
- **函数签名**：
  ```c
  typedef void (*MhguStylePreloadFn)(void *uplayer);

  typedef struct MhguStylePreloadV1 {
      uint32_t (*bind)(uint32_t style_id, MhguStylePreloadFn fn); /* +0x00 */
  } MhguStylePreloadV1;
  ```
- **实证依据**：
  - `mhgu-sdk.nro @0x10f08c..0x10f0d4`：遍历已注册风格链表（`0x1d539c`），查找 `node->desc->id == style_id`，以原子发布存储（`stl`）将 `fn` 写入 `node + 0xA4`，找到返回 `1`，未注册该 `style_id` 返回 `0`。
  - `mhgu-sdk.nro @0x152230..0x1522a4`：玩家加载时通过 `0x110050(player)` 取得当前风格节点，原子加载 `[node + 0xA4]` 到 `r4`，若非空则直接执行：
    ```asm
    001522a0: mov r0, r8     ; r0 = uPlayer *player
    001522a4: blx r4         ; fn(player)
    ```
  - `dual_blades_extreme.nro @0x16a08` 将 `fn = 0x7ab4` 传给 `SPL1->bind(style_id, fn)`；在 `0x7ab4` 内部，回调调用 `0x17820` 预加载 `player\mot\frontier_db\0`、`\2`、`\4`（见第 4 节引擎 LMT 加载流程）。
- **调用顺序约束**：必须在 `StyleRegistryV4::reg()` 注册完 `style_id` **之后** 调用 `SPL1->bind(style_id, fn)`。

---

### 3.3 `mhgu::StylePlaybackV1`（`SPB1`，`0x31425053`）

- **服务实现**：`mhgu-sdk.nro @0x1526e4`
- **关联钩子**（`0x1a3150..0x1a31b4`）：
  - `main_text + 0x00282DA8`（`playerDispatch`）→ `0x157840`（帧驱动，调用 `desc->on_frame`）
  - `main_text + 0x002B8178` → `0x15395c`（武器动作分派，命中 `StyleRegistryV4` 的 `action_mask` 位图后调用 `desc->on_action`）
  - `main_text + 0x002AB670`（`changeAction`）→ `0x152d7c`
- **描述符结构体 `MhguStylePlaybackDescV1`（12 字节，`0x0C`）**：
  对照 `mhgu-sdk.nro @0x1526e4..0x152778`、`@0x153a3c`、`@0x157ebc`、`@0x182ae8` 与 `dual_blades_extreme.nro @0x3171c`：
  ```c
  typedef struct MhguStylePlaybackPeerV1 {
      uint8_t (*query_state)(void *uplayer);                 /* +0x00 (DBE @0x10270) */
      void    (*apply_state)(void *uplayer, uint8_t state);  /* +0x04 (DBE @0x0f9f4) */
  } MhguStylePlaybackPeerV1;

  typedef struct MhguStylePlaybackDescV1 {
      void (*on_action)(void *uplayer, uint8_t action_id);   /* +0x00 (DBE @0x0f87c): 动作执行回调 */
      void (*on_frame)(void *uplayer);                       /* +0x04 (DBE @0x10454): 可选，每逻辑帧回调 */
      const MhguStylePlaybackPeerV1 *peer_sync;              /* +0x08 (DBE @0x31714): 可选，联机状态同步（可为 NULL） */
  } MhguStylePlaybackDescV1;

  typedef struct MhguStylePlaybackV1 {
      uint32_t (*bind)(uint32_t style_id, const MhguStylePlaybackDescV1 *desc); /* +0x00 */
  } MhguStylePlaybackV1;
  ```
- **实证细节**：
  1. `0x152720..0x152754`：若 `desc->peer_sync != NULL` 且为独立风格（`node->kind == 2`），SDK 校验武器号掩码 `0x0B03`（支持武器 `0,1,8,9,11`——双刀 `11` 位于 bit 11，在允许范围内）。若 `peer_sync == NULL` 则直接跳过该检查。
  2. `0x152754..0x152774`：将 `desc` 原子发布到 `node + 0x30`；若 `desc->on_frame != NULL`，将本风格节点登记到全局帧回调链表 `0x1d57c0`（在 `playerDispatch` 钩子 `0x157e80..0x157ed4` 中每帧调用 `desc->on_frame(player)`）。
  3. **动作位图门禁**（`0x1539b8..0x153a48`）：只有当 `action_group == 0x10`、动作号 `action_id` 位于自定义范围，且 **`StyleRegistryV4` 注册结构 `MhguStyleDesc + 0x1C` 处的 256-bit `action_mask` 对应位为 `1`** 时，SDK 才会调用 `desc->on_action(player, (uint8_t)action_id)`！
  4. **生命周期要求**：`desc`（及其 `peer_sync`）必须为 `static const` 永久生命周期。

---

## 4. 引擎级自定义 LMT 加载与挂载流程（实证自 `dual_blades_extreme.nro`）

`0-mhgu-sdk` 的 `ARV1` 只负责**透明拦截并挂载 `.arc` 容器**；实际把 `.lmt` 读入内存并绑定到 `uPlayer` 动作槽位的逻辑，是在插件的 `SPL1` 预加载回调与动作回调中直接调用 MHGU 1.4.0 原生引擎函数完成的（实证于 `dual_blades_extreme.nro @0x1712c..0x17260` 与 `@0x16e44..0x17128`）：

| 引擎符号 | `main_text` 偏移 | 实证位置（DBE） | 签名与用途 |
| :--- | :--- | :--- | :--- |
| `sResourceMgr`（全局指针） | `+0x02126A64` | `0x17178` | `void **sResourceMgr`；`vtable[0x30]` 为 `loadResource(mgr, dti, path, flags)` |
| `rMotionList_DTI`（全局对象） | `+0x02125210` | `0x1719c` | 传给 `loadResource` 的第 2 参数（LMT 资源类型描述符） |
| `rMotionList_hasSlot` | `+0x00B49E54` | `0x1a5e8` | `uint32_t (*)(void *lmt_res, uint32_t slot_id)`，返回非 0 表示该槽位有效 |
| `rResource_release` | `+0x00887660` | `0x171c8` | `void (*)(void *res)`，加载校验失败或重复竞争时释放引用 |
| `uPlayer_setMotionList` | `+0x00957400` | `0x170f0` | `void (*)(void *uplayer, void *lmt_res, uint32_t bank_idx)`，绑定 LMT 到指定 bank |
| `uPlayer::lmt_banks[16]` | `uPlayer + 0x0F04` | `0x16f14..0x16f88` | 16 个 `void*` 槽位；自定义安全区间为 **bank `8..15`**（`+0x0F24..+0x0F40`） |

### 安全加载与播放四步法（与极之型完全一致）

1. **启动注册期**（`StyleStartupV4` 回调 / 游戏主线程）：
   - 先调用 `StyleRegistryV4::reg(...)` 注册 `WORLD_DB_STYLE_ID (101)`；
   - 再调用 `ARV1->register_archive(&k_wdb_arc_desc)` 注册 `"world_db"` → `"arc\\forge\\world_db_mot"`；
   - 再调用 `SPL1->bind(101, on_world_db_preload)` 绑定预加载回调；
   - 按需调用 `SPB1->bind(101, &k_wdb_playback_desc)` 绑定自定义动作回调。
2. **预加载期**（`on_world_db_preload(uPlayer *pl)`）：
   - 取得 `mgr = *(void **)(main_text + 0x02126A64)`，调用 `lmt = vtable[0x30](mgr, main_text + 0x02125210, "player\\mot\\world_db\\0", 1)`；
   - 校验 `lmt != NULL`、`(*(uint8_t *)((uintptr_t)lmt + 0x50) & 1) != 0` 及 `rMotionList_hasSlot(lmt, 1) != 0`；
   - 原子缓存 `lmt` 指针供后续动作复用（失败时调用 `rResource_release(lmt)`）。
3. **挂载到玩家动作银行**（运行时首次播放前）：
   - 在确认本地猎人已装备 101 后扫描 `uPlayer + 0x0F24..0x0F40`（`bank = 8..15`）：若已存在 `lmt` 则复用该 `bank`；否则找首个为 `NULL` 的 `bank`，调用 `uPlayer_setMotionList(player, lmt, bank)`。
4. **合成 16 位引擎动作 ID**：
   - `motion_id = (bank << 8) | slot_id`（例如 `bank = 8, slot_id = 1` → `0x0801`，即 `WDB_MOT_DEMON_RUN_LOOP`）。
   - 注意：`slot_id` 统一保持在 `1..127`（`< 0x80`），兼容女性角色可选 `slot_id | 0x80` 探测逻辑且无符号扩展冲突。

---

## 5. 配套服务与依赖结论

加载 `arc/forge/world_db_mot.arc` 并在动作期间安全播放自定义 LMT 槽位所需的最小服务集合：

1. **必需**：
   - `mhgu::StyleRegistryV4`（`SRG4`）+ `mhgu::StyleStartupV4`（`SSI4`）：提供已注册的 `style_id` 节点与主线程初始化时机（`world_db_m1.c` 已接入）。
   - `mhgu::ResourceArchiveV1`（**`ARV1`**）：将路径段 `"world_db"` 映射到 `"arc\\forge\\world_db_mot"`。
   - `mhgu::StylePreloadV1`（`SPL1`）：在进图/切装时主线程预加载 `player\mot\world_db\0`（避免战斗首帧卡顿或异步缺资源）。
2. **按需**：
   - `mhgu::StylePlaybackV1`（`SPB1`）：当需要由 SDK 自动接管自定义 `action_id`（`group == 0x10`）动作播放或联机同步时绑定；若仅在既有原生动作中直接把 `uPlayer` 的自定义 LMT bank 切到 `(bank << 8) | slot`，也可仅靠 `ARV1 + SPL1 + uPlayer_setMotionList` 独立运行，无需强制注册 `SRL4`/`SWG1`/`SRS1` 等其他 Frontier 服务。

## 本地猎人的风格判断与卸载

下表偏移均相对本机对应的 NRO。原生装备字节 `+0x4D9` 只用来检测载体变化，已有 101 生效时它仍为 5 的记录。

| 接口 | 实证和用途 |
| --- | --- |
| `StyleRegistryV4`（SRG4） | `mhgu-sdk.nro` 的 `0x1CAB34 + 4` 指向 `0x1101B0`。查询会尝试当前装备记录，随后可回退到 `0x110094` 的按武器查询。极之形双剑在 `0x1A29C`、霸玉弓在 `0x137F0` 读取此入口。 |
| `HunterPartyV1`（HPT1） | SDK 在 `0x1A4B30` 发布表 `0x1D46CC`。偏移 `+4` 的 `0x10E904` 解析玩家为 12 字节句柄。偏移 `+0x20` 的 `0x10E3BC` 核对玩家、代次、类型、槽位后返回风格。极之形双剑在 `0x8284` 调用 `0x1AACC`，经 `0x1AB40` 和 `0x1ABEC` 使用这两个入口。 |
| 狩技槽 | SDK 在 `0x152978` 读取注册描述的 `+0x11`。101 已声明 3 槽，插件无需拦截原生风格查询。 |

SPL1 仅预热动作资源。游戏 `main_text + 0x957400` 支持传入空资源释放旧引用并标记受影响的动作层。退出时仅对仍属同一猎人、且资源指针仍匹配的自有 bank 执行卸载。

实机回归时打开 Forge 的风格与动作切换日志。装备 101 后从道具箱直接切到勇气，再用装备组合切换到其余原生风格，检查 `active=0`、原生槽位和招式。最后重新选择 101，确认三槽、鬼人化入口和动作映射恢复。若 SRG4 与 HPT1 都持续返回 101，需要保留日志进一步检查 SDK 的选择状态。
