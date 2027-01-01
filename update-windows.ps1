$ErrorActionPreference = 'Stop'
$stage = $env:NOX_STAGE
$target = $env:NOX_TARGET
$exe = Join-Path $target 'nox-alarm.exe'
$backup = Join-Path $stage 'backup'
$installed = @()
try {
    $parent = Get-Process -Id $env:NOX_PID -ErrorAction SilentlyContinue
    if ($parent -and !$parent.WaitForExit(30000)) { throw 'Nox Alarm is still running.' }
    Expand-Archive -LiteralPath (Join-Path $stage 'nox-alarm-windows-x86_64.zip') -DestinationPath $stage
    $source = Join-Path $stage 'nox-alarm-windows-x86_64'
    foreach ($file in 'nox-alarm.exe', 'curl.exe', 'Qt6Core.dll', 'platforms\qwindows.dll') {
        if (!(Test-Path -LiteralPath (Join-Path $source $file) -PathType Leaf)) { throw "Missing $file" }
    }
    # Replace only files shipped in the ZIP. Leave settings and other user files alone.
    foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File) {
        $relative = $file.FullName.Substring($source.Length + 1)
        $dest = Join-Path $target $relative
        $saved = Join-Path $backup $relative
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest)) | Out-Null
        if ([IO.File]::Exists($dest)) {
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($saved)) | Out-Null
            [IO.File]::Copy($dest, $saved)
        }
        $installed += $relative
        [IO.File]::Copy($file.FullName, $dest, $true)
    }
    if ($env:NOX_SMOKE_TEST) {
        $app = Start-Process -FilePath $exe -WorkingDirectory $target -ArgumentList '--smoke-test' -PassThru
        if (!$app.WaitForExit(30000) -or $app.ExitCode -ne 0) { throw 'Windows smoke test failed' }
    } else {
        Start-Process -FilePath $exe -WorkingDirectory $target
    }
} catch {
    $message = $_.Exception.Message
    foreach ($relative in $installed) {
        $dest = Join-Path $target $relative
        $saved = Join-Path $backup $relative
        try {
            if ([IO.File]::Exists($saved)) { [IO.File]::Copy($saved, $dest, $true) }
            else { [IO.File]::Delete($dest) }
        } catch { $message += "`n$($_.Exception.Message)" }
    }
    if ($env:NOX_SMOKE_TEST) { throw $message }
    Add-Type -AssemblyName System.Windows.Forms
    [Windows.Forms.MessageBox]::Show("$message`nBackup: $backup", 'Nox Alarm') | Out-Null
    exit 1
}
Set-Location -LiteralPath $target
[Environment]::CurrentDirectory = $target
Remove-Item -LiteralPath $stage -Recurse -Force
