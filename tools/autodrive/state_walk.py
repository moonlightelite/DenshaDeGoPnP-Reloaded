import struct, subprocess, time, os, sys
P = int(sys.argv[1]) if len(sys.argv) > 1 else 0; DISP=":0"
def r(a,f="<I"):
    with open(f"/proc/{P}/mem","rb",buffering=0) as m:
        m.seek(a); return struct.unpack(f,m.read(struct.calcsize(f)))[0]
def menu_type():
    try:
        wp = r(0x219148)
        if not wp: return -1
        with open(f"/proc/{P}/mem","rb",buffering=0) as m:
            m.seek(wp); return struct.unpack("<H",m.read(2))[0]
    except OSError: return -99
def key(k):
    subprocess.run(["xdotool","key",k],env=dict(os.environ,DISPLAY=DISP)); time.sleep(0.8)
def wait_type(t, n=40, what=""):
    for i in range(n):
        m = menu_type()
        if m == t: return True
        time.sleep(0.5)
    print(f"TIMEOUT waiting type {t} (got {menu_type()}) {what}"); return False
def wait(fn, n=60, what=""):
    for i in range(n):
        if fn(): return True
        time.sleep(0.5)
    print(f"TIMEOUT {what}"); return False
WID = subprocess.run(["xdotool","search","--class","dgf_cr.new"],capture_output=True,text=True,env=dict(os.environ,DISPLAY=DISP)).stdout.split()
subprocess.run(["xdotool","windowfocus",WID[0]],env=dict(os.environ,DISPLAY=DISP))
print("state:", menu_type())
# title -> line list
wait_type(0,60,"title"); key("Return")
wait_type(11,60,"linelist"); 
for i in range(4):
    key("Right")
    t = menu_type()
    if t == 15: print("conductor sel", t); break
if menu_type() != 15:
    print("WARN: line list at", menu_type())
key("Return")       # -> StartCheck (menu-less)
wait(lambda: menu_type()==-1 or True, 2)
key("backslash"); time.sleep(0.5)
key("Return")       # accept
seen = wait(lambda: r(0x6d32f8,"<i") in (2,3) and r(0x6d32f0,"<i")==1, 60, "conductor-accept")
for i in range(9): key("bracketleft")
time.sleep(6)
print("FINAL mode", r(0x6d32f8,"<i"), "autorun", r(0x6d32f0,"<i"), "rd", round(r(0x6f0454,"<f"),1), "sp", round(r(0x6d2470,"<f"),1))
