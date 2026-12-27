# Dragon Ball Z - Attack of the Saiyans Enhanced: setup wizard (dark). Started by Install.bat in the project folder.
# Pages: welcome, ROM, folder, options, installing (installer\prepare.ps1 does the work), done. Runs on the PowerShell that ships with Windows 10/11.
#   -Test  load the functions only (no window), for checking them
param([switch]$Test)

$ErrorActionPreference = 'Stop'
$env:PSModulePath = "$PSHOME\Modules"          # started from PowerShell 7 or the game, the path names modules this PowerShell cannot load
$Project = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$AppName = 'Dragon Ball Z - Attack of the Saiyans Enhanced'
$ShortName = 'DBZ Enhanced'
$FolderName = 'DBZ-Enhanced'
$KnownCodes = @{ 'BRPP' = 'Europe'; 'BRPE' = 'USA' }   # the two supported releases
$RepoUrl = 'https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced'
$UninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\DBZ-Enhanced'

# ---------------------------------------------------------------- checks (no window needed)
function Test-Rom([string]$Path) {
    if (-not $Path -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) { return @{ Ok = $false; Warn = $false; Text = 'Choose your ROM file (it ends in .nds).' } }
    try {
        $fs = [IO.File]::OpenRead($Path)
        try {
            if ($fs.Length -lt 0x4000) { return @{ Ok = $false; Warn = $false; Text = 'This file is too small to be a Nintendo DS ROM.' } }
            $buf = New-Object byte[] 16; [void]$fs.Read($buf, 0, 16)
        } finally { $fs.Close() }
    } catch { return @{ Ok = $false; Warn = $false; Text = "This file can't be read: $($_.Exception.Message)" } }
    $title = ([Text.Encoding]::ASCII.GetString($buf, 0, 12) -replace '[^\x20-\x7E]', '').Trim()
    $code = [Text.Encoding]::ASCII.GetString($buf, 12, 4) -replace '[^A-Za-z0-9]', ''
    if ($KnownCodes.ContainsKey($code)) { return @{ Ok = $true; Warn = $false; Text = "Dragon Ball Z - Attack of the Saiyans ($($KnownCodes[$code])), game code $code." } }
    return @{ Ok = $true; Warn = $true; Text = "This is '$title' (game code '$code'). Only the European (BRPP) and USA (BRPE) versions are supported: another one will most likely not run, but you can try." }
}
function Get-LocalFolder { return (Join-Path $env:USERPROFILE $FolderName) }
function Get-DefaultFolder {                 # Documents, unless OneDrive uploads it
    $d = Join-Path ([Environment]::GetFolderPath('MyDocuments')) $FolderName
    foreach ($od in @($env:OneDrive, $env:OneDriveConsumer, $env:OneDriveCommercial)) { if (Test-Under $d $od) { return (Get-LocalFolder) } }
    return $d
}
function Test-Under([string]$Path, [string]$Root) {
    if (-not $Root) { return $false }
    return ($Path.TrimEnd('\') + '\').StartsWith(($Root.TrimEnd('\') + '\'), [StringComparison]::OrdinalIgnoreCase)
}
function Test-Folder([string]$Path) {
    $r = @{ Ok = $true; Text = ''; OneDrive = $false; Existing = $false }
    if (-not $Path) { $r.Ok = $false; $r.Text = 'Choose a folder.'; return $r }
    try { $full = [IO.Path]::GetFullPath($Path) } catch { $r.Ok = $false; $r.Text = 'That is not a folder path.'; return $r }
    if ($full.TrimEnd('\').Length -le 3) { $r.Ok = $false; $r.Text = 'Choose a folder, not a whole drive.'; return $r }
    if ($full.Length -gt 120) { $r.Ok = $false; $r.Text = 'This path is too long for the build tools. Choose a folder nearer to the start of the drive.'; return $r }
    if ($full -match '[%!^]') { $r.Ok = $false; $r.Text = 'The build tools cannot work in a folder with % ! or ^ in its path. Choose another one.'; return $r }
    foreach ($root in @($env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:windir, $env:ProgramData)) {
        if (Test-Under $full $root) { $r.Ok = $false; $r.Text = "Windows protects this folder: the game couldn't save there. Choose another one, such as your Documents."; return $r }
    }
    foreach ($od in @($env:OneDrive, $env:OneDriveConsumer, $env:OneDriveCommercial)) { if (Test-Under $full $od) { $r.OneDrive = $true } }
    if (Test-Path -LiteralPath (Join-Path $full 'installer\prepare.ps1')) { $r.Existing = $true }
    try {
        $drive = New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($full))
        if ($drive.AvailableFreeSpace -lt 6GB -and -not $r.Existing) { $r.Ok = $false; $r.Text = "This drive has only $([math]::Round($drive.AvailableFreeSpace / 1GB, 1)) GB free; setup needs about 6 GB (build tools and the build)."; return $r }
    } catch { }
    $notes = @()
    if ($r.Existing) { $notes += 'The game is already installed here: it will be built again, and your saves and settings are kept.' }
    if ($r.OneDrive) { $notes += 'This folder is synced to OneDrive, which would upload the game. A folder that is not synced is better.' }
    $r.Text = ($notes -join ' ')
    return $r
}
function Resolve-PickedFolder([string]$Picked) {
    if (Test-Path -LiteralPath (Join-Path $Picked 'installer\prepare.ps1')) { return $Picked }
    if ((Split-Path -Leaf $Picked) -ieq $FolderName) { return $Picked }
    return (Join-Path $Picked $FolderName)
}

# ---------------------------------------------------------------- doing it
function Copy-Project([string]$Dest) {
    $src = [IO.Path]::GetFullPath($Project).TrimEnd('\'); $dst = [IO.Path]::GetFullPath($Dest).TrimEnd('\')
    if ($src -ieq $dst) { return }
    New-Item -ItemType Directory -Force -Path $dst | Out-Null
    & robocopy.exe $src $dst /E /XD .git build deps game target extracted rom saves screenshots dev /XF settings.ini controls.ini dbz.sav /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying the files to $dst failed (robocopy $LASTEXITCODE)." }
}
function New-Shortcut([string]$Lnk, [string]$Target, [string]$Arguments, [string]$WorkDir, [string]$Icon, [string]$Description) {
    $s = (New-Object -ComObject WScript.Shell).CreateShortcut($Lnk)
    $s.TargetPath = $Target
    if ($Arguments) { $s.Arguments = $Arguments }
    if ($WorkDir) { $s.WorkingDirectory = $WorkDir }
    if ($Icon) { $s.IconLocation = $Icon }
    if ($Description) { $s.Description = $Description }
    $s.Save()
}
function Add-Shortcuts([string]$Dest, [bool]$Desktop, [bool]$StartMenu) {
    $game = Join-Path $Dest 'game'; $exe = Join-Path $game 'dbz.exe'
    if ($Desktop) { New-Shortcut (Join-Path ([Environment]::GetFolderPath('Desktop')) "$ShortName.lnk") $exe '' $game "$exe,0" "Play $AppName" }
    if ($StartMenu) {
        $sm = Join-Path ([Environment]::GetFolderPath('Programs')) $ShortName
        New-Item -ItemType Directory -Force -Path $sm | Out-Null
        New-Shortcut (Join-Path $sm "$ShortName.lnk") $exe '' $game "$exe,0" "Play $AppName"
        New-Shortcut (Join-Path $sm 'Save files.lnk') $game '' $game "$exe,0" 'The folder with your save file, settings and screenshots'
        $ps = Join-Path $env:windir 'System32\WindowsPowerShell\v1.0\powershell.exe'
        $ws = Join-Path $env:windir 'System32\wscript.exe'
        New-Shortcut (Join-Path $sm "Uninstall $ShortName.lnk") $ws "`"$(Join-Path $Dest 'installer\launch-hidden.vbs')`" `"$(Join-Path $Dest 'installer\uninstall.ps1')`"" $Dest "$exe,0" "Remove $AppName"
    }
}
function Register-Uninstall([string]$Dest) {
    $ps = Join-Path $env:windir 'System32\WindowsPowerShell\v1.0\powershell.exe'
    New-Item -Force -Path $UninstallKey | Out-Null
    $v = @{ DisplayName = $AppName; DisplayIcon = (Join-Path $Dest 'game\dbz.exe'); InstallLocation = $Dest; Publisher = 'DBZ Enhanced'
            UninstallString = "`"$(Join-Path $env:windir 'System32\wscript.exe')`" `"$(Join-Path $Dest 'installer\launch-hidden.vbs')`" `"$(Join-Path $Dest 'installer\uninstall.ps1')`"" }
    foreach ($k in $v.Keys) { Set-ItemProperty -Path $UninstallKey -Name $k -Value $v[$k] }
    Set-ItemProperty -Path $UninstallKey -Name NoModify -Value 1 -Type DWord
    Set-ItemProperty -Path $UninstallKey -Name NoRepair -Value 1 -Type DWord
}
# Progress from prepare.ps1's output: @{ Step 0-3; Line; Done; Why }: Why is the reason it stopped (its "!! " line)
function Read-Progress([string]$Log) {
    $p = @{ Step = 0; Line = 'Starting...'; Done = $false; Why = '' }
    foreach ($line in ($Log -split "`r?`n")) {
        if ($line -match '^== Checking') { $p.Step = 0 } elseif ($line -match '^== Reading') { $p.Step = 1 } elseif ($line -match '^== Recompiling') { $p.Step = 2 }
        elseif ($line -match '^== Putting') { $p.Step = 3 } elseif ($line -match '^== Done') { $p.Step = 4; $p.Done = $true }
        if ($line -match '^(== |   [A-Z])') { $p.Line = $line.Trim().TrimStart('=', ' ') }
        if ($line -match '^!! (.+)$') { $p.Why = $Matches[1] }
    }
    return $p
}

# ---------------------------------------------------------------- the report of a failed setup (nothing is sent by itself)
function Read-LogText([string]$File) {       # the compilers write UTF-8, Windows' own programs the old code page of the console: decided line by line
    try { $fs = [IO.File]::Open($File, 'Open', 'Read', 'ReadWrite'); try { $ms = New-Object IO.MemoryStream; $fs.CopyTo($ms); $b = $ms.ToArray() } finally { $fs.Close() } } catch { return '' }
    $utf = New-Object Text.UTF8Encoding($false, $true)
    try { return $utf.GetString($b) } catch { }
    try { $oem = [Text.Encoding]::GetEncoding([int](Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Nls\CodePage').OEMCP) } catch { $oem = [Text.Encoding]::GetEncoding(850) }
    $l1 = [Text.Encoding]::GetEncoding(28591)
    return (($l1.GetString($b) -split "`n" | ForEach-Object { $x = $l1.GetBytes($_); try { $utf.GetString($x) } catch { $oem.GetString($x) } }) -join "`n")
}
function Get-PrivateWords {                  # what names this person or PC: the text to hide and what stands there instead
    $w = @()
    if ($state) { $w += , @($state.Rom, '<ROM file>'); $w += , @($state.Folder, '<game folder>') }
    $w += , @($Project, '<setup folder>'); $w += , @($env:USERPROFILE, '<user folder>'); $w += , @($env:OneDrive, '<OneDrive>')
    $full = ''; try { $full = (Get-CimInstance Win32_UserAccount -Filter "LocalAccount=True AND Name='$($env:USERNAME -replace "'", "\'")'" -OperationTimeoutSec 5).FullName } catch { }
    $w += , @($full, '<user>'); foreach ($part in @($full -split '\s+')) { $w += , @($part, '<user>') }
    $w += , @($env:USERNAME, '<user>'); $w += , @($env:COMPUTERNAME, '<PC>'); $w += , @($env:USERDOMAIN, '<PC>'); $w += , @($env:USERDNSDOMAIN, '<PC>')
    return $w
}
function Hide-Private([string]$Text, $Words = (Get-PrivateWords)) {
    foreach ($w in $Words) {                 # paths first; also with / or doubled \ as some programs write them
        if (-not $w[0] -or $w[0].Length -lt 3) { continue }
        $rx = (($w[0].TrimEnd('\') -split '[\\/]+' | ForEach-Object { [regex]::Escape($_) }) -join '[\\/]+')
        $Text = [regex]::Replace($Text, "(?<![\p{L}\p{N}])$rx(?![\p{L}\p{N}])", $w[1].Replace('$', '$$'), 'IgnoreCase')
    }
    $Text = $Text -replace '(?i)([\\/]+Users[\\/]+)(?!<user>|Public\b)[^\\/"''<>|:*?\r\n]+', '$1<user>'      # any user's folder, also in its short form (NAME~1)
    $Text = $Text -replace '(?i)(\w+://)[^/\s:@]+(:[^/\s@]*)?@', '$1<login>@'                                 # a proxy with its password
    $Text = $Text -replace '[\w.+-]+@[\w-]+(\.[\w-]+)+', '<e-mail>'
    $Text = $Text -replace '\bS-1-5-21-[\d-]+', '<account>'
    return ($Text -replace '(?<![\d.])((25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(25[0-5]|2[0-4]\d|1?\d?\d)(?![\d.])', '<IP address>')      # versions such as 10.0.22621.0 are none
}
function Get-Facts {                         # what usually explains a failed build; nothing that names the person
    $o = @(); $ver = try { (Get-Content -LiteralPath (Join-Path $Project 'VERSION') -Raw).Trim() } catch { '?' }
    $cpu = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
    $o += "Version: $ver"; $o += "Windows: $([Environment]::OSVersion.Version) $cpu, language $((Get-UICulture).Name), PowerShell $($PSVersionTable.PSVersion)"
    $f = $state.Folder; $free = try { '{0:N1} GB free' -f ((New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($f))).AvailableFreeSpace / 1GB) } catch { 'free space unknown' }
    $o += "Folder: $($f.Length) letters$(if ($f -match ' ') { ', spaces' })$(if ($f -match '[^\x20-\x7E]') { ', special letters' })$(if (Test-Under $f $env:OneDrive) { ', in OneDrive' }), $free"
    $o += "ROM: $((Test-Rom $state.Rom).Text)"
    foreach ($t in 'winget', 'cargo', 'rustup', 'clang') { $c = Get-Command $t -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1; $o += "${t}: $(if ($c) { $c.Source } else { 'not found' })" }
    $vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $o += "Visual Studio: $(if (Test-Path $vw) { @(& $vw -all -products * -format value -property installationVersion 2>$null) -join ', ' } else { 'not found' })"
    return $o
}
function New-Report([string]$Why) {          # the report as text, private things hidden
    $t = @("$AppName - report of a failed setup", '', "Stopped: $Why", '') + (Get-Facts) + @('', '---- log ----', (Read-LogText $state.Log), '', '---- errors ----', (Read-LogText $state.Err))
    return ((Hide-Private ($t -join "`n")) -replace "`r?`n", "`r`n")
}
function Save-Report([string]$Text, [string]$File) { [IO.File]::WriteAllText($File, $Text, (New-Object Text.UTF8Encoding($true))) }
function Get-IssueUrl([string]$Why) {        # a filled in GitHub issue; short, because Windows cuts long addresses: the file has the rest
    $why = (Hide-Private $Why) -replace '\s+', ' '; $facts = @(Get-Facts | Select-Object -First 3 | ForEach-Object { Hide-Private $_ }) -join "`n"
    for ($n = 500; ; $n -= 50) {
        $w = if ($why.Length -gt $n) { $why.Substring(0, $n) + '...' } else { $why }
        $body = "Setup stopped:`n> $w`n`n$facts`n`n**Please drag the file dbz-setup-report.txt from the opened folder in here.**`n"
        $u = "$RepoUrl/issues/new?labels=bug&title=" + [Uri]::EscapeDataString('Setup failed: ' + $why.Substring(0, [math]::Min(70, $why.Length))) + '&body=' + [Uri]::EscapeDataString($body)
        if ($u.Length -le 1900 -or $n -le 50) { return $u }
    }
}

if ($Test) { return }

# ---------------------------------------------------------------- the window (dark)
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type -Name Native -Namespace Wiz -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);
'@
try { [void][Wiz.Native]::SetProcessDPIAware() } catch { }
[System.Windows.Forms.Application]::EnableVisualStyles()
trap {
    $why = $_.Exception.Message
    if ([System.Windows.Forms.MessageBox]::Show("Setup hit a problem: $why`n`nMake a report file for the developers? Your name, folders and other private things are hidden in it, and nothing is sent.", $AppName, 'YesNo', 'Error') -eq 'Yes') {
        try { $f = Join-Path $env:TEMP 'dbz-setup-report.txt'; Save-Report (New-Report $why) $f; Start-Process explorer.exe "/select,`"$f`"" } catch { }
    }
    exit 1
}
function C([int]$r, [int]$g, [int]$b) { return [System.Drawing.Color]::FromArgb($r, $g, $b) }
$cBg = C 28 28 31; $cPanel = C 38 38 43; $cText = C 235 235 240; $cDim = C 150 150 160; $cAccent = C 255 138 0; $cOk = C 110 200 120; $cWarn = C 255 190 70; $cBad = C 240 100 100

$form = New-Object System.Windows.Forms.Form
$form.Text = "$ShortName - Setup"; $form.BackColor = $cBg; $form.ForeColor = $cText
$form.Font = New-Object System.Drawing.Font('Segoe UI', 10)
$g = $form.CreateGraphics(); $scale = $g.DpiX / 96.0; $g.Dispose()
function S([double]$n) { return [int]($n * $scale) }
$form.ClientSize = New-Object System.Drawing.Size((S 660), (S 480))
$form.FormBorderStyle = 'FixedDialog'; $form.MaximizeBox = $false; $form.StartPosition = 'CenterScreen'
function Set-DarkTitle {                      # 20: Windows 10 2004 and newer, 19: before that; the frame colours: Windows 11
    try {
        $v = 1; if ([Wiz.Native]::DwmSetWindowAttribute($form.Handle, 20, [ref]$v, 4) -ne 0) { [void][Wiz.Native]::DwmSetWindowAttribute($form.Handle, 19, [ref]$v, 4) }
        $v = 0x2B2626; [void][Wiz.Native]::DwmSetWindowAttribute($form.Handle, 35, [ref]$v, 4); $v = 0xF0EBEB; [void][Wiz.Native]::DwmSetWindowAttribute($form.Handle, 36, [ref]$v, 4)
    } catch { }
}
$form.Add_HandleCreated({ Set-DarkTitle }); Set-DarkTitle      # the window has its handle already (CreateGraphics above made it)

function Style-Button($b, [bool]$primary = $false) {
    $b.FlatStyle = 'Flat'; $b.FlatAppearance.BorderSize = 1; $b.FlatAppearance.BorderColor = $(if ($primary) { $cAccent } else { C 80 80 90 })
    $b.BackColor = $(if ($primary) { $cAccent } else { $cPanel }); $b.ForeColor = $(if ($primary) { C 20 20 20 } else { $cText }); $b.Cursor = 'Hand'
    $b.FlatAppearance.MouseOverBackColor = $(if ($primary) { C 255 165 50 } else { C 56 56 64 })
}
function Style-Box($t) { $t.BackColor = $cPanel; $t.ForeColor = $cText; $t.BorderStyle = 'FixedSingle' }

$header = New-Object System.Windows.Forms.Panel; $header.SetBounds(0, 0, (S 660), (S 76)); $header.BackColor = $cPanel
$bar = New-Object System.Windows.Forms.Panel; $bar.SetBounds(0, (S 73), (S 660), (S 3)); $bar.BackColor = $cAccent
$title = New-Object System.Windows.Forms.Label; $title.SetBounds((S 22), (S 12), (S 620), (S 32)); $title.Font = New-Object System.Drawing.Font('Segoe UI', 15, [System.Drawing.FontStyle]::Bold); $title.ForeColor = $cText
$subtitle = New-Object System.Windows.Forms.Label; $subtitle.SetBounds((S 24), (S 44), (S 620), (S 24)); $subtitle.ForeColor = $cDim
$header.Controls.AddRange(@($title, $subtitle)); $form.Controls.AddRange(@($header, $bar))
$body = New-Object System.Windows.Forms.Panel; $body.SetBounds((S 24), (S 92), (S 612), (S 330)); $form.Controls.Add($body)
$btnBack = New-Object System.Windows.Forms.Button; $btnBack.Text = '< Back'; $btnBack.SetBounds((S 340), (S 435), (S 90), (S 32)); Style-Button $btnBack
$btnNext = New-Object System.Windows.Forms.Button; $btnNext.Text = 'Next >'; $btnNext.SetBounds((S 436), (S 435), (S 110), (S 32)); Style-Button $btnNext $true
$btnCancel = New-Object System.Windows.Forms.Button; $btnCancel.Text = 'Cancel'; $btnCancel.SetBounds((S 552), (S 435), (S 90), (S 32)); Style-Button $btnCancel
$form.Controls.AddRange(@($btnBack, $btnNext, $btnCancel)); $form.AcceptButton = $btnNext

function New-Label([string]$Text, [int]$Y, [int]$H, [switch]$Bold, $Color) {
    $l = New-Object System.Windows.Forms.Label; $l.Text = $Text; $l.SetBounds(0, $Y, (S 612), $H); $l.AutoSize = $false; $l.ForeColor = $(if ($Color) { $Color } else { $cText })
    if ($Bold) { $l.Font = New-Object System.Drawing.Font('Segoe UI', 10, [System.Drawing.FontStyle]::Bold) }
    $body.Controls.Add($l); return $l
}

$state = @{ Page = 0; Rom = ''; RomOk = $false; Folder = (Get-DefaultFolder); Desktop = $true; StartMenu = $true; Proc = $null; Log = ''; Err = ''; Why = ''; Timer = $null; Play = $true }
if ($env:DBZ_SETUP_ROM) { $state.Rom = $env:DBZ_SETUP_ROM }              # test hooks: preset ROM and folder
if ($env:DBZ_SETUP_DIR) { $state.Folder = $env:DBZ_SETUP_DIR }
$pages = @('Welcome', 'Rom', 'Folder', 'Options', 'Install', 'Done')
$handlers = @{}                                       # click handler of the primary button per page, set by the page function

function Show-Welcome {
    $title.Text = "Welcome to $ShortName"; $subtitle.Text = 'A native PC version of the Nintendo DS game, built from your own ROM.'
    [void](New-Label ("You will need:`n   - your own copy (a .nds file) of Dragon Ball Z - Attack of the Saiyans (Europe or USA)`n   - an internet connection and about 6 GB of free space`n   - 10 to 20 minutes the first time (the build tools are installed once)") 0 (S 110))
    [void](New-Label ("What happens: you pick your ROM and a folder, then setup installs free build tools (Visual Studio C++ build tools, Rust, LLVM, SDL3) if they are missing and builds the game from your ROM, right on your PC. Nothing from the game is downloaded: everything comes from your own cartridge.") (S 125) (S 90) -Color $cDim)
    [void](New-Label 'Windows may ask for permission to install the build tools: choose Yes.' (S 225) (S 30) -Color $cWarn)
    $btnBack.Enabled = $false; $btnNext.Text = 'Next >'; $btnNext.Enabled = $true
}
function Show-Rom {
    $title.Text = 'Your ROM'; $subtitle.Text = 'Choose the .nds file made from your cartridge, or drag it into this window.'
    [void](New-Label 'ROM file:' 0 (S 24) -Bold)
    $box = New-Object System.Windows.Forms.TextBox; $box.SetBounds(0, (S 28), (S 490), (S 28)); $box.ReadOnly = $true; $box.Text = $state.Rom; Style-Box $box; $body.Controls.Add($box)
    $browse = New-Object System.Windows.Forms.Button; $browse.Text = 'Browse...'; $browse.SetBounds((S 500), (S 27), (S 110), (S 30)); Style-Button $browse; $body.Controls.Add($browse)
    $status = New-Label '' (S 72) (S 90)
    $check = {
        param($path)
        $state.Rom = $path; $box.Text = $path; $status.ForeColor = $cDim; $status.Text = 'Checking the file...'; $form.Refresh()
        $r = Test-Rom $path; $state.RomOk = $r.Ok; $status.Text = $r.Text
        $status.ForeColor = $(if (-not $r.Ok) { $cBad } elseif ($r.Warn) { $cWarn } else { $cOk }); $btnNext.Enabled = $r.Ok
    }.GetNewClosure()
    $browse.Add_Click({
        $d = New-Object System.Windows.Forms.OpenFileDialog; $d.Filter = 'Nintendo DS ROM (*.nds)|*.nds|All files (*.*)|*.*'; $d.Title = 'Choose your ROM'
        if ($d.ShowDialog($form) -eq 'OK') { & $check $d.FileName }
    }.GetNewClosure())
    $script:dropCheck = $check
    [void](New-Label "Only a ROM you made from your own cartridge. It is copied into the game's folder, so the game can be rebuilt later." (S 175) (S 50) -Color $cDim)
    $btnBack.Enabled = $true; $btnNext.Text = 'Next >'; $btnNext.Enabled = $state.RomOk
    if ($state.Rom) { & $check $state.Rom }
}
function Show-Folder {
    $title.Text = 'Where to put the game'; $subtitle.Text = 'The game, its saves and settings all live in this folder.'
    [void](New-Label 'Folder:' 0 (S 24) -Bold)
    $box = New-Object System.Windows.Forms.TextBox; $box.SetBounds(0, (S 28), (S 490), (S 28)); $box.Text = $state.Folder; Style-Box $box; $body.Controls.Add($box)
    $change = New-Object System.Windows.Forms.Button; $change.Text = 'Change...'; $change.SetBounds((S 500), (S 27), (S 110), (S 30)); Style-Button $change; $body.Controls.Add($change)
    $status = New-Label '' (S 72) (S 80)
    $alt = New-Object System.Windows.Forms.Button; $alt.SetBounds(0, (S 160), (S 420), (S 30)); $alt.Visible = $false; Style-Button $alt; $body.Controls.Add($alt)
    $validate = {
        $state.Folder = $box.Text.Trim(); $r = Test-Folder $state.Folder; $status.Text = $r.Text
        $status.ForeColor = $(if (-not $r.Ok) { $cBad } elseif ($r.OneDrive) { $cWarn } else { $cDim })
        $alt.Visible = $r.Ok -and $r.OneDrive; $alt.Text = "Use $(Get-LocalFolder) instead"; $btnNext.Enabled = $r.Ok
    }.GetNewClosure()
    $box.Add_TextChanged($validate)
    $change.Add_Click({
        $d = New-Object System.Windows.Forms.FolderBrowserDialog; $d.Description = "Choose where to put the game (a folder called $FolderName is made inside it)."
        if ($d.ShowDialog($form) -eq 'OK') { $box.Text = Resolve-PickedFolder $d.SelectedPath }
    }.GetNewClosure())
    $alt.Add_Click({ $box.Text = Get-LocalFolder }.GetNewClosure())
    $btnBack.Enabled = $true; $btnNext.Text = 'Next >'; & $validate
}
function Show-Options {
    $title.Text = 'Shortcuts'; $subtitle.Text = 'How do you want to start the game?'
    $d = New-Object System.Windows.Forms.CheckBox; $d.Text = 'A shortcut on the desktop'; $d.Checked = $state.Desktop; $d.SetBounds(0, (S 10), (S 500), (S 28)); $d.ForeColor = $cText
    $m = New-Object System.Windows.Forms.CheckBox; $m.Text = 'A shortcut in the Start menu (with an uninstaller)'; $m.Checked = $state.StartMenu; $m.SetBounds(0, (S 44), (S 500), (S 28)); $m.ForeColor = $cText
    $d.Add_CheckedChanged({ $state.Desktop = $d.Checked }.GetNewClosure()); $m.Add_CheckedChanged({ $state.StartMenu = $m.Checked }.GetNewClosure())
    $body.Controls.AddRange(@($d, $m))
    [void](New-Label ("Ready to install:`n   ROM:      $($state.Rom)`n   Folder:   $($state.Folder)") (S 100) (S 80) -Color $cDim)
    $btnBack.Enabled = $true; $btnNext.Text = 'Install'; $btnNext.Enabled = $true
}
function Show-Failure([string]$Why) {         # why it stopped, and a report to share if the player wants to
    $title.Text = 'Something went wrong'; $subtitle.Text = 'Nothing is lost: you can go back and try again.'; $state.Why = $Why
    $line.ForeColor = $cBad; $line.Height = (S 92); $line.Text = "Setup stopped: $Why"; $btnBack.Enabled = $true; $btnCancel.Text = 'Close'
    $note = New-Label "You can share a report with the developers. Your name, folders, PC name and addresses are hidden in it. Nothing is sent until you do it yourself." (S 242) (S 40) -Color $cDim
    $make = { $form.Cursor = 'WaitCursor'; try { New-Report $state.Why } finally { $form.Cursor = 'Default' } }
    $tell = { param($t) $note.ForeColor = $cOk; $note.Text = $t }.GetNewClosure()
    $oops = { param($e) $note.ForeColor = $cBad; $note.Text = "That did not work: $($e.Exception.Message)" }.GetNewClosure()
    $defs = @(
        @('Look at it', { try { $f = Join-Path $env:TEMP 'dbz-setup-report.txt'; Save-Report (& $make) $f; Start-Process notepad.exe "`"$f`"" } catch { & $oops $_ } }.GetNewClosure()),
        @('Save as file...', {
            try {
                $d = New-Object System.Windows.Forms.SaveFileDialog; $d.FileName = 'dbz-setup-report.txt'; $d.Filter = 'Text (*.txt)|*.txt'; $d.Title = 'Save the report'; $d.InitialDirectory = [Environment]::GetFolderPath('Desktop')
                if ($d.ShowDialog($form) -eq 'OK') { Save-Report (& $make) $d.FileName; & $tell "Saved: $($d.FileName)`nYou can send this file, for example on Discord." }
            } catch { & $oops $_ }
        }.GetNewClosure()),
        @('Report on GitHub...', {
            try {
                $dir = Join-Path $env:TEMP 'dbz-setup-report'; New-Item -ItemType Directory -Force -Path $dir | Out-Null; $f = Join-Path $dir 'dbz-setup-report.txt'
                Save-Report (& $make) $f; Start-Process explorer.exe "/select,`"$f`""; Start-Process (Get-IssueUrl $state.Why)
                & $tell 'Your browser opens a filled in issue (a GitHub account is needed). Drag the file from the opened folder into it, then choose Create.'
            } catch { & $oops $_ }
        }.GetNewClosure()))
    $x = 0; foreach ($def in $defs) { $b = New-Object System.Windows.Forms.Button; $b.Text = $def[0]; $b.SetBounds($x, (S 290), (S 170), (S 32)); Style-Button $b; $b.Add_Click($def[1]); $body.Controls.Add($b); $x += (S 180) }
}
function Show-Install {
    $title.Text = 'Installing...'; $subtitle.Text = 'This takes a while the first time. You can leave this window open and do something else.'
    $steps = @('Build tools (installed once)', 'Reading your ROM', 'Recompiling the game code', 'Putting the game together')
    $script:labels = @(); for ($i = 0; $i -lt $steps.Count; $i++) { $script:labels += (New-Label ("   o  " + $steps[$i]) ($i * (S 28)) (S 26)) }
    $script:trackBg = $trackBg = New-Object System.Windows.Forms.Panel; $trackBg.SetBounds(0, (S 125), (S 612), (S 12)); $trackBg.BackColor = $cPanel
    $script:fill = $fill = New-Object System.Windows.Forms.Panel; $fill.SetBounds(0, 0, 0, (S 12)); $fill.BackColor = $cAccent; $trackBg.Controls.Add($fill); $body.Controls.Add($trackBg)
    $script:line = New-Label 'Starting...' (S 145) (S 180) -Color $cDim
    $script:steps = $steps
    $btnBack.Enabled = $false; $btnNext.Enabled = $false; $btnCancel.Text = 'Cancel'
    $state.Log = Join-Path $env:TEMP 'dbz-setup.log'; $state.Err = Join-Path $env:TEMP 'dbz-setup-err.log'
    Remove-Item -LiteralPath $state.Log, $state.Err -Force -ErrorAction SilentlyContinue      # of an earlier try
    try { Copy-Project $state.Folder } catch { Show-Failure $_.Exception.Message; return }
    $ps = Join-Path $env:windir 'System32\WindowsPowerShell\v1.0\powershell.exe'
    $state.Proc = Start-Process $ps -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$(Join-Path $state.Folder 'installer\prepare.ps1')`"", '-Rom', "`"$($state.Rom)`"", '-Dest', "`"$($state.Folder)`"") -WindowStyle Hidden -PassThru -RedirectStandardOutput $state.Log -RedirectStandardError $state.Err
    $null = $state.Proc.Handle                      # keeps the exit code readable after the process ends
    $t = New-Object System.Windows.Forms.Timer; $t.Interval = 700; $state.Timer = $t; $script:t = $t
    $t.Add_Tick({
        $txt = ''; try { $fsr = [IO.File]::Open($state.Log, 'Open', 'Read', 'ReadWrite'); $sr = New-Object IO.StreamReader($fsr); $txt = $sr.ReadToEnd(); $sr.Close() } catch { }
        $p = Read-Progress $txt
        for ($i = 0; $i -lt $labels.Count; $i++) {
            $mark = if ($i -lt $p.Step) { '+' } elseif ($i -eq $p.Step) { '>' } else { 'o' }
            $labels[$i].Text = "   $mark  " + $steps[$i]; $labels[$i].ForeColor = $(if ($i -lt $p.Step) { $cOk } elseif ($i -eq $p.Step) { $cText } else { $cDim })
        }
        $fill.Width = [int]($trackBg.Width * [math]::Min(4, $p.Step + 0.4) / 4); $line.Text = $p.Line; $line.ForeColor = $cDim
        if ($state.Proc.HasExited) {
            $t.Stop()
            if ($state.Proc.ExitCode -eq 0 -and $p.Done) { $fill.Width = $trackBg.Width; Go-Page 5 }
            else {
                $err = (Read-Progress (Read-LogText $state.Log)).Why
                if (-not $err) { $err = @((Read-LogText $state.Err) -split "`r?`n" | Where-Object { $_.Trim() } | Select-Object -Last 4) -join "`n" }
                Show-Failure $err
            }
        }
    })
    $t.Start()
}
function Show-Done {
    $title.Text = 'All done'; $subtitle.Text = "$ShortName is installed."
    Add-Shortcuts $state.Folder $state.Desktop $state.StartMenu; Register-Uninstall $state.Folder
    [void](New-Label ("The game is in:`n   $($state.Folder)`n`nControls: arrow keys = D-pad, X = A, Z = B, S = X, A = Y, Q / W = L / R, Enter = Start, Right Shift = Select, mouse = touch screen, Tab = fast forward. Every setting is in the menu bar at the top of the window.") 0 (S 160))
    $play = New-Object System.Windows.Forms.CheckBox; $play.Text = 'Play now'; $play.Checked = $true; $play.SetBounds(0, (S 190), (S 300), (S 28)); $play.ForeColor = $cText
    $play.Add_CheckedChanged({ $state.Play = $play.Checked }.GetNewClosure()); $body.Controls.Add($play)
    $btnBack.Visible = $false; $btnCancel.Visible = $false; $btnNext.Text = 'Finish'; $btnNext.Enabled = $true
}

function Go-Page([int]$n) {
    $state.Page = $n; $body.Controls.Clear(); $btnBack.Visible = $true
    switch ($pages[$n]) { 'Welcome' { Show-Welcome } 'Rom' { Show-Rom } 'Folder' { Show-Folder } 'Options' { Show-Options } 'Install' { Show-Install } 'Done' { Show-Done } }
}
$btnNext.Add_Click({
    if ($state.Page -eq 5) {
        if ($state.Play) { $exe = Join-Path $state.Folder 'game\dbz.exe'; Start-Process $exe -WorkingDirectory (Join-Path $state.Folder 'game') }
        $form.Close(); return
    }
    Go-Page ($state.Page + 1)
})
$btnBack.Add_Click({ if ($state.Page -gt 0) { Go-Page ($state.Page - 1) } })
$btnCancel.Add_Click({
    if ($state.Proc -and -not $state.Proc.HasExited) {
        if ([System.Windows.Forms.MessageBox]::Show('Stop the installation? It can be started again later.', $AppName, 'YesNo', 'Question') -ne 'Yes') { return }
        if ($state.Timer) { $state.Timer.Stop() }
        & taskkill.exe /PID $state.Proc.Id /T /F | Out-Null
    }
    $form.Close()
})
$form.AllowDrop = $true
$form.Add_DragEnter({ if ($_.Data.GetDataPresent([Windows.Forms.DataFormats]::FileDrop)) { $_.Effect = 'Copy' } })
$form.Add_DragDrop({ $f = $_.Data.GetData([Windows.Forms.DataFormats]::FileDrop); if ($state.Page -eq 1 -and $f) { & $script:dropCheck $f[0] } })
# test mode (DBZ_SETUP_AUTO=<report dir>): the wizard clicks through itself, saves a picture of every page and a report, then closes. No mouse needed.
if ($env:DBZ_SETUP_AUTO) {
    $rep = $env:DBZ_SETUP_AUTO; New-Item -ItemType Directory -Force -Path $rep | Out-Null
    $script:seen = -1; $script:ticks = 0; $script:shotDone = @{}
    function Save-Page([string]$name) { $b = New-Object System.Drawing.Bitmap($form.ClientSize.Width, $form.ClientSize.Height); $form.DrawToBitmap($b, (New-Object System.Drawing.Rectangle(0, 0, $b.Width, $b.Height))); $b.Save((Join-Path $rep "$name.png")); $b.Dispose() }
    $auto = New-Object System.Windows.Forms.Timer; $auto.Interval = 800
    $auto.Add_Tick({
        $script:ticks++
        $key = "$($state.Page)-$($title.Text)"
        if (-not $script:shotDone[$key]) { $script:shotDone[$key] = 1; Save-Page ("page{0}-{1}" -f $state.Page, ($title.Text -replace '[^A-Za-z]', '')); Add-Content (Join-Path $rep 'report.txt') "page $($state.Page): $($title.Text) | next=$($btnNext.Enabled)" }
        if ($title.Text -eq 'Something went wrong') { Add-Content (Join-Path $rep 'report.txt') "FAIL: $($script:line.Text)"; Save-Report (New-Report $state.Why) (Join-Path $rep 'dbz-setup-report.txt'); Add-Content (Join-Path $rep 'report.txt') (Get-IssueUrl $state.Why); $auto.Stop(); $form.Close(); return }
        if ($script:ticks -gt 1500) { Add-Content (Join-Path $rep 'report.txt') 'FAIL: timeout'; $auto.Stop(); $form.Close(); return }
        if ($state.Page -eq 4) { return }                                  # installing: wait
        if ($state.Page -eq 5) { $state.Play = $false; Add-Content (Join-Path $rep 'report.txt') 'DONE'; $auto.Stop(); $btnNext.PerformClick(); return }
        if ($btnNext.Enabled) { $btnNext.PerformClick() }
    })
    $auto.Start()
}
Go-Page 0
[void]$form.ShowDialog()
