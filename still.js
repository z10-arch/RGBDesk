// Persistent RGB tiles for a single Sway output. Video remains live underneath.
const video = document.querySelector('#screen');
if (video.requestVideoFrameCallback && localStorage.getItem('rgbStill') !== 'off') {
  const layer = document.createElement('canvas');
  layer.id = 'rgbStill';
  video.after(layer);
  const rgb = layer.getContext('2d');
  const probe = document.createElement('canvas');
  const ctx = probe.getContext('2d',{willReadFrequently:true});
  const size = 64, step = 1;
  let tiles = [], previous, busy = false, next = 0, last = 0, trailing;
  function align() {
    layer.style.cssText = video.style.cssText;
    Object.assign(layer.style,{position:'absolute', pointerEvents:'none', left:'0', top:'0',
      width:video.style.width || '100%', height:video.style.height || '100%',
      transformOrigin:'0 0', objectFit:'contain'});
  }
  new MutationObserver(align).observe(video,{attributes:true,attributeFilter:['style']});
  function reset() {
    rgb.clearRect(0,0,layer.width,layer.height);
    tiles = [];
    previous = null;
  }
  function frame(now) {
    video.requestVideoFrameCallback(frame);
    clearTimeout(trailing);
    if (now-last<48) {
      trailing=setTimeout(()=>sample(performance.now()),50);
      return;
    }
    sample(now);
  }
  function sample(now) {
    if (document.hidden || video.readyState<2) return;
    last = now;
    const w = video.videoWidth, h = video.videoHeight;
    if (!w || !h) return;
    if (!tiles.length || layer.width!==w || layer.height!==h) {
      reset();
      layer.width=w; layer.height=h;
      probe.width=Math.ceil(w/step); probe.height=Math.ceil(h/step);
      for(let y=0;y<h;y+=size) for(let x=0;x<w;x+=size)
        tiles.push({x,y,w:Math.min(size,w-x),h:Math.min(size,h-y),changed:now,painted:false});
      align();
    }
    ctx.drawImage(video,0,0,probe.width,probe.height);
    const data = ctx.getImageData(0,0,probe.width,probe.height).data;
    if (previous) for(const t of tiles) {
      outer: for(let y=t.y/step;y<(t.y+t.h)/step;y++)
        for(let x=t.x/step;x<(t.x+t.w)/step;x++) {
          const i=(y*probe.width+x)*4;
          if(Math.abs(data[i]-previous[i])+Math.abs(data[i+1]-previous[i+1])+Math.abs(data[i+2]-previous[i+2])>12) {
            t.changed=now;
            if(t.painted) rgb.clearRect(t.x,t.y,t.w,t.h);
            t.painted=false;
            break outer;
          }
        }
    }
    previous=data;
  }
  video.requestVideoFrameCallback(frame);
  setInterval(async()=>{
    if(document.hidden || video.paused || !video.srcObject?.active) return reset();
    const now=performance.now();
    if(busy || now<next) return;
    const pending=tiles.filter(t=>!t.painted && now-t.changed>350);
    if(!pending.length) return;
    const batch=tiles;
    busy=true;
    next=now+1800;
    let image;
    try {
      const res=await fetch('/api/still.png',{cache:'no-store',signal:AbortSignal.timeout(5000)});
      if(!res.ok) return;
      image=await createImageBitmap(await res.blob());
      if(batch!==tiles || image.width!==layer.width || image.height!==layer.height) return;
      for(const t of pending) if(t.changed<now-350) {
        rgb.drawImage(image,t.x,t.y,t.w,t.h,t.x,t.y,t.w,t.h);
        t.painted=true;
      }
    } catch(err) { console.debug('RGB refresh skipped',err); }
    finally { image?.close(); busy=false; }
  },150);
  for(const e of ['pause','emptied','ended','waiting']) video.addEventListener(e,reset);
  for(const e of ['visibilitychange','wheel']) document.addEventListener(e,reset,true);
}
