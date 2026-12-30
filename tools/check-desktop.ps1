#requires -Version 5.1
# Run from a logged-in Windows desktop with the matching Qt runtime on PATH.
# Never uses the interactive clipboard, real payment pictures or actual caches.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Bin,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [double]$NativeScale=1.5
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if ($NativeScale -le 0) { throw 'Expected a positive native device pixel ratio' }
$binPath=(Get-Item -LiteralPath $Bin).FullName
$samples=Join-Path (Split-Path -Parent $PSScriptRoot) 'samples'
$doc=@(Get-ChildItem -LiteralPath $samples -Filter '*.docx' -File)
if ($doc.Count -ne 1) { throw 'Need the original DOCX fixture' }
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Use a new output directory' }
$target=[IO.Directory]::CreateDirectory($OutputDirectory).FullName
$oldQpa=$env:QT_QPA_PLATFORM
$oldScale=$env:QT_SCALE_FACTOR
function Invoke-YFBoxDesktopTest([string]$Exe,[string[]]$TestArguments) {
    & $Exe @TestArguments
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $Exe ($LASTEXITCODE)" }
}
function New-YFBoxColorMarker([string]$Path,[Drawing.Color]$Color) {
    $image=[Drawing.Bitmap]::new(144,144)
    $g=[Drawing.Graphics]::FromImage($image)
    try {
        $g.Clear($Color)
        $image.Save($Path,[Drawing.Imaging.ImageFormat]::Png)
    } finally {
        $g.Dispose()
        $image.Dispose()
    }
}
try {
    Add-Type -AssemblyName System.Drawing
    $env:QT_QPA_PLATFORM='windows:fontengine=freetype'
    foreach ($percent in 100,150,200) {
        $folder=[IO.Directory]::CreateDirectory((Join-Path $target "$percent")).FullName
        $env:QT_SCALE_FACTOR=($percent/100/$NativeScale).ToString('0.########',[Globalization.CultureInfo]::InvariantCulture)
        Write-Host "Target DPR $percent% | QT_SCALE_FACTOR=$env:QT_SCALE_FACTOR"
        $exe=Join-Path $folder 'desktop_test.exe'
        [IO.File]::Copy((Join-Path $binPath 'desktop_test.exe'),$exe,$false)
        Invoke-YFBoxDesktopTest $exe @($folder,'0')
        Invoke-YFBoxDesktopTest (Join-Path $binPath 'ui_test.exe') @(
            (Join-Path $folder 'main.png'),(Join-Path $folder 'mini.png'),$doc[0].FullName,(Join-Path $folder 'two-pages.pdf')
        )
        Invoke-YFBoxDesktopTest (Join-Path $binPath 'cache_test.exe') @((Join-Path $folder 'cache.png'))
        if ($percent -eq 150) {
            $support=[IO.Directory]::CreateDirectory((Join-Path $folder 'support')).FullName
            New-YFBoxColorMarker (Join-Path $support 'wechat.png') ([Drawing.Color]::ForestGreen)
            Invoke-YFBoxDesktopTest $exe @($folder,'1')
            New-YFBoxColorMarker (Join-Path $support 'alipay.png') ([Drawing.Color]::RoyalBlue)
            Invoke-YFBoxDesktopTest $exe @($folder,'2')
            Invoke-YFBoxDesktopTest (Join-Path $binPath 'stress_test.exe') @('--large')
        }
    }
} finally {
    $env:QT_QPA_PLATFORM=$oldQpa
    $env:QT_SCALE_FACTOR=$oldScale
}
