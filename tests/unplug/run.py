import socket,subprocess,sys,time,os
name,extra=sys.argv[1],sys.argv[2]
hub=len(sys.argv)>3; at=",port=1.1" if hub else ""
m=f"/tmp/lyte-{name}.sock"
q=subprocess.Popen(["qemu-system-aarch64","-M","virt,gic-version=2","-cpu","cortex-a72","-smp","2","-m","512","-kernel","Image","-initrd","i.cpio","-append","console=ttyAMA0 isolcpus=1 nohz_full=1 loglevel=5 "+extra,"-audiodev","none,id=a","-device","qemu-xhci,id=x",*(["-device","usb-hub,bus=x.0,port=1"] if hub else []),"-device","usb-audio,audiodev=a,id=dac,bus=x.0"+at,"-nic","none","-display","none","-monitor",f"unix:{m},server,nowait","-serial","stdio","-no-reboot"],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL)
import threading
time.sleep(1)
last=[time.time()]
def stuck():
    while time.time()-last[0]<14: time.sleep(1)
    s2=s
    for i in range(3):
        s2.sendall(b"info registers -a\n"); time.sleep(.7)
    s2.settimeout(.5); b=b""
    try:
        while True: b+=s2.recv(65536)
    except Exception: pass
    open(name+".regs","wb").write(b); open(name+".log","a").write("STUCK\n"); q.kill()

s=socket.socket(socket.AF_UNIX); s.connect(m); log=open(name+".log","w"); threading.Thread(target=stuck,daemon=True).start()
for l in q.stdout:
    last[0]=time.time(); l=l.decode(errors="replace").rstrip(); log.write(l+"\n"); log.flush()
    if l=="PULL": time.sleep(.3); s.sendall(b"device_del dac\n")
    if l=="PLUG": s.sendall(("device_add usb-audio,audiodev=a,id=dac,bus=x.0"+at+"\n").encode())
q.wait(); os._exit(0)
