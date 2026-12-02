# majistic-nx: package the Switch NRO, configs, shader cache, and optional game files for SD card deployment.
#
# Output structure (out/switch_packages/<date>_<time>_<name>/):
#   COPY_TO_SD_switch_majistic-nx/
#     majistic-nx.nro      Switch executable (everyday or release build)
#     majin.toml           active config read by the NRO (renut.toml if MAJIN_BUILTIN_CONFIG=OFF)
#     configs/             alternative profiles (majin_play.toml, majin_profile.toml)
#     deko3d_glsl.bin      pre-translated GLSL package (from app/out/renut_switch_release/sd/ or renut_switch/)
#     deko3d_shaders.bin   precompiled DKSH variant cache (out/deko3d_shaders/deko3d_shaders.bin)
#     game_root/           extracted PAL 0.0.0.3 disc files (only when -GameRoot is passed)
#   majistic-nx.elf        unstripped ELF matching the NRO (for Switch CPU profiler symbolication)
#   README.txt
#
# Usage:
#   powershell -File tools/package_switch.ps1 [-Name stage4] [-Build app\out\switch] [-GameRoot "<game-data>"]
param(
    [string]$Name = "stage4",
    [string]$Build = "app\out\switch",
    [string]$Notes = "",
    [string]$GameRoot = "",
    [string]$Guard = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$b = Join-Path $root $Build
$nro = Join-Path $b "renut.nro"
$elf = Join-Path $b "renut"
if (-not (Test-Path $nro)) { throw "no NRO at $nro" }

$stamp = Get-Date -Format "yyyy-MM-dd_HHmm"
$out = Join-Path $root "out\switch_packages\${stamp}_$Name"
$sd = Join-Path $out "COPY_TO_SD_switch_majistic-nx"
New-Item -ItemType Directory -Force $sd, (Join-Path $sd "configs"), (Join-Path $sd "game_root") | Out-Null

Copy-Item $nro (Join-Path $sd "majistic-nx.nro")
$dist = Join-Path $root "dist\switch\majistic-nx"
$builtin = Select-String -Path (Join-Path $b "CMakeCache.txt") -Pattern "^MAJIN_BUILTIN_CONFIG:BOOL=ON" -Quiet
$cfgName = if ($builtin) { "majin.toml" } else { "renut.toml" }
Copy-Item (Join-Path $dist "majin.toml") (Join-Path $sd $cfgName)
if (Test-Path (Join-Path $dist "configs")) {
    Copy-Item (Join-Path $dist "configs\*.toml") (Join-Path $sd "configs")
}

$glslRel = Join-Path $root "app\out\renut_switch_release\sd\deko3d_glsl.bin"
$glslDev = Join-Path $root "app\out\renut_switch\deko3d_glsl.bin"
if (Test-Path $glslRel) {
    Copy-Item $glslRel (Join-Path $sd "deko3d_glsl.bin")
} elseif (Test-Path $glslDev) {
    Copy-Item $glslDev (Join-Path $sd "deko3d_glsl.bin")
}

$cache = Join-Path $root "out\deko3d_shaders\deko3d_shaders.bin"
if (Test-Path $cache) {
    Copy-Item $cache (Join-Path $sd "deko3d_shaders.bin")
}

if ($Guard) {
    $g = Join-Path $root $Guard
    if (-not (Test-Path (Join-Path $g "renut.nro"))) { throw "no guard NRO at $g" }
    Copy-Item (Join-Path $g "renut.nro") (Join-Path $sd "majistic-nx-guard.nro")
    if (Test-Path (Join-Path $g "renut")) { Copy-Item (Join-Path $g "renut") (Join-Path $out "majistic-nx-guard.elf") }
}

if ($GameRoot) {
    & robocopy $GameRoot (Join-Path $sd "game_root") /E /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy of game files failed ($LASTEXITCODE)" }
} else {
    Set-Content -Path (Join-Path $sd "game_root\PUT_YOUR_GAME_FILES_HERE.txt") -Encoding ascii -Value `
        "Copy your extracted PAL 0.0.0.3 Majin disc files here (default.xex and finalizedXBox360/)."
}

if (Test-Path $elf) { Copy-Item $elf (Join-Path $out "majistic-nx.elf") }
if (Test-Path (Join-Path $dist "README.txt")) { Copy-Item (Join-Path $dist "README.txt") $out }
if ($Notes -and (Test-Path $Notes)) { Copy-Item $Notes (Join-Path $out "PACKAGE_NOTES.txt") }

$md5 = (Get-FileHash -Algorithm MD5 (Join-Path $sd "majistic-nx.nro")).Hash.ToLower()
Write-Output "package: $out"
Write-Output ("NRO {0:N1} MB, md5 {1}" -f ((Get-Item (Join-Path $sd "majistic-nx.nro")).Length / 1MB), $md5)
Get-ChildItem $sd -File | Select-Object Name, Length | Format-Table -AutoSize
