param(
    [string]$Pfx = $env:FOC48_SIGN_PFX,
    [string]$Password = $env:FOC48_SIGN_PASSWORD,
    [string]$Thumbprint = $env:FOC48_SIGN_SHA1
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$bin = Join-Path $root 'bin'

$signtool = @(
    "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.19041.0\x64\signtool.exe",
    "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $signtool) {
    $signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\' } |
        Sort-Object FullName -Descending |
        Select-Object -First 1 -ExpandProperty FullName
}
if (-not $signtool) {
    throw 'signtool.exe not found. Install the Windows SDK or pass a valid PFX/thumbprint.'
}
if (-not $Pfx -and -not $Thumbprint) {
    throw 'Set FOC48_SIGN_PFX (+ FOC48_SIGN_PASSWORD) or FOC48_SIGN_SHA1 (certificate thumbprint).'
}

$signArgs = @('sign', '/fd', 'SHA256')
if ($Pfx) {
    $signArgs += @('/f', $Pfx)
    if ($Password) { $signArgs += @('/p', $Password) }
}
else {
    $signArgs += @('/sha1', $Thumbprint)
}
# Timestamped signature: the certificate can expire without invalidating the file.
$signArgs += @('/tr', 'http://timestamp.digicert.com', '/td', 'SHA256')

$files = @(
    (Join-Path $bin 'FOC48.exe'),
    (Join-Path $bin 'my48WellFF_vF.dll')
)

foreach ($file in $files) {
    if (-not (Test-Path $file)) { throw "Missing file: $file" }
    & $signtool @signArgs /d 'FOC48 48-well analysis' $file
    if ($LASTEXITCODE -ne 0) { throw "Signing failed: $file" }
}

Get-AuthenticodeSignature $files | Format-Table Path, Status -AutoSize
Write-Host 'Signed. For Smart App Control use a CA-issued code-signing certificate; a self-signed certificate is not sufficient.'
