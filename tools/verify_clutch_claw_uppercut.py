"""Test the linked ARM plugin with Unicorn and a local MHGU 1.4.0 text image.

Run from the project root after build.ps1 with unicorn and pyelftools installed.
The engine fixtures supply motion progression, collision results and quest time.
The melee calculation and attack-spawn wrapper run the actual game instructions.
"""
import math
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, 'build/arm-check')
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_MAX, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
                              UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                              UC_ARM_REG_S0, UC_ARM_REG_S1)

from retarget_mhw_w02_lmt import (LMT_ENTRY_PATH, LMT_TYPE_HASH, decode_mhgu_lmt67_slot,
                                read_arc_entry)


def verify_motions():
    arc = Path('release/MHGU_World_DualBlades/romfs/nativeNX/arc/forge/world_db_mot.arc')
    lmt = read_arc_entry(arc, LMT_ENTRY_PATH, LMT_TYPE_HASH)
    assert struct.unpack_from('<H', lmt, 6)[0] == 80
    for slot in (0, *range(73, 80)):
        assert struct.unpack_from('<I', lmt, 8 + 4 * slot)[0] == 0
    clips = [decode_mhgu_lmt67_slot(lmt, slot) for slot in range(1, 73)]
    assert all(len(clip.rot) == 19 and len(clip.pos) == 2 for clip in clips)
    assert [(c.slot, c.frame_count, c.loop_frame) for c in clips[-6:]] == [
        (67, 159, -1), (68, 167, 80), (69, 86, -1),
        (70, 129, -1), (71, 51, 0), (72, 61, -1)]


verify_motions()
elf = ELFFile(open('build/world_db_m1.elf', 'rb'))
symbols = {s.name: s for s in elf.get_section_by_name('.symtab').iter_symbols()}
u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
u.ctl_set_cpu_model(UC_CPU_ARM_MAX)
u.reg_write(UC_ARM_REG_C1_C0_2, 0xf00000)
u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
u.mem_map(0x100000, 0x4000000)
B, G, player, stack = 0x3000000, 0x200000, 0x2000000, 0x2f00000
eq, player_mgr, stage_mgr, sdk, stub, enemy, enemies, work, joints, lmt, quest, scratch = (
    player + i * 0x10000 for i in range(1, 13))
hit_main = player + 0x3020
hit_sub = player + 0x30d8
row, choice, part, point = (scratch + i * 0x100 for i in range(4))
ticks = 1000
motions, blends, spawned = [], [], []
act38_seen_end_flags = []


def address(value):
    return B + symbols[value]['st_value'] if isinstance(value, str) else value


def put(address_or_name, value, fmt='I'):
    u.mem_write(address(address_or_name), struct.pack('<' + fmt, value))


def get(address_or_name, fmt='I'):
    return struct.unpack('<' + fmt, u.mem_read(address(address_or_name), struct.calcsize('<' + fmt)))[0]


def ret(location, value):
    put(location, 0xe3a00000 + value)
    put(location + 4, 0xe12fff1e)
    u.ctl_remove_cache(location, location + 8)


def call(fn, *args, fp=()):
    end = stack + 4096
    u.reg_write(UC_ARM_REG_SP, stack)
    u.reg_write(UC_ARM_REG_LR, end)
    for i, value in enumerate(args[:4]):
        u.reg_write(UC_ARM_REG_R0 + i, value)
    for i, value in enumerate(args[4:]):
        put(stack + i * 4, value)
    for i, value in enumerate(fp):
        u.reg_write(UC_ARM_REG_S0 + i, struct.unpack('<I', struct.pack('<f', value))[0])
    u.emu_start(address(fn), end, count=100000)
    assert u.reg_read(UC_ARM_REG_PC) == end, fn
    return u.reg_read(UC_ARM_REG_R0)


def action(group, act):
    put(player + 0x2506, group, 'H')
    put(player + 0x250a, act, 'H')


for segment in elf.iter_segments():
    if segment['p_type'] == 'PT_LOAD':
        u.mem_write(B + segment['p_vaddr'], segment.data())
for reloc in elf.get_section_by_name('.rel.dyn').iter_relocations():
    addr = B + reloc['r_offset']
    if reloc['r_info_type'] == 23:
        put(addr, B + get(addr))
for reloc in elf.get_section_by_name('.rel.plt').iter_relocations():
    sym = elf.get_section_by_name('.dynsym').get_symbol(reloc['r_info_sym']).name
    if sym == 'forge_singleton_getInstanceByName':
        put(B + reloc['r_offset'], stub + 144)
    elif sym.startswith('forge_graphics_') or sym.startswith('forge_input_') or sym == 'forge_log':
        put(B + reloc['r_offset'], stub + 80)

put('g_main_text', G)
put(G + 0x1885b58, player_mgr)
put(G + 0x188ca48, quest)
put(G + 0x18a61c8, 1)
ret(G + 0x13effd4, 1)
put(player_mgr + 0x1c, player)
put(player + 0x13c4, eq)
put(eq + 0x4d4, 11, 'B')
put(eq + 0x4d9, 5, 'B')
put('g_sdk_style_api', sdk)
put('g_sdk_party', sdk + 64)
put(sdk + 4, stub)
put(sdk + 68, stub + 16)
put(sdk + 96, stub + 48)
ret(stub, 101)
ret(stub + 48, 101)
for i, op in enumerate((0xe5810000, 0xe3a00007, 0xe5810004, 0xe3a00c01,
                        0xe5810008, 0xe3a00001, 0xe12fff1e)):
    put(stub + 16 + i * 4, op)
ret(stub + 64, 222)
ret(stub + 80, 0)
ret(stub + 88, 1)
for name in symbols:
    if name.startswith('g_orig_'):
        put(name, stub + 64)
for name in ('g_sdk_registered', 'g_mot_fns_ok', 'g_hook_pma_ok', 'g_hook_init_hit_ok', 'g_fn_spawn_hit_ok'):
    put(name, 1, 'B')
put('g_fn_rmot_has_slot', stub + 88)
put('g_fn_change_action', stub + 96)
put('g_orig_play_layer', stub + 112)
put('g_fn_spawn_hit', stub + 128)
put('g_orig_air_collision', stub + 160)
put('g_orig_claw_hp', stub + 168)
put('g_orig_claw_evade', stub + 80)
put('g_orig_claw_melee', G + 0x16dc6c)
put('g_claw_ticks', stub + 176)
put('g_claw_frequency', stub + 184)
put('g_orig_act38', stub + 192)
put('g_mot_lmt_res', lmt)
put(lmt + 0x50, 1, 'B')
put(player + 0xf24, lmt)
put(player, stub + 0x1000)
put(stub + 0x17c8, stub + 80)
put(enemies + 0x1c, enemy)
put(enemy + 0x1428, work)
put(enemy + 0xc, 1)
put(enemy + 0x13, 1, 'B')
put(enemy + 0xb5f0, 66, 'H')
put(enemy + 0x490, 2)
put(enemy + 0x494, joints)
bone_map = joints + 0x400
u.mem_write(bone_map, b'\xff' * 256)
put(bone_map + 13, 0, 'B')
put(bone_map + 27, 1, 'B')
put(enemy + 0x498, bone_map)
put(work + 0x370, 5000)
put(quest + 0x1c, 5)
put(quest + 0xe0, 123)
u.mem_write(joints + 0x10, struct.pack('<16f', 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,150,170,1))
u.mem_write(joints + 160 + 0x10, struct.pack('<16f', 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,150,300,1))
put(row, 45, 'B')
put(row + 1, 30, 'B')
put(part, 13, 'H')
put(part + 2, 27, 'H')
put(part + 6, 2, 'B')
u.mem_write(point, struct.pack('<fff', 0, 150, 160))

image = Path(os.environ.get('MHGU_MAIN_IMAGE', 'D:/Games/mhgu_mod_dev/ref/main_image.bin')).read_bytes()
for va, ops in {
    0x370968: (0xe92d41f0, 0xe24dd010), 0x4a451c: (0xe92d48f0, 0xe1a05002),
    0x4a680c: (0xe1a01000, 0xe302074a), 0x4ee508: (0xe92d4ff0, 0xe28db01c),
    0x36dc6c: (0xe92d4830, 0xed2d8b0a), 0xa3ec90: (0xe92d4800, 0xe24dd008),
    0xa3eca8: (0xe59f0028, 0xe79f0000),
}.items():
    assert struct.unpack_from('<II', image, va - 0x200000) == ops
for offset, size in ((0x16dc6c, 0x124), (0x0bad1c, 0x28), (0x2ad1c8, 4), (0x2b7240, 0x94)):
    u.mem_write(G + offset, image[offset:offset + size])
ret(G + 0x2a263c, 0)
put(G + 0x2b72d4, 0xe51ff004)
put(G + 0x2b72d8, address('detour_init_player_hit'))


def engine_call(uc, pc, _size, _data):
    a, b, c, d = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
    result = 0
    if pc == stub + 96:
        assert a == player
        action(b, c)
        put(player + 5, 0, 'B')
    elif pc == stub + 112:
        assert a == player and b == 0
        slot = c % 1000
        blend = struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_ARM_REG_S0)))[0]
        put(player + 0x4b4, ((c // 1000) << 8) | slot, 'H')
        motions.append(slot)
        blends.append(blend)
        result = 1
    elif pc == stub + 128:
        assert a == player and b in (0, 1) and c == 104 - b and d == 8
        hit = hit_sub if b else hit_main
        assert get('g_claw_spawning') == hit
        put(hit + 0xc, a)
        put(hit + 0x6d, 1, 'B')
        put(hit + 0xb0, 0)
        put(hit + 0xb4, 0, 'B')
        spawned.append(b)
        uc.reg_write(UC_ARM_REG_PC, G + 0x2b7240)
        return
    elif pc == stub + 144:
        assert u.mem_read(a, 7) == b'sEnemy\0'
        result = enemies
    elif pc == stub + 160:
        assert get(b + 0x3a, 'B') == 0x42
        assert get(uc.reg_read(UC_ARM_REG_SP) + 8) == part
        put(b + 0xb0, c)
        put(b + 0xb4, 1, 'B')
        result = 222
    elif pc == stub + 168:
        if a == player:
            delta = struct.unpack('<i', struct.pack('<I', b))[0]
            put(player + 0x13d6, get(player + 0x13d6, 'h') + delta, 'h')
        result = 222
    elif pc in (stub + 176, stub + 184):
        uc.reg_write(UC_ARM_REG_R0 + 1, 0)
        result = ticks if pc == stub + 176 else 1000
    elif pc == stub + 192:
        assert a == player
        end_flag = (get(player + 0x4b6, 'B') >> 2) & 1
        act38_seen_end_flags.append(end_flag)
        if end_flag:
            # Emulate native 0x013BE0DC..0x013BE104 snapping to 5026 + phase 3 on isMotionEnd()
            put(player + 0x4b4, 0x51a, 'H')
            put(player + 5, 3, 'B')
        result = 0
    uc.reg_write(UC_ARM_REG_R0, result)
    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))


u.hook_add(UC_HOOK_CODE, engine_call, begin=stub + 96, end=stub + 192)


def bind_pending():
    group, act = (get(player + offset, 'H') for offset in (0x2506, 0x250a))
    if get(player + 5, 'B') == 0 and group == 16 and act != 0x22:
        packed = call('detour_map_motion_id', player, 5110)
        put(player + 0x4b4, packed, 'H')
        put(player + 5, 2, 'B')
        motions.append(packed & 255)


def phase():
    return get('g_claw')


def command(button=0):
    put(player + 0x13f8, button, 'H')
    call('detour_exec_command', player)
    put(player + 0x13f8, 0, 'H')


def frame(anim_frame):
    bind_pending()
    put(player + 0x14d0, anim_frame, 'f')
    put(player + 0x500, anim_frame, 'f')
    call('detour_dispatch', player)


def setup(slot=35, demon=1, custom=True):
    call('forge_onUpdate', 0)
    ret(stub + 48, 101 if custom else 0)
    call('forge_onUpdate', 0)
    put('g_mot_bound_bank', 8)
    put('g_mot_bound_player', player)
    put(player + 0xf24, lmt)
    put(player + 0x4b4, 0x800 + slot, 'H')
    put(player + 0x3370, demon, 'B')
    put(player + 0x2749, 1, 'B')
    put(player + 0x2505, 0, 'B')
    put(player + 0x13, 1, 'B')
    put(player + 0x13cc, 1)
    put(player + 0x13d6, 100, 'H')
    put(player + 5, 2, 'B')
    u.mem_write(player + 0x40, struct.pack('<fff', 0, 70, 100))
    action(16, 0x11)
    motions.clear()
    blends.clear()
    spawned.clear()
    act38_seen_end_flags.clear()


def shot(slot=35):
    setup(slot=slot)
    command(0x200)
    assert phase() == 1
    frame(28)
    frame(41)
    assert phase() == 2 and motions == [37 if slot == 35 else 38, 67]
    assert spawned == [0] and get(hit_main + 0x38, 'H') == 0
    assert call('detour_claw_hp', player, 0xffffffff, 0) == 222
    put(player + 0x13d6, 100, 'H')


def latch(press_x=True):
    assert call('detour_air_collision', 0, hit_main, enemy, point, 0, 0, part, 0) == 222
    frame(43)
    assert phase() == 3 and not get(hit_main + 5, 'B')
    assert get(player + 0x1014, 'f') > 0.0  # AIR_VEL.y > 0 immediately on frame 1 of CLAW_PULL
    z = get(player + 0x48, 'f')
    for f in (45, 47, 49):
        if phase() != 3:
            break
        frame(f)
    assert get(player + 0x48, 'f') >= z
    assert phase() == 4  # CLAW_CLING
    if press_x:
        command(0x0020)  # X triggers MHW[342] finisher
        frame(0)
        assert phase() == 5  # CLAW_FINISH


def melee(actor, zone=2, cut=100.0, blunt=0.0):
    call('detour_claw_melee', 0, enemy, row, choice, actor, zone, fp=(cut, blunt))
    return struct.unpack('<f', struct.pack('<I', u.reg_read(UC_ARM_REG_S0)))[0]


def near(actual, expected):
    assert math.isclose(actual, expected, abs_tol=1e-5), (actual, expected)


setup(custom=False)
command(0x200)
assert not phase()
for demon in (0, 2):
    setup(demon=demon)
    command(0x200)
    assert not phase()
setup(slot=36)
command(0x200)
assert not phase()
setup()
command()
assert not phase()
print('Only a fresh ZL edge in local style 101 Demon double roundslash starts a link')

shot(34)
frame(70)
command(0x0080)
assert not phase() and not get(hit_main + 5, 'B')
print('Uppercut whiff cancelable by dodge at frame 70 (MHW[329] PlMotionInput)')

shot(34)
frame(85)
assert not get(hit_main + 5, 'B')
frame(155)
assert not phase() and not get(hit_main + 5, 'B') and not get(hit_sub + 5, 'B') and motions == [38, 67]
print('Left spin link, uppercut whiff and idle recovery (no landing on whiff)')

shot()
latch()
assert call('detour_claw_hp', player, 0xfffffff6, 0) == 0
assert get(player + 0x13d6, 'h') == 100
assert call('detour_claw_hp', player + 0x8000, 0xfffffff6, 0) == 222
assert call('detour_claw_evade', player) == 1 and call('detour_claw_evade', player + 0x8000) == 0
put(player + 0x31e0, 1, 'B')
assert call('detour_claw_reaction', player) == 0 and not get(player + 0x31e0, 'B')
assert call('detour_claw_reaction', player + 0x8000) == 222
assert call('detour_claw_hp', player, 1, 0) == 222 and get(player + 0x13d6, 'h') == 101
put('g_cfg_mv_scale', 1.0, 'f')
for i, (anim_frame, expected) in enumerate(zip((20,29,36,37,40,47), (23,23,23,23,23,23))):
    frame(anim_frame)
    assert spawned[-1] == i % 2 and get((hit_sub if i % 2 else hit_main) + 0x38, 'H') == expected
    assert call('detour_pma_tick', player, 1) == 0
assert spawned[-6:] == [0, 1, 0, 1, 0, 1] and get('g_mv_override_count') == 0
frame(55)
assert phase() == 6 and get(player + 0x2505, 'B') == 2
assert call('detour_claw_hp', player, 0xffffffff, 0) == 222
frame(127)
assert phase() == 7 and get(player + 0x2505, 'B') == 2
put(player + 0x2505, 0, 'B')
frame(0)
frame(7)
assert phase() == 8 and motions == [37, 67, 68, 70, 71, 72]
command(0x0100)
frame(27)
command()
bind_pending()
assert not phase() and motions[-1] == 5
print('Right spin link, native catch, MHW[330] pull+cling, X -> MHW[342] 6-hit MV23 + f55..127 backflip, MHW[343] fall, MHW[344] landing and A cancel')

near(melee(player), 0.5875)
near(melee(player + 0x8000), 0.45)
near(melee(player, zone=3), 0.45)
near(melee(player, cut=68, blunt=100), 0.475)
assert get(choice, 'B') == 1
# Floor-to-45 test: raw hitzone 10 -> 10*0.75+25 = 32.5 -> floored to 45 (0.45)
u.mem_write(row, bytes([10, 10]))
near(melee(player), 0.45)
# Zero-hitzone immunity test: raw hitzone 0 stays 0.0
u.mem_write(row, bytes([0, 0]))
near(melee(player), 0.0)
u.mem_write(row, bytes([45, 30]))
put(work + 0x5db4, 1.0, 'f')
near(melee(player), 0.475)
put(work + 0x5db4, 0.0, 'f')
ret(stub + 48, 0)
near(melee(player), 0.45)
ret(stub + 48, 101)
ticks += 179999
near(melee(player), 0.5875)
ticks += 1
near(melee(player), 0.45)
assert any(u.mem_read(address('g_claw_marks'), symbols['g_claw_marks']['st_size']))
print('Native hard-float melee coefficient, floor-to-45, zero immunity, and 180-second expiry')

shot()
latch(press_x=False)
ticks += 2999
frame(0)
assert phase() == 4  # still clinging just before 3s
ticks += 2
frame(0)
assert phase() == 7  # dropped off at 3s timeout
assert get(player + 0x250a, 'H') == 0x38 and get(player + 5, 'B') == 2
assert motions[-1] == 71 and math.isclose(blends[-1], 8.0, abs_tol=1e-4)
put(player + 0x2505, 0, 'B')
frame(0)
frame(60)
assert not phase()
print('Cling 3-second timeout drops cleanly on act 0x38 + MHW[343] without touching 0x22')

# High-altitude finisher fall regression @ 144 FPS (df ~= 0.417 anim frames/tick):
# must NOT cut MHW[342] backflip early at age=70 (f~=84), must wait until f>=126.5
# (pose-matched to MHW[343][0], blend=3.0), detour_act38 clears isMotionEnd() across
# 300+ ticks without snapping to vanilla 5026, and lands cleanly into MHW[344].
shot()
latch()
for f_hit in (20, 29, 36, 37, 40, 47):
    frame(f_hit)
frame(55)
assert phase() == 6 and get(player + 0x250a, 'H') == 0x38
sim_f = 55.0
for tick_i in range(1, 175):
    sim_f += 60.0 / 144.0
    put(player + 0x4b6, 0x04, 'B')
    call('detour_act38', player, 1)
    assert act38_seen_end_flags[-1] == 0 and get(player + 5, 'B') == 2
    frame(sim_f)
    if sim_f < 126.5:
        assert phase() == 6 and (get(player + 0x4b4, 'H') & 0xff) == 70, f'cut early at tick={tick_i} f={sim_f:.2f}'
    else:
        assert phase() == 7 and motions[-1] == 71 and math.isclose(blends[-1], 3.0, abs_tol=1e-4)
        break
assert phase() == 7 and sim_f >= 126.5
for tick_i in range(300):
    put(player + 0x4b6, 0x04, 'B')  # simulate 51f loop wrap / isMotionEnd()
    call('detour_act38', player, 1)
    assert act38_seen_end_flags[-1] == 0 and get(player + 5, 'B') == 2
    frame(tick_i % 51)
    assert phase() == 7 and (get(player + 0x4b4, 'H') & 0xff) == 71
put(player + 0x2505, 0, 'B')
frame(0)
bind_pending()
assert phase() == 8 and motions[-1] == 72
# At 144 FPS, 80 ticks is only ~33 anim frames: CLAW_LAND must stay active until f>=58
for tick_i in range(100):
    frame(tick_i * (60.0 / 144.0))
    assert phase() == 8
frame(60)
assert not phase()
print('144 FPS high-altitude CLAW_FLIP(f>=126.5)->CLAW_FALL(300 ticks, blend=3, isMotionEnd blocked)->MHW[344] landing')

# Mid-air interruption during CLAW_FALL resets cleanly without forcing CLAW_LAND
shot()
latch(press_x=False)
command(0x0080)  # B button voluntary drop
frame(0)
assert phase() == 7 and get(player + 0x250a, 'H') == 0x38 and motions[-1] == 71
action(1, 0x40)  # monster knockback mid-air
frame(0)
assert phase() == 0
print('Voluntary B-drop uses 0x38 + MHW[343], and mid-air knockback resets cleanly')

shot()
latch()
put(work + 0x370, 0)
frame(0)
assert phase() == 7 and call('detour_claw_hp', player, 0xffffffff, 0) == 222
put(work + 0x370, 5000)
put(player + 0x2505, 0, 'B')
frame(0)
frame(30)
command(0x0020)
bind_pending()
assert not phase() and motions[-1] == 27

shot()
latch()
put(player + 0x13, 2, 'B')
frame(0)
assert not phase()
shot()
latch()
for _ in range(910):
    frame(0)
assert phase() == 7
put(quest + 0x1c, 0)
call('forge_onUpdate', 0)
assert not phase() and not any(u.mem_read(address('g_claw_marks'), symbols['g_claw_marks']['st_size']))
put(quest + 0x1c, 5)
shot()
latch()
ret(stub + 48, 0)
call('forge_onUpdate', 0)
for name in ('g_claw', 'g_claw_contact', 'g_claw_marks', 'g_claw_quest', 'g_claw_spawning'):
    assert not any(u.mem_read(address(name), symbols[name]['st_size'])), name
assert not get(hit_main + 5, 'B') and not get(hit_sub + 5, 'B')
print('Monster death, area change, timeout, X cancel, quest end and style deactivation')
