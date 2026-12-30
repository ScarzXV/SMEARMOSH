# Installs the finished setup.exe on a clean Windows, checks every DLL is there, and runs the app.
param([string]$Setup, [string]$Version, [string]$Video)
$ErrorActionPreference = 'Stop'
$video = (Resolve-Path $Video).Path
New-Item -ItemType Directory -Force shots | Out-Null
$shots = (Resolve-Path shots).Path

function Run($exe, $list, $sec) {
  $p = Start-Process $exe -ArgumentList $list -PassThru
  $null = $p.Handle
  if (-not $p.WaitForExit($sec * 1000)) { $p.Kill(); throw "$exe did not finish in $sec s" }
  $p.ExitCode
}

$dir = "$env:ProgramFiles\SMEARMOSH"
$uninst = 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\SMEARMOSH'
$msys = (& msys2 -c 'cygpath -w /ucrt64/bin').Trim()
$env:GALLIUM_DRIVER = 'llvmpipe'   # Mesa's default Direct3D 12 mode exits the process on these machines
# Build machines have no GPU: Mesa draws OpenGL in software.
function Add-Mesa($to) {
  $added = @(Get-ChildItem "$msys\*.dll" | Where-Object { $_.Name -notmatch '^(av|sw|postproc)' -and -not (Test-Path "$to\$($_.Name)") })
  $added | Copy-Item -Destination $to
  $added | ForEach-Object { "$to\$($_.Name)" }
}

# ---- Update: the last release is open while the new installer runs, like Menu > Check for updates does it ----
$old = $null
try { $old = Invoke-RestMethod "https://api.github.com/repos/$env:GITHUB_REPOSITORY/releases/latest" } catch { 'no earlier release, skipping the update test' }
if ($old -and $old.tag_name -ne "v$Version") {
  $asset = $old.assets | Where-Object { $_.name -like '*-setup.exe' } | Select-Object -First 1
  Invoke-WebRequest $asset.browser_download_url -OutFile old-setup.exe
  $code = Run (Resolve-Path old-setup.exe).Path '/S' 300
  if ($code -ne 0) { throw "old installer exit code $code" }
  $mesa = Add-Mesa $dir
  $app = Start-Process "$dir\smearmosh.exe" -PassThru
  $null = $app.Handle
  Start-Sleep 12
  if ($app.HasExited) { throw "$($old.tag_name) did not stay open" }
  # Explorer reopens the app, so Explorer itself has to know about the software driver
  [Environment]::SetEnvironmentVariable('GALLIUM_DRIVER', 'llvmpipe', 'Machine')
  "explorer running: $(@(Get-Process explorer -ErrorAction SilentlyContinue).Count)"
  Get-Process explorer -ErrorAction SilentlyContinue | Stop-Process -Force
  Start-Sleep 5
  if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe; Start-Sleep 5 }
  $up = Start-Process (Resolve-Path $Setup).Path -ArgumentList '/S', '/UPDATE' -PassThru
  $null = $up.Handle
  Start-Sleep 3
  $null = $app.CloseMainWindow()
  if (-not $up.WaitForExit(300000)) { throw 'the update did not finish' }
  if ($up.ExitCode -ne 0) { throw "update exit code $($up.ExitCode)" }
  $now = (Get-ItemProperty $uninst).DisplayVersion
  if ($now -ne $Version) { throw "still $now after the update" }
  $again = @()
  for ($i = 0; $i -lt 100 -and -not $again.Count; $i++) { Start-Sleep -Milliseconds 200; $again = @(Get-Process smearmosh -ErrorAction SilentlyContinue) }
  Start-Sleep 6
  $still = @(Get-Process smearmosh -ErrorAction SilentlyContinue).Count
  "seen starting: $($again.Count), still open after 6 s: $still"
  "updated $($old.tag_name) -> v$now, reopened: $($again.Count -gt 0)"
  $again | Stop-Process -Force
  Start-Sleep 2
  $mesa | Remove-Item -Force
}

# ---- Fresh install ----
$code = Run (Resolve-Path $Setup).Path '/S' 300
if ($code -ne 0) { throw "installer exit code $code" }
$key = Get-ItemProperty $uninst
if ($key.DisplayVersion -ne $Version) { throw "installed version is $($key.DisplayVersion)" }
foreach ($f in "$dir\smearmosh.exe", "$dir\licenses\FFmpeg-LGPL.txt", "$env:PUBLIC\Desktop\SMEARMOSH.lnk") {
  if (-not (Test-Path $f)) { throw "missing $f" }
}

if (Test-Path "$dir\opengl32.dll") { throw 'a software OpenGL driver got packed into the installer' }

# With no MSYS2 on PATH, a missing DLL stops the process before main() with a negative exit code.
$oldPath = $env:PATH
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$code = Run "$dir\smearmosh.exe" '--uninstall-vcam' 60
if ($code -ne 0 -and $code -ne 4) { throw "smearmosh.exe could not start, exit code $code" }
"DLL check ok (exit $code)"

# Then really run it, from a copy of the install that has the software graphics driver.
$env:PATH = $oldPath
$copy = "$env:RUNNER_TEMP\smtest"
Copy-Item $dir $copy -Recurse
$null = Add-Mesa $copy
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"

function Shot($name) {
  Add-Type -AssemblyName System.Windows.Forms, System.Drawing
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $bmp.Save("$shots\$name.png")
}
foreach ($mode in 'gpu', 'cpu') {
  $list = @("`"$video`"")
  if ($mode -eq 'cpu') { $list += '--cpu' }
  $p = Start-Process "$copy\smearmosh.exe" -ArgumentList $list -PassThru -RedirectStandardError "$shots\$mode.txt"
  $null = $p.Handle
  Start-Sleep 20
  Shot $mode
  if ($p.HasExited) { Get-Content "$shots\$mode.txt"; throw "$mode run closed by itself, exit code $($p.ExitCode)" }
  $p.Refresh()
  if ($p.MainWindowTitle -notmatch 'SMEARMOSH') { throw "$mode run shows '$($p.MainWindowTitle)'" }
  $null = $p.CloseMainWindow()
  if (-not $p.WaitForExit(20000)) { Shot "$mode-stuck"; $p.Kill(); throw "$mode run did not close" }
  if ($p.ExitCode -ne 0) { throw "$mode run exit code $($p.ExitCode)" }
  "$mode run ok"
}
$log = Get-ChildItem "$env:APPDATA\SMEARMOSH" -Filter crash.log -Recurse -ErrorAction SilentlyContinue
if ($log) { Get-Content $log.FullName; throw 'the app wrote a crash report' }

$env:PATH = $oldPath
$code = Run "$dir\uninstall.exe" '/S' 60
"uninstaller exit $code"
