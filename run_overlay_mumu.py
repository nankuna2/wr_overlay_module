import frida, subprocess, sys, time

ADB = r"C:\Program Files\Netease\MuMuPlayer\nx_main\adb.exe"
dev = frida.get_device_manager().add_remote_device("127.0.0.1:27042")
pid = int(sys.argv[1]) if len(sys.argv) > 1 else 5223
session = dev.attach(pid)

js = """
var m = Process.findModuleByName('libwroverlay_x64_v18.so');
if (!m) {
    m = Module.load('/data/local/tmp/libwroverlay_x64_v18.so');
}
var renderPtr  = m.getExportByName('WROverlay_RenderFrame');
var touchPtr   = m.getExportByName('WROverlay_OnMotionEvent');
var setSizePtr = m.getExportByName('WROverlay_SetInputSize');
var popTapPtr  = m.getExportByName('WROverlay_PopCastTap');
var renderFn   = new NativeFunction(renderPtr,  'void', ['pointer', 'pointer']);
var touchFn    = new NativeFunction(touchPtr,   'void', ['pointer']);
var setSizeFn  = new NativeFunction(setSizePtr, 'void', ['float', 'float']);
var popTapFn   = new NativeFunction(popTapPtr,  'int',  ['pointer', 'pointer']);
var tapBuf     = Memory.alloc(8);
setSizeFn(1600.0, 900.0);

rpc.exports = {
    polltap: function() {
        if (popTapFn(tapBuf, tapBuf.add(4)) !== 0) {
            return [tapBuf.readFloat(), tapBuf.add(4).readFloat()];
        }
        return null;
    }
};

var swapAddr = Process.getModuleByName('libEGL.so').getExportByName('eglSwapBuffers');
Interceptor.attach(swapAddr, {
    onEnter: function(args) {
        renderFn(args[0], args[1]);
    }
});

var initMotionAddr = Process.getModuleByName('libinput.so').getExportByName('_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE');
Interceptor.attach(initMotionAddr, {
    onEnter: function(args) {
        this.ev = args[0];
    },
    onLeave: function(retval) {
        if (this.ev && !this.ev.isNull()) {
            touchFn(this.ev);
        }
    }
});

send({ok: true, pid: Process.id, base: m.base.toString(), swap: swapAddr.toString(), touch: initMotionAddr.toString()});
"""

script = session.create_script(js)
script.on('message', lambda m, d: print("FRIDA:", m, flush=True))
script.load()
print("Overlay active on PID", pid, "- keeping session alive...", flush=True)
while True:
    tap = script.exports_sync.polltap()
    if tap:
        x, y = int(round(tap[0])), int(round(tap[1]))
        subprocess.Popen([ADB, "-s", "127.0.0.1:16384", "shell", "input", "tap", str(x), str(y)])
    time.sleep(0.015)
