<#
.SYNOPSIS
Stages BoxTube for Windows and builds its per-user Inno Setup installer.

.DESCRIPTION
Stages boxtube.exe, Qt, mpv, the core's scripts, the Visual C++ runtime DLLs and
the licenses in dist\windows\x64\stage, then compiles packaging\windows\boxtube.iss
into dist\windows\x64\BoxTube-<version>-windows-x64-setup.exe with a .sha256 file
beside it. Build the app first (scripts\build-desktop-win.cmd). Needs Visual
Studio's C++ build tools for the runtime DLLs, Qt for windeployqt, and Inno Setup 6
(https://jrsoftware.org/isdl.php) for the installer. Installs nothing.

.PARAMETER Version
Defaults to the project version in app\desktop\CMakeLists.txt.

.PARAMETER BuildNumber
The fourth number of the installer's file version; defaults to 0.

.PARAMETER QtDir
The Qt kit the app was built with.

.PARAMETER StageOnly
Stage the files and list them without compiling an installer.
#>
[CmdletBinding()]
param(
    [string] $Version,
    [string] $BuildNumber = '0',
    [string] $QtDir = 'C:\Qt\6.12.1\msvc2022_64',
    [switch] $StageOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $Version) {
    $cmake = Get-Content -Raw -LiteralPath (Join-Path $root 'app\desktop\CMakeLists.txt')
    if ($cmake -notmatch 'project\(boxtube_desktop VERSION (\d+\.\d+\.\d+)') {
        throw 'No project version in app\desktop\CMakeLists.txt'
    }
    $Version = $Matches[1]
}
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "Unexpected version '$Version'" }
if ($BuildNumber -notmatch '^\d{1,5}$' -or [int] $BuildNumber -gt 65535) {
    throw "The build number must be 0 to 65535, not '$BuildNumber'"
}
$fileVersion = "$Version.$BuildNumber"

$build = Join-Path $root 'build\desktop-x64'
$exe = Join-Path $build 'boxtube.exe'
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "$exe does not exist. Build it first: scripts\vsenv.cmd x64 scripts\build-desktop-win.cmd"
}
$deploy = Join-Path $QtDir 'bin\windeployqt.exe'
if (-not (Test-Path -LiteralPath $deploy -PathType Leaf)) { throw "$deploy is missing; pass -QtDir" }

# The app-local Visual C++ runtime from the newest MSVC redist folder: vc_redist would need an administrator.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'vswhere.exe is missing; install Visual Studio Build Tools with the C++ workload'
}
$vs = @(& $vswhere -latest -products '*' -property installationPath)
if ($LASTEXITCODE -ne 0 -or $vs.Count -eq 0 -or -not $vs[0]) { throw 'vswhere found no Visual Studio installation' }
$redist = Join-Path $vs[0] 'VC\Redist\MSVC'
$runtime = Get-ChildItem -LiteralPath $redist -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -as [version] } |
    Sort-Object { [version] $_.Name } -Descending |
    ForEach-Object { Get-ChildItem -LiteralPath (Join-Path $_.FullName 'x64') -Directory -Filter 'Microsoft.VC14*.CRT' -ErrorAction SilentlyContinue } |
    Select-Object -First 1
if (-not $runtime) { throw "No x64 Visual C++ runtime under $redist" }

$out = Join-Path $root 'dist\windows\x64'
$stage = Join-Path $out 'stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null

# The program, then Qt for it (the same options as scripts\build-desktop-win.cmd, without the runtime installer).
Copy-Item -LiteralPath $exe -Destination $stage
& $deploy --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime `
    --qmldir (Join-Path $root 'app\desktop\qml') (Join-Path $stage 'boxtube.exe') | Out-Null
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }
# The QML debugging plugins are of no use to an installed program.
Remove-Item -LiteralPath (Join-Path $stage 'qmltooling') -Recurse -Force -ErrorAction SilentlyContinue
Copy-Item -LiteralPath (Join-Path $root 'build\third_party\mpv-x64-build\mpv-2.dll') -Destination $stage
Copy-Item -LiteralPath (Join-Path $root 'build\third_party\qtimageformats-x64\plugins\imageformats\qwebp.dll') -Destination (Join-Path $stage 'imageformats')
Get-ChildItem -LiteralPath $runtime.FullName -Filter '*.dll' | Copy-Item -Destination $stage

# What the core reads at run time (core\src\bt_core.cpp: CORE_JS, SESSION_JS, BG_JS, the root certificates).
$scripts = 'core\js\session.js', 'core\js\web.js', 'core\js\tv.js', 'core\js\account.js', 'core\js\pot.js',
    'harness\js\shim.js', 'harness\js\driver.js', 'harness\js\dom-data.js', 'harness\js\dom-ifaces.js', 'harness\js\dom.js',
    'core\certs\cacert.pem'
foreach ($f in $scripts) {
    $to = Join-Path $stage $f
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    Copy-Item -LiteralPath (Join-Path $root $f) -Destination $to
}

# The license of BoxTube and of every library that ships in it.
$tp = Join-Path $root 'third_party'
$sub = Join-Path $tp 'mpv-0.42.0\subprojects'
$qtif = Join-Path $root 'build\third_party\dl-qtimageformats\qtimageformats-everywhere-src-6.12.1'
$licenses = [ordered] @{
    'BoxTube-GPL-3.0.txt'      = Join-Path $root 'LICENSE'
    'Qt-LGPL-3.0.txt'          = Join-Path $qtif 'LICENSES\LGPL-3.0-only.txt'
    'Qt-GPL-3.0.txt'           = Join-Path $qtif 'LICENSES\GPL-3.0-only.txt'
    'libwebp.txt'              = Join-Path $qtif 'src\3rdparty\libwebp\COPYING'
    'mpv-Copyright.txt'        = Join-Path $tp 'mpv-0.42.0\Copyright'
    'mpv-GPL.txt'              = Join-Path $tp 'mpv-0.42.0\LICENSE.GPL'
    'mpv-LGPL.txt'             = Join-Path $tp 'mpv-0.42.0\LICENSE.LGPL'
    'FFmpeg.md'                = Join-Path $sub 'ffmpeg\LICENSE.md'
    'FFmpeg-GPL-3.0.txt'       = Join-Path $sub 'ffmpeg\COPYING.GPLv3'
    'FFmpeg-LGPL-3.0.txt'      = Join-Path $sub 'ffmpeg\COPYING.LGPLv3'
    'dav1d.txt'                = Join-Path $sub 'dav1d-1.5.5\COPYING'
    'libass.txt'               = Join-Path $tp 'libass-0.17.5\COPYING'
    'libplacebo.txt'           = Join-Path $sub 'libplacebo\LICENSE'
    'FreeType.txt'             = Join-Path $sub 'freetype-2.15.0\LICENSE.TXT'
    'FreeType-FTL.txt'         = Join-Path $sub 'freetype-2.15.0\docs\FTL.TXT'
    'FriBidi.txt'              = Join-Path $sub 'fribidi-1.0.18\COPYING'
    'HarfBuzz.txt'             = Join-Path $sub 'harfbuzz-13.0.1\COPYING'
    'zlib.txt'                 = Join-Path $sub 'zlib-1.3.2\LICENSE'
    'shaderc.txt'              = Join-Path $tp 'shaderc-2026.5\LICENSE'
    'SPIRV-Cross.txt'          = Join-Path $tp 'SPIRV-Cross-1.4.363\LICENSE'
    'curl.txt'                 = Join-Path $tp 'curl-8.24.0\COPYING'
    'Mbed-TLS.txt'             = Join-Path $tp 'mbedtls-4.3.0\LICENSE'
    'nghttp2.txt'              = Join-Path $tp 'nghttp2-1.71.0\COPYING'
    'Brotli.txt'               = Join-Path $tp 'brotli-1.2.1\LICENSE'
    'QuickJS-NG.txt'           = Join-Path $root 'engines\quickjs-ng\LICENSE'
}
$licenseDir = Join-Path $stage 'licenses'
New-Item -ItemType Directory -Path $licenseDir | Out-Null
foreach ($name in $licenses.Keys) {
    if (-not (Test-Path -LiteralPath $licenses[$name] -PathType Leaf)) { throw "$($licenses[$name]) is missing" }
    Copy-Item -LiteralPath $licenses[$name] -Destination (Join-Path $licenseDir $name)
}

$files = @(Get-ChildItem -LiteralPath $stage -Recurse -File)
# Nothing may name the folders of whoever built it (their user name).
$latin1 = [Text.Encoding]::GetEncoding(28591)
$names = foreach ($p in $env:USERPROFILE, $env:USERPROFILE.Replace('\', '/')) { $p; $latin1.GetString([Text.Encoding]::Unicode.GetBytes($p)) }
$telling = @($files | Where-Object {
    $text = $latin1.GetString([IO.File]::ReadAllBytes($_.FullName))
    @($names | Where-Object { $text.IndexOf($_, [StringComparison]::OrdinalIgnoreCase) -ge 0 }).Count
})
if ($telling.Count) { throw "These files name this computer's user folder: $($telling.FullName -join ', ')" }
$size = ($files | Measure-Object -Property Length -Sum).Sum
Write-Host ("Staged BoxTube $Version (file version $fileVersion) in $stage" + ': {0} files, {1:N1} MB' -f $files.Count, ($size / 1MB))
Write-Host "Visual C++ runtime from $($runtime.FullName)"
if ($StageOnly) { return }

$iscc = $null
if ($env:ISCC) {
    if (-not (Test-Path -LiteralPath $env:ISCC -PathType Leaf)) { throw "ISCC is set to $env:ISCC, which does not exist" }
    $iscc = $env:ISCC
} else {
    $command = Get-Command 'ISCC.exe' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) {
        $iscc = $command.Path
    } else {
        $iscc = @(
            (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
            (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
        ) | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    }
}
if (-not $iscc) {
    throw 'Inno Setup 6 is not installed. Download it from https://jrsoftware.org/isdl.php, or set ISCC to the path of ISCC.exe'
}

$name = "BoxTube-$Version-windows-x64-setup.exe"
$installer = Join-Path $out $name
Remove-Item -LiteralPath $installer, "$installer.sha256" -ErrorAction SilentlyContinue
& $iscc "/DAppVersion=$Version" "/DFileVersion=$fileVersion" "/DStageDir=$stage" "/DOutputDir=$out" (Join-Path $root 'packaging\windows\boxtube.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }
if (-not (Test-Path -LiteralPath $installer -PathType Leaf)) { throw "ISCC did not write $installer" }
# The format sha256sum -c and shasum -a 256 -c read.
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $installer).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$installer.sha256", "$hash  $name`n")
# To name the functions in a crash's stack (app\desktop\src\diagnostics_win.cpp); kept, not shipped.
Copy-Item -LiteralPath (Join-Path $build 'boxtube.pdb') -Destination (Join-Path $out "BoxTube-$Version-windows-x64.pdb")
Write-Host ('Packaged {0} ({1:N1} MB)' -f $installer, ((Get-Item -LiteralPath $installer).Length / 1MB))
