# In-game updater, two steps, started by the game's update window (no console window):
#   -Mode Stage   downloads release <Tag> and builds it from your ROM in <project>\update\stage WHILE THE GAME KEEPS RUNNING; progress goes to update\status.txt
#   -Mode Finish  after the game closed: keeps the old version in update\previous\<old version>, swaps the new files in and starts the game
#   powershell -File installer\update.ps1 -Mode Stage|Finish -Tag v0.4.0 -Dest <project folder> [-WaitProcess dbz] [-Quiet 1]
# Only the source parts and game\dbz.exe / SDL3.dll / data / version.txt are replaced; the ROM, saves and settings are never touched.
param(
    [Parameter(Mandatory = $true)][ValidateSet('Stage', 'Finish')][string]$Mode,
    [Parameter(Mandatory = $true)][string]$Tag,
    [string]$Dest = '',
    [string]$GameDir = '',
    [string]$WaitProcess = '',
    [string]$Quiet = ''
)
$ErrorActionPreference = 'Stop'
$env:PSModulePath = "$env:USERPROFILE\Documents\WindowsPowerShell\Modules;$env:ProgramFiles\WindowsPowerShell\Modules;$env:windir\System32\WindowsPowerShell\v1.0\Modules"   # a PowerShell 7 parent leaves a path that Windows PowerShell cannot load its cmdlets from
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12      # older Windows 10 does not use it by itself
$ProgressPreference = 'SilentlyContinue'
$Repo = 'mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced'
if (-not $Dest) { $Dest = Split-Path -Parent $PSScriptRoot }
$Dest = [IO.Path]::GetFullPath($Dest)
if (-not $GameDir) { $GameDir = Join-Path $Dest 'game' }; $GameDir = [IO.Path]::GetFullPath($GameDir)     # where dbz.exe lives: <project>\game when installed, <project>\build in a development tree
$Upd = Join-Path $Dest 'update'; $Stage = Join-Path $Upd 'stage'
New-Item -ItemType Directory -Force -Path $Upd | Out-Null
$Log = Join-Path $Upd 'update.log'; $StatusFile = Join-Path $Upd 'status.txt'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$Parts = @('Install.bat', 'Install.sh', 'Update.bat', 'Update.sh', 'LICENSE', 'NOTICE', 'VERSION', 'README.md', 'Cargo.toml', 'Cargo.lock', '.gitattributes', 'installer', 'scripts', 'src', 'tools', 'docs', 'release')

function St([string]$state, [int]$pct, [string]$text) {
    Add-Content -LiteralPath $Log -Value ("{0} [{1}] {2}% {3}" -f (Get-Date -Format 's'), $state, $pct, $text)
    [IO.File]::WriteAllText($StatusFile, "$state`n$pct`n$text`n")
}
function Find-Rom {
    $r = Join-Path $Dest 'rom\game.nds'; if (Test-Path $r) { return $r }
    $any = Get-ChildItem -LiteralPath (Join-Path $Dest 'rom') -Filter *.nds -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($any) { return $any.FullName }
    throw 'No ROM found in the rom folder: run Install.bat once.'
}
function Get-Ver { $v = Join-Path $Dest 'VERSION'; if (Test-Path $v) { return (Get-Content $v -Raw).Trim() } else { return 'unknown' } }

try {
    if ($Mode -eq 'Stage') {
        Set-Content -LiteralPath $Log -Value "update to $Tag started $(Get-Date -Format s)"
        $ver = $Tag.TrimStart('v'); $rom = Find-Rom
        St 'working' 3 'Downloading the new version'
        $zip = Join-Path $env:TEMP "dbz-update-$ver.zip"; $tmp = Join-Path $env:TEMP "dbz-update-$ver"
        if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
        $ok = $false
        foreach ($url in @("https://github.com/$Repo/releases/download/$Tag/release-$ver.zip", "https://github.com/$Repo/archive/refs/tags/$Tag.zip")) {
            try { Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing; $ok = $true; break } catch { Add-Content $Log "download failed: $url $_" }
        }
        if (-not $ok) { throw 'The download did not work (no internet?).' }
        [IO.Compression.ZipFile]::ExtractToDirectory($zip, $tmp); Remove-Item $zip -Force
        $src = $tmp
        if (-not (Test-Path (Join-Path $src 'VERSION'))) { $inner = Get-ChildItem -LiteralPath $tmp -Directory | Select-Object -First 1; if ($inner) { $src = $inner.FullName } }
        if (-not (Test-Path (Join-Path $src 'src\app\front.c'))) { throw 'The download is not a release of this project.' }
        foreach ($bad in '*.exe', '*.dll', '*.nds') { if (Get-ChildItem -LiteralPath $src -Recurse -Filter $bad -ErrorAction SilentlyContinue) { throw "The download contains $bad files: refused." } }

        St 'working' 8 'Preparing the build folder'
        if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
        New-Item -ItemType Directory -Force -Path $Stage, (Join-Path $Stage 'rom') | Out-Null
        foreach ($p in $Parts) { $s = Join-Path $src $p; if (Test-Path $s) { Copy-Item -LiteralPath $s -Destination (Join-Path $Stage $p) -Recurse -Force } }
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
        Copy-Item -LiteralPath $rom -Destination (Join-Path $Stage 'rom\game.nds') -Force
        $deps = Join-Path $Dest 'deps\sdl3'; if (Test-Path $deps) { New-Item -ItemType Directory -Force -Path (Join-Path $Stage 'deps') | Out-Null; Copy-Item -LiteralPath $deps -Destination (Join-Path $Stage 'deps\sdl3') -Recurse -Force }

        St 'working' 12 'Building (a few minutes, you can keep playing)'
        $steps = @{ 'Checking the build tools' = 15; 'Reading your ROM' = 30; 'Recompiling the game code' = 40; 'Putting the game folder together' = 92; 'Done' = 97 }
        $stagePrep = Join-Path $Stage 'installer\prepare.ps1'
        $why = ''
        $ErrorActionPreference = 'Continue'                      # cargo writes progress to stderr, which must not abort the script
        & powershell -NoProfile -ExecutionPolicy Bypass -File $stagePrep -Rom (Join-Path $Stage 'rom\game.nds') -Dest $Stage 2>&1 | ForEach-Object {
            $line = "$_"; Add-Content -LiteralPath $Log -Value $line
            if ($line -match '^!! (.+)$') { $why = $Matches[1] }
            if ($line -match '^== (.+)$') { $k = $Matches[1]; $pct = if ($steps.ContainsKey($k)) { $steps[$k] } else { 50 }; St 'working' $pct $k }
        }
        $ec = $LASTEXITCODE; $ErrorActionPreference = 'Stop'
        if ($ec -ne 0 -or -not (Test-Path (Join-Path $Stage 'game\dbz.exe'))) { throw "The new version could not be built$(if ($why) { ": $why" }) (see update\update.log)." }
        St 'ready' 100 "Version $ver is ready"
    }
    else {
        if ($WaitProcess) { for ($i = 0; $i -lt 120 -and (Get-Process -Name $WaitProcess -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 } }
        $sg = Join-Path $Stage 'game'
        if (-not (Test-Path (Join-Path $sg 'dbz.exe'))) { throw 'There is no prepared update (update\stage).' }
        $old = Get-Ver; $prev = Join-Path $Upd "previous\$old"
        if (Test-Path $prev) { Remove-Item -Recurse -Force $prev }
        New-Item -ItemType Directory -Force -Path (Join-Path $prev 'game') | Out-Null
        foreach ($p in $Parts) { $s = Join-Path $Dest $p; if (Test-Path $s) { Copy-Item -LiteralPath $s -Destination $prev -Recurse -Force } }
        $game = $GameDir; $dataDir = Join-Path $game 'data'; if (-not (Test-Path $dataDir) -and (Test-Path (Join-Path $Dest 'extracted'))) { $dataDir = Join-Path $Dest 'extracted' }     # a development tree keeps the data in <project>\extracted
        foreach ($f in 'dbz.exe', 'SDL3.dll', 'version.txt') { $s = Join-Path $game $f; if (Test-Path $s) { Copy-Item -LiteralPath $s -Destination (Join-Path $prev 'game') -Force } }
        try {
            foreach ($p in $Parts) {
                $s = Join-Path $Stage $p; if (-not (Test-Path $s)) { continue }
                $d = Join-Path $Dest $p
                if ((Get-Item -LiteralPath $s).PSIsContainer) { if (Test-Path $d) { Remove-Item -Recurse -Force $d }; Copy-Item -LiteralPath $s -Destination $d -Recurse -Force }
                else { Copy-Item -LiteralPath $s -Destination $d -Force }
            }
            foreach ($f in 'dbz.exe', 'SDL3.dll', 'version.txt') { Copy-Item -LiteralPath (Join-Path $sg $f) -Destination (Join-Path $game $f) -Force }
            $s = Join-Path $sg 'dbzpack.exe'; if (Test-Path $s) { $t = Join-Path $game 'dbzpack.exe'; Remove-Item -Force "$t.old" -ErrorAction SilentlyContinue; try { Copy-Item -LiteralPath $s -Destination $t -Force } catch { Move-Item -LiteralPath $t -Destination "$t.old" -Force; Copy-Item -LiteralPath $s -Destination $t -Force } }     # the tool for mods (older versions had none); a running mod editor locks the file, but it can be renamed
            if (Test-Path $dataDir) { Remove-Item -Recurse -Force $dataDir }
            Move-Item -LiteralPath (Join-Path $sg 'data') -Destination $dataDir -Force
        } catch {
            Add-Content $Log "swap failed, restoring: $_"
            foreach ($p in $Parts) { $s = Join-Path $prev $p; if (Test-Path $s) { $d = Join-Path $Dest $p; if (Test-Path $d) { Remove-Item -Recurse -Force $d }; Copy-Item -LiteralPath $s -Destination $d -Recurse -Force } }
            foreach ($f in 'dbz.exe', 'SDL3.dll', 'version.txt') { $s = Join-Path $prev "game\$f"; if (Test-Path $s) { Copy-Item -LiteralPath $s -Destination (Join-Path $game $f) -Force } }
            throw
        }
        Remove-Item -Recurse -Force $Stage -ErrorAction SilentlyContinue
        Add-Content $Log "updated $old -> $Tag"
        Start-Process -FilePath (Join-Path $game 'dbz.exe') -WorkingDirectory $game
    }
} catch {
    St 'error' 0 ($_.Exception.Message)
    if ($Mode -eq 'Finish') { $exe = Join-Path $GameDir 'dbz.exe'; if (Test-Path $exe) { Start-Process -FilePath $exe -WorkingDirectory $GameDir } }     # never leave the player without a game
    exit 1
}
