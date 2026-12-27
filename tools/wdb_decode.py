"""Lossless WDBTEST hex -> CSV decoder. Run from any directory."""
from pathlib import Path
import struct,csv,sys,collections,math,os
EV=Path(os.environ.get('WDB_EV_DIR') or (Path(__file__).resolve().parents[1]/'evidence'/'baseline_20261227'))
LOG=EV/'run.log'
common='logic_seq wall_ms g_frame_seq '
state='grp act fsm mhw_slot bind_seq anim_f total_f '
pos='px py pz yaw '
hs='hitstop_a hitstop_b '
desc='r p0x p0y p0z p1x p1y p1z'.split()
geo=' '.join(p+x for p in ['raw_','scaled_'] for x in desc)
hit=state+'bound pending_atk_idx geom_idx hand hand_atk_idx contact_hflags '+pos+hs+'is_dance shape final_scale native_scale '+geo
schema={'F':'sim_delta '+state+'target_speed speed_before_dispatch speed_after_dispatch pad_held pad_trig combo_state a_consumed a_now buf_a buf_al buf_ar demon arch gauge '+pos+hs+'captured consumed_before captured_a captured_al captured_ar prev_fsm prev_slot prev_bind bound pre_anim speed_reapplied drawn stick stamina',
        'U':state+'bound '+hs+pos+'speed sim_delta',
        'R':state+'bound speed_before_dispatch speed_after_dispatch',
        'M':'idx monster_id wx wy wz mx my mz myaw',
        'S':hit,'B':hit,'C':hit,'P':hit,
        'T':state+'bound dec_motion pending_slot mapped_slot',
        'G':state+'pending_atk_idx category local owner desc out_ctx native_scale enabled active'}
fields={k:(common+v).split() for k,v in schema.items()}
floats=set(('wx wy wz mx my mz px py pz anim_f total_f sim_delta target_speed speed_before_dispatch speed_after_dispatch pre_anim speed_reapplied stamina speed final_scale native_scale '+hs+geo).split())
def decode(line):
    if b'[WDBTEST] ' not in line:return
    for row in line.split(b'[WDBTEST] ')[1].strip().decode('ascii').split('|'):
        k,*d=row.split(',')
        if len(d)!=len(fields[k]):raise ValueError((k,len(d),len(fields[k]),row))
        r={}
        for name,item in zip(fields[k],d):
            v=int(item,16)
            r[name]=struct.unpack('<f',struct.pack('<I',v))[0] if name in floats else v
        yield k,r
def read(offset=0,strict=False):
    with LOG.open('rb') as f:
        f.seek(offset)
        if offset:f.readline()
        for line in f:
            if not line.endswith(b'\n') and not strict:break
            yield from decode(line)
def latest(n=150000):
    return list(read(max(0,LOG.stat().st_size-n)))
def show(n=150000):
    data=latest(n)
    last={};prev=None
    for k,r in data:
        if k=='M':last[r['monster_id']]=[round(r[t],1) for t in 'wx wy wz mx my mz myaw'.split()]
        if k=='F':
            key=[r[t] for t in 'grp act fsm mhw_slot bound bind_seq demon arch drawn'.split()]
            if key!=prev or r['pad_trig'] or r['a_now']:
                print(r['logic_seq'],r['wall_ms'],key,round(r['anim_f'],2),'trig',hex(r['pad_trig']),'A',r['a_now'],'gauge',r['gauge'])
            prev=key;end=r
    print('monsters',last)
    if prev: print('end', ' '.join('%s=%g'%(x,end[x]) for x in 'logic_seq wall_ms px py pz yaw anim_f gauge stamina sim_delta'.split()),collections.Counter(k for k,r in data))
def output():
    from contextlib import ExitStack
    counts=collections.Counter()
    with ExitStack() as stack:
        writers={}
        for k,filename in zip('FURMSBCPTG','frames updates reentry monsters spawn build contact prefilter motion gate'.split()):
            f=stack.enter_context((EV/(filename+'.csv')).open('w',newline=''))
            writers[k]=csv.DictWriter(f,fields[k]);writers[k].writeheader()
        for k,r in read(strict=True):writers[k].writerow(r);counts[k]+=1
    print(counts)
if __name__=='__main__':
    if 'export' in sys.argv:output()
    else:show(int(sys.argv[1]) if len(sys.argv)>1 else 150000)
