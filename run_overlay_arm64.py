import frida, os, re, subprocess, sys, time

ADB = r"C:\Program Files\Netease\MuMuPlayer\nx_main\adb.exe"
SO_LOCAL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "libwroverlay.so")
PKG = "com.riotgames.league.wildriftvn"

def run_adb(serial, *args):
    env = os.environ.copy()
    env.setdefault("ADB_VENDOR_KEYS", r"C:\Users\Administrator\.android\adbkey")
    cmd = [ADB] + (["-s", serial] if serial else []) + list(args)
    return subprocess.check_output(cmd, text=True, stderr=subprocess.STDOUT, env=env).strip()

def detect_arm64_serial():
    if len(sys.argv) > 1 and not sys.argv[1].isdigit():
        return sys.argv[1]
    out = run_adb(None, "devices")
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            s = parts[0]
            if not s.startswith("127.0.0.1:") and not s.startswith("emulator-"):
                return s
    raise RuntimeError(f"No authorized physical ARM64 device found in:\n{out}")

def main():
    serial = detect_arm64_serial()
    print(f"[ARM64] Device: {serial}", flush=True)

    wm_out = run_adb(serial, "shell", "wm", "size")
    m = re.search(r"(\d+)x(\d+)", wm_out.splitlines()[-1])
    w, h = (int(m.group(1)), int(m.group(2))) if m else (2480, 1116)
    in_w, in_h = (max(w, h), min(w, h))
    print(f"[ARM64] Screen landscape input size: {in_w}x{in_h}", flush=True)

    remote_so = f"/data/local/tmp/libwroverlay_arm64_{int(time.time()) % 10000}.so"
    run_adb(serial, "push", SO_LOCAL, remote_so)
    run_adb(serial, "shell", f"su -c 'chmod 755 {remote_so} && chcon u:object_r:system_lib_file:s0 {remote_so}'")
    print(f"[ARM64] Pushed {remote_so}", flush=True)

    pid_str = run_adb(serial, "shell", f"pidof {PKG}")
    if not pid_str:
        raise RuntimeError(f"{PKG} is not running on {serial}")
    pid = int(pid_str.split()[0])
    print(f"[ARM64] Target PID: {pid}", flush=True)

    fpid = run_adb(serial, "shell", "su -c 'pidof frida-server || true'")
    if not fpid:
        print("[ARM64] Starting /data/local/tmp/frida-server as root...", flush=True)
        run_adb(serial, "shell", "su -c 'nohup /data/local/tmp/frida-server -l 0.0.0.0:27042 >/dev/null 2>&1 &'")
        time.sleep(1.5)

    run_adb(serial, "forward", "tcp:27043", "tcp:27042")
    try:
        dev = frida.get_device_manager().add_remote_device("127.0.0.1:27043")
        sess = dev.attach(pid)
    except Exception:
        dev = frida.get_usb_device(timeout=5)
        sess = dev.attach(pid)

    js = f"""
    var m = Module.load('{remote_so}');
    var renderPtr  = m.getExportByName('WROverlay_RenderFrame');
    var touchPtr   = m.getExportByName('WROverlay_OnMotionEvent');
    var setSizePtr = m.getExportByName('WROverlay_SetInputSize');
    var setBasePtr = m.getExportByName('WROverlay_SetBases');
    var skillUpPtr = m.getExportByName('WROverlay_OnSkillUIUpdate');
    var camPrePtr  = m.getExportByName('WROverlay_OnCameraPreUpdate');
    var camUpPtr   = m.getExportByName('WROverlay_OnCameraUpdate');

    var renderFn   = new NativeFunction(renderPtr,  'void', ['pointer', 'pointer']);
    var touchFn    = new NativeFunction(touchPtr,   'void', ['pointer']);
    var setSizeFn  = new NativeFunction(setSizePtr, 'void', ['float', 'float']);
    var setBaseFn  = new NativeFunction(setBasePtr, 'void', ['pointer', 'pointer', 'pointer']);
    var skillUpFn  = new NativeFunction(skillUpPtr, 'void', ['pointer']);
    var camPreFn   = new NativeFunction(camPrePtr,  'void', []);
    var camUpFn    = new NativeFunction(camUpPtr,   'void', []);

    var il2Mod = Process.findModuleByName('libil2cpp.so');
    var uniMod = Process.findModuleByName('libunity.so');
    var feMod  = Process.findModuleByName('libFEProj.so');
    setBaseFn(il2Mod ? il2Mod.base : ptr(0), uniMod ? uniMod.base : ptr(0), feMod ? feMod.base : ptr(0));
    setSizeFn({float(in_w)}, {float(in_h)});

    var swapAddr = Process.getModuleByName('libEGL.so').getExportByName('eglSwapBuffers');
    Interceptor.attach(swapAddr, {{
        onEnter: function(args) {{
            renderFn(args[0], args[1]);
        }}
    }});

    var initMotionAddr = Process.getModuleByName('libinput.so').findExportByName('_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE');
    if (initMotionAddr) {{
        Interceptor.attach(initMotionAddr, {{
            onEnter: function(args) {{ this.ev = args[0]; }},
            onLeave: function(retval) {{
                if (this.ev && !this.ev.isNull()) touchFn(this.ev);
            }}
        }});
    }}

    var il2 = Process.findModuleByName('libil2cpp.so');
    var skillHooked = false;
    if (il2) {{
        var updAddr = il2.base.add(0x6541E60);
        Interceptor.attach(updAddr, {{
            onLeave: function(retval) {{
                if (this.self && !this.self.isNull()) skillUpFn(this.self);
            }},
            onEnter: function(args) {{
                this.self = args[0];
            }}
        }});
        var fovUpdAddr = il2.base.add(0x7D7A51C);
        Interceptor.attach(fovUpdAddr, {{
            onEnter: function(args) {{
                camPreFn();
            }},
            onLeave: function(retval) {{
                camUpFn();
            }}
        }});
        skillHooked = true;
    }}

    send({{ok: true, pid: Process.id, base: m.base.toString(), swap: swapAddr.toString(), touch: initMotionAddr ? initMotionAddr.toString() : null, skillHooked: skillHooked}});
    """
    sc = sess.create_script(js)
    sc.on("message", lambda msg, d: print("FRIDA:", msg, flush=True))
    sc.load()
    print(f"[ARM64] Active on PID {pid} ({in_w}x{in_h}) - keeping session alive...", flush=True)
    while True:
        time.sleep(1)

if __name__ == "__main__":
    main()
