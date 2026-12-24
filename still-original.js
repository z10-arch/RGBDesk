// The video stays live underneath. Never retain a still across a new frame.
const video = document.querySelector('#screen');
if (video.requestVideoFrameCallback && localStorage.getItem('rgbStill') !== 'off') {
  const layer = document.createElement('img');
  layer.id = 'rgbStill';
  layer.alt = '';
  video.after(layer);
  let revision = 0, timer, busy = false, url, next = 0;
  function align() {
    layer.style.cssText = video.style.cssText;
    Object.assign(layer.style, {position:'absolute', pointerEvents:'none',
      left:video.offsetLeft+'px', top:video.offsetTop+'px',
      width:video.offsetWidth+'px', height:video.offsetHeight+'px',
      transformOrigin:'0 0', objectFit:'contain'});
  }
  new ResizeObserver(align).observe(video);
  new MutationObserver(align).observe(video,{attributes:true,attributeFilter:['style']});
  function invalidate() {
    revision++;
    clearTimeout(timer);
    if (url) {
      layer.removeAttribute('src');
      URL.revokeObjectURL(url);
      url = null;
    }
  }
  async function refresh() {
    if (busy || document.hidden || video.paused || video.srcObject?.active !== true) return;
    busy = true;
    const id = revision;
    next = performance.now()+1500;
    let temp;
    try {
      const res = await fetch('/api/still.png',{cache:'no-store', signal:AbortSignal.timeout(5000)});
      if (!res.ok) return;
      temp = URL.createObjectURL(await res.blob());
      const img = new Image();
      img.src = temp;
      await img.decode();
      if (revision !== id || img.width !== video.videoWidth || img.height !== video.videoHeight) return;
      align();
      layer.src = url = temp;
      temp = null;
    } catch (err) { console.debug('RGB refresh skipped',err); }
    finally {
      if (temp) URL.revokeObjectURL(temp);
      busy = false;
    }
  }
  function frame() {
    invalidate();
    timer = setTimeout(refresh, Math.max(350,next-performance.now()));
    video.requestVideoFrameCallback(frame);
  }
  video.requestVideoFrameCallback(frame);
  for (const event of ['pause','emptied','ended','waiting']) video.addEventListener(event,invalidate);
  for (const event of ['pointerdown','keydown','wheel','visibilitychange'])
    document.addEventListener(event,invalidate,true);
}
if (document.querySelector('#rgbStill')) {
  const layer = document.querySelector('#rgbStill');
  video.addEventListener('loadedmetadata', () => {
    const stream = video.srcObject;
    stream?.addEventListener('inactive', () => {
      if (video.srcObject === stream) layer.removeAttribute('src');
    }, {once:true});
  });
}
