// =====================================================================
// ZOMBILASER AI - Aplicacion web (servida por la propia ESP32-CAM)
// Colores: negro, verde neon y rojo.
// =====================================================================
#pragma once

static const char PAGINA_HTML[] = R"rawliteral(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ZOMBILASER AI</title>
<style>
:root{--negro:#050505;--panel:#0d0f0d;--borde:#1d2a1d;--verde:#39ff14;--verde2:#1fae0a;--rojo:#ff1f3d;--texto:#d8ffd0;--gris:#7c8f78}
*{box-sizing:border-box}
body{margin:0;background:var(--negro);color:var(--texto);font-family:system-ui,Segoe UI,Roboto,sans-serif}
header{padding:18px 16px 10px;text-align:center;border-bottom:1px solid var(--borde)}
h1{margin:0;font-size:2rem;letter-spacing:.18em;color:var(--verde);text-shadow:0 0 10px var(--verde),0 0 24px rgba(57,255,20,.4)}
h1 span{color:var(--rojo);text-shadow:0 0 10px var(--rojo)}
.sub{margin:4px 0 0;font-size:.95rem}
.lema{margin:6px 0 0;color:var(--rojo);font-weight:600;font-size:.85rem;letter-spacing:.06em}
main{max-width:1000px;margin:0 auto;padding:14px;display:grid;gap:14px;grid-template-columns:minmax(0,3fr) minmax(0,2fr)}
@media(max-width:760px){main{grid-template-columns:1fr}}
.col{display:grid;gap:14px;align-content:start}
.panel{background:var(--panel);border:1px solid var(--borde);border-radius:10px;padding:12px}
.panel h2{margin:0 0 10px;font-size:.8rem;letter-spacing:.14em;color:var(--gris);text-transform:uppercase}
.video{position:relative;width:100%;aspect-ratio:4/3;background:#000;border:1px solid var(--verde2);border-radius:8px;overflow:hidden;box-shadow:0 0 14px rgba(57,255,20,.18)}
.video img,.video canvas{position:absolute;inset:0;width:100%;height:100%}
.camOff{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center;color:var(--gris);font-weight:600;letter-spacing:.05em}
.camOff small{font-weight:400;margin-top:4px}
.envio{margin:4px 0 10px;padding:10px;border:1px solid var(--borde);border-radius:8px;background:#080a08}
.envioFila{display:flex;align-items:center;gap:4px;font-size:.9rem}
.envioFila b{flex:1;font-weight:600}
.seg{font-variant-numeric:tabular-nums;color:var(--gris);font-size:.85rem}
.seg.lento{color:var(--rojo)}
.pasos{display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin:8px 0 6px}
.pasos i{height:5px;border-radius:3px;background:#1c261c}
.pasos i.hecho{background:var(--verde2)}
.pasos i.activo{background:var(--verde);box-shadow:0 0 8px var(--verde);animation:parpadeo 1s infinite}
@keyframes parpadeo{50%{opacity:.35}}
@media(prefers-reduced-motion:reduce){.pasos i.activo{animation:none}}
.punto.trabajando{background:#ffd21f;box-shadow:0 0 8px #ffd21f}
[hidden]{display:none!important}
.estado{display:flex;justify-content:space-between;align-items:center;gap:8px;margin-top:8px;font-size:.85rem;color:var(--gris)}
.punto{display:inline-block;width:9px;height:9px;border-radius:50%;background:var(--gris);margin-right:6px;vertical-align:middle}
.punto.ok{background:var(--verde);box-shadow:0 0 8px var(--verde)}
.punto.mal{background:var(--rojo);box-shadow:0 0 8px var(--rojo)}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.dato{background:#080a08;border:1px solid var(--borde);border-radius:8px;padding:10px}
.dato b{display:block;font-size:1.7rem;font-variant-numeric:tabular-nums}
.dato small{color:var(--gris);font-size:.72rem;letter-spacing:.06em;text-transform:uppercase}
.r b{color:var(--rojo)} .v b{color:var(--verde)}
label{display:flex;justify-content:space-between;align-items:center;gap:10px;margin:8px 0;font-size:.9rem}
input[type=range]{width:55%;accent-color:var(--verde)}
input[type=checkbox]{width:20px;height:20px;accent-color:var(--verde)}
input[type=text],input[type=password]{flex:1;min-width:0;padding:8px;border-radius:6px;border:1px solid var(--borde);background:#000;color:var(--texto)}
select{flex:1;min-width:0;padding:8px;border-radius:6px;border:1px solid var(--borde);background:#000;color:var(--texto)}
input:focus,select:focus{outline:1px solid var(--verde)}
.botones{display:flex;gap:8px;margin-top:10px}
button{flex:1;padding:10px;border-radius:8px;border:1px solid var(--verde);background:transparent;color:var(--verde);font-weight:600;cursor:pointer}
button:hover{background:rgba(57,255,20,.1)}
button.peligro{border-color:var(--rojo);color:var(--rojo)}
button.peligro:hover{background:rgba(255,31,61,.1)}
#staIp a{color:var(--verde);font-weight:600;word-break:break-all}
.redes{margin-top:8px;max-height:220px;overflow:auto;border:1px solid var(--borde);border-radius:8px}
.redes:empty{display:none}
.red{display:flex;justify-content:space-between;align-items:center;padding:9px 10px;border-bottom:1px solid var(--borde);cursor:pointer;font-size:.9rem}
.red:last-child{border-bottom:0}
.red:hover,.red.sel{background:rgba(57,255,20,.08)}
.barras{display:inline-flex;align-items:flex-end;gap:2px;height:14px;margin-left:8px}
.barras i{width:3px;background:#2b3a2b;border-radius:1px}
.barras i.on{background:var(--verde)}
.formRed{margin-top:8px;padding:10px;border:1px dashed var(--verde2);border-radius:8px}
.msg{font-size:.82rem;color:var(--gris);margin-top:6px;min-height:1em}
.mira{margin-top:8px;padding:8px 10px;border:1px solid var(--borde);border-radius:8px;font-size:.9rem;font-weight:600;color:var(--gris)}
.mira.blanco{border-color:var(--rojo);color:#fff;background:rgba(255,31,61,.18);box-shadow:0 0 12px rgba(255,31,61,.35)}
.mira.bloq{border-color:var(--verde);color:var(--verde)}
.historial{grid-column:1/-1}
#logTxt{display:block;width:100%;height:280px;resize:vertical;padding:10px;border-radius:8px;border:1px solid var(--borde);
  background:#000;color:#b8f5a8;font:12px/1.5 ui-monospace,Consolas,"Courier New",monospace;white-space:pre;overflow:auto}
#logTxt:focus{outline:1px solid var(--verde)}
.seguridad{border-color:#4a1a1f}
.seguridad p{margin:4px 0;font-size:.85rem}
.bloq{color:var(--rojo);font-weight:700;letter-spacing:.05em}
.seguro{color:var(--verde);font-weight:700;letter-spacing:.05em}
.armado{color:#fff;background:var(--rojo);padding:1px 8px;border-radius:6px;font-weight:700;letter-spacing:.05em}
.disparando{color:#fff;background:var(--rojo);padding:1px 8px;border-radius:6px;font-weight:700;box-shadow:0 0 14px var(--rojo)}
.info{font-size:.8rem;color:var(--gris);margin-top:8px;line-height:1.5}
.ok{color:var(--verde)} .mal{color:var(--rojo)}
footer{text-align:center;color:var(--gris);font-size:.8rem;padding:14px;border-top:1px solid var(--borde)}
footer b{color:var(--verde)}
</style>
</head>
<body>
<header>
  <h1>ZOMBILASER <span>AI</span></h1>
  <p class="sub">Cazador de zombies con ESP32-CAM</p>
  <p class="lema">Detecta al zombie, protege a los demas.</p>
</header>

<main>
  <div class="col">
    <section class="panel">
      <h2>Vision en vivo &middot; Inteligencia artificial</h2>
      <label style="margin-top:0">Ver camara <input id="verCam" type="checkbox"></label>
      <div class="video">
        <img id="cam" alt="Camara" hidden>
        <div id="camOff" class="camOff">Camara apagada<br><small>Marca "Ver camara" para ver el video</small></div>
        <canvas id="capa" width="320" height="240"></canvas>
      </div>
      <div class="estado">
        <span><span id="punto" class="punto"></span><span id="txtEstado">Conectando...</span></span>
        <span id="rend">--</span>
      </div>
      <div id="mira" class="mira">Mira: --</div>
    </section>

    <section class="panel">
      <h2>Contadores</h2>
      <div class="grid">
        <div class="dato r"><small>Zombies en vista</small><b id="mAhora">0</b></div>
        <div class="dato v"><small>Protegidos en vista</small><b id="cAhora">0</b></div>
        <div class="dato r"><small>Zombies total</small><b id="mTotal">0</b></div>
        <div class="dato v"><small>Protegidos total</small><b id="cTotal">0</b></div>
        <div class="dato r"><small>Zombies alcanzados en la mira</small><b id="blancoTotal">0</b></div>
        <div class="dato r"><small>Disparos del laser</small><b id="disparosTotal">0</b></div>
        <div class="dato"><small>Analisis IA</small><b id="inf">0</b></div>
      </div>
    </section>
  </div>

  <div class="col">
    <section class="panel">
      <h2>Conexion Wi-Fi</h2>
      <p class="info" style="margin-top:0">Red propia: <b id="apNombre">ZombiLaserAI</b> &middot; <span id="apIp">192.168.4.1</span><br>
        Red de casa: <b id="staEstado">--</b><br><span id="staIp"></span></p>
      <div class="botones">
        <button onclick="buscarRedes()">Buscar redes</button>
        <button class="peligro" onclick="olvidarRed()">Olvidar red</button>
      </div>
      <div id="listaRedes" class="redes"></div>
      <div id="formRed" class="formRed" hidden>
        <div style="margin-bottom:6px">Conectar a <b id="redElegida"></b></div>
        <label id="filaClave">Contrasena <input id="claveRed" type="password" autocomplete="off"></label>
        <div class="botones"><button onclick="conectarRed()">Conectar</button></div>
      </div>
      <div id="msgWifi" class="msg"></div>
    </section>

    <section class="panel">
      <h2>Inteligencia artificial</h2>
      <p class="info" style="margin-top:0">Motor: <b id="iaMotor">--</b><br>Estado: <span id="iaEstado">--</span></p>
      <div id="iaNube">
        <label>Analisis IA activo <input id="iaActiva" type="checkbox"></label>
        <div class="envio">
          <div class="envioFila"><span id="envioPunto" class="punto"></span><b id="envioFase">--</b><span id="envioSeg" class="seg"></span></div>
          <div class="pasos" id="pasos"><i></i><i></i><i></i><i></i></div>
          <div class="info" id="envioUltimo">Todavia no hay consultas</div>
          <div class="info" id="envioDatos"></div>
        </div>
        <label>Proveedor <select id="iaProv"><option value="deepseek">DeepSeek (api.deepseek.com)</option><option value="openrouter">OpenRouter (openrouter.ai)</option></select></label>
        <label>Objetivo a eliminar <input id="iaObjetivo" type="text" placeholder="ej. zombie"></label>
        <label>Modelo <input id="iaModelo" type="text"></label>
        <label>Clave API <input id="iaClave" type="password" autocomplete="off"></label>
        <div class="botones">
          <button onclick="guardarIA()">Guardar</button>
          <button class="peligro" onclick="borrarClave()">Borrar clave</button>
        </div>
        <div id="msgIa" class="msg"></div>
        <p class="info">Consultas a la IA: <b id="iaConsultas">0</b>. Cada imagen analizada se cobra en tu cuenta del proveedor.
          Las claves de OpenRouter empiezan con <b>sk-or-</b> y se detectan solas.</p>
      </div>
    </section>

    <section class="panel">
      <h2>Controles</h2>
      <label>Confianza minima <span><input id="umbral" type="range" min="0.1" max="0.99" step="0.01"> <b id="umbralTxt">--</b></span></label>
      <label>Tolerancia de la mira <span><input id="tol" type="range" min="0.02" max="0.30" step="0.01"> <b id="tolTxt">--</b></span></label>
      <label>Solo detectar en el centro <input id="soloCentro" type="checkbox"></label>
      <label>Voltear vertical <input id="vflip" type="checkbox"></label>
      <label>Espejo horizontal <input id="hmirror" type="checkbox"></label>
      <p class="info">Si la camara se ve de cabeza, activa los dos. Se guarda y la IA ve la imagen ya girada.</p>
      <div class="botones">
        <button class="peligro" onclick="if(confirm('Reiniciar todos los contadores?'))control('reiniciar',1)">Reiniciar contadores</button>
      </div>
    </section>

    <section class="panel seguridad">
      <h2>Seguridad</h2>
      <p>Laser KY-008 (GPIO 13): <span id="laserEstado" class="seguro">DESARMADO</span></p>
      <label>Armar laser <input id="laserArmar" type="checkbox"></label>
      <div class="botones"><button id="btnProbarLaser" onclick="control('probarlaser',1)" disabled>Probar laser 0,5 s (alinear)</button></div>
      <p>Disparos: <b id="laserDisparos">0</b> <span id="laserResta" class="info"></span></p>
      <p>Se enciende si el laser esta armado, hay un zombie en la mira y nada protegido la ocupa (personas y animales reales siempre estan protegidos), y se queda encendido mientras la IA siga viendo al zombie. Viene armado por defecto (se arma al iniciar y al activar la IA) y se desarma solo al pausar la IA, ante errores del sistema o a los 10 min.</p>
      <p class="info" id="uptime"></p>
    </section>
  </div>
  <section class="panel historial">
    <h2>Historial de acciones y resultados</h2>
    <textarea id="logTxt" readonly wrap="off" spellcheck="false" aria-label="Historial"></textarea>
    <div class="botones">
      <button onclick="copiarLog()">Copiar todo</button>
      <button id="btnPausa" onclick="pausarLog()">Pausar</button>
      <button onclick="descargarLog()">Descargar .txt</button>
      <button class="peligro" onclick="$('logTxt').value=''">Limpiar vista</button>
    </div>
    <div id="msgLog" class="msg">La placa guarda las ultimas 300 lineas. Hora = tiempo desde que se encendio (hh:mm:ss.mmm).</div>
  </section>
</main>

<footer>Autor: <b>Programador Novato</b> &middot; ZombiLaser AI</footer>

<script>
const $=id=>document.getElementById(id);
const capa=$('capa'),ctx=capa.getContext('2d');
// Video apagado por defecto: solo se conecta al marcar "Ver camara"
const URL_VIDEO=location.protocol+'//'+location.hostname+':81/stream';
$('verCam').checked=false;
$('verCam').addEventListener('change',e=>{
  const on=e.target.checked,img=$('cam');
  if(on){img.src=URL_VIDEO+'?t='+Date.now();}else{img.removeAttribute('src');img.src='';}  // cierra la conexion
  img.hidden=!on;$('camOff').hidden=on;
});
let editandoUmbral=false,umbralTimer,iaCargada=false,redSel=null,buscando=false;

function control(v,val){return fetch('/control?var='+v+'&val='+val).catch(()=>{});}
function post(url,datos){return fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(datos).toString()});}

$('umbral').addEventListener('input',e=>{editandoUmbral=true;$('umbralTxt').textContent=Math.round(e.target.value*100)+'%';
  clearTimeout(umbralTimer);umbralTimer=setTimeout(()=>{control('umbral',e.target.value).then(()=>editandoUmbral=false);},250);});
let editandoTol=false,tolTimer,staClave=null;
$('tol').addEventListener('input',e=>{editandoTol=true;$('tolTxt').textContent=Math.round(e.target.value*320)+' px';
  clearTimeout(tolTimer);tolTimer=setTimeout(()=>{control('tol',e.target.value).then(()=>editandoTol=false);},250);});
$('soloCentro').addEventListener('change',e=>control('solocentro',e.target.checked?1:0));
$('vflip').addEventListener('change',e=>control('vflip',e.target.checked?1:0));
$('hmirror').addEventListener('change',e=>control('hmirror',e.target.checked?1:0));
$('laserArmar').addEventListener('change',e=>{
  if(e.target.checked&&!confirm('Armar el laser?\n\nComprueba que la cubierta contiene el haz, y que nadie mira hacia la zona.')){e.target.checked=false;return;}
  control('laser',e.target.checked?1:0);});
$('iaActiva').addEventListener('change',e=>control('iaactiva',e.target.checked?1:0));

// ---------- Wi-Fi ----------
function barras(rssi){const n=rssi>-55?4:rssi>-65?3:rssi>-75?2:1;let h='<span class="barras">';
  for(let i=1;i<=4;i++)h+='<i class="'+(i<=n?'on':'')+'" style="height:'+(i*3+2)+'px"></i>';return h+'</span>';}
async function buscarRedes(){
  if(buscando)return;buscando=true;$('msgWifi').textContent='Buscando redes...';$('listaRedes').innerHTML='';$('formRed').hidden=true;
  try{
    let d=await (await fetch('/redes?nuevo=1')).json();
    for(let i=0;i<20&&d.buscando;i++){await new Promise(r=>setTimeout(r,1000));d=await (await fetch('/redes')).json();}
    if(d.buscando){$('msgWifi').textContent='La busqueda tardo demasiado, intenta de nuevo.';return;}
    const redes=(d.redes||[]).sort((a,b)=>b.r-a.r);
    $('msgWifi').textContent=redes.length?redes.length+' redes encontradas. Toca una para conectarte.':'No se encontraron redes.';
    const lista=$('listaRedes');
    for(const r of redes){
      const fila=document.createElement('div');fila.className='red';
      const nom=document.createElement('span');nom.textContent=r.s;
      const der=document.createElement('span');der.innerHTML=(r.c?'&#128274;':'')+barras(r.r);
      fila.append(nom,der);
      fila.onclick=()=>{document.querySelectorAll('.red').forEach(x=>x.classList.remove('sel'));fila.classList.add('sel');
        redSel=r;$('redElegida').textContent=r.s;$('filaClave').hidden=!r.c;$('claveRed').value='';$('formRed').hidden=false;if(r.c)$('claveRed').focus();};
      lista.append(fila);
    }
  }catch(e){$('msgWifi').textContent='Error al buscar redes.';}
  finally{buscando=false;}
}
async function conectarRed(){
  if(!redSel)return;
  await post('/wifi',{ssid:redSel.s,pass:$('claveRed').value}).catch(()=>{});
  $('claveRed').value='';$('formRed').hidden=true;$('listaRedes').innerHTML='';
  $('msgWifi').textContent='Conectando a '+redSel.s+'... Si tu celular se desconecta un momento, vuelve a conectarte a ZombiLaserAI.';
}
async function olvidarRed(){
  if(!confirm('Olvidar la red de casa guardada?'))return;
  await post('/olvidar',{}).catch(()=>{});$('msgWifi').textContent='Red olvidada.';
}

// ---------- IA ----------
const MODELOS={deepseek:'deepseek-flash',openrouter:'deepseek/deepseek-v4.1-flash'};
function ajustarModeloWeb(){const p=$('iaProv').value,m=$('iaModelo').value.trim();
  if(!m||m.includes('/')!==(p==='openrouter'))$('iaModelo').value=MODELOS[p];}
$('iaProv').addEventListener('change',ajustarModeloWeb);
$('iaClave').addEventListener('input',e=>{const v=e.target.value.trim();
  if(v.length>6){$('iaProv').value=v.startsWith('sk-or-')?'openrouter':'deepseek';ajustarModeloWeb();}});
async function guardarIA(){
  const datos={prov:$('iaProv').value,objetivo:$('iaObjetivo').value.trim(),modelo:$('iaModelo').value.trim()};
  if($('iaClave').value.trim())datos.clave=$('iaClave').value.trim();
  const r=await post('/ia',datos).catch(()=>null);
  $('iaClave').value='';
  $('msgIa').textContent=r&&r.ok?'Configuracion guardada.':'No se pudo guardar.';
}
async function borrarClave(){
  if(!confirm('Borrar la clave API guardada?'))return;
  await post('/ia',{borrar:1}).catch(()=>{});$('msgIa').textContent='Clave borrada.';
}

// ---------- Dibujo ----------
function dibujar(d){
  if(capa.width!==d.ancho){capa.width=d.ancho;capa.height=d.alto;}
  ctx.clearRect(0,0,capa.width,capa.height);
  const r=d.recorte;
  if(r[2]<d.ancho||r[3]<d.alto){ctx.setLineDash([4,4]);ctx.strokeStyle='rgba(57,255,20,.35)';ctx.lineWidth=1;ctx.strokeRect(r[0]+.5,r[1]+.5,r[2]-1,r[3]-1);ctx.setLineDash([]);}
  // Mira en el centro exacto (hacia donde apuntaria el laser)
  const mx=d.ancho/2,my=d.alto/2,m=d.mira||{r:22};
  const colMira=m.blanco?'#ff1f3d':(m.bloq?'#39ff14':'rgba(255,255,255,.85)');
  ctx.save();
  ctx.strokeStyle=colMira;ctx.lineWidth=m.blanco?2.5:1.5;
  if(m.blanco){ctx.shadowColor='#ff1f3d';ctx.shadowBlur=10;}
  ctx.setLineDash(m.blanco?[]:[5,4]);
  ctx.beginPath();ctx.arc(mx,my,m.r,0,Math.PI*2);ctx.stroke();ctx.setLineDash([]);
  ctx.beginPath();
  ctx.moveTo(mx-m.r-10,my);ctx.lineTo(mx-5,my);ctx.moveTo(mx+5,my);ctx.lineTo(mx+m.r+10,my);
  ctx.moveTo(mx,my-m.r-10);ctx.lineTo(mx,my-5);ctx.moveTo(mx,my+5);ctx.lineTo(mx,my+m.r+10);
  ctx.stroke();
  ctx.fillStyle=colMira;ctx.beginPath();ctx.arc(mx,my,1.8,0,Math.PI*2);ctx.fill();
  ctx.restore();

  ctx.font='bold 10px system-ui';
  for(const b of d.det){
    const col=b.c===0?'#ff1f3d':(b.c===1?'#39ff14':'#9aa59a');
    const cx=b.x+b.w/2,cy=b.y+b.h/2,rad=Math.max(b.w,b.h)/2+4;
    ctx.strokeStyle=col;ctx.lineWidth=b.ok?2:1;ctx.globalAlpha=b.z?(b.ok?1:.6):.35;   // fuera de la mira: tenue
    ctx.beginPath();ctx.arc(cx,cy,rad,0,Math.PI*2);ctx.stroke();
    ctx.beginPath();ctx.moveTo(cx-rad-4,cy);ctx.lineTo(cx-rad+3,cy);ctx.moveTo(cx+rad-3,cy);ctx.lineTo(cx+rad+4,cy);ctx.stroke();
    const t=b.e+' #'+b.id+' '+Math.round(b.p*100)+'%';
    const w=ctx.measureText(t).width+6;
    ctx.fillStyle='rgba(0,0,0,.7)';ctx.fillRect(cx-w/2,cy-rad-15,w,13);
    ctx.fillStyle=col;ctx.fillText(t,cx-w/2+3,cy-rad-5);
    ctx.globalAlpha=1;
  }
}

// ---------- Estado ----------
async function actualizar(){
  try{
    const d=await (await fetch('/estado',{cache:'no-store'})).json();
    const trabajando=/^\d\/4 /.test(d.ia.fase||'');
    $('punto').className='punto '+(!d.ok?'mal':(trabajando?'trabajando':'ok'));
    $('txtEstado').textContent=!d.ok?'Error: '+d.error:(trabajando?d.ia.fase.replace(/^(\d)\/4 /,'Paso $1/4: ')+' · '+d.ia.faseSeg+' s':(d.ia.estado||'IA lista'));
    $('rend').textContent=d.inferencias?(d.fps.toFixed(2)+' analisis/s · '+d.msInferencia+' ms'):'--';
    $('mAhora').textContent=d.zombieAhora;$('cAhora').textContent=d.protegidoAhora;
    $('mTotal').textContent=d.zombieTotal;$('cTotal').textContent=d.protegidoTotal;
    $('inf').textContent=d.inferencias;
    if(!editandoUmbral){$('umbral').value=d.umbral;$('umbralTxt').textContent=Math.round(d.umbral*100)+'%';}
    const L=d.laser;
    if(L){
      $('laserArmar').checked=L.armado;
      $('btnProbarLaser').disabled=!L.armado;
      $('laserEstado').textContent=L.on?'DISPARANDO':(L.armado?'ARMADO':'DESARMADO');
      $('laserEstado').className=L.on?'disparando':(L.armado?'armado':'seguro');
      $('laserDisparos').textContent=L.disparos;$('disparosTotal').textContent=L.disparos;
      $('laserResta').textContent=L.armado?'(se desarma en '+Math.floor(L.resta/60)+':'+String(L.resta%60).padStart(2,'0')+')':'';
    }

    const mi=d.mira;
    if(mi){
      if(!editandoTol){$('tol').value=mi.tol;$('tolTxt').textContent=mi.r+' px';}
      $('soloCentro').checked=mi.solo;
      $('vflip').checked=mi.vf;$('hmirror').checked=mi.hm;
      $('blancoTotal').textContent=mi.total;
      let t,c='mira';
      const nom=mi.nom?' ('+mi.nom+')':'';
      if(mi.blanco){t='EN EL BLANCO: zombie #'+mi.id+nom+' en el centro'+(d.laser&&d.laser.on?' · LASER DISPARANDO':(d.laser&&d.laser.armado?' · laser armado':' · laser desarmado'));c+=' blanco';}
      else if(mi.bloq&&mi.id){t='Bloqueado: hay algo protegido'+(mi.nom?' ('+mi.nom+')':'')+' en la mira junto al zombie #'+mi.id;c+=' bloq';}
      else if(mi.bloq){t=(mi.nom||'Protegido')+' en la mira: protegido';c+=' bloq';}
      else if(mi.id){t='Zombie #'+mi.id+' en la mira, pero la IA dice que en el centro hay "'+mi.ia+'"';}
      else t='Mira libre: nada que senalar en el centro';
      if(mi.ia&&mi.ia!=='?')t+=' · IA: centro = '+mi.ia;
      $('mira').textContent=t;$('mira').className=c;
    }

    const w=d.wifi;
    $('apNombre').textContent=w.ap;$('apIp').textContent=w.apIp;
    $('staEstado').textContent=w.estado;$('staEstado').className=w.sta?'ok':'';
    // Enlaces de la red de casa (se abren en otra ventana). Solo se rehacen si
    // cambian, para que el clic no se pierda con la actualizacion periodica.
    const clave=w.sta?(w.ip+'|'+w.local):'';
    if(clave!==staClave){
      staClave=clave;const s=$('staIp');s.textContent='';
      if(w.sta){
        const enlace=u=>{const a=document.createElement('a');a.href=u;a.textContent=u;a.target='_blank';a.rel='noopener';return a;};
        s.append('En tu casa: ',enlace('http://'+w.ip+'/'),' o ',enlace('http://'+w.local+'/'),' · senal ',Object.assign(document.createElement('span'),{id:'staRssi'}));
      }
    }
    if(w.sta)$('staRssi').textContent=w.rssi+' dBm';

    const ia=d.ia;
    $('iaMotor').textContent=ia.motor;$('iaEstado').textContent=ia.estado;
    $('iaEstado').className=d.ok&&ia.estado.indexOf('Analizando')===0?'ok':(d.ok?'':'mal');
    $('iaNube').hidden=!ia.nube;
    if(ia.nube){
      // Progreso del envio: "1/4 ..." a "4/4 ..." mientras trabaja
      const m=/^(\d)\/4 /.exec(ia.fase||''),paso=m?+m[1]:0;
      $('envioFase').textContent=(ia.fase||'--').replace(/^\d\/4 /,(m?'Paso '+paso+' de 4: ':''));
      $('envioSeg').textContent=paso?ia.faseSeg+' s':'';
      $('envioSeg').className='seg'+(paso===3&&ia.faseSeg>=15?' lento':'');
      $('envioPunto').className='punto '+(paso?'trabajando':(d.ok?'ok':'mal'));
      [...$('pasos').children].forEach((el,i)=>el.className=paso?(i+1<paso?'hecho':(i+1===paso?'activo':'')):'');
      $('envioUltimo').textContent=ia.ultimoHace>=0?('Ultimo resultado (hace '+ia.ultimoHace+' s): '+ia.ultimo):ia.ultimo;
      $('envioDatos').textContent='Consultas: '+ia.consultas+(ia.kb?' · foto '+ia.kb+' KB':'')+(ia.http?' · HTTP '+ia.http:'')+' · RAM libre '+ia.ram+' KB';
      $('iaActiva').checked=ia.activa;$('iaConsultas').textContent=ia.consultas;
      $('iaClave').placeholder=ia.clave?'configurada (escribe para cambiarla)':'pega aqui tu clave API';
      if(!iaCargada){$('iaProv').value=ia.prov;$('iaObjetivo').value=ia.objetivo;$('iaModelo').value=ia.modelo;iaCargada=true;}
    }
    $('uptime').textContent='Encendido hace '+d.uptime+' s';
    dibujar(d);
  }catch(e){
    $('punto').className='punto mal';$('txtEstado').textContent='Sin conexion con ZombiLaser AI';
  }
  setTimeout(actualizar,400);
}
actualizar();

// ---------- Historial ----------
let logDesde=0,logPausa=false;
const logTxt=$('logTxt');
async function leerLog(){
  if(!logPausa){
    try{
      const t=await (await fetch('/log?desde='+logDesde,{cache:'no-store'})).text();
      const nl=t.indexOf('\n');
      const sig=parseInt(t.slice(1,nl<0?t.length:nl),10);
      if(!isNaN(sig)){
        if(sig<logDesde)logTxt.value+='----- La placa se reinicio -----\n';
        const lineas=nl<0?'':t.slice(nl+1);
        logDesde=sig;
        if(lineas){
          const abajo=logTxt.scrollTop+logTxt.clientHeight>=logTxt.scrollHeight-30;
          logTxt.value+=lineas;
          const todas=logTxt.value.split('\n');
          if(todas.length>3000)logTxt.value=todas.slice(-3000).join('\n');
          if(abajo)logTxt.scrollTop=logTxt.scrollHeight;   // solo baja solo si ya estabas abajo
        }
      }
    }catch(e){}
  }
  setTimeout(leerLog,1000);
}
function textoLog(){return 'ZombiLaser AI - historial copiado el '+new Date().toLocaleString()+'\n'+logTxt.value;}
async function copiarLog(){
  const txt=textoLog();
  let ok=false;
  try{if(window.isSecureContext&&navigator.clipboard){await navigator.clipboard.writeText(txt);ok=true;}}catch(e){}
  if(!ok){  // http://192.168.4.1 no es "seguro": se usa el metodo clasico
    const ta=document.createElement('textarea');ta.value=txt;ta.style.cssText='position:fixed;top:0;left:0;opacity:0';
    document.body.append(ta);ta.select();
    try{ok=document.execCommand('copy');}catch(e){}
    ta.remove();
  }
  $('msgLog').textContent=ok?'Historial copiado. Ya puedes pegarlo (Ctrl + V).':'No se pudo copiar solo: haz clic en el recuadro, Ctrl + A y Ctrl + C.';
}
function pausarLog(){logPausa=!logPausa;$('btnPausa').textContent=logPausa?'Reanudar':'Pausar';
  $('msgLog').textContent=logPausa?'Pausado: puedes seleccionar con calma. Las lineas nuevas llegaran al reanudar.':'Recibiendo lineas nuevas.';}
function descargarLog(){
  const a=document.createElement('a');
  a.href=URL.createObjectURL(new Blob([textoLog()],{type:'text/plain'}));
  a.download='zombilaser_historial.txt';document.body.append(a);a.click();a.remove();
}
leerLog();
</script>
</body>
</html>
)rawliteral";
