"""Exercise the x86 graphics proxy in fresh processes without launching the game."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

proxy = Path(__file__).resolve().parents[1] / "build-x86/src/loader/Release/d3d9.dll"
shell = Path(os.environ["WINDIR"]) / "SysWOW64/WindowsPowerShell/v1.0/powershell.exe"
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    shutil.copy2(proxy, folder)
    script = folder / "probe.ps1"
    script.write_text(r'''
$ErrorActionPreference = "Stop"
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Probe {
    [DllImport(@"$PSScriptRoot\d3d9.dll")] public static extern IntPtr Direct3DCreate9(uint sdk);
    [DllImport(@"$PSScriptRoot\d3d9.dll")] public static extern uint EM2DXBootReady();
}
"@
$api = [Probe]::Direct3DCreate9(32)
if ($api -eq [IntPtr]::Zero) { exit 10 }
if ($args[0] -eq 'ready') { [Probe]::EM2DXBootReady() }
[void][Runtime.InteropServices.Marshal]::Release($api)
''')

    def launch(mode, expected, pending):
        result = subprocess.check_output(
            [shell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, mode],
            text=True,
        )
        assert result.strip() == expected, result
        assert marker.exists() == pending

    marker = folder / "em2dx_boot_recovery.flag"
    log = folder / "em2dx.log"
    frame = "DX9_BRIDGE: frame=121 dt=1.00ms draws=6 rec=0 tris=12 shm=1\n"
    stalled = "NI_ON12: interop=00000000\n" + frame * 2
    log.write_text(stalled + "NI_TITLE: credit=1\n")
    launch("ready", "1", False)
    launch("interrupt", "", True)
    launch("ready", "2", True)
    marker.unlink()
    log.write_text(stalled)
    launch("ready", "2", True)
    print("Boot recovery passed")
