# Removes TouchCursorKeeper completely: process, files, autostart, tray settings, Installed apps entry.
$app = 'TouchCursorKeeper'
$dst = Join-Path $env:LOCALAPPDATA "Programs\$app"
$exe = Join-Path $dst "$app.exe"
$cv = 'HKCU:\Software\Microsoft\Windows\CurrentVersion'

if (Get-Process $app -ErrorAction SilentlyContinue) {
    if (Test-Path $exe) { Start-Process $exe '/exit' -Wait }   # quits cleanly and removes the tray icon
    Start-Sleep -Milliseconds 700
    Get-Process $app -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Milliseconds 300
}

Remove-ItemProperty "$cv\Run" $app -ErrorAction SilentlyContinue
Remove-ItemProperty "$cv\Explorer\StartupApproved\Run" $app -ErrorAction SilentlyContinue
Get-ChildItem 'HKCU:\Control Panel\NotifyIconSettings' -ErrorAction SilentlyContinue |
    Where-Object { "$($_.GetValue('ExecutablePath'))" -like "*\$app\$app.exe" } | Remove-Item -Recurse
Set-Location $env:TEMP
if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
Remove-Item "$cv\Uninstall\$app" -Recurse -ErrorAction SilentlyContinue

if (Test-Path $dst) { Write-Host "Could not delete $dst" -ForegroundColor Yellow }
else { Write-Host "$app has been removed." -ForegroundColor Green }
