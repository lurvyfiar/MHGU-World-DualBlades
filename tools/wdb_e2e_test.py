"""Win32 controller for a local, offline MHGU training run. py -3.14 tools/wdb_e2e_test.py --help"""
import argparse, csv, ctypes as c, json, math, struct, subprocess, os, time
from ctypes import wintypes as w
from pathlib import Path
import win32gui as gui, win32process, win32api
from PIL import Image
import win32ui, win32service
GAME=Path(r'D:\Games\V0.20.0')
EV=Path(os.environ.get('WDB_EV_DIR') or (Path(__file__).resolve().parents[1]/'evidence'/'baseline_20261227'))
BASE_EV=Path(__file__).resolve().parents[1]/'evidence'/'baseline_20261227'
EV.mkdir(exist_ok=True,parents=True)
LOG=EV/'run.log'
u=c.windll.user32
u.SetProcessDPIAware()
def windows(exe):
    result=[]
    def collect(h,_):
        if not gui.IsWindowVisible(h):return
        pid=win32process.GetWindowThreadProcessId(h)[1]
        try:
            proc=win32api.OpenProcess(0x1000,False,pid)
            name=c.create_unicode_buffer(1024)
            n=w.DWORD(len(name))
            if c.windll.kernel32.QueryFullProcessImageNameW(int(proc),0,name,c.byref(n)) and Path(name.value) in (GAME/exe,GAME/"runtime"/exe):
                result.append((h,pid,gui.GetWindowText(h),gui.GetWindowRect(h)))
        except OSError:pass
    try: gui.EnumWindows(collect,None)
    except gui.error as error:
        if error.winerror!=6: raise
    return result
def event(*data):
    with (EV/'controller.jsonl').open('a',encoding='utf8') as f:
        print(json.dumps([time.time(),time.perf_counter(),*data],ensure_ascii=False),file=f)
def check(h):
    if not gui.IsWindow(h) or gui.IsIconic(h):raise RuntimeError('Window unavailable or minimized')
def shot(h,label):
    check(h)
    _,_,x,y=gui.GetClientRect(h)
    src=gui.GetDC(h)
    dc=win32ui.CreateDCFromHandle(src)
    dest=dc.CreateCompatibleDC()
    bmp=win32ui.CreateBitmap()
    try:
        bmp.CreateCompatibleBitmap(dc,x,y)
        dest.SelectObject(bmp)
        if not u.PrintWindow(h,dest.GetSafeHdc(),3):raise RuntimeError('PrintWindow failed')
        im=Image.frombytes('RGB',(x,y),bmp.GetBitmapBits(True),'raw','BGRX')
    finally:
        dest.DeleteDC()
        dc.DeleteDC()
        gui.ReleaseDC(h,src)
        gui.DeleteObject(bmp.GetHandle())
    im.save(EV/(label+'.png'))
    im.thumbnail((880,510))
    im.save(EV/'preview.jpg',quality=90)
    event('shot',label)
    if all(hi-lo<3 for lo,hi in im.getextrema()): print('WARNING: uniform capture')
def send(h,k,up=False):
    check(h)
    if k in ('X','A'):
        _,_,x,y=gui.GetClientRect(h)
        msg=(0x201 if k=='X' else 0x204)+int(up)
        gui.PostMessage(h,msg,0 if up else (1 if k=='X' else 2),(y//2<<16)|(x//2))
    else:
        vk={'R':69,'B':32,'Y':82,'plus':13,'minus':8,'up':38,'down':40,'left':37,'right':39,'esc':27,'L':81,'ZR':84,'shift':160}.get(k)
        if not vk: vk=ord(k.upper())
        flags=1|(u.MapVirtualKeyW(vk,0)<<16)|(int(37<=vk<=40)<<24)|(0xc0000000 if up else 0)
        gui.PostMessage(h,0x101 if up else 0x100,vk,c.c_int32(flags).value)
    event('up' if up else 'down',k)
def sequence(h,parts):
    for action in parts:
        check(h)
        if action.startswith('@'):
            shot(h,action[1:])
        elif action.startswith('wait='):
            time.sleep(float(action[5:]))
        elif action.startswith('pad='):
            _,btn,ms=action.split('=')
            if btn not in ('A','B','X','Y','R','L','UP','RIGHT','LEFT','DOWN','PLUS','MINUS') or not 1<=int(ms)<=5000:raise ValueError(action)
            with (EV/'game_control.txt').open('a',encoding='ascii') as f:print(btn,ms,file=f)
            event('pad',btn,int(ms))
            time.sleep(int(ms)/1000)
        elif action=='close':
            gui.PostMessage(h,16,0,0)
        else:
            k,_,duration=action.partition('=')
            held=[]
            try:
                for code in k.split('+'):
                    check(h)
                    send(h,code)
                    held.append(code)
                time.sleep(float(duration or .09))
            finally:
                for code in reversed(held):send(h,code,True)
def main():
    parser=argparse.ArgumentParser(description='Use X/A for left/right click, R for E, B for space, lowercase wasd. HWND only. Never takes focus.')
    parser.add_argument('actions',nargs='*',help='start | list |  X=.08 wait=.4 @screenshot | close')
    args=parser.parse_args().actions
    launch='\u602a\u7269\u730e\u4ebaGU\u542f\u52a8\u5668.exe'
    exe='mhgurecomp.exe'
    name="WdbLab20261227"
    if args==['start']:
        if windows(exe): raise RuntimeError('Game already running on current desktop')
        desktop=win32service.CreateDesktop(name,0,0x1ff,None)
    else:
        desktop=win32service.OpenDesktop(name,0,False,0x1ff)
    desktop.SetThreadDesktop()
    if args==['list']:
        print(windows(launch),windows(exe));return
    if args==['start']:
        if windows(exe): raise RuntimeError('Game already running')
        startup=win32process.STARTUPINFO()
        startup.lpDesktop=name
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow=4
        target=GAME/"runtime"/exe
        control=EV/'game_control.txt'
        control.write_text('')
        import msvcrt,shutil
        save=EV/'test_save'
        if not save.exists():
            src_save=EV/'backup'/'save_0'
            if not src_save.exists():src_save=BASE_EV/'backup'/'save_0'
            shutil.copytree(src_save,save/'save_0')
        ini=EV/'test.ini'
        ini.write_bytes((GAME/'mhgurecomp.ini').read_bytes().replace(b'SaveLocation = save',b'SaveLocation = '+save.as_posix().encode()))
        env={**os.environ,'MHGU_QUICKHUNT':'town','MHGU_CONTROL':str(control),
             'MHGU_HOME':str(GAME),'MHGU_CONFIG':str(ini),'MHGU_GAME_DIR':str(GAME/'runtime'/'data'),
             'MHGU_DATA_DIR':str(GAME/'runtime'/'data'),'MHGU_BONUS_DIR':str(GAME/'runtime'/'bonus'),
             'MHGU_SAVE_DIR':str(save),'MHGU_MODS_DIR':str(GAME/'mods'),'MHGU_LOCALE':'zh-Hans'}
        if LOG.exists(): LOG.rename(EV/('run_%d.log'%time.time()))
        with LOG.open('wb') as log,open(os.devnull,'rb') as inp:
            startup.dwFlags |= subprocess.STARTF_USESTDHANDLES
            for f in (log,inp):os.set_inheritable(f.fileno(),True)
            startup.hStdError=startup.hStdOutput=msvcrt.get_osfhandle(log.fileno())
            startup.hStdInput=msvcrt.get_osfhandle(inp.fileno())
            _,_,pid,_=win32process.CreateProcess(str(target),None,None,None,True,subprocess.CREATE_NEW_PROCESS_GROUP|0x400,env,str(GAME),startup)
        event('start',pid);print(pid);time.sleep(.6);return
    wins=[v for v in windows(exe) if v[2]]
    print(wins)
    if len(wins)!=1: raise RuntimeError('Expected exactly one visible target. No input sent.')
    h=wins[0][0]
    sequence(h,args)
if __name__=='__main__':
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(1) as pool:pool.submit(main).result()





