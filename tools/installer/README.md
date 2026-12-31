# Building Setup

Use Visual Studio with C++, the Windows SDK, CMake and Python 3.13. Release builds need the original Windows signing profile. Keep the private key off GitHub.

Set `$game` to the clean Steam folder, `$vita` to the extracted PCSA00110 folder and `$iso` to the Xbox 360 disc image. Run from the repository root.

```powershell
cmake -S . -B build-x86 -A Win32
cmake -S . -B build-x64 -A x64 -DEM2DX_BUILD_RENDER64=ON
py -3.13 -m pip install pefile pyinstaller pillow
py -3.13 -m pip install --target build-x86/setup/deps bsdiff4==1.4.4
New-Item -ItemType Directory -Force build-x86/coop
py -3.13 tools/coop_x360.py $iso "$game/InputMappings.xml" build-x86/em2dx_coop.xml --sidecar
py -3.13 tools/coop_hud_x360.py $iso "$game/packfiles/UIhud.pak" build-x86/coop/UIhud.pak
py -3.13 tools/audit_vita_sync.py $vita $game build-x86/setup/vita-sync.json
py -3.13 tools/compare_vita_lua.py $vita $game build-x86/setup/vita-lua.json
py -3.13 tools/prepare_vita_overlay.py $vita $game build-x86/setup build-x86/setup/vita-overlay
Copy-Item build-x86/setup/vita-overlay/vita_scripts.inc src/fixes/vita_scripts.inc
cmake --build build-x86 --config Release --target em2dx dinput8 em2dx_on12 em2dx_options_test
cmake --build build-x64 --config Release --target em2dx_render64
py -3.13 tools/installer/build.py $game 1.0.6
py -3.13 tools/installer/check.py $game
```

Set `EM2DX_REDIST` and `EM2DX_DXREDIST` if the VC++ or June 2010 DirectX installers are elsewhere. Setup checks runtime hashes before packaging.

## Antivirus warnings

Scanners can flag unsigned installers by reputation or machine learning alone. Two things help:

1. Sign it with a code signing certificate. Set `EM2DX_SIGN_CERT` to the certificate's SHA-1 thumbprint and `build.py` signs Setup and the programs inside it. Set `EM2DX_SIGNTOOL` if `signtool.exe` is not on `PATH`, and `EM2DX_TIMESTAMP` to use another timestamp server. This is separate from `release.pub`, which only the updater checks.
2. Report false positives for each release, for example to [Microsoft](https://www.microsoft.com/wdsi/filesubmission) as a software developer.

## Publishing an update

1. Increase the version. Use three numbers from 0 to 255.
2. Build and check Setup. Keep the same signing key and `release.pub`.
3. Create a draft release tagged `v` plus the version.
4. Attach **EM2DX-Setup.exe** and **EM2DX-Setup.sig** from `build-x86/installer-release`.
5. Mark it latest once both files are uploaded.

Changing the installer after signing will break [updates](../../docs/updates.md).
