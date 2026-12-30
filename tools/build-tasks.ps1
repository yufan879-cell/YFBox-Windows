param([Parameter(Mandatory=$true)][string]$OutFile)
$ErrorActionPreference='Stop'
$fx=Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319'
$meta=Join-Path $env:SystemRoot 'System32\WinMetadata'
$src=Join-Path $PSScriptRoot '..\engine\LocalTasks.cs'
$refs=@('System.Runtime.dll','System.Runtime.InteropServices.WindowsRuntime.dll','System.Runtime.WindowsRuntime.dll','System.IO.Compression.dll','System.Web.Extensions.dll')
$options=@('/nologo','/target:exe','/platform:x64','/optimize+','/codepage:65001',"/out:$OutFile")
foreach ($name in $refs) {$options+='/reference:'+(Join-Path $fx $name)}
foreach ($name in 'Foundation','Globalization','Media','Storage','Graphics') {
    $options+='/reference:'+(Join-Path $meta "Windows.$name.winmd")
}
& (Join-Path $fx 'csc.exe') @options $src
if ($LASTEXITCODE) {throw "C# helper compilation failed."}
