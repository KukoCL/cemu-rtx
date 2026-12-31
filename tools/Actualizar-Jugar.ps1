[CmdletBinding(SupportsShouldProcess)]
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'
$lab = Join-Path $PSScriptRoot '..\bin'
$jugar = (Resolve-Path -LiteralPath $Destination).Path
$stamp = [guid]::NewGuid().ToString('N')

function Assert-CemuClosed {
    if (Get-Process -Name Cemu,Cemu_release -ErrorAction SilentlyContinue) {
        throw 'Cierra Cemu antes de actualizar Jugar.'
    }
}
function Get-Digest($path) {
    $stream = [IO.File]::OpenRead($path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash($stream)) }
    finally { $stream.Dispose(); $sha.Dispose() }
}

Assert-CemuClosed
foreach ($name in 'portable\settings.xml','Cemu_release.exe') {
    if (!(Test-Path -LiteralPath (Join-Path $jugar $name) -PathType Leaf)) {
        throw "No se reconoce la instalacion de Jugar. Falta $name"
    }
}
$files = @('Cemu_release.exe')
$runtime = Get-ChildItem -LiteralPath (Join-Path $lab 'streamline') -File |
    Where-Object { $_.Extension -in '.dll','.txt' }
if ('sl.interposer.dll' -notin $runtime.Name -or 'nvngx_dlss.dll' -notin $runtime.Name) {
    throw 'Faltan bibliotecas de Streamline en Lab.'
}
if ('MFGUnlocker.dll' -in $runtime.Name) {
    $mod = Join-Path $lab 'streamline\MFGUnlocker.dll'
    if ((Get-Digest $mod).Replace('-','') -ne 'A9B1C01727FA72763BEF8F604E44EC165CE1C98272DE00719572B766A11CF28F' -or
        'MFGUnlocker.license.txt' -notin $runtime.Name) {
        throw 'Revisar MFG Unlocker 1.7.2 y su licencia antes de actualizar.'
    }
}
$files += @($runtime | ForEach-Object { 'streamline\' + $_.Name })
$files += @(Get-ChildItem -Path "$lab\resources\*\cemu.mo" -File |
    ForEach-Object { "resources\$($_.Directory.Name)\cemu-rtx.mo" })
$files += 'resources\ar\cemu.mo'
$changes = foreach ($name in $files) {
    $src = Join-Path $lab $name
    $dst = Join-Path $jugar $name
    $dir = Get-Item -LiteralPath (Split-Path $dst)
    while ($dir) {
        if ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Ruta enlazada: $dir" }
        if ($dir.FullName -eq $jugar) { break }
        $dir = $dir.Parent
    }
    if ((Get-Item -LiteralPath $src).Length -le 0) { throw "Archivo vacio en Lab: $name" }
    $hash = Get-Digest $src
    $old = $null
    if (Test-Path -LiteralPath $dst) {
        if ((Get-Item -LiteralPath $dst).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Enlace: $dst" }
        $old = Get-Digest $dst
        if ($old -eq $hash) { continue }
    }
    Write-Host "Cambio: $name"
    [pscustomobject]@{Source=$src; Target=$dst;
        Temp="$dst.$stamp.tmp"; Hash=$hash; Old=$old}
}
$legacyPack = 'portable\graphicPacks\BotwRTXLab\rules.txt'
$legacyPath = Join-Path $jugar $legacyPack
$removePack = Test-Path -LiteralPath $legacyPath -PathType Leaf
if ($removePack) {
    $item = Get-Item -LiteralPath $legacyPath
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Enlace: $legacyPath" }
    $dir = $item.Directory
    while ($dir) {
        if ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Ruta enlazada: $dir" }
        if ($dir.FullName -eq $jugar) { break }
        $dir = $dir.Parent
    }
    $legacyHash = Get-Digest $legacyPath
    Write-Host "Retirar: $legacyPack"
}
if (!$changes -and !$removePack) { Write-Host 'Jugar ya esta al dia.'; return }
if (!$PSCmdlet.ShouldProcess($jugar,'Actualizar desde Lab sin respaldo local')) { return }

# Solo se preparan los archivos entrantes. La referencia de recuperacion es main en GitHub.
try {
    foreach ($file in $changes) {
        [IO.File]::Copy($file.Source,$file.Temp)
        if ((Get-Digest $file.Temp) -ne $file.Hash) { throw 'La compilacion ha cambiado durante la copia.' }
    }
    Assert-CemuClosed
    foreach ($file in $changes) {
        if ($file.Old) {
            if ((Get-Digest $file.Target) -ne $file.Old) { throw 'Jugar ha cambiado durante la copia.' }
            [IO.File]::Replace($file.Temp,$file.Target,[System.Management.Automation.Language.NullString]::Value)
        } else {
            [IO.File]::Move($file.Temp,$file.Target)
        }
        if ((Get-Digest $file.Target) -ne $file.Hash) { throw "Fallo de verificacion: $($file.Target)" }
    }
    if ($removePack) {
        if ((Get-Digest $legacyPath) -ne $legacyHash) { throw 'El paquete antiguo ha cambiado durante la copia.' }
        [IO.File]::Delete($legacyPath)
    }
} catch {
    Write-Warning 'La actualizacion puede estar incompleta. Corrige el error y vuelve a ejecutarla antes de abrir Jugar.'
    throw
} finally {
    foreach ($file in $changes) {
        if ([IO.File]::Exists($file.Temp)) { [IO.File]::Delete($file.Temp) }
    }
}
Write-Host 'Jugar actualizado y verificado. Puedes usar tus lanzadores habituales.'
