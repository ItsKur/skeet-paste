param([switch]$Test)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path $csc)) { throw '.NET Framework C# compiler is missing.' }
& $csc /nologo /warn:4 /warnaserror+ /target:winexe /optimize+ /out:CSGOLauncher.exe /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.Management.dll /resource:game-icon.png,game-icon.png /resource:background-tile.png,background-tile.png Launcher.cs ReferenceForm.cs GameLocator.cs InjectionFlow.cs
if ($LASTEXITCODE -ne 0) { throw 'Launcher build failed.' }
if ($Test) {
    $scratch = Join-Path $env:LOCALAPPDATA 'hermes\cache\scratch'
    $testDir = Join-Path $scratch ('csgo-launcher-test-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $testDir | Out-Null
    & $csc /nologo /warn:4 /warnaserror+ /target:exe /out:"$testDir\csgo.exe" Fixture.cs
    if ($LASTEXITCODE -ne 0) { throw 'Fixture build failed.' }
    & $csc /nologo /warn:4 /warnaserror+ /target:exe /main:Tests /out:"$testDir\Tests.exe" /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.Management.dll /resource:game-icon.png,game-icon.png /resource:background-tile.png,background-tile.png Launcher.cs ReferenceForm.cs GameLocator.cs InjectionFlow.cs Tests.cs
    if ($LASTEXITCODE -ne 0) { throw 'Tests build failed.' }
    & "$testDir\Tests.exe" $testDir
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
    Write-Output "TEST_DIRECTORY=$testDir"
}
Get-FileHash CSGOLauncher.exe -Algorithm SHA256 | Format-List
