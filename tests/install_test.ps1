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

$code = Run (Resolve-Path $Setup).Path '/S' 300
if ($code -ne 0) { throw "installer exit code $code" }
$dir = "$env:ProgramFiles\SMEARMOSH"
$key = Get-ItemProperty 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\SMEARMOSH'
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

# Build machines have no GPU: Mesa draws OpenGL in software, in a copy of the install.
$env:PATH = $oldPath
$env:GALLIUM_DRIVER = 'llvmpipe'   # Mesa's default Direct3D 12 mode exits the process on these machines
$copy = "$env:RUNNER_TEMP\smtest"
Copy-Item $dir $copy -Recurse
$msys = (& msys2 -c 'cygpath -w /ucrt64/bin').Trim()
Copy-Item "$msys\opengl32.dll", "$msys\libgallium_wgl.dll" $copy
Get-ChildItem "$msys\*.dll" | Where-Object { $_.Name -notmatch '^(av|sw|postproc)' -and -not (Test-Path "$copy\$($_.Name)") } | Copy-Item -Destination $copy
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
