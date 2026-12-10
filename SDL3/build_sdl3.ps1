# Downloads SDL3 source and builds static libs for OpenSOW.vcxproj.
# Output: SDL3\include\SDL3\*.h and SDL3\lib\<Platform>\<Configuration>\SDL3-static.lib
# Usage: powershell -ExecutionPolicy Bypass -File SDL3\build_sdl3.ps1 [-Version 3.4.22]
param(
    [string]$Version = "3.4.22",
    [string[]]$Platforms = @("x64", "Win32"),
    [string[]]$Configs = @("Debug", "Release")
)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$work = Join-Path $root "_work"
$src = Join-Path $work "SDL3-$Version"

function Invoke-Checked([string]$exe, [string[]]$params) {
    & $exe @params
    if ($LASTEXITCODE -ne 0) { throw "$exe failed ($LASTEXITCODE)" }
}

New-Item -ItemType Directory -Force $work | Out-Null

# Source release
if (-not (Test-Path (Join-Path $src "CMakeLists.txt"))) {
    $zip = Join-Path $work "SDL3-$Version.zip"
    $url = "https://github.com/libsdl-org/SDL/releases/download/release-$Version/SDL3-$Version.zip"
    Write-Host "Downloading $url"
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
    Expand-Archive -Path $zip -DestinationPath $work -Force
}

foreach ($plat in $Platforms) {
    $build = Join-Path $work "build-$plat"
    # Static lib, dynamic CRT (/MD, /MDd) like OpenSOW
    Invoke-Checked "cmake" @("-S", $src, "-B", $build, "-G", "Visual Studio 17 2022", "-A", $plat,
        "-DSDL_SHARED=OFF", "-DSDL_STATIC=ON", "-DSDL_TEST_LIBRARY=OFF", "-DSDL_TESTS=OFF", "-DSDL_EXAMPLES=OFF",
        "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`$<`$<CONFIG:Debug>:Debug>DLL")
    foreach ($cfg in $Configs) {
        $inst = Join-Path $work "install-$plat-$cfg"
        Invoke-Checked "cmake" @("--build", $build, "--config", $cfg, "--parallel")
        Invoke-Checked "cmake" @("--install", $build, "--config", $cfg, "--prefix", $inst)

        $libDir = Join-Path $root "lib\$plat\$cfg"
        New-Item -ItemType Directory -Force $libDir | Out-Null
        Copy-Item (Join-Path $inst "lib\SDL3-static.lib") $libDir -Force
        # Compiler pdb for debug info (avoids LNK4099)
        Get-ChildItem -Path (Join-Path $build "$cfg") -Filter *.pdb -ErrorAction SilentlyContinue |
            Copy-Item -Destination $libDir -Force
    }
}

# Headers and license
$firstInst = Join-Path $work ("install-" + $Platforms[0] + "-" + $Configs[0])
$inc = Join-Path $root "include"
if (Test-Path $inc) { Remove-Item -Recurse -Force $inc }
Copy-Item (Join-Path $firstInst "include") $inc -Recurse
Copy-Item (Join-Path $src "LICENSE.txt") (Join-Path $root "LICENSE.txt") -Force
Set-Content -Path (Join-Path $root "VERSION.txt") -Value $Version -Encoding ascii
Write-Host "SDL3 $Version ready in $root"
