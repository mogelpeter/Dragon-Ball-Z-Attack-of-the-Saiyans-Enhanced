# Removes Dragon Ball Z - Attack of the Saiyans Enhanced: shortcuts, the Add/Remove entry and the game folder (saves only if you agree).
$ErrorActionPreference = 'Continue'
$env:PSModulePath = "$PSHOME\Modules"          # started from PowerShell 7 or the game, the path names modules this PowerShell cannot load
Add-Type -AssemblyName System.Windows.Forms
$Dest = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$App = 'Dragon Ball Z - Attack of the Saiyans Enhanced'; $Short = 'DBZ Enhanced'
$Key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\DBZ-Enhanced'
function Ask($t, $b) { if ($env:DBZ_UNINSTALL_AUTO) { return 'Yes' }; return [System.Windows.Forms.MessageBox]::Show($t, $App, $b, 'Question') }
if (Test-Path (Join-Path $Dest '.git')) {          # a source checkout, not an installed copy: removing it would lose the work in it
    if ($env:DBZ_UNINSTALL_AUTO) { Write-Output "$Dest has a .git folder: nothing is removed." }
    else { [void][System.Windows.Forms.MessageBox]::Show("$Dest is a source checkout (it has a .git folder): nothing is removed.", $App, 'OK', 'Information') }
    exit 1
}
if ((Ask "Remove $App and its files from`n$Dest ?" 'YesNo') -ne 'Yes') { return }
$game = Join-Path $Dest 'game'
$keep = $false
if (Test-Path (Join-Path $game 'dbz.sav')) {
    $a = Ask "Keep your save file and settings? (They are copied to your Documents folder.)" 'YesNoCancel'
    if ($a -eq 'Cancel') { return }
    $keep = $a -eq 'Yes'
}
Get-Process dbz, dbzpack -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$game*" } | Stop-Process -Force
if ($keep) {
    $bk = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'DBZ-Enhanced-saves'; New-Item -ItemType Directory -Force -Path $bk | Out-Null
    foreach ($f in 'dbz.sav', 'settings.ini', 'controls.ini') { Copy-Item -LiteralPath (Join-Path $game $f) -Destination $bk -Force -ErrorAction SilentlyContinue }
    Copy-Item -LiteralPath (Join-Path $game 'screenshots') -Destination $bk -Recurse -Force -ErrorAction SilentlyContinue
}
# shortcuts and the Add/Remove entry: only if they are this folder's, another installation keeps its own
$entry = Get-ItemProperty -Path $Key -ErrorAction SilentlyContinue
if ($entry -and "$($entry.InstallLocation)".TrimEnd('\') -eq $Dest.TrimEnd('\')) {
    Remove-Item -LiteralPath (Join-Path ([Environment]::GetFolderPath('Desktop')) "$Short.lnk") -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath (Join-Path ([Environment]::GetFolderPath('Programs')) $Short) -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item -Path $Key -Recurse -Force -ErrorAction SilentlyContinue
}
# the folder this script lives in cannot delete itself while running: let a detached cmd do it
$cmd = "ping 127.0.0.1 -n 3 >nul & rmdir /s /q `"$Dest`""
Set-Location $env:TEMP
[Environment]::CurrentDirectory = $env:TEMP     # the folder being removed must not be anyone's working folder
Start-Process cmd.exe -ArgumentList '/c', $cmd -WindowStyle Hidden -WorkingDirectory $env:TEMP
if (-not $env:DBZ_UNINSTALL_AUTO) { [void][System.Windows.Forms.MessageBox]::Show("$App was removed.", $App, 'OK', 'Information') }
