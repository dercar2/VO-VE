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
    for (const link of movies) {
      const name = link === searchFilm ? 'filter' : 'folders';
      link.href = new URL(name + '.mp4?v=50fps', base).href;
      link.querySelector('source').srcset = new URL('screen-' + name + '.webp', base).href;
      link.querySelector('img').src = new URL(name + '-start.webp', base).href;
      syncMovie(link);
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
const movies = document.querySelectorAll('.demo-film');
const nearbyMovies = new Set();
const movieSources = new WeakMap();
let enlargedMovie;

function createMovie(search) {
  const video = document.createElement('video');
  video.muted = video.defaultMuted = video.loop = video.playsInline = true;
  video.hidden = true;
  video.setAttribute('aria-hidden', 'true');
  video.addEventListener('playing', () => {
    video.hidden = false;
  });
  video.addEventListener('error', () => { video.hidden = true; });
  if (search) {
    // Keep the camera aligned with typing across buffering, loops and dialog moves.
    const align = () => {
      const camera = video.getAnimations()[0];
      if (camera) camera.currentTime = video.currentTime * 1000;
    };
    video.addEventListener('playing', align);
    video.addEventListener('animationstart', align);
    video.addEventListener('seeked', align);
    video.addEventListener('waiting', () => { video.style.animationPlayState = 'paused'; });
    video.addEventListener('playing', () => { video.style.animationPlayState = 'running'; });
  }
  return video;
}

// A short clip can have most of its bytes in one transition. Buffer it before
// playback instead of trusting the browser's average bitrate estimate.
async function prepareMovie(link, video) {
  const source = {url: link.href, controller: new AbortController()};
  movieSources.set(video, source);
  if (location.protocol !== 'file:') {
    try {
      const response = await fetch(source.url, {signal: source.controller.signal});
      if (!response.ok) throw new Error('Video unavailable');
      const blob = await response.blob();
      if (source.controller.signal.aborted) return;
      source.objectURL = URL.createObjectURL(blob);
    } catch {
      if (source.controller.signal.aborted) return;
      // Allow the native media loader to retry if fetch is unavailable.
    }
  }
  video.src = source.objectURL || source.url;
  syncMovie(link);
}

function syncMovie(link) {
  const enlarged = link === enlargedMovie;
  const host = enlarged ? full.parentElement : link;
  const image = link.querySelector('img');
  if (enlarged) full.src = reduced.matches ? link.querySelector('source').srcset : image.src;
  const show = enlarged || link.classList.contains('play');
  let video = host.querySelector('video');
  if (video && movieSources.get(video).url !== link.href) {
    const source = movieSources.get(video);
    source.controller.abort();
    if (source.objectURL) URL.revokeObjectURL(source.objectURL);
    video.pause();
    video.removeAttribute('src');
    video.load();
    video.remove();
    video = null;
  }
  const enabled = !reduced.matches && !document.hidden && (!viewer.open || enlarged);
  if (!video && enabled && (show || nearbyMovies.has(link))) {
    video = createMovie(link === searchFilm);
    video.preload = 'auto';
    host.append(video);
    prepareMovie(link, video);
    return;
  }
  if (!video?.src) return;
  if (!show || !enabled) {
    video.pause();
    if (!show || reduced.matches) {
      video.hidden = true;
      if (video.currentTime) video.currentTime = 0;
    }
    return;
  }
  video.play().catch(() => {
    if (video.paused) video.hidden = true;
  });
}
function syncMovies() {
  movies.forEach(syncMovie);
}
reduced.addEventListener('change', syncMovies);
document.addEventListener('visibilitychange', syncMovies);
for (const link of document.querySelectorAll('.shot')) {
  link.addEventListener('click', event => {
    if (!viewer.showModal || event.ctrlKey || event.metaKey || event.shiftKey) return;
    event.preventDefault();
    const image = link.querySelector('img');
    full.parentElement.classList.toggle('boat-frame', image === screenImage);
    full.parentElement.classList.toggle('search', link === searchFilm);
    full.parentElement.classList.toggle('demo-film', link.classList.contains('demo-film'));
    if (link.classList.contains('demo-film')) {
      enlargedMovie = link;
      const video = link.querySelector('video');
      if (video) full.parentElement.append(video);
    } else {
      full.src = image.currentSrc || image.src;
    }
    full.alt = image.alt;
    viewer.showModal();
    syncMovies();
    viewer.querySelector('.zoom').scrollLeft = 0;
  });
}
viewer.addEventListener('click', event => {
  if (event.target === viewer) viewer.close();
});
viewer.addEventListener('close', () => {
  const video = viewer.querySelector('video');
  if (video) enlargedMovie.append(video);
  enlargedMovie = null;
  syncMovies();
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
  if (element.classList.contains('demo-film')) syncMovie(element);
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

  // Buffer ahead of scrolling, but keep playback gated by actual visibility below.
  const warmup = new IntersectionObserver(entries => {
    for (const {target, isIntersecting} of entries) {
      if (isIntersecting) {
        nearbyMovies.add(target);
        syncMovie(target);
      } else {
        nearbyMovies.delete(target);
      }
    }
  }, {rootMargin:'800px 0px'});
  movies.forEach(link => warmup.observe(link));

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
