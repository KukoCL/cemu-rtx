param(
    [Parameter(Mandatory)][string]$GamePath,
    [ValidateSet('Pack','Off','DLAA','DLSS','Quality','Balanced','Performance','UltraPerformance')][string]$RTX='Pack',
    [ValidateSet('Menu','Off','Reflex','ReflexBoost','FG','2','3','4','5','6','Dynamic')][string]$Presentation='Menu',
    [switch]$Fullscreen,
    [switch]$QuietRTX,
    [ValidateSet('Menu','Auto','J','K','L','M')][string]$Model='Menu',
    [ValidateSet('Menu','Off','On')][string]$MFG='Menu',
    [ValidateScript({$_ -eq 0 -or ($_ -ge 30 -and $_ -le 1000)})][int]$TargetFPS
)
$ErrorActionPreference='Stop'
$bin=(Resolve-Path (Join-Path $PSScriptRoot '..\bin')).Path
$exe=Join-Path $bin 'Cemu_release.exe'
$port=Join-Path $bin 'portable'
[xml]$cfg=Get-Content -Raw -LiteralPath "$port\settings.xml"
if([IO.Path]::GetFullPath($cfg.content.mlc_path).TrimEnd('\') -ne "$port\mlc01"){throw 'Ruta MLC fuera del laboratorio'}
if(Get-Process -Name Cemu,Cemu_release -ErrorAction SilentlyContinue){throw 'Ya hay una instancia de Cemu'}
$game=(Resolve-Path -LiteralPath $GamePath).Path
if(!(Test-Path -LiteralPath $game)){throw 'Falta el juego base'}
$previous=$env:CEMU_RTX_LAB
$oldPresentation=$env:CEMU_RTX_PRESENT
$oldModel=$env:CEMU_RTX_MODEL
$oldMfg=$env:CEMU_RTX_MFG
$oldTarget=$env:CEMU_RTX_TARGET
$oldDiagnostics=$env:CEMU_RTX_DIAGNOSTICS
try {
    if($QuietRTX){ $env:CEMU_RTX_DIAGNOSTICS='0' }
    elseif(!$oldDiagnostics){ $env:CEMU_RTX_DIAGNOSTICS='1' }
    if($Presentation -ne 'Menu'){
        $env:CEMU_RTX_PRESENT=switch($Presentation){
            'Dynamic' {'Dynamic'}
            'Reflex' {'Reflex'}
            'ReflexBoost' {'ReflexBoost'}
            'FG' {'FG'}
            default {$Presentation}
        }
    }
    if($Model -ne 'Menu'){ $env:CEMU_RTX_MODEL=$Model.ToUpperInvariant() }
    if($MFG -ne 'Menu'){ $env:CEMU_RTX_MFG=if($MFG -eq 'On'){'1'}else{'0'} }
    if($PSBoundParameters.ContainsKey('TargetFPS')){ $env:CEMU_RTX_TARGET=[string]$TargetFPS }
    $env:CEMU_RTX_LAB=switch($RTX){
        'DLSS' {'DLSS Performance'}
        'Performance' {'DLSS Performance'}
        'UltraPerformance' {'DLSS Ultra Performance'}
        'Quality' {'DLSS Quality'}
        'Balanced' {'DLSS Balanced'}
        'DLAA' {'DLAA'}
        'Off' {'Off'}
        'Pack' {$null}
    }
    $gameArgs=@('-g',('"{0}"' -f $game))
    if($Fullscreen){ $gameArgs+='-f' }
    Start-Process -FilePath $exe -WorkingDirectory $bin -ArgumentList $gameArgs -PassThru | Select-Object Id,Path
} finally {
    $env:CEMU_RTX_DIAGNOSTICS=$oldDiagnostics
    $env:CEMU_RTX_LAB=$previous
    $env:CEMU_RTX_PRESENT=$oldPresentation
    $env:CEMU_RTX_MODEL=$oldModel
    $env:CEMU_RTX_MFG=$oldMfg
    $env:CEMU_RTX_TARGET=$oldTarget
}
