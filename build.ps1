param(
    [string]$VideoProbe=$env:PEN_VIDEO_PROBE,
    [string]$Python="",
    [switch]$Preview,
    [switch]$Test
)
$ErrorActionPreference='Stop'
if (!$VideoProbe) {
    $base=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    $source=Get-ChildItem -LiteralPath $base -Directory -Filter 'DeepSeek Harness*' | Select-Object -First 1
    if ($source) {
        $VideoProbe=Get-ChildItem -LiteralPath $source.FullName -Directory | ForEach-Object { Join-Path $_.FullName 'video_probe' } | Where-Object { Test-Path -LiteralPath "$_\miniapp-template\ui" } | Select-Object -First 1
    }
}
if (!$Python) { $Python=(Get-Command python.exe -ErrorAction Stop).Source }
$zig=Join-Path $VideoProbe 'tools\zig\ziglang\zig.exe'
$tpl=Join-Path $VideoProbe 'miniapp-template'
$stage=Join-Path $env:LOCALAPPDATA 'PenPulseBuild'
if (!(Test-Path -LiteralPath $zig)) { throw "Pass -VideoProbe <video_probe path>" }
$cc=Join-Path $stage 'zig.exe'
$env:ZIG_LIB_DIR=Join-Path (Split-Path $zig) 'lib'
$env:ZIG_GLOBAL_CACHE_DIR=Join-Path $stage 'cache'
$env:ZIG_LOCAL_CACHE_DIR=Join-Path $stage 'local'
$env:PYTHONUTF8='1'
$env:NODE_PATH=Join-Path $tpl 'node_modules\.pnpm\node_modules'
function Confirm-ProcessSuccess([string]$Step) {
    if ($LASTEXITCODE -ne 0) { throw "Failed: $Step ($LASTEXITCODE)" }
}
Push-Location -LiteralPath $PSScriptRoot
try {
    New-Item -ItemType Directory -Force -Path $stage,$env:ZIG_LOCAL_CACHE_DIR,$env:ZIG_GLOBAL_CACHE_DIR,'build','out','ui\libs','ui\assets','shots' | Out-Null
    if (!(Test-Path -LiteralPath $cc) -or (Get-Item $cc).LastWriteTime -ne (Get-Item $zig).LastWriteTime) {
        Copy-Item -LiteralPath $zig -Destination $cc -Force
    }
    & $Python tools/glyphs.py
    Confirm-ProcessSuccess 'glyphs'
    $flags=@('cc','-target','arm-linux-gnueabihf.2.23','-mcpu=cortex_a7','-std=gnu11','-Os','-Wall','-Wextra','-Ibuild','-Inative','-s')
    $common=@('native/metrics.c','native/control.c','native/draw.c')
    & $cc @flags '-DPANEL_ONLY' @common native/layer.c native/overlay.c native/sensors.c -lm -o ui/assets/penpulse
    Confirm-ProcessSuccess 'overlay'
    & $cc @flags -isystem "$tpl\jsapi\iot-miniapp-sdk\include" -shared -fPIC -fvisibility=hidden @common native/screen.c native/bridge.c native/processes.c native/sensors.c -ldl -lm -o ui/libs/libjsapi_penpulse.so
    Confirm-ProcessSuccess 'QuickJS module'
    & node.exe tools/package.cjs "$tpl\aiot-vue-cli"
    Confirm-ProcessSuccess 'package'
    if ($Preview) {
        & $cc cc -Ibuild -Inative -O2 -Wall -Wextra native/screen.c native/draw.c test/preview.c -o build/layout.exe
        Confirm-ProcessSuccess 'preview'
        & .\build\layout.exe
        Confirm-ProcessSuccess 'test render'
        & $Python tools/preview.py
        Confirm-ProcessSuccess 'preview capture'
    }
    if ($Test) {
        & node.exe test/scroll.cjs
        Confirm-ProcessSuccess 'scroll gestures'
        & $cc cc -DOFFLINE_TEST -Ibuild -Inative -O2 -Wall -Wextra native/screen.c native/draw.c native/layer.c native/metrics.c native/processes.c native/sensors.c test/offline.c -o build/offline.exe
        Confirm-ProcessSuccess 'offline tests'
        & .\build\offline.exe
        Confirm-ProcessSuccess 'native tests'
        & $cc cc -DOFFLINE_TEST -Inative -O2 -Wall -Wextra native/metrics.c native/sensors.c test/power_replay.c -o build/power_replay.exe
        Confirm-ProcessSuccess 'power replay build'
        & .\build\power_replay.exe test/power-steps.csv test/power-full.csv test/power-light.csv
        Confirm-ProcessSuccess 'power replay'
        & $Python test/verify.py
        Confirm-ProcessSuccess 'verification'
    }
    Get-Item -LiteralPath 'out/PenPulse.amr' | Format-Table Name,Length,LastWriteTime
} finally {
    Pop-Location
}
