# Builds the PC game from the user's own ROM inside an installed project folder. Called by the setup wizard (or by hand):
#   powershell -File installer\prepare.ps1 -Rom "C:\path\game.nds" [-Dest <folder with this project>]
# Output lines starting with "== " are the progress steps the wizard shows, a line starting with "!! " is why it stopped.
#   -Test  load the functions only (nothing is installed or built), for checking them
param(
    [string]$Rom = '',
    [string]$Dest = '',                        # default: the folder this script's folder is in
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
$env:PSModulePath = "$PSHOME\Modules"          # started from PowerShell 7 or the game, the path names modules this PowerShell cannot load
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12      # older Windows 10 does not use it by itself
$ProgressPreference = 'SilentlyContinue'      # the progress bar makes Invoke-WebRequest and Expand-Archive very slow in Windows PowerShell
if (-not $Dest) { $Dest = Split-Path -Parent $PSScriptRoot }    # not in param(): Windows PowerShell has no script path there with -File
$Dest = [IO.Path]::GetFullPath($Dest)

$Sdl = @{
    Version = '3.4.22'
    Url     = 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-VC.zip'
    Sha256  = '8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b'
}

function Update-Path {                       # tools installed a moment ago are not in this process' PATH yet
    $m = [Environment]::GetEnvironmentVariable('Path', 'Machine'); $u = [Environment]::GetEnvironmentVariable('Path', 'User')
    $parts = @($env:Path -split ';') + @($m -split ';') + @($u -split ';') + @("$env:USERPROFILE\.cargo\bin", "$env:ProgramFiles\LLVM\bin")
    $env:Path = (($parts | Where-Object { $_ } | Select-Object -Unique) -join ';')
}
function Test-Tool([string]$Name) { return [bool](Get-Command $Name -ErrorAction SilentlyContinue) }
function Test-BuildTools {
    $vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vw)) { return $false }
    $p = & $vw -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    return ([bool]$p -and (Test-WindowsSdk))
}
function Test-WindowsSdk {                   # Visual Studio can be there without it: then nothing can be linked
    foreach ($k in 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Microsoft SDKs\Windows\v10.0', 'HKLM:\SOFTWARE\Microsoft\Microsoft SDKs\Windows\v10.0') {
        $r = (Get-ItemProperty -Path $k -ErrorAction SilentlyContinue).InstallationFolder
        if ($r -and (Get-ChildItem -Path (Join-Path $r 'Lib\10.*\um\x64\kernel32.lib') -ErrorAction SilentlyContinue)) { return $true }
    }
    return $false
}
function Get-Cpu {                           # of Windows, not of this process
    if ($env:PROCESSOR_ARCHITEW6432) { return $env:PROCESSOR_ARCHITEW6432 }; return $env:PROCESSOR_ARCHITECTURE
}
function Test-System([Version]$Os, [string]$Cpu) {      # why the game cannot be built on this PC, or nothing
    if ($Os.Major -lt 10) { return 'This needs Windows 10 or 11 (the build tools do not run on older versions).' }
    if ($Cpu -notin 'AMD64', 'ARM64') { return 'This needs a 64-bit Windows.' }
}
$Toolchain = 'stable-x86_64-pc-windows-msvc'
function Test-Cargo {                        # rustup's cargo.exe exists without a toolchain too: it has to run
    if (-not (Test-Tool 'cargo')) { return $false }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'      # Windows PowerShell turns a program's error output into an exception
    try {
        & cargo --version 2>&1 | Out-Null; if ($LASTEXITCODE -ne 0) { return $false }
        return ((Get-Cpu) -ne 'ARM64' -or [bool](@(& rustc -vV 2>$null) -match ('^host: ' + $Toolchain.Substring(7) + '$')))      # the ARM Rust needs other build tools
    } catch { return $false } finally { $ErrorActionPreference = $old }
}

# The same tools straight from their makers, for a PC where winget is missing or does not work.
$Direct = @{
    VS   = @{ Url = 'https://aka.ms/vs/17/release/vs_buildtools.exe'; Signer = 'Microsoft Corporation' }      # always the newest one: checked by its signature
    Rust = @{ Url = 'https://static.rust-lang.org/rustup/archive/1.29.3/x86_64-pc-windows-msvc/rustup-init.exe'
              Sha256 = '38027d51d69a5d05493627a0634dbea52d6cd793c8f072d2373d3f4163eec7db' }
    LLVM = @{ Url = 'https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.7/LLVM-23.1.7-win64.msi'
              Sha256 = 'cd0b22824b56c238f1049d87d62e849469b1cc8e8101b594e1d96d66d12ddbac' }
}
$VcParts = '--add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --includeRecommended'

function Get-Sha256([string]$File) {         # .NET, not Get-FileHash (see the ROM check below)
    $sha = [Security.Cryptography.SHA256]::Create(); $fs = [IO.File]::OpenRead($File)
    try { return ([BitConverter]::ToString($sha.ComputeHash($fs)) -replace '-', '').ToLower() } finally { $fs.Close() }
}
function Get-File([string]$Url, [string]$File) {         # three tries, then curl (part of Windows 10 and 11), which goes through some proxies the other does not
    for ($i = 1; ; $i++) {
        try { Invoke-WebRequest -Uri $Url -OutFile $File -UseBasicParsing; return }
        catch {
            if ($i -lt 3) { Start-Sleep -Seconds (2 * $i); continue }
            $why = $_.Exception.Message; $curl = Join-Path $env:windir 'System32\curl.exe'
            if (Test-Path $curl) { $p = Start-Process $curl -ArgumentList "-L -f -s --retry 2 -o `"$File`" `"$Url`"" -Wait -PassThru -WindowStyle Hidden; if ($p.ExitCode -eq 0) { return } }
            throw "$Url could not be downloaded ($why). Is this PC online, and does a firewall or virus scanner block it?"
        }
    }
}
function Get-Download($What) {               # a file from $Direct in a new folder of its own; refused when it is not the expected one
    $dir = Join-Path $env:TEMP ("dbz-tool-" + [Guid]::NewGuid().ToString('N')); New-Item -ItemType Directory -Path $dir | Out-Null
    $f = Join-Path $dir ($What.Url -split '/')[-1]
    Get-File $What.Url $f
    if ($What.Sha256) { $good = (Get-Sha256 $f) -eq $What.Sha256 }
    else { $sig = Get-AuthenticodeSignature -LiteralPath $f; $good = $sig.Status -eq 'Valid' -and $sig.SignerCertificate.Subject -match ("(^|, )O=" + [regex]::Escape($What.Signer) + "(,|$)") }
    if (-not $good) { Remove-Item -Recurse -Force $dir; throw "the download from $($What.Url) is not the expected file" }
    return $f
}
function Start-Setup([string]$File, [string]$Arguments, [switch]$Admin) {      # runs an installer to its end, gives its exit code
    $p = @{ FilePath = $File; ArgumentList = $Arguments; Wait = $true; PassThru = $true }
    if ($Admin) { $p.Verb = 'RunAs' } else { $p.WindowStyle = 'Hidden' }
    return (Start-Process @p).ExitCode
}
function Invoke-Winget([string]$Id, [string]$Override) {                       # gives winget's exit code; its output goes to the log
    $a = @('install', '--id', $Id, '-e', '--source', 'winget', '--accept-package-agreements', '--accept-source-agreements', '--silent', '--disable-interactivity')
    if ($Override) { $a += @('--override', $Override) } elseif ((Get-Cpu) -eq 'ARM64') { $a += @('--architecture', 'x64') }      # the game is a 64-bit Intel program, also on ARM
    & winget @a | Out-Host
    return $LASTEXITCODE
}
function Test-Winget([string]$Id) {          # on ARM winget would bring the ARM Rust, which needs other build tools
    return ((Test-Tool 'winget') -and -not ($Id -eq 'Rustlang.Rustup' -and (Get-Cpu) -eq 'ARM64'))
}
function Install-VsDirect {
    $vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $setup = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\setup.exe'
    $have = if (Test-Path $vw) { & $vw -latest -products Microsoft.VisualStudio.Product.BuildTools -property installationPath 2>$null | Select-Object -First 1 }
    if ($have -and (Test-Path $setup)) {     # the build tools are there, only their C++ part is missing: winget says "nothing to update" then
        return Start-Setup $setup "modify --installPath `"$have`" $VcParts --quiet --norestart" -Admin
    }
    $f = Get-Download $Direct.VS
    try { return Start-Setup $f "--wait --quiet --norestart $VcParts" -Admin } finally { Remove-Item -Recurse -Force (Split-Path -Parent $f) -ErrorAction SilentlyContinue }
}
function Install-RustDirect {
    $f = Get-Download $Direct.Rust
    try { return Start-Setup $f '-y --default-toolchain stable-x86_64-pc-windows-msvc --profile minimal' } finally { Remove-Item -Recurse -Force (Split-Path -Parent $f) -ErrorAction SilentlyContinue }
}
function Install-LlvmDirect {
    $f = Get-Download $Direct.LLVM
    try { return Start-Setup (Join-Path $env:windir 'System32\msiexec.exe') "/i `"$f`" /qn /norestart" -Admin } finally { Remove-Item -Recurse -Force (Split-Path -Parent $f) -ErrorAction SilentlyContinue }
}
# Installs one tool: winget first, then the maker's own installer. What counts is whether the tool is there afterwards, not the exit code: winget
# reports "restart to finish" (0x8A150109) and "no update to install" (0x8A15002B) as errors although the first one is a success, and the second
# one is no success when a part of the tool is missing.
function Install-Tool([string]$Name, [string]$Id, [string]$Override, [scriptblock]$Check, [scriptblock]$ByHand, [string]$Page) {
    if (& $Check) { return }
    $why = @(); $restart = $false
    Write-Output "   Installing $Name"
    if (Test-Winget $Id) {
        $code = $null
        try { $code = Invoke-Winget $Id $Override } catch { $why += "winget: $($_.Exception.Message)" }
        Update-Path
        if (& $Check) { return }
        if ($null -ne $code) { $why += ('winget: code 0x{0:X8}' -f [int]$code); if ($code -in -1978334967, -1978334966, -1978334965) { $restart = $true } }
    } else { $why += 'winget: not used' }
    if (-not $restart) {
        Write-Output "   Installing $Name with its own installer (winget did not do it)"
        try {
            $code = & $ByHand | Select-Object -Last 1
            Update-Path
            if (& $Check) { return }
            $why += "own installer: code $code"; if ($code -in 3010, 1641) { $restart = $true }
        } catch { $why += "own installer: $($_.Exception.Message)" }
    }
    if ($restart) { throw "$Name needs a restart of Windows to finish. Restart the PC and run setup again." }
    throw "$Name could not be installed ($($why -join '; ')). Install it by hand from $Page and run setup again."
}
function Install-BuildTools {
    Update-Path
    Install-Tool 'the Visual Studio C++ build tools (a few GB, Windows asks for permission)' 'Microsoft.VisualStudio.2022.BuildTools' "--wait --quiet --norestart $VcParts" `
        { Test-BuildTools } { Install-VsDirect } 'https://aka.ms/vs/17/release/vs_buildtools.exe (choose "Desktop development with C++")'
    Install-Tool 'Rust' 'Rustlang.Rustup' '' {      # rustup without a chosen toolchain: choose one
        if ((Test-Tool 'rustup') -and -not (Test-Cargo)) {
            $ErrorActionPreference = 'Continue'
            if ((Get-Cpu) -eq 'ARM64') { & rustup toolchain install $Toolchain --profile minimal --force-non-host 2>&1 | Out-Host; $env:RUSTUP_TOOLCHAIN = $Toolchain }      # only for this setup: the player's own choice stays
            else { & rustup default stable-msvc 2>&1 | Out-Host }
        }
        Test-Cargo
    } { Install-RustDirect } 'https://rustup.rs'
    Install-Tool 'LLVM (clang)' 'LLVM.LLVM' '' { Test-Tool 'clang' } { Install-LlvmDirect } 'https://github.com/llvm/llvm-project/releases'
}

if ($Test) { return }
trap { Write-Output "!! $($_.Exception.Message)"; exit 1 }                     # one plain line for the wizard, whatever the language of Windows
if (-not $Rom) { throw 'Which ROM? Use: prepare.ps1 -Rom "C:\path\game.nds"' }
Set-Location -LiteralPath $Dest
$no = Test-System ([Environment]::OSVersion.Version) (Get-Cpu); if ($no) { throw $no }

Write-Output '== Checking the build tools'
Install-BuildTools

$sdlDir = Join-Path $Dest "deps\sdl3\SDL3-$($Sdl.Version)"
if (-not (Test-Path (Join-Path $sdlDir 'include\SDL3\SDL.h'))) {
    Write-Output '   Downloading SDL3 (window and input library)'
    $zip = Join-Path $env:TEMP "sdl3-$($Sdl.Version).zip"
    Get-File $Sdl.Url $zip
    $h = Get-Sha256 $zip
    if ($h -ne $Sdl.Sha256) { Remove-Item $zip -Force; throw "The SDL3 download does not match its checksum ($h). Try again later." }
    New-Item -ItemType Directory -Force -Path (Join-Path $Dest 'deps\sdl3') | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $out = Join-Path $Dest 'deps\sdl3'; if (Test-Path $sdlDir) { Remove-Item -Recurse -Force $sdlDir }
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $out)
    Remove-Item $zip -Force
}
$env:SDL3_DIR = $sdlDir

Write-Output '== Reading your ROM'
$romDir = Join-Path $Dest 'rom'; New-Item -ItemType Directory -Force -Path $romDir | Out-Null
$romTarget = Join-Path $romDir 'game.nds'
if ([IO.Path]::GetFullPath($Rom) -ne [IO.Path]::GetFullPath($romTarget)) {
    Copy-Item -LiteralPath $Rom -Destination $romTarget -Force
}
$sha1 = [Security.Cryptography.SHA1]::Create(); $rf = [IO.File]::OpenRead($romTarget)      # .NET, not Get-FileHash: that cmdlet is missing when the module path is not set (started from the game)
try { $romSha = ([BitConverter]::ToString($sha1.ComputeHash($rf)) -replace '-', '').ToLower() } finally { $rf.Close() }
$knownRoms = @{ '38514326cb14ab397028e80d8c093749940ef5be' = 'Europe (BRPP)'; 'b5d8ebbc8813db68270ea02f0e581f6005f54736' = 'USA (BRPE)' }
if ($knownRoms.ContainsKey($romSha)) { Write-Output "   $($knownRoms[$romSha]): the dump the game was tested with" }
else { Write-Output "   This ROM ($romSha) is not one of the dumps the game was tested with: it may still work if it is a BRPP or BRPE ROM." }
& cargo build --release -p ndsx
if ($LASTEXITCODE -ne 0) { throw 'The tools could not be built (see the log).' }
& cargo run --release -p ndsx -- $romTarget
if ($LASTEXITCODE -ne 0) { throw 'The ROM could not be read (is it a Nintendo DS ROM?).' }

Write-Output '== Recompiling the game code'
if (Test-Path build) { Remove-Item -Recurse -Force build }
& cmd.exe /c ".\scripts\build.bat"
if ($LASTEXITCODE -ne 0) { throw 'Building the game failed (see the log).' }
if (-not (Test-Path 'build\dbz.exe')) { throw 'The game program was not built (SDL3 missing?).' }

Write-Output '== Putting the game folder together'
$game = Join-Path $Dest 'game'; New-Item -ItemType Directory -Force -Path $game | Out-Null
Copy-Item 'build\dbz.exe', 'build\SDL3.dll' -Destination $game -Force
if (Test-Path 'build\dbzpack.exe') { $t = Join-Path $game 'dbzpack.exe'; Remove-Item -Force "$t.old" -ErrorAction SilentlyContinue; try { Copy-Item 'build\dbzpack.exe' -Destination $t -Force } catch { Move-Item -LiteralPath $t -Destination "$t.old" -Force; Copy-Item 'build\dbzpack.exe' -Destination $t -Force } }     # the tool for mods; a running mod editor locks the file, but it can be renamed
$data = Join-Path $game 'data'
if (Test-Path $data) { Remove-Item -Recurse -Force $data }
if (Test-Path (Join-Path $Dest '.git')) {                       # a development checkout keeps its build and extracted files
    Copy-Item -LiteralPath (Join-Path $Dest 'extracted') -Destination $data -Recurse -Force
} else {
    Move-Item -LiteralPath (Join-Path $Dest 'extracted') -Destination $data -Force
    Remove-Item -Recurse -Force 'build', 'target' -ErrorAction SilentlyContinue      # the lifted code is derived from the ROM: not kept around
}
$ver = if (Test-Path (Join-Path $Dest 'VERSION')) { (Get-Content (Join-Path $Dest 'VERSION') -Raw).Trim() } else { '?' }
Set-Content -LiteralPath (Join-Path $game 'version.txt') -Value @("version $ver", "built $((Get-Date).ToString('yyyy-MM-dd'))", "rom sha1 $romSha") -Encoding ASCII
Write-Output '== Done'
