// SPDX-License-Identifier: GPL-3.0-or-later
//
// The screen: words, transport, meters, the settings menu and full screen.
const $ = id => document.getElementById(id);
const base = location.pathname.replace(/\/$/, '');
const FLOOR = -60;
const MODES = ['auto', 'low', 'medium', 'high'];
const WORDS = {
  pt: { connecting: 'conectando', connected: 'conectado', closed: 'Sonora fechado', noLink: 'sem conexão',
        oldLink: 'endereço antigo', stopped: 'parado', rolling: 'tocando', recording: 'gravando · controle travado',
        ready: 'pronto para gravar · controle travado', offline: 'Sonora fechado',
        prompt: 'Tocar o som no celular', soundOn: 'Som no celular: ligado', soundOff: 'Som no celular: desligado',
        retry: 'Reconectando…', lost: 'Sem conexão com o computador',
        expired: 'Este endereço não vale mais. Escaneie o QR code de novo.',
        noaudio: 'Sem áudio do Sonora',
        warn: 'Sem som: o áudio do Sonora não está chegando a esta página. Confira a janela no computador.',
        volume: 'Volume', short: 'LUFS curto (3 s)', integrated: 'Integrado · toque zera',
        peak: 'Pico de amostra · toque zera', meterNote: 'Mede a saída de monitor do Sonora, antes do volume do celular.',
        menu: 'Ajustes', delay: 'Atraso', auto: 'Automático', low: 'Baixo', medium: 'Médio', high: 'Alto',
        holding: 'Reserva de áudio agora: {n} ms', measuring: 'Enchendo a reserva…', idle: 'Ligue o som para medir.',
        hint: 'No Automático, se picotar, o atraso aumenta sozinho.', full: 'Tela cheia', unfull: 'Sair da tela cheia',
        output: ' · saída do celular: {n} ms', rewind: 'Voltar ao início',
        homeHint: 'Tela cheia: “Adicionar à Tela de Início”',
        close: 'Fechar', play: 'tocar ou parar o Sonora' },
  en: { connecting: 'connecting', connected: 'connected', closed: 'Sonora closed', noLink: 'no connection',
        oldLink: 'old address', stopped: 'stopped', rolling: 'playing', recording: 'recording · control locked',
        ready: 'record ready · control locked', offline: 'Sonora closed',
        prompt: 'Play the sound on this phone', soundOn: 'Phone sound: on', soundOff: 'Phone sound: off',
        retry: 'Reconnecting…', lost: 'No connection to the computer',
        expired: 'This address is no longer valid. Scan the QR code again.',
        noaudio: 'No audio from Sonora',
        warn: 'No sound: the audio from Sonora is not reaching this page. Check the window on the computer.',
        volume: 'Volume', short: 'Short-term LUFS (3 s)', integrated: 'Integrated · tap to reset',
        peak: 'Sample peak · tap to reset', meterNote: 'Measures Sonora’s monitor output, before the phone’s volume.',
        menu: 'Settings', delay: 'Delay', auto: 'Automatic', low: 'Low', medium: 'Medium', high: 'High',
        holding: 'Audio held now: {n} ms', measuring: 'Filling the reserve…', idle: 'Turn the sound on to measure.',
        hint: 'On Automatic, if it breaks up, the delay increases by itself.', full: 'Full screen', unfull: 'Leave full screen',
        output: ' · phone output: {n} ms', rewind: 'Back to start',
        homeHint: 'Full screen: “Add to Home Screen”',
        close: 'Close', play: 'play or stop Sonora' },
};
const pt = (navigator.language || '').toLowerCase().indexOf('pt') === 0;
const T = pt ? WORDS.pt : WORDS.en;
document.documentElement.lang = pt ? 'pt' : 'en';

// Added here because their addresses carry the page's secret.
[['manifest', 'manifest.webmanifest'], ['apple-touch-icon', 'icon.png'], ['icon', 'icon.png']].forEach(([rel, file]) => {
  const link = document.createElement('link');
  link.rel = rel;
  link.href = base + '/' + file;
  document.head.appendChild(link);
});

const ICON = {
  play: '<svg viewBox="0 0 24 24"><path d="M8 5l12 7-12 7z"/></svg>',
  stop: '<svg viewBox="0 0 24 24"><rect x="6" y="6" width="12" height="12" rx="1.5"/></svg>',
  record: '<svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="7"/></svg>',
};

let mode = 'auto';
try { mode = MODES.indexOf(localStorage.getItem('sonora.delay')) >= 0 ? localStorage.getItem('sonora.delay') : 'auto'; }
catch (error) { /* private browsing: the choice lasts as long as the page */ }

let transport = 'offline', frames = 0, clockRate = 48000, seenAt = 0, reach = 'connecting', unheard = false;
let peaks = [0, 0], levels = [FLOOR, FLOOR], holds = [FLOOR, FLOOR], held = [0, 0];
let meter = null, meterRate = 0, rolled = false;
const position = db => Math.max(0, Math.min(1, (db - FLOOR) / -FLOOR));
const locked = () => transport === 'recording' || transport === 'ready';
const moving = word => word === 'rolling' || word === 'recording';

const player = SonoraPlayer({
  base,
  mode: () => mode,
  onAudio(channels, rate) {
    if (rate !== meterRate) { meter = SonoraLoudness.create(rate); meterRate = rate; }
    SonoraLoudness.push(meter, channels, moving(transport));
    for (let c = 0; c < 2; c++) {
      for (let i = 0; i < channels[c].length; i++) peaks[c] = Math.max(peaks[c], Math.abs(channels[c][i]));
    }
  },
  onBreak() { if (meter) SonoraLoudness.gap(meter); },
  onChange: () => showAll(),
});

function showSound() {
  const button = $('sound');
  // A dead address can give no sound: no control that says otherwise.
  button.hidden = reach === 'expired';
  const asking = !player.audible();
  button.textContent = asking ? T.prompt : player.muted() ? T.soundOff : T.soundOn;
  button.className = asking ? 'prompt' : player.muted() ? '' : 'on';
  const phase = player.phase();
  $('soundState').textContent = ['retry', 'lost', 'noaudio'].indexOf(phase) >= 0 && player.started() ? T[phase] : '';
}

function showLink() {
  if (player.phase() === 'expired') expire();
  const word = reach === 'expired' ? T.oldLink : reach === 'lost' ? T.noLink : reach === 'connecting' ? T.connecting
             : transport === 'offline' ? T.closed : T.connected;
  $('link').textContent = word;
  // A closed Sonora already says so; the last case is the running one that cannot be heard.
  const warning = reach === 'expired' ? T.expired : reach === 'lost' ? T.lost
                : unheard && transport !== 'offline' ? T.warn : '';
  $('warn').textContent = warning;
  $('warn').hidden = !warning;
}

function showDelay() {
  const ms = player.delay();
  const output = player.outputDelay();
  $('delayNow').textContent = ms !== null ? T.holding.replace('{n}', ms) + (output ? T.output.replace('{n}', output) : '')
                            : player.phase() === 'live' ? T.measuring : player.started() ? '—' : T.idle;
  MODES.forEach(name => $('mode-' + name).setAttribute('aria-pressed', String(name === mode)));
}

function showAll() {
  showLink();
  showSound();
  showDelay();
}

const reading = value => (value === null || value === -Infinity ? '—' : value.toFixed(1));

function showLoudness() {
  const now = meter ? SonoraLoudness.read(meter) : null;
  const flowing = player.flowing();
  $('short').textContent = now && flowing ? reading(now.short) : '—';
  $('integrated').textContent = now ? reading(now.integrated) : '—';
  $('peak').textContent = now ? reading(now.peak) : '—';
  $('clip').hidden = !(now && now.clipped);
}

function showTransport(reply) {
  const [word, position_, rate_, audio_] = reply.split(' ');
  const known = ['stopped', 'rolling', 'recording', 'ready', 'offline'];
  transport = known.indexOf(word) >= 0 ? word : 'offline';
  // A new play starts a new integrated reading. A punch inside a roll does
  // not, nor does a poll that was lost while Sonora kept playing.
  if (transport !== 'offline') {
    if (moving(transport) && !rolled && meter) SonoraLoudness.reset(meter);
    rolled = moving(transport);
  }
  frames = Number(position_) || 0;
  clockRate = Number(rate_) || clockRate;
  seenAt = performance.now();
  unheard = audio_ === '0';
  const kind = transport === 'recording' ? 'recording' : transport === 'rolling' ? 'rolling' : 'stopped';
  $('app').className = 'app ' + kind + (locked() ? ' locked' : '');
  $('state').textContent = T[transport];
  $('play').disabled = locked() || reach === 'expired';
  $('rewind').disabled = locked() || transport === 'offline' || reach === 'expired';
  const icon = transport === 'recording' ? ICON.record : transport === 'rolling' ? ICON.stop : ICON.play;
  if ($('play').dataset.icon !== kind) { $('play').innerHTML = icon; $('play').dataset.icon = kind; }
  showAll();
}

const helper = SonoraLink({
  base,
  fetch: (url, options) => fetch(url, options),
  after: (ms, run) => setTimeout(run, ms),
  cancel: timer => clearTimeout(timer),
  onReply(line) { reach = 'ok'; showTransport(line); },
  onLost() { reach = 'lost'; showTransport('offline'); },
  onExpired: () => expire(),
});
let polling = 0;
// A dead address stays dead: stop asking.
function expire() {
  if (reach === 'expired') return;
  reach = 'expired';
  helper.stop();
  clearInterval(polling);
  showTransport('offline');
}

// --- full screen: a plain-HTTP page cannot be installed, but it can fill the glass
const root = document.documentElement;
const requestFull = root.requestFullscreen || root.webkitRequestFullscreen;
const canFill = Boolean(requestFull) && (document.fullscreenEnabled || document.webkitFullscreenEnabled) !== false;
const filled = () => Boolean(document.fullscreenElement || document.webkitFullscreenElement);
const installed = window.matchMedia('(display-mode: standalone), (display-mode: fullscreen)').matches
                || navigator.standalone === true;
let offered = false, declined = false;
function fill() {
  try {
    const entering = requestFull.call(root, { navigationUI: 'hide' });
    if (entering) entering.catch(() => { offered = false; });   // the next tap tries again
  } catch (error) { offered = false; }
}
// Capture phase: asked before anything else a tap does can use up the gesture.
document.addEventListener('click', event => {
  if (offered || !canFill || installed || filled() || event.target === $('full')) return;
  offered = true;
  fill();
}, true);
function showFill() { $('full').textContent = filled() ? T.unfull : T.full; }
$('full').hidden = !canFill;
$('full').onclick = () => {
  offered = true;
  declined = filled();
  if (declined) (document.exitFullscreen || document.webkitExitFullscreen).call(document); else fill();
};
// iPhone Safari has no full screen for a page; the home screen gives it one.
$('homeHint').hidden = canFill || installed;
$('homeHint').onclick = () => { $('homeHint').hidden = true; };
['fullscreenchange', 'webkitfullscreenchange'].forEach(name => document.addEventListener(name, showFill));
document.addEventListener('visibilitychange', () => {
  if (document.hidden) { offered = declined; return; }   // coming back, the next tap fills again
  player.wake();
});

$('play').onclick = () => {
  if (locked()) return;   // the engine refuses it anyway (ADR-0361)
  if (!player.audible()) player.start();   // the same tap lets the browser play sound
  helper.command(transport === 'rolling' ? '/stop' : '/play');
};
$('rewind').onclick = () => {
  if (!locked()) helper.command('/start');
};
$('sound').onclick = () => {
  if (!player.audible()) player.start(); else player.setMuted(!player.muted());
};
$('volume').oninput = () => {
  $('volumeOut').textContent = $('volume').value + '%';
  player.setVolume($('volume').value / 100);
};
$('resetIntegrated').onclick = $('resetPeak').onclick = () => {
  if (meter) SonoraLoudness.reset(meter);
  showLoudness();
};
$('gear').onclick = () => { showDelay(); showFill(); $('menu').hidden = false; };
$('close').onclick = () => { $('menu').hidden = true; };
$('menu').onclick = event => { if (event.target === $('menu')) $('menu').hidden = true; };
MODES.forEach(name => {
  $('mode-' + name).textContent = T[name];
  $('mode-' + name).onclick = () => {
    mode = name;
    try { localStorage.setItem('sonora.delay', name); } catch (error) { /* as above */ }
    player.setMode();
  };
});

[['link', 'connecting'], ['volumeName', 'volume'], ['shortName', 'short'], ['integratedName', 'integrated'],
 ['peakName', 'peak'], ['meterNote', 'meterNote'], ['gear', 'menu'], ['menuTitle', 'menu'], ['delayName', 'delay'],
 ['delayHint', 'hint'], ['close', 'close'],
 ['rewindName', 'rewind'], ['homeHint', 'homeHint']].forEach(([id, word]) => { $(id).textContent = T[word]; });
$('play').setAttribute('aria-label', T.play);
$('volumeOut').textContent = $('volume').value + '%';

[0, -6, -12, -18, -24, -36, -48, -60].forEach(db => {
  const mark = document.createElement('span');
  mark.textContent = db;
  mark.style.top = (1 - position(db)) * 100 + '%';
  $('scale').appendChild(mark);
});

function clock(seconds) {
  const pad = (value, size) => String(value).padStart(size, '0');
  const whole = Math.floor(seconds);
  return pad(Math.floor(whole / 60), 2) + ':' + pad(whole % 60, 2) + '.' + pad(Math.floor((seconds % 1) * 1000), 3);
}

// The meters at 20 frames a second: on a phone the audio callback shares this
// thread, and style changes 60 times a second take time it needs.
const PAINT_MS = 50;
let last = performance.now(), told = 0;
function draw(now) {
  requestAnimationFrame(draw);
  if (now - last < PAINT_MS) return;
  const step = Math.min(0.1, (now - last) / 1000);
  last = now;
  for (let i = 0; i < 2; i++) {
    const db = peaks[i] > 0 ? 20 * Math.log10(peaks[i]) : FLOOR;
    peaks[i] = 0;
    levels[i] = Math.max(db, levels[i] - 30 * step);
    if (db >= holds[i] || now - held[i] > 1500) { holds[i] = db; held[i] = now; }
    $('fill' + i).style.clipPath = 'inset(' + (1 - position(levels[i])) * 100 + '% 0 0 0)';
    $('hold' + i).style.bottom = position(holds[i]) * 100 + '%';
    $('hold' + i).style.opacity = holds[i] > FLOOR ? 0.8 : 0;
  }
  $('time').textContent = clock(frames / clockRate + (moving(transport) ? (now - seenAt) / 1000 : 0));
  // Numbers that change 60 times a second cannot be read.
  if (now - told > 250) { told = now; showLoudness(); }
}

showTransport('offline');
polling = setInterval(() => helper.poll(), 500);
helper.poll();
requestAnimationFrame(draw);
