"""Exercise an unmodified portable ZIP on Windows, with only system PATH and synthetic files.

Uses fresh shelves selected by the shipped portable.flag. No clipboard writes, personal files or UI in other applications.
Requires psutil and pywin32. Pass --idle 60 or higher for acceptance measurements.
"""
from argparse import ArgumentParser
import hashlib
import ctypes
import json
import os
from pathlib import Path
import subprocess
import time
import zipfile

import psutil
import win32api
import win32con
import win32file
import win32gui
import win32process

get_prop = ctypes.WinDLL("user32").GetPropW
get_prop.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p]
get_prop.restype = ctypes.c_void_p

# Request physical client sizes when comparing the Windows highlights at high DPI.
try:
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
except AttributeError:
    pass

p = ArgumentParser()
p.add_argument("archive", type=Path)
p.add_argument("work", type=Path)
p.add_argument("--samples", type=Path, default=Path(__file__).resolve().parents[1]/"samples")
p.add_argument("--idle", type=int, default=60)
p.add_argument("--rounds", type=int, default=3)
p.add_argument("--tray", action="store_true", help="Also time a second idle interval with a real tray icon and hidden window.")
p.add_argument("--contention", action="store_true", help="Exercise transient index locks with a non-sharing reader.")
a = p.parse_args()
if a.rounds<1 or a.idle<0:
    p.error("Use at least one merge and a nonnegative idle duration.")
work = a.work.resolve()
work.mkdir(parents=True, exist_ok=False)
scratch = work/"isolated-temp"
scratch.mkdir()
env = {k:v for k,v in os.environ.items() if not k.upper().startswith(
       ("QT", "QML", "CMAKE", "MINGW", "VIRTUAL_ENV", "PYTHON", "GCC_"))}
env.update(PATH=os.pathsep.join([str(Path(os.environ["SystemRoot"])/"System32"), os.environ["SystemRoot"]]),
           TEMP=str(scratch), TMP=str(scratch))
source = a.samples.resolve()


def demand(condition, label):
    if not condition:
        raise RuntimeError(label)


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


checksum = digest(a.archive)
demand(checksum == Path(str(a.archive)+".sha256").read_text("ascii").split()[0].lower(), "SHA-256")
inputs = [source/"试卷 01.png", source/"试卷 02.jpg"]
original = list(map(digest, inputs))
with zipfile.ZipFile(a.archive) as z:
    files = {x.filename:x.file_size for x in z.infolist() if not x.is_dir()}
    demand(z.testzip() is None, "ZIP CRC")
    demand(len(files)==sum(not x.is_dir() for x in z.infolist()), "duplicate archive names")
    for name in z.namelist():
        demand(name.startswith("YFBox/") and not any(x in name.lower() for x in
            ["..",":","\\","support/","yfboxdata", "test.exe",".pdb","__pycache__","soffice","private","index.json",".log"]), name)
    for leaf in ["YFBox.exe","YFBoxOffice.exe","YFBoxTools.exe","YFBoxAssist.exe","portable.flag","LICENSE","Qt6Core.dll","Qt6Gui.dll","Qt6Widgets.dll",
                 "platforms/qwindows.dll","imageformats/qjpeg.dll","imageformats/qwebp.dll","imageformats/qtiff.dll",
                 "imageformats/qgif.dll","imageformats/qico.dll","qt.conf","licenses/NOTICE.txt"]:
        demand("YFBox/"+leaf in files, "incomplete archive: "+leaf)
    members = {name:hashlib.sha256(z.read(name)).hexdigest() for name in files}
    prefix="YFBox/Components/"
    bundle={name.removeprefix(prefix):members[name] for name in members if name.startswith(prefix)}
    if bundle:
        pins={"dbe9e5fd2a90248a84dc8dd069de860ed5b2912d9aa1d6a10411a7cf5337e063":357,
              "0b2cabacf4b7e1174eb990a2f56f65a23df8b595a806a096432229a4c0a5b7cf":328}
        count=pins.get(bundle.pop("manifest.json"))
        demand(count is not None, "manifest")
        demand(bundle==json.loads(z.read(prefix+"manifest.json")) and len(bundle)==count,"component bytes")

report = {"archive": a.archive.name, "sha256":checksum, "bytes":a.archive.stat().st_size,
          "unpacked_bytes":sum(files.values()), "file_count":len(files),
          "files":files, "processes":[], "idle_seconds":a.idle, "contention":a.contention}
print(json.dumps({k:v for k,v in report.items() if k!="files"}),flush=True)


def extract(key):
    dest = work/key
    dest.mkdir()
    with zipfile.ZipFile(a.archive) as z:
        z.extractall(dest)
    for key, sha in members.items():
        demand(digest(dest/key)==sha, "extracted file mismatch")
    return dest/"YFBox"


def hwnd_for(pid, visible=True):
    matches=[]
    def check(hwnd, _):
        if win32process.GetWindowThreadProcessId(hwnd)[1] == pid and (not visible or win32gui.IsWindowVisible(hwnd)):
            if get_prop(hwnd,"YFBox.MainWindow"):
                matches.append(hwnd)
        return True
    win32gui.EnumWindows(check, None)
    return matches[0] if matches else None


def wait_for(predicate, seconds, label):
    start = time.monotonic()
    value = predicate()
    while not value and time.monotonic()-start < seconds:
        time.sleep(.04)
        value = predicate()
    demand(value, label)
    return value


def modules(pid, directory):
    handle=win32api.OpenProcess(win32con.PROCESS_QUERY_INFORMATION|win32con.PROCESS_VM_READ,False,pid)
    found=[]
    try:
        for mod in win32process.EnumProcessModules(handle):
            path=Path(win32process.GetModuleFileNameEx(handle,mod))
            if path.name.lower().startswith(("qt6","qwindows","qjpeg","libwinpthread","libstdc++","libgcc_s")):
                demand(path.is_relative_to(directory),"runtime outside package: "+path.name)
                found.append(path.name)
    finally:
        handle.Close()
    demand("qwindows.dll" in found and "Qt6Widgets.dll" in found, "loaded Qt Windows runtime")
    return sorted(found)


def edge_for(pid):
    matches=[]
    def check(hwnd, _):
        if (win32process.GetWindowThreadProcessId(hwnd)[1] == pid and win32gui.IsWindowVisible(hwnd)
                and "贴边接收条" in win32gui.GetWindowText(hwnd)):
            matches.append(hwnd)
        return True
    win32gui.EnumWindows(check,None)
    return matches[0] if len(matches)==1 else None


def launch(root, *args, tray=False):
    start = subprocess.STARTUPINFO()
    start.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    start.wShowWindow = win32con.SW_SHOWNOACTIVATE
    flags=[] if tray else ["--no-tray"]
    return subprocess.Popen([root/"YFBox.exe",*flags,*args],cwd=scratch,env=env,
                            creationflags=subprocess.CREATE_NO_WINDOW,startupinfo=start)


def wait_main(child, seconds, label):
    def visible():
        code = child.poll()
        if code is not None:
            raise RuntimeError(f"{label} process exited with code 0x{code & 0xffffffff:08x}")
        return hwnd_for(child.pid)
    return wait_for(visible, seconds, label)


def normal_exit(child):
    handle = hwnd_for(child.pid,False)
    if handle:
        win32gui.PostMessage(handle, win32con.WM_CLOSE, 0, 0)
    demand(child.wait(timeout=12)==0, "exit code")


def stop_if_left(child):
    # The Popen handle belongs only to the test executable started here.
    if child.poll() is None:
        child.terminate()
        child.wait(timeout=10)


def index(root):
    return root/"YFBoxData"/"shelf-v1"/"index.json"


def rows(root):
    file=index(root)
    if not file.exists():
        return []
    if a.contention:
        with file.open("rb") as reader:
            # Deliberately block one or more atomic commit attempts.
            time.sleep(.012)
            return json.load(reader)["items"]
    # Observing a live index must not itself block QSaveFile's atomic replace.
    share=win32con.FILE_SHARE_READ | win32con.FILE_SHARE_WRITE | win32con.FILE_SHARE_DELETE
    handle=win32file.CreateFile(str(file),win32con.GENERIC_READ,share,None,
                                win32con.OPEN_EXISTING,win32con.FILE_ATTRIBUTE_NORMAL,None)
    try:
        size=win32file.GetFileSize(handle)
        demand(0<size<=16*1024*1024,"index size")
        code,raw=win32file.ReadFile(handle,size)
        demand(code==0 and len(raw)==size,"complete index snapshot")
        return json.loads(raw)["items"]
    finally:
        handle.Close()


def sample(root, key, args, idle=0):
    start=time.perf_counter()
    tray = a.tray and idle>0
    child=launch(root,*(["--main"] if tray else []),*args,tray=tray)
    ps=psutil.Process(child.pid)
    hist=[]
    visible=complete=None
    try:
        while True:
            demand(child.poll() is None, f"{key} exited at startup: {child.returncode}")
            now=time.perf_counter()-start
            mem=ps.memory_info()
            hist.append((round(now,4),mem.rss,mem.private,mem.peak_wset))
            if visible is None and hwnd_for(child.pid):
                visible=now
            if idle:
                if visible is not None and now-visible>=idle:
                    break
            else:
                if complete is None and index(root).exists() and len(rows(root))==3:
                    complete=now
                if complete is not None and now>=complete+.6 and visible is not None:
                    break
            demand(now<idle+35,f"{key} timed out after {now:.1f} seconds")
            time.sleep(.2 if idle else .008)
        info=ps.memory_info()
        cpu=ps.cpu_times()
        loaded=modules(child.pid,root)
        data={"run":key,"startup_to_window_s":round(visible,3),"samples":len(hist),
              "elapsed_s":round(now,3),"cpu_user_kernel_s":round(cpu.user+cpu.system,3),
              "last_working_set":info.rss,"last_private":info.private,
              "observed_peak":max(r[1] for r in hist),"peak_wset":info.peak_wset,
              "peak_private":info.peak_pagefile,"runtime":loaded,"tray":tray}
        if not idle:
            data["three_items_ready_s"]=round(complete,3)
            items=rows(root)
            folder=index(root).parent/"files"
            demand(len(items)==3 and items[-1]["kind"]=="result","merge records")
            actual=[]
            for row,requested in zip(items[:2],args[1:]):
                demand(row["kind"] in ("copy","reference"),"original record type")
                if row["kind"]=="reference":
                    path=Path(row["source"])
                    demand(path.samefile(requested),"reference to different source")
                else:
                    path=folder/row["name"]
                    demand(not path.samefile(requested),"copy alias")
                actual.append(digest(path))
            demand(actual==list(map(digest,args[1:])),"source and result order")
            demand((folder/items[-1]["name"]).read_bytes().startswith(b"%PDF-"), "valid PDF header")
            demand("qjpeg.dll" in loaded,"JPEG plugin")
        else:
            demand(not rows(root),"empty isolated shelf")
        print(json.dumps(data),flush=True)
        report["processes"].append(data)
        (work/(key+".csv")).write_text("elapsed_s,working_set,private,peak_working_set\n"+
              "".join(",".join(map(str,r))+"\n" for r in hist),"ascii")
        if not tray:
            normal_exit(child)
        else:
            win32gui.PostMessage(hwnd_for(child.pid),win32con.WM_CLOSE,0,0)
            wait_for(lambda:not hwnd_for(child.pid),8,"hide to tray")
            before=ps.cpu_times()
            start=time.perf_counter()
            hist=[]
            while True:
                demand(child.poll() is None and not hwnd_for(child.pid),"unexpected tray exit or restore")
                now=time.perf_counter()-start
                mem=ps.memory_info()
                hist.append((round(now,4),mem.rss,mem.private,mem.peak_wset))
                if now>=idle:
                    break
                time.sleep(.2)
            after=ps.cpu_times()
            data={"run":"hidden","elapsed_s":round(now,3),"samples":len(hist),
                  "last_working_set":mem.rss,"last_private":mem.private,"observed_peak":max(r[1] for r in hist),
                  "cpu_user_kernel_s":round(after.user+after.system-before.user-before.system,3)}
            report["processes"].append(data)
            print(json.dumps(data),flush=True)
            (work/"hidden.csv").write_text("elapsed_s,working_set,private,peak_working_set\n"+
                    "".join(",".join(map(str,r))+"\n" for r in hist),"ascii")
            other=launch(root)
            try:
                demand(other.wait(timeout=8)==0,"reveal from tray via second launch")
                wait_for(lambda:hwnd_for(child.pid),8,"hidden window did not return")
            finally:
                stop_if_left(other)
            # This optional tray sample is a disposable process in a fresh,
            # empty, test-only data directory. Normal tray exit is covered
            # separately by desktop_test, which can trigger the menu directly.
            demand(not rows(root),"tray test not empty")
            stop_if_left(child)
            report["tray_restored"]=True
    finally:
        stop_if_left(child)


def edge_sample(root, idle):
    """Pristine tray launch. No clicks, focus changes or clipboard access."""
    start=time.perf_counter()
    child=launch(root,tray=True)
    history=[]
    try:
        ps=psutil.Process(child.pid)
        grip=wait_for(lambda:edge_for(child.pid),15,"edge not present on desktop")
        ready=time.perf_counter()
        left,top,right,bottom=win32gui.GetWindowRect(grip)
        demand((right-left)<=(bottom-top)/3 and right-left>=8 and bottom-top>=72,"default grip size")
        demand(win32gui.GetWindowLong(grip,win32con.GWL_EXSTYLE)&win32con.WS_EX_TOPMOST,"grip topmost")
        demand(hwnd_for(child.pid,False) and not hwnd_for(child.pid),"main not hidden")
        before=ps.cpu_times()
        while True:
            elapsed=time.perf_counter()-ready
            m=ps.memory_info()
            history.append((round(elapsed,4),m.rss,m.private,m.peak_wset))
            demand(child.poll() is None and edge_for(child.pid)==grip and not hwnd_for(child.pid),"edge state changed")
            if elapsed>=idle:break
            time.sleep(.2)
        cpu=ps.cpu_times()
        loaded=modules(child.pid,root)
        demand(not ps.children(recursive=True),"unexpected background converter")
        data={"run":"edge","startup_to_window_s":round(ready-start,4),
              "elapsed_s":round(elapsed,3),"samples":len(history),"pixels":[right-left,bottom-top],
              "cpu_user_kernel_s":round(cpu.user+cpu.system-before.user-before.system,4),
              "last_working_set":m.rss,"last_private":m.private,
              "observed_peak":max(x[1] for x in history),"peak_wset":m.peak_wset,
              "peak_private":m.peak_pagefile,"runtime":loaded,"children":0}
        (work/"edge.csv").write_text("elapsed_s,working_set,private,peak_working_set\n"+
            "".join(",".join(map(str,row))+"\n" for row in history),"ascii")
        demand(not rows(root),"unexpected data")
        print(json.dumps(data),flush=True)
        report["processes"].append(data)
        demand((root/"YFBoxData"/"shelf-v1").is_dir(),"portable.flag was ignored")
        # This process owns only the new, empty fixture shelf. A second
        # launch must restore the existing main window without locking up.
        other=launch(root)
        try:
            demand(other.wait(timeout=10)==0,"second instance did not acknowledge")
            wait_for(lambda:hwnd_for(child.pid),8,"reveal from cold edge")
        finally:
            stop_if_left(other)
        report["edge_restored"]=True
    finally:
        stop_if_left(child)


if a.idle>0 and a.tray:
    edge_sample(extract("edge"), a.idle)
for i in range(a.rounds):
    key="merge-"+str(i+1)
    root=extract(key)
    sample(root,key,["--merge",*(inputs if i%2==0 else inputs[::-1])])

# Simulate OS interruption only on a copy that lives in the fresh test folder.
current=index(root).read_bytes()
proc=launch(root)
try:
    wait_main(proc, 10, "restart")
    other=launch(root)
    try:
        demand(other.wait(timeout=8)==0, "second instance should reveal the first")
        demand(proc.poll() is None, "wrong process exited")
    finally:
        stop_if_left(other)
    proc.terminate()
    proc.wait(timeout=8)
finally:
    stop_if_left(proc)
proc=launch(root)
try:
    wait_main(proc, 12, "restart after interruption")
    demand(current==index(root).read_bytes(),"index changed after abnormal stop")
    normal_exit(proc)
finally:
    stop_if_left(proc)
print("PASS: single instance and restart after interruption",flush=True)
report.update(single_instance=True,restart_after_interruption=True)
if a.tray:
    # Exercise cold lazy creation of the main window with a populated shelf.
    saved = index(root).read_bytes()
    resident = launch(root, tray=True)
    try:
        wait_for(lambda:edge_for(resident.pid), 15, "resume to grip")
        demand(not hwnd_for(resident.pid), "unexpected restored main")
        other = launch(root)
        try:
            demand(other.wait(timeout=10)==0, "reopen populated station")
        finally:
            stop_if_left(other)
        wait_main(resident, 12, "populated lazy restore")
        demand(saved == index(root).read_bytes() and len(rows(root))==3, "history changed on reveal")
        report["restored_with_files"] = True
        print("PASS: populated edge launch and second-instance restore, index unchanged",flush=True)
    finally:
        stop_if_left(resident)
if a.idle>0:
    sample(extract("idle"),"idle",[],a.idle)
demand(list(map(digest,inputs))==original,"input bytes changed")
report["originals_unchanged"]=True
(work/"performance.json").write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding="utf8")
print("PASS: isolated PATH, local DLLs, byte comparison, visible native window and exit.",flush=True)
