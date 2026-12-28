const menu = document.querySelector('#menu');
const english = document.documentElement.lang === 'en';
const languageLink = document.querySelector('.language');
const otherPage = location.protocol === 'file:' ? languageLink.href : new URL('.', languageLink.href).href;
const platforms = ['desktop', 'mac'];
let preferredPlatform = new URLSearchParams(location.search).get('platform');
if (!platforms.includes(preferredPlatform)) {
  try { preferredPlatform = localStorage.getItem('vove.platform'); } catch {}
}
function syncLanguageLink() {
  const url = new URL(otherPage);
  if (platforms.includes(preferredPlatform)) {
    url.searchParams.set('platform', preferredPlatform);
  }
  url.hash = location.hash;
  languageLink.href = url.href;
}
syncLanguageLink();
window.addEventListener('hashchange', syncLanguageLink);
const nav = document.querySelector('#sections');
function toggleMenu(open) {
  menu.setAttribute('aria-expanded', String(open));
  nav.classList.toggle('open', open);
}
menu.addEventListener('click', () => toggleMenu(!nav.classList.contains('open')));
nav.addEventListener('click', () => toggleMenu(false));
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && nav.classList.contains('open')) {
    toggleMenu(false);
    menu.focus();
  }
});
matchMedia('(max-width: 820px)').addEventListener('change', () => toggleMenu(false));

const screenImage = document.querySelector('#screen');
const themes = document.querySelectorAll('[data-theme]');
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
const platformSwitch = document.querySelector('.platform');
const imageRoot = new URL('.', screenImage.closest('a').href);
let selectedTheme = document.querySelector('[data-theme][aria-pressed=true]');
let platform = 'desktop';
let pending;

async function showInterface(theme, target, manual = false) {
  const base = target === 'mac' ? new URL('mac/', imageRoot) : imageRoot;
  const src = new URL('screen-' + theme.dataset.theme + '.webp', base).href;
  const initial = !screenImage.hasAttribute('src');
  platformSwitch.dataset.tuning = target;
  if (!initial) {
    const image = new Image();
    pending = { image, theme, target, manual };
    image.src = src;
    try {
      await image.decode();
    } catch {
      if (pending?.image === image) {
        pending = null;
        platformSwitch.dataset.tuning = platform;
        document.querySelector('#theme-name').textContent = english ? 'Image unavailable' : 'Ошибка загрузки';
      }
      return;
    }
    if (pending?.image !== image) return;
    pending = null;
  }
  if (manual) {
    preferredPlatform = target;
    try { localStorage.setItem('vove.platform', target); } catch {}
    const url = new URL(location.href);
    if (url.searchParams.has('platform')) {
      url.searchParams.set('platform', target);
      if (location.protocol !== 'file:') history.replaceState(history.state, '', url);
    }
    syncLanguageLink();
  }
  if (target !== platform) {
    platform = target;
    document.documentElement.classList.toggle('mac', platform === 'mac');
    for (const option of platformSwitch.querySelectorAll('button')) {
      option.setAttribute('aria-pressed', String(option.value === platform));
    }
    for (const link of tours) {
      const name = link === searchFilm ? 'filter' : 'folders';
      link.href = new URL('screen-' + name + '.webp', base).href;
      link.querySelector('source').srcset = new URL('screen-' + name + '.webp', base).href;
      link.querySelector('img').src = new URL(name + '-start.webp', base).href;
      syncTour(link);
    }
    const workspace = document.querySelector('.workspace');
    workspace.href = new URL('screen-holiday.webp', base).href;
    workspace.querySelector('img').src = workspace.href;
    for (const shot of [screenImage, workspace.querySelector('img')]) {
      shot.width = platform === 'mac' ? 1247 : 1380;
      shot.height = platform === 'mac' ? 702 : 685;
    }
  }
  selectedTheme = theme;
  for (const item of themes) item.setAttribute('aria-pressed', String(item === theme));
  document.querySelector('#theme-name').textContent = theme.title;
  screenImage.src = src;
  screenImage.closest('a').href = src;
  screenImage.alt = english
    ? 'Vo-Ve in the ' + theme.title + ' theme. Twelve posters on the left, including the Motorboat GIF, and a large preview of the Disco PSD on the right.'
    : 'Vo-Ve в теме «' + theme.title + '». Слева двенадцать плакатов, в том числе «Катер» в GIF, справа крупно «Диско» в PSD';
  if (platform === 'mac') screenImage.alt = 'macOS: ' + screenImage.alt;
  if (!initial && !reduced.matches) screenImage.closest('a').animate([{opacity:.55},{opacity:1}], {duration:340});
}
for (const button of themes) {
  button.addEventListener('click', () => showInterface(button, pending?.target ?? platform, pending?.manual));
}

const eye = document.querySelector('.eye');
const catalogs = document.querySelector('#catalogs');
eye.addEventListener('click', () => {
  const expanded = catalogs.classList.toggle('spread');
  eye.setAttribute('aria-pressed', String(expanded));
  eye.title = english
    ? (expanded ? 'Show folders' : 'Show files from subfolders')
    : (expanded ? 'Вернуть папки' : 'Показать файлы из подпапок');
});

// Play through once on entry, then leave the controls to the visitor.
function demoPlayback(element, delay, atEnd, advance, reset) {
  let timer;
  let manual = false;
  function schedule() {
    clearTimeout(timer);
    if (manual || reduced.matches || document.hidden || !element.classList.contains('play') || atEnd()) return;
    timer = setTimeout(() => {
      advance();
      schedule();
    }, delay);
  }
  function takeControl() {
    manual = true;
    clearTimeout(timer);
  }
  element.addEventListener('focusin', takeControl);
  element.addEventListener('click', takeControl);
  document.addEventListener('visibilitychange', schedule);
  reduced.addEventListener('change', schedule);
  return play => {
    if (!play && !manual) reset();
    schedule();
  };
}

const mosaicDemo = document.querySelector('.mosaic-demo');
const folderButtons = [...mosaicDemo.querySelectorAll('button')];
let selectedFolder = 0;

function showFolder(index) {
  selectedFolder = index;
  folderButtons.forEach((button, i) => {
    button.setAttribute('aria-pressed', String(i === index));
    document.getElementById(button.getAttribute('aria-controls')).hidden = i !== index;
  });
}

folderButtons.forEach((button, index) => {
  button.addEventListener('click', () => showFolder(index));
});
const playFolders = demoPlayback(mosaicDemo, 4000,
  () => selectedFolder === folderButtons.length - 1, () => showFolder(selectedFolder + 1), () => showFolder(0));

const pageDemo = document.querySelector('.page-demo');
const documents = [...pageDemo.querySelectorAll('.documents button')];
const [previousPage, nextPage] = pageDemo.querySelectorAll('.page-controls button');
const pageNumber = pageDemo.querySelector('input');
const pageTotal = pageDemo.querySelector('.page-controls span');
let pageSet = pageDemo.querySelector('.page-art > div');
let currentPage = 1;

function showPage(number) {
  const total = pageSet.children.length;
  if (!Number.isInteger(number) || number < 1 || number > total) {
    pageNumber.value = currentPage;
    return;
  }
  currentPage = number;
  pageNumber.value = number;
  pageTotal.textContent = total;
  previousPage.disabled = number === 1;
  nextPage.disabled = number === total;
  [...pageSet.children].forEach((image, index) => {
    image.hidden = index !== number - 1;
  });
}

const playPages = demoPlayback(pageDemo, 3500,
  () => nextPage.disabled, () => showPage(currentPage + 1), () => showPage(1));
for (const button of documents) {
  button.addEventListener('click', () => {
    for (const item of documents) item.setAttribute('aria-pressed', String(item === button));
    pageSet.hidden = true;
    pageSet = document.getElementById(button.getAttribute('aria-controls'));
    pageSet.hidden = false;
    showPage(1);
  });
}
previousPage.addEventListener('click', () => showPage(currentPage - 1));
nextPage.addEventListener('click', () => showPage(currentPage + 1));
pageNumber.addEventListener('focus', () => pageNumber.select());
pageNumber.addEventListener('click', () => pageNumber.select());
pageNumber.addEventListener('blur', () => { pageNumber.value = currentPage; });
pageNumber.addEventListener('keydown', event => {
  if (event.key === 'Enter') showPage(Number(pageNumber.value));
  else if (event.key !== 'Escape') return;
  pageNumber.blur();
});

const operations = document.querySelector('.operations');
const tabs = [...operations.querySelectorAll('[role=tab]')];
const operationDuration = 8000;
let operationsVisible = false;
let operationTimer;

function scheduleOperation() {
  clearTimeout(operationTimer);
  if (!operationsVisible || document.hidden || reduced.matches ||
      operations.querySelector(':focus-visible')) return;

  operationTimer = setTimeout(() => {
    const current = tabs.findIndex(tab => tab.getAttribute('aria-selected') === 'true');
    selectOperation(tabs[(current + 1) % tabs.length]);
  }, operationDuration);
}

document.addEventListener('visibilitychange', scheduleOperation);
reduced.addEventListener('change', scheduleOperation);
operations.addEventListener('focusin', scheduleOperation);
operations.addEventListener('focusout', scheduleOperation);

function selectOperation(active) {
  for (const tab of tabs) {
    const selected = tab === active;
    tab.setAttribute('aria-selected', String(selected));
    tab.tabIndex = selected ? 0 : -1;
    document.getElementById(tab.getAttribute('aria-controls')).hidden = !selected;
  }
  scheduleOperation();
}
tabs.forEach((tab, index) => {
  tab.addEventListener('click', () => selectOperation(tab));
  tab.addEventListener('keydown', event => {
    const next = {
      ArrowDown: (index + 1) % tabs.length,
      ArrowUp: (index + tabs.length - 1) % tabs.length,
      Home: 0,
      End: tabs.length - 1
    }[event.key];
    if (next === undefined) return;
    event.preventDefault();
    tabs[next].focus();
    selectOperation(tabs[next]);
  });
});

const viewer = document.querySelector('dialog');
const full = viewer.querySelector('img');
const searchFilm = document.querySelector('.shot.search');
const tours = document.querySelectorAll('.demo-film');
const nearby = new Set();
const scenesByLink = new WeakMap();
let enlargedTour;

function layer(parent, name, style = {}) {
  const part = document.createElement('div');
  part.className = name;
  Object.assign(part.style, style);
  parent.append(part);
  return part;
}
const pct = (n, extent) => n * 100 / extent + '%';
const texture = src => 'url("' + src + '")';

// Each layer uses the same clock. A still frame costs no JavaScript per repaint.
function composeTour(scene, search) {
  const {stage, start, steps, result, mac} = scene;
  const duration = search ? 11040 : 14860;
  const animate = (element, cues) => {
    const frames = cues.map(([ms, props, easing = 'ease-in-out']) => ({offset: ms / duration, easing, ...props}));
    const animation = element.animate(frames, {duration, iterations: Infinity});
    animation.pause();
    scene.tracks.push(animation);
  };
  const expose = (part, from, until, fade = 0) => animate(part, [
    [0, {opacity:0}], [from, {opacity:0}], [from + fade, {opacity:1}],
    [until, {opacity:1}], [until + fade, {opacity:0}], [duration, {opacity:0}]
  ]);
  if (search) {
    const [w,h,bar,foot,x0,y0,dx,dy,tw] = mac
      ? [773,652,49,26,42,54,166,184,148] : [858,600,30,21,34,33,208,182,182];
    const stripHeight = 4 * (bar + foot) + dy;
    const times = [2600,3680,4760,5840];
    // Each character identifies a poster in the original grid (0..9, a, b).
    const rows = english
      ? (mac ? ['012345678','1234567','234567','2345'] : ['0123457','2345','2345','2345'])
      : ['23456789b','3456789','345678','3456'];
    layer(stage, 'toolbar', {backgroundImage:texture(start),backgroundSize:'100% 100%'});
    const grid = layer(stage, 'filter-grid', {top:pct(bar,h),bottom:pct(foot,h)});
    // The toolbar and status line are thin slices of the actual four captures.
    times.forEach((time,i) => {
      for (const [top,height,offset] of [[0,bar,0],[h-foot,foot,bar]]) {
        const part = layer(stage, 'strip', {top:pct(top,h),height:pct(height,h),
          backgroundImage:texture(steps),backgroundSize:'100% '+pct(stripHeight,height),
          backgroundPosition:'0 '+pct(i*(bar+foot)+offset,stripHeight-height)});
        expose(part, time, times[i+1] || 10640);
      }
    });
    const cruise = english ? 2 : 6;
    for(let id=0;id<12;id++) {
      const col=id%4, row=Math.floor(id/4), x=x0+col*dx, y=y0+row*dy;
      const tile = layer(grid, 'tile', {
        left:pct(x,w),top:pct(y-bar,h-bar-foot),width:pct(tw,w),height:pct(dy,h-bar-foot),
        backgroundImage:texture(start),backgroundSize:pct(w,tw)+' '+pct(h,dy),
        backgroundPosition:pct(x,w-tw)+' '+pct(y,h-dy)
      });
      if(id===cruise) {
        const plain = layer(tile, 'plain', {backgroundImage:texture(steps),
          backgroundSize:pct(w,tw)+' '+pct(stripHeight,dy),backgroundPosition:'0 100%'});
        expose(plain, times[0],10640);
      }
      const at = (index,opacity) => ({opacity,transform:'translate('+
        pct((index%4-col)*dx,tw)+','+pct((Math.floor(index/4)-row)*dy,dy)+')'});
      let slot = id;
      const path = [[0,at(id,1)]];
      for(const [i,order] of rows.entries()) {
        const next=order.indexOf(id.toString(16)), time=times[i];
        if(next===slot) continue;
        path.push([time,at(slot,1)]);
        if(next<0) {
          path.push([time+180,at(slot,0)]);
          slot=-1;
          break;
        }
        // Wrap to the next row without sweeping across other posters.
        if(Math.floor(next/4)!==Math.floor(slot/4)) {
          path.push([time+145,at(slot,0)],[time+155,at(next,0)]);
        }
        path.push([time+410,at(next,1)]);
        slot=next;
      }
      if(slot>=0)path.push([10460,at(slot,1)],[10630,at(slot,0)]);
      path.push([10640,at(id,0)],[duration,at(id,1)]);
      animate(tile,path);
    }
    const wide={transform:'scale(1)'}, close={transform:'scale(var(--closeup))'};
    animate(stage,[[0,wide],[880,wide],[2540,close],[6740,close],[8390,wide],[duration,wide]]);
    return;
  }
  const points = mac ? [[325,279],[630,154],[134,328],[466,152],[470,319]]
                     : [[396,209],[161,308],[374,308],[593,125],[570,300]];
  const slices = mac ? [[534,691],[36,194],[368,526]] : [[36,230],[252,446],[468,662]];
  layer(stage,'root',{backgroundImage:texture(start),backgroundSize:'100% 100%'});
  const sheet={backgroundImage:texture(steps),backgroundSize:'100% 400%'};
  for(let i=0;i<3;i++){
    const [left,right]=slices[i], change=(i+1)*2540;
    const highlight=layer(stage,'selection',{...sheet,backgroundPosition:'0 100%',
      clipPath:'inset(0 '+pct(732-right,732)+' 0 '+pct(left,732)+')'});
    expose(highlight,change-740,change+140);
    if(i<2){
      const level=layer(stage,'folder-level',{...sheet,backgroundPosition:'0 '+pct(i,3)});
      expose(level,change,duration-340,140);
    }
  }
  // Scroll the grid under the toolbar, then zoom the entire window from its top left.
  const [fw,fh,w,h,bar,scroll,divider]=mac?[1247,702,732,416,49,204,773]:[1440,820,704,400,30,182,898];
  const final=layer(stage,'reveal');
  const windowImage={backgroundImage:texture(result),backgroundSize:'100% 100%'};
  const grid=layer(final,'poster-grid',windowImage);
  // The third strip contains the unselected poster at the original screenshot crop.
  const [x,y,cw,ch]=mac?[0,204,732,416]:[211,202,658,374];
  const [left,top,right,bottom]=mac?[372,421,522,595]:[455,392,635,557];
  const unselected=layer(grid,'before-selection',{...sheet,backgroundPosition:'0 '+pct(2,3),
    left:pct(x,fw),top:pct(y,fh),width:pct(cw,fw),height:pct(ch,fh),
    clipPath:'inset('+[pct(top-y,ch),pct(x+cw-right,cw),pct(y+ch-bottom,ch),pct(left-x,cw)].join(' ')+')'});
  animate(unselected,[[0,{opacity:1}],[9420,{opacity:1}],[9500,{opacity:0}],[duration,{opacity:0}]]);
  const split=pct(divider,fw), edge=pct(bar,fh);
  layer(final,'window-frame',{...windowImage,
    clipPath:'polygon(0 0,100% 0,100% 100%,'+split+' 100%,'+split+' '+edge+',0 '+edge+')'});
  const close={transform:'scale('+fw/w+','+fh/h+')'};
  const offset={transform:'translateY('+pct(-scroll,fh)+')'};
  expose(final,7620,14480,140);
  animate(grid,[[0,{transform:'none'}],[7930,{transform:'none'}],[8610,offset],
    [10460,offset],[11460,{transform:'none'}],[duration,{transform:'none'}]]);
  animate(final,[[0,close],[10460,close],[11460,{transform:'none'}],[duration,{transform:'none'}]]);
  const cursor=layer(stage,'cursor');
  const move=([x,y])=>({transform:'translate('+pct(x,732)+','+pct(y,416)+')'});
  const path=[[0,{...move(points[0]),opacity:1}]];
  for(let i=0;i<4;i++){
    const click=i*2540+1800;
    path.push([click-880,move(points[i])],[click-240,move(points[i+1])]);
    const ring=layer(cursor,'pulse');
    animate(ring,[[0,{opacity:0}],[click,{opacity:0,transform:'translate(-50%,-50%) scale(.2)'}],
      [click+25,{opacity:1,transform:'translate(-50%,-50%) scale(.28)'}],
      [click+270,{opacity:0,transform:'translate(-50%,-50%) scale(1)'}],[duration,{opacity:0}]]);
  }
  path.push([10160,{...move(points[4]),opacity:1}],[10460,{...move(points[4]),opacity:0}],
    [14560,{...move(points[0]),opacity:0}],[duration,{...move(points[0]),opacity:1}]);
  animate(cursor,path);
}

function syncTour(link) {
  const enlarged = link === enlargedTour;
  const host = enlarged ? full.parentElement : link;
  const start = link.querySelector('img').src;
  const result = link.href;
  if (enlarged) full.src = reduced.matches ? result : start;
  const visible = enlarged || link.classList.contains('play');
  const enabled = !reduced.matches && !document.hidden && (!viewer.open || enlarged);
  let scene = scenesByLink.get(link);
  if (scene && (scene.start !== start || reduced.matches)) {
    scene.tracks.forEach(track => track.cancel());
    scene.stage.remove();
    scenesByLink.delete(link);
    scene = null;
  }
  if (!scene && enabled && (visible || nearby.has(link))) {
    const stage = layer(host,'stage');
    stage.setAttribute('aria-hidden','true');
    stage.hidden = true;
    const steps = start.replace('-start.webp','-steps.webp');
    scene = {stage,start,steps,result,mac:platform==='mac',tracks:[]};
    scenesByLink.set(link,scene);
    // The full-window reveal is only needed after 7.62 s; its background
    // can load while the cursor travels through the first three folders.
    Promise.all([start,steps].map(src=>{
      const img = new Image();
      img.src = src;
      return img.decode();
    })).then(()=>{
      if (scenesByLink.get(link) !== scene) return;
      scene.ready = true;
      syncTour(link);
    }).catch(()=>{ /* Keep the native still when a sheet is unavailable. */ });
  }
  if (!scene?.ready) return;
  if (scene.stage.parentElement !== host) host.append(scene.stage);
  if (visible && enabled) {
    scene.stage.hidden = false;
    if (!scene.tracks.length) composeTour(scene,link === searchFilm);
    scene.tracks.forEach(track=>track.play());
  } else {
    scene.tracks.forEach(track=>{
      track.pause();
      if (!visible) track.currentTime = 0;
    });
    scene.stage.hidden = !visible;
  }
}
function syncTours() {
  tours.forEach(syncTour);
}
reduced.addEventListener('change', syncTours);
document.addEventListener('visibilitychange', syncTours);
for (const link of document.querySelectorAll('.shot')) {
  link.addEventListener('click', event => {
    if (!viewer.showModal || event.ctrlKey || event.metaKey || event.shiftKey) return;
    event.preventDefault();
    const image = link.querySelector('img');
    full.parentElement.classList.toggle('boat-frame', image === screenImage);
    full.parentElement.classList.toggle('search', link === searchFilm);
    full.parentElement.classList.toggle('demo-film', link.classList.contains('demo-film'));
    if (link.classList.contains('demo-film')) {
      enlargedTour = link;
    } else {
      full.src = image.currentSrc || image.src;
    }
    full.alt = image.alt;
    viewer.showModal();
    syncTours();
    viewer.querySelector('.zoom').scrollLeft = 0;
  });
}
viewer.addEventListener('click', event => {
  if (event.target === viewer) viewer.close();
});
viewer.addEventListener('close', () => {
  enlargedTour = null;
  syncTours();
  full.removeAttribute('src');
});

const scenes = operations.querySelector('.scenes');
const demos = document.querySelectorAll('.demo-film, .demo .boat-frame, .mosaic-demo, .page-demo, .scenes, .editor-display, .workspace, .ports, .proofs');
platformSwitch.hidden = false;
for (const button of platformSwitch.querySelectorAll('button')) {
  button.addEventListener('click', () => showInterface(pending?.theme ?? selectedTheme, button.value, true));
}
const needle = platformSwitch.querySelector('.needle');
let drag;
needle.addEventListener('pointerdown', event => {
  if (drag || !event.isPrimary || event.button !== 0) return;
  const mark = needle.getBoundingClientRect();
  const track = platformSwitch.querySelector('.frequencies').getBoundingClientRect();
  const x = mark.left + mark.width / 2;
  drag = { id: event.pointerId, track, offset: event.clientX - x, start: x };
  needle.setPointerCapture(event.pointerId);
  needle.classList.add('dragging');
  needle.style.left = (x - platformSwitch.getBoundingClientRect().left) + 'px';
});
needle.addEventListener('pointermove', event => {
  if (event.pointerId !== drag?.id) return;
  const { track, offset } = drag;
  const x = Math.max(track.left, Math.min(track.right, event.clientX - offset));
  needle.style.left = (x - platformSwitch.getBoundingClientRect().left) + 'px';
});
needle.addEventListener('pointerup', event => {
  if (event.pointerId !== drag?.id) return;
  const { track, offset, start } = drag;
  const x = event.clientX - offset;
  if (Math.abs(x - start) < 3) return;
  const target = x < track.left + track.width / 2 ? 'desktop' : 'mac';
  if (platformSwitch.dataset.tuning !== target) {
    showInterface(pending?.theme ?? selectedTheme, target, true);
  }
});
// Capture also ends on touch scrolling, cancellation or release outside the dial.
needle.addEventListener('lostpointercapture', event => {
  if (event.pointerId !== drag?.id) return;
  drag = null;
  needle.classList.remove('dragging');
  needle.style.removeProperty('left');
});
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && drag) needle.releasePointerCapture(drag.id);
});
const desktopMac = navigator.platform.startsWith('Mac') && navigator.maxTouchPoints < 2;
const startOnMac = preferredPlatform === 'mac' || (!platforms.includes(preferredPlatform) && desktopMac);
showInterface(selectedTheme, startOnMac ? 'mac' : 'desktop');
document.documentElement.classList.remove('no-js');

// Keep the real heading intact. Only the decorative code changes, as in FileDetailsLabel.
const film = document.querySelector('.color-film');
const code = film.querySelector('.film-code');
let filmVisible = false;
let letters;
function rollLetters() {
  const randomLetter = () => String.fromCharCode(65 + Math.floor(Math.random() * 26));
  const glyphs = Array.from({length: 10}, randomLetter);
  code.textContent = glyphs.join('');
  letters = setInterval(() => {
    for (let i = 0; i < glyphs.length; i++) {
      if (Math.random() < 1 / 3) glyphs[i] = randomLetter();
    }
    code.textContent = glyphs.join('');
  }, 110);
}

function syncFilm() {
  if (reduced.matches) {
    film.classList.remove('ready');
    code.textContent = '';
  }
  const play = filmVisible && !document.hidden && film.classList.contains('ready');
  film.classList.toggle('play', play);
  clearInterval(letters);
  if (play && code.getAnimations().some(a => a.effect.getComputedTiming().progress != null)) rollLetters();
}

code.addEventListener('animationstart', syncFilm);
code.addEventListener('animationend', () => {
  clearInterval(letters);
  code.textContent = '';
});
reduced.addEventListener('change', syncFilm);
document.addEventListener('visibilitychange', syncFilm);

function setPlayback(element, play) {
  if (element.classList.contains('play') === play) return;
  element.classList.toggle('play', play);
  if (element.classList.contains('demo-film')) syncTour(element);
  if (element === mosaicDemo) playFolders(play);
  if (element === pageDemo) playPages(play);
  if (element === scenes) {
    operationsVisible = play;
    scheduleOperation();
  }
}

if ('IntersectionObserver' in window) {
  const backTop = document.querySelector('.back-top');
  const heroVisibility = new IntersectionObserver(([entry]) => {
    backTop.classList.toggle('visible', !entry.isIntersecting);
  });
  heroVisibility.observe(document.querySelector('.hero'));

  // Decode the static sheets nearby; start the timeline only once in view.
  const warmup = new IntersectionObserver(entries => {
    for (const {target, isIntersecting} of entries) {
      if (isIntersecting) {
        nearby.add(target);
        syncTour(target);
      } else {
        nearby.delete(target);
      }
    }
  }, {rootMargin:'800px 0px'});
  tours.forEach(link => warmup.observe(link));

  const visibility = new IntersectionObserver(entries => {
    for (const entry of entries) {
      // On short screens the illustration may be taller than the viewport.
      const height = Math.min(entry.boundingClientRect.height, entry.rootBounds?.height ?? innerHeight);
      const visible = height > 0 && entry.intersectionRect.height >= height * .8;
      const element = entry.target;
      if (element === film) {
        if ((visible && !filmVisible) || !entry.isIntersecting) {
          filmVisible = visible;
          syncFilm();
        }
      } else if (visible || !entry.isIntersecting) {
        setPlayback(element, visible);
      }
    }
  }, {threshold: Array.from({length: 21}, (_, i) => i / 20)});
  demos.forEach(element => visibility.observe(element));
  if (!reduced.matches) {
    film.classList.add('ready');
    Promise.all([...film.querySelectorAll('img')].map(img => img.decode()))
      .then(() => visibility.observe(film))
      .catch(() => film.classList.remove('ready'));
  }
} else {
  demos.forEach(element => setPlayback(element, true));
}
