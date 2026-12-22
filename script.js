const menu = document.querySelector('#menu');
const english = document.documentElement.lang === 'en';
const languageLink = document.querySelector('.language');
const otherPage = location.protocol === 'file:' ? languageLink.href : new URL('.', languageLink.href).href;
function syncLanguageLink() {
  languageLink.href = otherPage + location.hash;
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
let pendingTheme;
for (const button of themes) {
  button.addEventListener('click', async () => {
    pendingTheme = button;
    const image = new Image();
    image.src = new URL('screen-' + button.dataset.theme + '.webp', screenImage.src).href;
    try {
      await image.decode();
    } catch {
      if (pendingTheme === button) document.querySelector('#theme-name').textContent = english ? 'Image unavailable' : 'Ошибка загрузки';
      return;
    }
    if (pendingTheme !== button) return;
    for (const item of themes) item.setAttribute('aria-pressed', String(item === button));
    document.querySelector('#theme-name').textContent = button.title;
    screenImage.src = image.src;
    screenImage.closest('a').href = image.src;
    screenImage.alt = english
      ? 'Vo-Ve in the ' + button.title + ' theme. Twelve posters on the left, including the Motorboat GIF, and a large preview of the Disco PSD on the right.'
      : 'Vo-Ve в теме «' + button.title + '». Слева двенадцать плакатов, в том числе «Катер» в GIF, справа крупно «Диско» в PSD';
    if (!reduced.matches) screenImage.closest('a').animate([{opacity:.55},{opacity:1}], {duration:240});
  });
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
const searchImage = searchFilm.querySelector('img');
searchImage.addEventListener('load', () => {
  searchFilm.classList.toggle('filming', searchImage.currentSrc === searchFilm.href);
});
full.addEventListener('load', () => {
  if (full.currentSrc !== searchFilm.href || !viewer.open) return;
  full.parentElement.classList.add('filming');
  // The dialog shares the playing GIF, so its camera must join at the same instant.
  const camera = full.getAnimations()[0];
  const start = searchImage.getAnimations()[0]?.startTime;
  if (camera && start != null) camera.startTime = start;
});
for (const link of document.querySelectorAll('.shot')) {
  link.addEventListener('click', event => {
    if (!viewer.showModal || event.ctrlKey || event.metaKey || event.shiftKey) return;
    event.preventDefault();
    const image = link.querySelector('img');
    full.parentElement.classList.toggle('boat-frame', image === screenImage);
    full.parentElement.classList.toggle('search', link === searchFilm);
    full.src = reduced.matches ? image.currentSrc || image.src : link.href;
    full.alt = image.alt;
    viewer.showModal();
    viewer.querySelector('.zoom').scrollLeft = 0;
  });
}
viewer.addEventListener('click', event => {
  if (event.target === viewer) viewer.close();
});
viewer.addEventListener('close', () => {
  full.parentElement.classList.remove('filming');
  full.removeAttribute('src');
});
document.documentElement.classList.remove('no-js');

const scenes = operations.querySelector('.scenes');
const demos = document.querySelectorAll('.demo-film, .demo .boat-frame, .mosaic-demo, .page-demo, .scenes, .editor-display, .workspace, .ports, .proofs');
const posters = new Map([...document.querySelectorAll('.demo-film')].map(link => [link, link.querySelector('img').src]));
const introductions = new Set(document.querySelectorAll('.pair .copy, .operations > :first-child, .specs, .landing'));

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
  if (posters.has(element)) element.querySelector('img').src = play ? element.href : posters.get(element);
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
      } else if (introductions.has(element)) {
        if (!visible) continue;
        visibility.unobserve(element);
        if (!reduced.matches) element.animate([{transform:'translateY(17px)'}, {transform:'translateY(0)'}], {duration:550,easing:'ease-out'});
      } else if (visible || !entry.isIntersecting) {
        setPlayback(element, visible);
      }
    }
  }, {threshold: Array.from({length: 21}, (_, i) => i / 20)});
  demos.forEach(element => visibility.observe(element));
  introductions.forEach(element => visibility.observe(element));
  if (!reduced.matches) {
    film.classList.add('ready');
    Promise.all([...film.querySelectorAll('img')].map(img => img.decode()))
      .then(() => visibility.observe(film))
      .catch(() => film.classList.remove('ready'));
  }
} else {
  demos.forEach(element => setPlayback(element, true));
}
