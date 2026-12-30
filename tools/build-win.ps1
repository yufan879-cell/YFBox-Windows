#requires -Version 5.1
# Native x64 Windows. Use a trusted Qt MSVC 2022 or Qt MinGW kit.
# Every build uses a fresh directory. Nothing is published or downloaded.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateNotNullOrEmpty()][string]$QtRoot,
    [string]$MinGWRoot,
    [switch]$IncludeSupport
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT' -or -not [Environment]::Is64BitProcess) {
    throw 'Use a 64-bit Windows PowerShell session.'
}

function Assert-YFBoxEntry([string]$Path, [bool]$IsDirectory) {
    $entry = Get-Item -LiteralPath $Path -Force
    if ($entry.PSIsContainer -ne $IsDirectory -or
        ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected an ordinary local file or directory: $Path"
    }
}

function Invoke-YFBoxTool([string]$Program, [string[]]$ToolArgs) {
    & $Program @ToolArgs
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with status $LASTEXITCODE"
    }
}

function Copy-YFBoxSupport([string]$Source, [string]$Destination) {
    Assert-YFBoxEntry $Source $false
    $size = (Get-Item -LiteralPath $Source -Force).Length
    if ($size -lt 33 -or $size -gt 2MB) { throw "Bad PNG size: $Source" }
    # Check PNG signature, IHDR type and big-endian dimensions. The owner must
    # still open the image and verify the payee on the assembled build.
    $raw = [IO.File]::ReadAllBytes($Source)
    if ([BitConverter]::ToString($raw, 0, 16) -ne '89-50-4E-47-0D-0A-1A-0A-00-00-00-0D-49-48-44-52') {
        throw "Invalid PNG header: $Source"
    }
    foreach ($offset in 16, 20) {
        $side = [Convert]::ToUInt32(([BitConverter]::ToString($raw, $offset, 4)).Replace('-', ''), 16)
        if ($side -lt 96 -or $side -gt 2048) { throw "Bad PNG dimensions: $Source" }
    }
    $target = [IO.File]::Open($Destination, [IO.FileMode]::CreateNew)
    try { $target.Write($raw, 0, $raw.Length) } finally { $target.Dispose() }
}

$root = Split-Path -Parent $PSScriptRoot
$qt = (Get-Item -LiteralPath $QtRoot).FullName
if ($root.Contains(';') -or $qt.Contains(';')) { throw 'Avoid semicolons in project and Qt paths.' }
$bin = Join-Path $qt 'bin'
$mingw = -not [string]::IsNullOrWhiteSpace($MinGWRoot)
$toolPath = $bin
$generator = @('-G', 'Visual Studio 17 2022', '-A', 'x64')
if ($mingw) {
    $compiler = (Get-Item -LiteralPath $MinGWRoot).FullName
    $gccBin = Join-Path $compiler 'bin'
    $gxx = Join-Path $gccBin 'g++.exe'
    Assert-YFBoxEntry $gxx $false
    if ((& $gxx -dumpmachine) -ne 'x86_64-w64-mingw32') { throw 'Expected MinGW x86_64' }
    $ninja = (Get-Command ninja.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
    $toolPath = "$bin;$gccBin"
    $generator = @('-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_CXX_COMPILER=$gxx", '-DCMAKE_BUILD_TYPE=Release')
}
$deploy = Join-Path $bin 'windeployqt.exe'
$qmake = Join-Path $bin 'qmake.exe'
$cmake = (Get-Command cmake.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
$qtConfig = Join-Path $qt 'lib\cmake\Qt6'
foreach ($file in $ctest, $deploy, $qmake, (Join-Path $root 'CMakeLists.txt'), (Join-Path $qtConfig 'Qt6Config.cmake')) {
    Assert-YFBoxEntry $file $false
}
$toolVersion = @(& $ctest --version)[0]
if ($LASTEXITCODE -ne 0 -or $toolVersion -notmatch '^ctest version (\d+\.\d+\.\d+)' -or
    [version]($Matches[1]) -lt [version]'3.26.0') {
    throw "Use CMake and CTest 3.26 or newer. Detected: $toolVersion"
}
$initialPath = $env:Path
try {
    $env:Path = "$toolPath;$initialPath"
    $spec = & $qmake -query QMAKE_XSPEC
    $version = & $qmake -query QT_VERSION
} finally { $env:Path = $initialPath }
if (($mingw -and $spec -ne 'win32-g++') -or (-not $mingw -and $spec -ne 'win32-msvc')) {
    throw 'Qt compiler mismatch. Supply -MinGWRoot for win32-g++, or use MSVC 2022 Qt in Developer PowerShell.'
}
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^6\.(8|9|10|11)\.\d+$') {
    throw "Use a Qt 6.8-6.11 x64 kit compatible with the selected compiler. Detected Qt: $version"
}

$buildBase = Join-Path $root 'build-win'
[void][IO.Directory]::CreateDirectory($buildBase)
Assert-YFBoxEntry $buildBase $true
$job = Join-Path $buildBase ([Guid]::NewGuid().ToString('N').Substring(0, 12))
if (Test-Path -LiteralPath $job) { throw 'Build directory exists. Please retry.' }
[void][IO.Directory]::CreateDirectory($job)
$build = Join-Path $job 'obj'
$stage = Join-Path $job 'YFBox'
[void][IO.Directory]::CreateDirectory($stage)
Write-Host "Qt $version | Output: $job"

$oldPath = $env:Path
$oldQtDir = $env:QTDIR
$oldTemp = $env:TEMP
$oldTmp = $env:TMP
$oldPlugin = $env:QT_PLUGIN_PATH
$oldPlatform = $env:QT_QPA_PLATFORM_PLUGIN_PATH
try {
    $env:Path = "$toolPath;$oldPath"
    $env:QTDIR = $qt
    $env:QT_PLUGIN_PATH = Join-Path $qt 'plugins'
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $qt 'plugins\platforms'
    $env:TEMP = $env:TMP = Join-Path $job 'test-tmp'
    [void][IO.Directory]::CreateDirectory($env:TEMP)
    $configArgs = @('-S', $root, '-B', $build) + $generator + @(
        "-DCMAKE_PREFIX_PATH=$qt", "-DQt6_DIR=$qtConfig", '-DBUILD_TESTING=ON'
    )
    Invoke-YFBoxTool $cmake $configArgs
    Invoke-YFBoxTool $cmake @('--build', $build, '--config', 'Release', '--parallel', '6')
    Invoke-YFBoxTool $ctest @('--test-dir', $build, '-C', 'Release', '--no-tests=error', '--output-on-failure', '--output-junit', (Join-Path $job 'test-results.xml'))
    $built = @(Get-ChildItem -LiteralPath $build -Recurse -File -Filter 'YFBox.exe')
    if ($built.Count -ne 1) { throw 'Expected exactly one fresh Release build of YFBox.exe.' }
    $exe = Join-Path $stage 'YFBox.exe'
    [IO.File]::Copy($built[0].FullName, $exe, $false)
    foreach ($leaf in 'YFBoxOffice.exe','YFBoxTools.exe','YFBoxAssist.exe') {
        $helper = Join-Path $built[0].DirectoryName $leaf
        Assert-YFBoxEntry $helper $false
        [IO.File]::Copy($helper, (Join-Path $stage $leaf), $false)
    }
    $deployArgs = @('--release', '--no-compiler-runtime', '--no-translations', '--no-plugins', '--no-network',
                    '--no-opengl-sw', '--no-system-d3d-compiler', '--no-patchqt')
    $help = (& $deploy --help | Out-String)
    if ($help.Contains('--no-system-dxc-compiler')) { $deployArgs += '--no-system-dxc-compiler' }
    Invoke-YFBoxTool $deploy ($deployArgs + @('--dir', $stage, $exe))
    foreach ($item in 'platforms\qwindows.dll','imageformats\qjpeg.dll','imageformats\qgif.dll','imageformats\qico.dll','imageformats\qtiff.dll','imageformats\qwebp.dll') {
        $src = Join-Path (Join-Path $qt 'plugins') $item
        Assert-YFBoxEntry $src $false
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent (Join-Path $stage $item)))
        [IO.File]::Copy($src, (Join-Path $stage $item), $false)
    }
    $translation = Join-Path $qt 'translations\qtbase_zh_CN.qm'
    if (Test-Path -LiteralPath $translation) {
        Assert-YFBoxEntry $translation $false
        [void][IO.Directory]::CreateDirectory((Join-Path $stage 'translations'))
        [IO.File]::Copy($translation, (Join-Path $stage 'translations\qtbase_zh_CN.qm'), $false)
    }
    if ($mingw) {
        foreach ($dll in 'libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll') {
            $src = Join-Path $gccBin $dll
            Assert-YFBoxEntry $src $false
            [IO.File]::Copy($src, (Join-Path $stage $dll), $false)
        }
    }
} finally {
    $env:Path = $oldPath
    $env:QTDIR = $oldQtDir
    $env:TEMP = $oldTemp
    $env:TMP = $oldTmp
    $env:QT_PLUGIN_PATH = $oldPlugin
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $oldPlatform
}
foreach ($name in 'YFBox.exe','YFBoxOffice.exe','YFBoxTools.exe','YFBoxAssist.exe','Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','platforms\qwindows.dll','imageformats\qjpeg.dll','imageformats\qgif.dll','imageformats\qico.dll','imageformats\qtiff.dll','imageformats\qwebp.dll') {
    Assert-YFBoxEntry (Join-Path $stage $name) $false
}
foreach ($pe in Get-ChildItem -LiteralPath $stage -Recurse -File | Where-Object { $_.Extension -in '.dll','.exe' }) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($pe.FullName))
    try {
        $reader.BaseStream.Position = 60
        $reader.BaseStream.Position = $reader.ReadInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "Not a Windows x64 PE: $($pe.Name)"
        }
    } finally { $reader.Dispose() }
}
[IO.File]::WriteAllLines((Join-Path $stage 'qt.conf'),[string[]]@('[Paths]','Prefix=.','Plugins=.','Translations=translations'),[Text.Encoding]::ASCII)
[void][IO.Directory]::CreateDirectory((Join-Path $stage 'licenses'))
foreach ($name in 'NOTICE.txt','Qt-ImageFormats.txt','Qt-THIRD-PARTY.txt','LGPL-2.1-only.txt','LGPL-3.0-only.txt','GPL-3.0-only.txt','MinGW-RUNTIME.txt') {
    if (-not $mingw -and $name -eq 'MinGW-RUNTIME.txt') { continue }
    $sourceFile = Join-Path (Join-Path $root 'licenses') $name
    Assert-YFBoxEntry $sourceFile $false
    [IO.File]::Copy($sourceFile,(Join-Path (Join-Path $stage 'licenses') $name),$false)
}
[IO.File]::Copy((Join-Path $root 'LICENSE'), (Join-Path $stage 'LICENSE'), $false)
[IO.File]::WriteAllText((Join-Path $stage 'portable.flag'),"YFBoxData",[Text.Encoding]::ASCII)
if ($version -ne '6.11.3') { Write-Warning 'Bundled notices correspond to Qt 6.11.3. Rebuild notices for the selected Qt before sharing.' }
[IO.File]::Copy((Join-Path $root 'resources\QuickStart.txt'), (Join-Path $stage 'QuickStart.txt'), $false)
$dest = Join-Path $stage 'support'
if (Test-Path -LiteralPath $dest) { throw 'Unexpected support directory in Qt deployment.' }
$label = 'YFBox-0.5.1-win-x64-lite'
if ($IncludeSupport) {
    $source = Join-Path $root 'private-support'
    Assert-YFBoxEntry $source $true
    [void][IO.Directory]::CreateDirectory($dest)
    $count = 0
    foreach ($name in 'wechat.png', 'alipay.png') {
        $png = Join-Path $source $name
        if (Test-Path -LiteralPath $png) {
            Copy-YFBoxSupport $png (Join-Path $dest $name)
            $count++
        }
    }
    if ($count -eq 0) { throw 'No supported payment PNG found. Refusing a branded build.' }
    $label += '-with-support'
    Write-Warning "Includes $count private payment image(s). Verify the payee before distribution."
}

# Include only this build's staging tree, never the repository or test data.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = Join-Path $job "$label.zip"
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
$writer = [IO.File]::Open("$zip.sha256", [IO.FileMode]::CreateNew)
try {
    $line = [Text.Encoding]::ASCII.GetBytes("$hash  $label.zip" + [Environment]::NewLine)
    $writer.Write($line, 0, $line.Length)
} finally { $writer.Dispose() }
Write-Host "Portable core: $zip"
Write-Host "SHA256: $hash"
if ($mingw) { Write-Host 'Includes MinGW x64 runtime. The office engines are external.' }
else { Write-Host 'Requires Microsoft VC++ x64 runtime.' }
Write-Host ('Unpacked bytes: ' + (Get-ChildItem -LiteralPath $stage -File -Recurse | Measure-Object -Property Length -Sum).Sum)
Write-Host ('ZIP bytes: ' + (Get-Item -LiteralPath $zip).Length)
Write-Host 'Check the notices and test the final archive before publishing.'
