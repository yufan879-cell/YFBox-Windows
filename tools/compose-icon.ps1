# Preserve the YF Lab PNG records verbatim when wrapping them for Windows.
param([Parameter(Mandatory=$true)][string]$IconPath)
$ErrorActionPreference='Stop'
$bytes=[IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $IconPath).Path)
$pngs=[ordered]@{}
$sizes=@{icp4=16;icp5=32;ic12=64;ic07=128;ic08=256}
if([Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'icns'){throw 'Expected an Apple icon container.'}
for ($i=8;$i -lt $bytes.Length;){
    $type=[Text.Encoding]::ASCII.GetString($bytes,$i,4)
    [byte[]]$be=$bytes[($i+4)..($i+7)]
    [array]::Reverse($be)
    $length=[BitConverter]::ToUInt32($be,0)
    if($length -lt 8 -or $length -gt $bytes.Length-$i){throw 'Corrupt icon.'}
    if($sizes.ContainsKey($type)){
        if([Text.Encoding]::ASCII.GetString($bytes,$i+9,3) -ne 'PNG'){throw 'Expected PNG.'}
        $pngs[$type]=[byte[]]$bytes[($i+8)..($i+$length-1)]
    }
    $i+=$length
}
if($pngs.Count -ne 5){throw 'Required icon sizes missing.'}
$resources=Join-Path $PSScriptRoot '..\resources'
[IO.File]::WriteAllBytes((Join-Path $resources 'logo.png'),$pngs.ic08)
$out=[IO.BinaryWriter]::new([IO.File]::Create((Join-Path $resources 'YFBox.ico')))
try{
    $out.Write([uint16]0)
    $out.Write([uint16]1)
    $out.Write([uint16]$pngs.Count)
    $offset=6+16*$pngs.Count
    foreach($key in $pngs.Keys){
        $width=$sizes[$key] % 256
        $out.Write([byte[]]@($width,$width,0,0,1,0,32,0))
        $out.Write([uint32]$pngs[$key].Length)
        $out.Write([uint32]$offset)
        $offset += $pngs[$key].Length
    }
    foreach($key in $pngs.Keys){$out.Write([byte[]]$pngs[$key])}
}finally{$out.Dispose()}
