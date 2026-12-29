New-Item -ItemType Directory -Force shots | Out-Null
$shots = (Resolve-Path shots).Path
$video = (Resolve-Path test.mp4).Path
$copy = "$env:RUNNER_TEMP\smtest"
Copy-Item "dist\SMEARMOSH-v$env:VERSION-win64" $copy -Recurse
$msys = (& msys2 -c 'cygpath -w /ucrt64/bin').Trim()
Copy-Item "$msys\opengl32.dll", "$msys\libgallium_wgl.dll" $copy
Get-ChildItem "$msys\*.dll" | Where-Object { $_.Name -notmatch '^(av|sw|postproc)' -and -not (Test-Path "$copy\$($_.Name)") } | Copy-Item -Destination $copy
$cdb = "${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe"
"cdb: $(Test-Path $cdb)"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Shot($name) {
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $bmp.Save("$shots\$name.png")
}
function Try1($name, $driver, $list) {
  if ($driver) { $env:GALLIUM_DRIVER = $driver } else { Remove-Item Env:GALLIUM_DRIVER -ErrorAction SilentlyContinue }
  $p = Start-Process "$copy\smearmosh.exe" -ArgumentList $list -PassThru -RedirectStandardError "$shots\$name.txt"
  $null = $p.Handle
  Start-Sleep 15
  Shot $name
  if ($p.HasExited) { "$name : closed, exit $('{0:x8}' -f $p.ExitCode)" } else { "$name : alive, title '$($p.MainWindowTitle)'"; $null = $p.CloseMainWindow(); if ($p.WaitForExit(15000)) { "   closed ok, exit $($p.ExitCode)" } else { "   did not close"; $p.Kill() } }
  Get-Content "$shots\$name.txt" | Select-Object -First 8
}
$v = "`"$video`""
Try1 'default' $null @($v)
Try1 'default-novideo' $null @()
Try1 'llvmpipe' 'llvmpipe' @($v)
Try1 'llvmpipe-cpu' 'llvmpipe' @($v, '--cpu')
Remove-Item Env:GALLIUM_DRIVER -ErrorAction SilentlyContinue
$p = Start-Process $cdb -ArgumentList '-g', '-logo', "$shots\cdb.txt", '-c', '"~*k 40; q"', "$copy\smearmosh.exe", $v -PassThru
if (-not $p.WaitForExit(90000)) { 'debugger run stayed alive'; $p.Kill() }
Get-Content "$shots\cdb.txt" | Where-Object { $_ -notmatch '^ModLoad' } | Select-Object -First 220
Get-WinEvent -FilterHashtable @{LogName='Application'; Level=2} -MaxEvents 6 -ErrorAction SilentlyContinue | ForEach-Object { $_.Message }
