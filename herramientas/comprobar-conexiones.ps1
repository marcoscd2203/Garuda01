<#
  Comprueba las conexiones de la sesión de Claude (pedido del usuario el 09/12/2026). Lo ejecuta el hook
  SessionStart de E:\AC6\.claude\settings.local.json al empezar cada sesión; también se puede ejecutar a mano.
    comprobar-conexiones.ps1          # JSON para el hook (contexto para Claude + mensaje corto)
    comprobar-conexiones.ps1 -Texto   # solo el informe en texto
  Local: carpeta y repos (rama y cambios sin commit). GitHub: gh con sesión y commits por subir o por bajar.
  Nube: Remote Control no se puede ver desde un script; el contexto le pide a Claude que lo compruebe.
  No sube ni cambia nada (solo git fetch).
#>
param([switch]$Texto)
$ErrorActionPreference = 'Continue'
$repos = [ordered]@{ 'AC6Recomp-vulkan' = 'E:/AC6/AC6Recomp-vulkan'; 'Source' = 'E:/AC6/AC6Recomp-vulkan/Source' }
$lineas = @(); $problemas = @()

function Invoke-Git([string]$Repo) { & git -c safe.directory=* -C $Repo @args 2>$null }

# Local
if (-not (Test-Path 'E:/AC6/AC6Recomp-vulkan')) { $problemas += 'falta E:\AC6\AC6Recomp-vulkan' }
foreach ($n in $repos.Keys) {
    $r = $repos[$n]
    if (-not (Test-Path "$r/.git")) { $lineas += "Local ${n}: no es un repo git"; $problemas += "$n sin git"; continue }
    $rama = Invoke-Git $r branch --show-current
    $cambios = @(Invoke-Git $r status --porcelain).Count
    $lineas += "Local ${n}: rama $rama, $cambios cambios sin commit"
}

# GitHub
$gh = Get-Command gh -ErrorAction SilentlyContinue
if (-not $gh) { $lineas += 'GitHub: gh no está instalado'; $problemas += 'gh no instalado' }
else {
    $auth = (& gh auth status 2>&1 | Out-String)
    if ($auth -match 'Logged in to github\.com account (\S+)') { $lineas += "GitHub: gh con sesión de $($Matches[1])" }
    else { $lineas += 'GitHub: gh sin sesión iniciada'; $problemas += 'gh sin sesión' }
}
foreach ($n in $repos.Keys) {
    $r = $repos[$n]; if (-not (Test-Path "$r/.git")) { continue }
    $rama = Invoke-Git $r branch --show-current
    $j = Start-Job { param($r) git -c safe.directory=* -C $r fetch -q github 2>&1; $LASTEXITCODE } -ArgumentList $r
    if (-not (Wait-Job $j -Timeout 20)) { Stop-Job $j; $lineas += "GitHub ${n}: sin respuesta en 20 s"; $problemas += "fetch de $n"; Remove-Job $j -Force; continue }
    $codigo = Receive-Job $j | Select-Object -Last 1; Remove-Job $j -Force
    if ($codigo -ne 0) { $lineas += "GitHub ${n}: falló git fetch"; $problemas += "fetch de $n"; continue }
    $c = (Invoke-Git $r rev-list --left-right --count "$rama...github/$rama") -split '\s+'
    if ($c.Count -lt 2) { $lineas += "GitHub ${n}: la rama $rama no existe en GitHub"; continue }
    $estado = if ($c[0] -eq '0' -and $c[1] -eq '0') { 'igual que GitHub' } else { "$($c[0]) commits sin subir, $($c[1]) por bajar" }
    $lineas += "GitHub ${n} (${rama}): $estado"
}

$informe = ($lineas -join "`n")
if ($Texto) { $informe; return }
$resumen = if ($problemas) { 'Conexiones con avisos: ' + ($problemas -join ', ') } else { 'Conexiones local y GitHub: bien' }
$contexto = "Comprobación automática de conexiones (hook SessionStart, memoria comprobar-conexiones):`n$informe`n" +
    'Falta la nube: llama a mcp__ccd_session_mgmt__get_session con "self" (remoteControlState debe ser "on"; si no, ' +
    'ofrece encenderlo) y resume al usuario en el primer mensaje, en pocas líneas, el estado de local, GitHub y nube. ' +
    'No subas nada a GitHub sin que el usuario lo diga.'
[pscustomobject]@{
    systemMessage      = $resumen
    hookSpecificOutput = [pscustomobject]@{ hookEventName = 'SessionStart'; additionalContext = $contexto }
} | ConvertTo-Json -Depth 4 -Compress
