$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$kit = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' |
    Sort-Object FullName -Descending | Select-Object -First 1
if (!$kit) {throw 'Install Windows SDK first.'}
$dist = Join-Path $root 'dist'
$build = Join-Path $root 'build'
$process = Start-Process -FilePath "$dist\CaelestiaWin.exe" -WorkingDirectory $build -ArgumentList '--package-assets' -WindowStyle Hidden -Wait -PassThru
if ($process.ExitCode) {throw 'Cannot generate logos. Close CaelestiaWin first.'}
$mapping = @('[Files]', ('"{0}\AppxManifest.xml" "AppxManifest.xml"' -f $PSScriptRoot))
foreach ($size in 44,50,150) {
    $mapping += '"{0}\Logo{1}.png" "Logo{1}.png"' -f $build,$size
}
foreach ($file in Get-ChildItem -LiteralPath $dist -Recurse -File) {
    $mapping += '"{0}" "{1}"' -f $file.FullName,$file.FullName.Substring($dist.Length+1)
}
$mapping | Set-Content -Encoding Unicode -LiteralPath "$build\pack.map"
& $kit.FullName pack /f "$build\pack.map" /p "$build\CaelestiaWin.msix" /o
if ($LASTEXITCODE) {throw 'MakeAppx failed.'}
