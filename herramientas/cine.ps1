param([string]$Nombre='cine',[int]$Segundos=230,[string[]]$Mas=@(),[int]$Desde=52)
Set-Location (Split-Path $PSScriptRoot)
$g='?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 54s:A; 58s:DOWN*0.15s; 59s:DOWN*0.15s; 60s:DOWN*0.15s; 62s:A; 67s:A; ?74s-110s/1.2s:A'
& herramientas/probar.ps1 -Segundos $Segundos -Capturas 2 -ComoUsuario -Rendimiento -Partida misiones -Guion $g -Extra (@('--ac6_cutscene_log=true','--ac6_cp_timing=true','--ac6_skip_intro=false')+$Mas) *> pruebas\$Nombre.log
$d=(gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 1).FullName; $d
Select-String $d\ac6recomp.log -Pattern 'Cinem' | select -First 12 | % {$_.Line.Substring(0,[Math]::Min(200,$_.Line.Length))}
Select-String $d\ac6recomp.log -Pattern 'CPU del hilo' | select -Last 2 | % Line
Select-String pruebas\$Nombre.log -Pattern 'FPS|flight|CRASH|Rendim' | ? Line -notmatch 'delivery' | % Line
python -c "
import glob
from PIL import Image
fs=sorted(glob.glob(r'$d\capturas\*'))[${Desde}:]
W=Image.new('RGB',(6*320,((len(fs)+5)//6)*180))
for i,f in enumerate(fs): W.paste(Image.open(f).convert('RGB').resize((320,180)),((i%6)*320,(i//6)*180))
W.save('pruebas/hoja.png');print(len(fs),fs[0])"
