#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Linux Mint/Ubuntu isolated OBS 32 smoke test. Run under xvfb-run.
Uses bubblewrap, python-xlib and the system OBS SDK/runtime. No network access,
no user OBS configuration, no third-party system plugins. Keeps temp logs.
"""
import os, pathlib, subprocess, sys, time, tempfile, shutil
from Xlib import X, display, protocol

if len(sys.argv) != 2:
    sys.exit("Usage: xvfb-run -a python3 scripts/test-obs-module-smoke.py /path/to/chatterino7-obs.so")
module=pathlib.Path(sys.argv[1]).resolve(strict=True)
root=pathlib.Path(tempfile.mkdtemp(prefix="c7-obs-smoke-"))
print("ISOLATED_ROOT",root,flush=True)
for name in ("home","config","data","cache","runtime","plugins","plugin-data"):
    (root/name).mkdir()
(root/"bundled").mkdir()
for name in ["image-source", "obs-filters", "obs-outputs", "obs-transitions", "obs-ffmpeg", "obs-x264", "rtmp-services"]:
    shutil.copyfile(pathlib.Path("/usr/lib/x86_64-linux-gnu/obs-plugins")/(name+".so"),root/"bundled"/(name+".so"))
(root/"config"/"obs-studio").mkdir()
(root/"config"/"obs-studio"/"user.ini").write_text("[General]\nConfirmOnExit=false\nFirstRun=true\n[Basic]\nConfigOnNewProfile=false\n[BasicWindow]\nSysTrayEnabled=false\n")
theme_dir = os.environ.get("C7_TEST_THEME_DIR")
theme_id = os.environ.get("C7_TEST_THEME_ID")
expected_palette = os.environ.get("C7_TEST_PALETTE")
if theme_dir and theme_id:
    (root/"config"/"obs-studio"/"themes").symlink_to(pathlib.Path(theme_dir).resolve(strict=True), target_is_directory=True)
    with (root/"config"/"obs-studio"/"user.ini").open("a") as ini:
        ini.write("[Appearance]\nTheme="+theme_id+"\nFontScale=10\nDensity=1\n")
(root/"runtime").chmod(0o700)
(root/"plugins"/module.name).symlink_to(module)
(root/"plugin-data"/module.stem).mkdir()
env=os.environ.copy()
env.update(HOME=str(root/"home"), XDG_CONFIG_HOME=str(root/"config"),
           XDG_DATA_HOME=str(root/"data"), XDG_CACHE_HOME=str(root/"cache"),
           XDG_RUNTIME_DIR=str(root/"runtime"), OBS_PLUGINS_PATH=str(root/"plugins"),
           OBS_PLUGINS_DATA_PATH=str(root/"plugin-data"),
           LIBGL_ALWAYS_SOFTWARE="1",
           QT_QPA_PLATFORM="xcb")
# No user account settings, no user profile, no existing session bus.
env.pop("DBUS_SESSION_BUS_ADDRESS",None)
env.pop("CHATTERINO7_OBS_EXPERIMENTAL",None)
marker=root/"config"/"obs-studio"/"plugin_config"/module.stem/"enable-experimental"
marker.parent.mkdir(parents=True)
marker.touch()
logpath=root/"obs.log"
with logpath.open("w") as log:
    command=["bwrap","--die-with-parent","--unshare-pid","--unshare-net","--ro-bind","/","/","--dev-bind","/dev","/dev","--proc","/proc","--bind","/tmp","/tmp",
             "--ro-bind",str(root/"bundled"),"/usr/lib/x86_64-linux-gnu/obs-plugins",
             "--ro-bind",str(root/"bundled"),"/usr/local/lib/obs-plugins",
             "/usr/bin/obs","--multi","--disable-missing-files-check","--verbose"]
    process=subprocess.Popen(command,env=env,stdout=log,stderr=log)
    try:
        deadline=time.monotonic()+60
        while time.monotonic()<deadline and process.poll() is None:
            logs=logpath.read_text(errors="replace")
            if "[Chatterino7] native chat window initialized" in logs:
                break
            if "[Chatterino7] experimental native module disabled" in logs:
                raise RuntimeError("local opt-in marker rejected")
            if "[Chatterino7] initialization failed" in logs:
                raise RuntimeError("module initialization failed")
            time.sleep(.25)
        else:
            raise RuntimeError(f"module not initialized, process status={process.poll()}")
        if expected_palette and "[Chatterino7] host theme: "+expected_palette not in logs:
            raise RuntimeError("OBS palette did not reach the Chatterino theme")
        print("REAL_OBS_DOCK_INITIALIZED",flush=True)
        if expected_palette:
            print("REAL_OBS_PALETTE_MATCH",expected_palette,flush=True)
        d=display.Display()
        proto=d.intern_atom("WM_PROTOCOLS")
        delete=d.intern_atom("WM_DELETE_WINDOW")
        def windows():
            return [(w,w.get_wm_name() or "") for w in d.screen().root.query_tree().children if w.get_attributes().map_state==X.IsViewable]
        def close(w):
            w.send_event(protocol.event.ClientMessage(window=w,client_type=proto,data=(32,[delete,X.CurrentTime,0,0,0])),event_mask=0)
            d.flush()
        time.sleep(1)
        print("WINDOWS",[(w.id,title) for w,title in windows()],flush=True)
        # First-run wizard is not part of the module. Close only this test instance's dialogs.
        for w,title in windows():
            if "Auto-Configuration Wizard" in title:
                close(w)
        time.sleep(.5)
        candidates=[(w,t) for w,t in windows() if t.startswith("OBS ")]
        if not candidates:
            raise RuntimeError("OBS main window not visible")
        close(candidates[0][0])
        deadline=time.monotonic()+25
        while process.poll() is None and time.monotonic()<deadline:
            time.sleep(.5)
            shown=windows()
            if shown and not any(t.startswith("OBS ") for w,t in shown):
                print("WAITING_WINDOWS",[(w.id,t) for w,t in shown],flush=True)
        if process.poll() is None:
            print("EXIT_TIMEOUT_WINDOWS",[(w.id,t) for w,t in windows()],flush=True)
            raise RuntimeError("OBS did not exit")
        rc=process.returncode
        print("REAL_OBS_EXIT_CODE",rc,flush=True)
        logs=logpath.read_text(errors="replace")
        if rc!=0 or "[Chatterino7] chat session stopped" not in logs or "[Chatterino7] native OBS dock registered" not in logs:
            raise RuntimeError("shutdown was not verified")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        print("LOG_PATH",logpath,flush=True)
        print("\n".join(logpath.read_text(errors="replace").splitlines()[-35:]),flush=True)
