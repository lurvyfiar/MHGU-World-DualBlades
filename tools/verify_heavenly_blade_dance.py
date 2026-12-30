"""Run after build.ps1 from project root with pyelftools + unicorn.

Exercise the linked ARM plugin (including its real style, command, dispatch,
PMA and damage detours). Only external engine/SDK calls are simulated.
"""
import pathlib
import struct
import sys

sys.path.insert(0, 'build/arm-check')
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_MAX, UC_ARM_REG_C1_C0_2,
    UC_ARM_REG_FPEXC, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0)

elf = ELFFile(open('build/world_db_m1.elf','rb'))
symbols = {s.name:s for s in elf.get_section_by_name('.symtab').iter_symbols()}
u = Uc(UC_ARCH_ARM,UC_MODE_ARM)
u.ctl_set_cpu_model(UC_CPU_ARM_MAX)
u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
u.mem_map(0x100000,0x4000000)
B, G, pl, stack = 0x3000000, 0x200000, 0x2000000, 0x2f00000
eq, mgr, lsm, sdk, stub, em, enemies, work, joints, lmt = (
    pl + i*0x10000 for i in range(1,11))
def addr(a):
    return B+symbols[a]['st_value'] if isinstance(a,str) else a
def put(a,v,f='I'):
    u.mem_write(addr(a),struct.pack('<'+f,v))
def get(a,f='I'):
    return struct.unpack('<'+f,u.mem_read(addr(a),struct.calcsize('<'+f)))[0]
def byte(a,v):
    put(a,v,'B')
def action(grp,act):
    put(pl+0x2506,grp,'H')
    put(pl+0x250a,act,'H')
def ret(a,v):
    put(a,0xe3a00000+v)
    put(a+4,0xe12fff1e)
    u.ctl_remove_cache(a,a+8)
def call(name,*args):
    end = stack+4096
    u.reg_write(UC_ARM_REG_SP,stack)
    u.reg_write(UC_ARM_REG_LR,end)
    for i,v in enumerate(args[:4]):
        u.reg_write(UC_ARM_REG_R0+i,v)
    for i,v in enumerate(args[4:]):
        put(stack+i*4,v)
    u.emu_start(addr(name),end,count=100000)
    assert u.reg_read(UC_ARM_REG_PC)==end, name
    return u.reg_read(UC_ARM_REG_R0)

for seg in elf.iter_segments():
    if seg['p_type']=='PT_LOAD':
        u.mem_write(B+seg['p_vaddr'],seg.data())
for r in elf.get_section_by_name('.rel.dyn').iter_relocations():
    a = B+r['r_offset']
    if r['r_info_type']==23:
        put(a,B+get(a))
for r in elf.get_section_by_name('.rel.plt').iter_relocations():
    sym = elf.get_section_by_name('.dynsym').get_symbol(r['r_info_sym']).name
    if sym=='forge_singleton_getInstanceByName':
        put(B+r['r_offset'],stub+144)
    elif sym.startswith('forge_graphics_') or sym.startswith('forge_input_') or sym=='forge_log':
        put(B+r['r_offset'],stub+80)

put('g_main_text',G)
put(G+0x1885b58,mgr)
put(G+0x188ca48,lsm)
put(mgr+0x1c,pl)
put(pl+0x13c4,eq)
byte(eq+0x4d4,11)
byte(eq+0x4d9,5)
put(G+0x18a61c8,1)
ret(G+0x13effd4,1)
put('g_sdk_style_api',sdk)
put('g_sdk_party',sdk+64)
put(sdk+4,stub)
put(sdk+68,stub+16)
put(sdk+96,stub+48)
ret(stub,101)
ret(stub+48,101)
for i,op in enumerate([0xe5810000,0xe3a00007,0xe5810004,0xe3a00c01,0xe5810008,0xe3a00001,0xe12fff1e]):
    put(stub+16+i*4,op)
ret(stub+64,222)
ret(stub+80,0)
ret(stub+88,1)
for s in symbols:
    if s.startswith('g_orig_'):
        put(s,stub+64)
for s in ('g_sdk_registered','g_mot_fns_ok','g_hook_pma_ok','g_hook_init_hit_ok','g_fn_spawn_hit_ok'):
    byte(s,1)
put('g_fn_rmot_has_slot',stub+88)
put('g_fn_change_action',stub+96)
put('g_orig_play_layer',stub+112)
put('g_fn_spawn_hit',stub+128)
put('g_orig_dispatch',stub+160)
put('g_mot_lmt_res',lmt)
byte(lmt+0x50,1)
put(pl+0xf24,lmt)
put(enemies+0x1c,em)
put(em+0x1428,work)
put(em+0xc,1)
put(em+0xb5f0,66,'H')
put(work+0x370,5000)
put(em+0x5c,1,'f')
put(em+0x494,joints)
for i in range(7):
    u.mem_write(joints+i*160+64,struct.pack('<fff',0,140+10*i,300-100*i))
hits, motions = [], []
clock = 0
off_ledge = False

def game_call(uc,pc,size,data):
    global off_ledge
    a,b,c,d = [uc.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
    if pc == stub+96:
        action(b,c)
        byte(pl+5,0)
    elif pc == stub+112:
        assert a==pl and b==0 and c//1000==8
        motions.append(c%1000)
        put(pl+0x4b4,0x800+c%1000,'H')
        put(pl+0x500,0,'f')
    elif pc == stub+128:
        assert a==pl and b in (0,1) and c==104-b and d==8
        assert get('g_air_spawning')==pl+0x3020+184*b
        hits.append((clock,b))
        uc.reg_write(UC_ARM_REG_PC,G+0x2b7240)
        return
    elif pc == stub+144:
        assert bytes(uc.mem_read(a,7))==b'sEnemy\x00'
        uc.reg_write(UC_ARM_REG_R0,enemies)
    elif pc == stub+160 and off_ledge:
        byte(pl+0x2505,2)
        action(1,0xa6)
        off_ledge = False
    uc.reg_write(UC_ARM_REG_PC,uc.reg_read(UC_ARM_REG_LR))
u.hook_add(UC_HOOK_CODE,game_call,begin=stub+96,end=stub+160)
# Run the real VA 0x4b7240 wrapper, including hand/slot selection and
# stack arguments. Hook its call into the plugin's hit initializer.
image = pathlib.Path('D:/Games/mhgu_mod_dev/ref/main_image.bin')
with image.open('rb') as f:
    f.seek(0x2b7240)
    u.mem_write(G+0x2b7240,f.read(0x94))
assert get(G+0x2b7240)==0xe92d41f0
ret(G+0x2a263c,0)
put(G+0x2b72d4,0xe51ff004)
put(G+0x2b72d8,addr('detour_init_player_hit'))
put(pl,stub+0x1000)
put(stub+0x17c8,stub+80)

def update():
    call('forge_onUpdate',0)
def phase():
    return get('g_air')
def frame():
    global clock
    clock += 1
    call('detour_exec_command',pl)
    call('detour_dispatch',pl)
def contact(target=em, hand=0):
    hit = pl+0x3020+184*hand
    put(hit+12,pl)
    put(hit+0x70,pl)
    byte(hit+0x6d,1)
    put(hit+0xb0,target)
    byte(hit+0xb4,1)
    assert call('detour_air_collision',0,hit,target,0,0,0,0,0)==222
def start(bones=7):
    byte(pl+0x2505,0)
    update()
    assert not phase()
    byte(pl+0x2505,2)
    byte(pl+0x2749,1)
    byte(pl+0x3370,1)
    put(pl+0x13cc,1)
    put(pl+0x13d6,100,'H')
    byte(pl+0x13,1)
    put(pl+0x4b4,0x58a,'H')
    action(16,0x24)
    put(em+0x490,bones)
    put(em+0x494,joints)
    put(work+0x370,5000)
    put(enemies+0x1c,em)
    put(em+0x40,0,'f')
    u.mem_write(pl+0x40,struct.pack('<fff',0,176,450))
    put(pl+0x1024,-0.4,'f')
    hits.clear()
    motions.clear()
def ride():
    start()
    frame()
    assert phase()==1 and not motions
    contact()
    frame()
    assert phase() in (3, 4) and motions==[53],(phase(),motions)
    for _ in range(4):
        if phase() != 3:
            break
        frame()
    assert phase()==4 and hits and get(pl+0x1024,'f')==0
def cleared():
    assert not any(u.mem_read(addr('g_air'),symbols['g_air']['st_size']))
    assert not get('g_air_contact') and not get('g_air_spawning')

start()
for mode in (0,2):
    byte(pl+0x3370,mode)
    contact()
    frame()
    cleared()
    assert not hits and not motions
byte(pl+0x3370,1)
for native in range(6):
    byte(eq+0x4d9,native)
    ret(stub+48,0)
    update()
    contact()
    frame()
    cleared()
    assert not hits and not motions
byte(eq+0x4d9,5)
ret(stub+48,101)
update()
start()
action(16,0x3b)
contact()
assert not get('g_air_contact')
print('Demon-only + native 0..5 isolation, no stale ground rush hit OK')

ride()
assert not get(pl+0x13f8,'H')
assert get('g_mv_override_count')==0
assert get(pl+0x3020+0x38,'H')==5 and get(pl+0x3020+0xa4,'B')==1
assert call('detour_pma_tick',pl,1)==0
byte(pl+0x2500,2)
before = bytes(u.mem_read(addr('g_air'),symbols['g_air']['st_size']))
call('detour_dispatch',pl)
assert before==bytes(u.mem_read(addr('g_air'),len(before)))
byte(pl+0x2500,0)
put(joints+0x40+160,40,'f')
frame()
assert get(pl+0x40,'f')>0
put(pl+0x500,32,'f')
for i in range(60):
    if phase()!=4:
        break
    frame()
assert phase()==5 and motions==[53,53]
assert get(pl+0x48,'f')==-300 and get(pl+0x1018,'f')==-5
assert get(pl+0x1014,'f')==-3 and abs(get(pl+0x1024,'f')+0.3)<0.001
assert len(hits)>=6
for i,(t,h) in enumerate(hits):
    assert h==i%2
    if i:
        assert t-hits[i-1][0]==(6 if i%2 else 4)
n = len(hits)
for i in range(10):
    contact()
    frame()
assert motions[-1]==54 and len(hits)==n+2 and phase()==5
assert get('g_mv_override_count')==0
assert get(pl+0x3020+0x38,'H')==12
byte(pl+0x2505,0)
update()
cleared()
assert get('g_mhw_rt')==0
print('Automatic ledge hit, live bones, 3/2 L/R cadence, PMA isolation, finish/landing OK')

start(0)
byte(pl+0x2505,0)
action(16,0x3b)
off_ledge = True
call('detour_dispatch',pl)
assert phase()==2 and motions==[52]
for i in range(5):
    frame()
assert hits and phase()==2
put(pl+0x48,-460,'f')
contact(hand=1)
frame()
assert phase()==4 and motions==[52,53]
for i in range(130):
    if phase()!=4:
        break
    frame()
assert phase()==5 and get(pl+0x1018,'f')==5
print('Rush -> common ledge -> spin -> hit -> reverse straight fallback OK')

start()
frame()
contact(em+0x2000)
frame()
assert phase()==6 and not hits and not motions
start()
action(16,0x3c)
frame()
for i in range(23):
    frame()
assert phase()==6 and motions==[52] and len(hits)==4
print('Non-member target rejected, missed rush falls without riding OK')

for fault in ('death','area','land','mode','loss','dead_enemy','bones','interrupted','timeout','style','weapon','despawn'):
    ride()
    if fault=='death': put(pl+0x13d6,0,'H')
    if fault=='area': byte(pl+0x13,2)
    if fault=='land': byte(pl+0x2505,0)
    if fault=='mode': byte(pl+0x3370,2)
    if fault=='loss': put(enemies+0x1c,0)
    if fault=='dead_enemy': put(work+0x370,0)
    if fault=='bones': put(em+0x494,0)
    if fault=='interrupted': action(0x40,1)
    if fault=='timeout': put(addr('g_air')+8,800,'H')
    if fault=='style': ret(stub+48,0)
    if fault=='weapon': byte(eq+0x4d4,8)
    if fault=='despawn': put(mgr+0x1c,0)
    update()
    if phase()==4: frame()
    assert phase() in (0,6),fault
    if fault in ('loss','dead_enemy','bones','timeout','style','weapon','mode','interrupted'):
        assert abs(get(pl+0x1024,'f')+0.4)<0.001,fault
    if not phase(): cleared()
    ret(stub+48,101)
    byte(eq+0x4d4,11)
    put(mgr+0x1c,pl)
    update()
print('Death, area, landing, mode, invalid target, interruption, timeout, deactivation, despawn OK')
