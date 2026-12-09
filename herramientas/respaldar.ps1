# Respaldo del trabajo al terminar cada tarea (desde AC6Recomp-vulkan; antes en AC6Recomp-desarrollo, borrada el 09/12/2026):
#   respaldo-conversacion\conversacion-<sesion>.jsonl      la conversación con Claude más reciente
#   respaldo-conversacion\pendientes\PENDIENTES-<fecha>.md y PENDIENTES.md (la última)
#   respaldo-conversacion\pendientes\RESUMEN-<fecha>.md    y RESUMEN.md (el resumen general con fechas)
#   respaldo-conversacion\memoria\                         la memoria de Claude del proyecto
# Uso: respaldar.ps1
$ErrorActionPreference = 'Stop'
$dev   = Split-Path $PSScriptRoot -Parent
$dst   = Join-Path $dev 'respaldo-conversacion'
$proj  = Join-Path $env:USERPROFILE '.claude\projects\E--AC6'
$stamp = '{0:yyyyMMdd-HHmm}' -f (Get-Date)
New-Item -ItemType Directory -Force $dst, (Join-Path $dst 'pendientes'), (Join-Path $dst 'memoria') | Out-Null

if ($env:CODEX_THREAD_ID) {
    $sesiones = Join-Path $env:USERPROFILE '.codex\sessions'
    $chat = Get-ChildItem -LiteralPath $sesiones -Recurse -File -Filter "*-$($env:CODEX_THREAD_ID).jsonl" |
        Select-Object -First 1
    if (-not $chat) { throw "No se encontró el chat de Codex $($env:CODEX_THREAD_ID)" }
    $archivo = Join-Path $dst 'conversacion-codex-01a1f9c9-b311-77a0-bfbb-49419834b0fc-20261120-144725.jsonl'
    & python (Join-Path $PSScriptRoot 'respaldo_codex.py') $chat.FullName $archivo $dev
    if ($LASTEXITCODE -ne 0) { throw 'Falló el respaldo de Codex' }
    return
}

$conv = Get-ChildItem $proj -Filter *.jsonl -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
if ($conv) {
    $out = Join-Path $dst ('conversacion-' + $conv.BaseName.Substring(0, 8) + '.jsonl')
    Copy-Item $conv.FullName $out -Force
    'Conversación: {0} ({1:N1} MB)' -f $out, ($conv.Length / 1MB)
} else { 'Aviso: no se encontró la conversación en ' + $proj }

foreach ($nombre in 'PENDIENTES', 'RESUMEN') {
    $pend = Join-Path $dev "$nombre.md"
    if (Test-Path $pend) {
        Copy-Item $pend (Join-Path $dst "pendientes\$nombre-$stamp.md") -Force
        Copy-Item $pend (Join-Path $dst "$nombre.md") -Force
        '{0}: respaldo-conversacion\pendientes\{0}-{1}.md' -f $nombre, $stamp
    }
}

$mem = Join-Path $proj 'memory'
if (Test-Path (Join-Path $mem '*')) { Copy-Item (Join-Path $mem '*') (Join-Path $dst 'memoria') -Force; 'Memoria copiada' }
