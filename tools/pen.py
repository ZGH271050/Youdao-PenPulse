"""S6 Pro lab helper. SSH uses the user's existing OpenSSH identity and known_hosts."""
import argparse, os, re, subprocess, sys, time, struct
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parents[1]
appid = '8001797697600126'
def run(cmd, binary=None, wait=45, quiet=False):
    out = subprocess.run(['ssh.exe',*auth,host,cmd],input=binary,stdout=subprocess.PIPE,timeout=wait,check=True)
    if not quiet: print(out.stdout.decode('utf-8','replace').rstrip())
    return out.stdout

def put(path, remote):
    subprocess.run(['scp.exe','-q',*auth,str(path),host+':'+remote],timeout=35,check=True)

grab='cat /sys/class/graphics/fb0/pan; dd if=/dev/fb0 bs=770560 count=1 2>/dev/null; cat /sys/class/graphics/fb0/pan'
def frame(tag,data=None):
    if data is None: data=run(grab,quiet=True)
    a,pixels=data.split(b'\n',1)
    b=pixels[770560:].strip()
    if len(pixels)<770560 or a not in [b'0,0',b'0,560'] or b not in [b'0,0',b'0,560']:
        raise RuntimeError(('framebuffer reply',len(data),a[:15],b[:15]))
    raw = Image.frombytes('RGB',(172,1120),pixels[:770560],'raw','BGRX')
    offset=int(b.split(b',')[1])
    def save(y,file):
        raw.crop((0,y,170,y+560)).transpose(Image.Transpose.ROTATE_270).save(file)
    save(offset,root/'shots'/f'{tag}.png')
    save(560-offset,root/'build'/'other.png')
    print(tag, a,b)

def touch(x,y,ex=None,ey=None,steps=24,hold_ms=0):
    ev=lambda t,c,v: struct.pack('<IIHHi',0,0,t,c,v)
    sync=ev(0,0,0)
    down=ev(3,47,0)+ev(3,57,517)+ev(3,48,2)+ev(3,53,x)+ev(3,54,y)+ev(3,58,30)+ev(1,330,1)+ev(1,325,1)+sync
    up=ev(3,47,0)+ev(3,57,-1)+ev(3,58,0)+ev(1,330,0)+ev(1,325,0)+sync
    moves=[]
    if ex is not None:
        if not 1<=steps<=80: raise ValueError('invalid step count')
        moves=[ev(3,53,round(x+(ex-x)*i/steps))+ev(3,54,round(y+(ey-y)*i/steps))+sync for i in range(1,steps+1)]
    seq=[down]+moves+[up]
    def event(n): return 'dd bs=16 count=%d >&3 2>/dev/null; sleep 0.041'%n
    body=[event(9)]
    if hold_ms:
        if not 0<hold_ms<=2000: raise ValueError('invalid hold')
        body.append('sleep %.3f'%(hold_ms/1000))
    if moves: body.append('for n in $(seq 1 %d); do '%steps+event(3)+'; done')
    body.append(event(6))
    cmd='(exec 3>/dev/input/event2; '+'; '.join(body)+')'
    return cmd, b''.join(seq)

def sequence(steps):
    cmds=[]
    data=b''
    tag=trace_id=None
    for step in steps:
        if step.startswith('wait='):
            cmds.append('sleep %.2f'%float(step[5:]))
        elif step.startswith('shot='):
            tag=step[5:]
        elif step.startswith('record='):
            trace_id=step[7:]
            if not re.fullmatch(r'[a-zA-Z0-9_]+',trace_id): raise ValueError('Invalid trace name')
        elif step=='start':
            cmds.append('miniapp_cli start '+appid+' >/dev/null 2>&1')
        elif step=='stats':
            cmds.append("p=$(pidof penpulse); if [ -n \"$p\" ]; then awk '{print $14,$15}' /proc/$p/stat >&2; head -1 /proc/stat >&2; fi")
        elif step in ('trace','trace-compact','trace-pages'):
            probe={'trace':'pp-swap detail','trace-compact':'pp-swap compact','trace-pages':'pp-pages'}[step]
            cmds.append('cd /tmp/penpulse-'+appid+' && (./'+probe+' </dev/null >timings.txt & echo $! >tracepid)')
        else:
            cmd,blob=touch(*map(int,step.split(',')))
            cmds.extend([cmd,'sleep 0.25'])
            data+=blob
    if trace_id and tag: raise ValueError('record and shot must be separate')
    if tag: cmds.append(grab)
    if trace_id: cmds.append('cat /tmp/penpulse-'+appid+'/timings.txt')
    result=run('; '.join(cmds),data,quiet=True,wait=50)
    if tag: frame(tag,result)
    if trace_id: (root/'build'/('trace-'+trace_id+'.txt')).write_bytes(result)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--ip',default=os.environ.get('PEN_IP'))
    p.add_argument('action',choices=['cmd','shot','tap','swipe','probe','install','start','check','upload','seq','times'])
    p.add_argument('args',nargs='*')
    a=p.parse_args()
    if not a.ip: p.error("Specify --ip or PEN_IP")
    host="root@"+a.ip
    auth=['-o','BatchMode=yes','-o','ConnectTimeout=12','-o','StrictHostKeyChecking=yes','-i',str(Path.home()/'.ssh'/'ydpen_ed25519')]
    if os.environ.get('PEN_HOST_KEY_ALIAS'):
        auth.extend(['-o','HostKeyAlias='+os.environ['PEN_HOST_KEY_ALIAS']])
    if a.action=='cmd': run(a.args[0],wait=40)
    if a.action=='shot': frame(a.args[0])
    if a.action in ('tap','swipe'): run(*touch(*map(int,a.args)))
    if a.action=='seq': sequence(a.args)
    if a.action=='times':
        (root/'build'/('trace-'+a.args[0]+'.txt')).write_bytes(run('cat /tmp/penpulse-'+appid+'/timings.txt',quiet=True))
    if a.action=='probe':
        put(root/'build'/'probe','/tmp/pp-probe')
        run('chmod 700 /tmp/pp-probe && /tmp/pp-probe && rm -f /tmp/pp-probe')
    if a.action=='upload': put(a.args[0],a.args[1])
    if a.action=='start': run('miniapp_cli start '+appid)
    if a.action in ('install','check'):
        registry='/userdata/miniapp/data/mini_app/pkg/packages.json'
        path=root/'out'/'PenPulse.amr'
        temp='/userdisk/penpulse-'+appid+'.amr'
        if a.action=='install':
            model=run('cat /proc/cpuinfo; cat /sys/class/graphics/fb0/virtual_size; pidof miniapp',quiet=True)
            if b'1826' not in model or b'172,1120' not in model or not model.splitlines()[-1].isdigit():
                raise SystemExit('设备或小程序运行时状态不匹配')
            put(path,temp)
            run('miniapp_cli install '+temp)
            time.sleep(2)
        import json
        meta=json.loads(run('cat '+registry,quiet=True))
        current=next((i for i in meta['packages'] if i['appid']==appid),None)
        if not current: raise SystemExit('未找到性能监视')
        print(current)
        if path.is_file():
            import zipfile,hashlib
            with zipfile.ZipFile(path) as z:
                files=[n for n in z.namelist() if not n.endswith(('/','.so'))]
                if not re.fullmatch('/userdisk/secondary/miniapp/data/mini_app/pkg/'+appid+'/[ab]/',current['installPath']):
                    raise SystemExit('安装路径异常')
                if not all(re.fullmatch(r'[a-zA-Z0-9_./]+',n) and '..' not in n for n in files):
                    raise SystemExit('包内路径异常')
                hashes=run('cd '+current['installPath']+' && md5sum '+' '.join(files),quiet=True).decode()
                for n in files:
                    if hashlib.md5(z.read(n)).hexdigest()+'  '+n not in hashes:
                        raise SystemExit(n+' 内容暂未更新')
                # Firmware rewrites the module's ELF metadata and filename on install.
                from io import BytesIO
                from elftools.elf.elffile import ELFFile
                local=ELFFile(BytesIO(z.read('libs/libjsapi_penpulse.so')))
                remote=ELFFile(BytesIO(run('cat '+current['installPath']+'libs/libjsapi_penpulse*.so',quiet=True)))
                for section in ['.text','.rodata']:
                    if local.get_section_by_name(section).data()!=remote.get_section_by_name(section).data():
                        raise SystemExit(section+' 代码段内容不匹配')
            if a.action=='install': run('rm -f '+temp)
            print('已核对所有安装文件')

