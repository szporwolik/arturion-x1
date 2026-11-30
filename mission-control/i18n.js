'use strict';

/* ARTURION-X1 UI strings. Polish first, English second.
 * Keys are referenced from data-i18n attributes in index.html and from app.js
 * through t(). {placeholders} are substituted from the second argument.
 */

const I18N = {
  pl: {
    'page.title': 'ARTURION-X1 · Panel misji',
    'brand.tagline': 'panel misji · łazik eksperymentalny',

    'pill.link': 'ŁĄCZE',
    'pill.net': 'SIEĆ',
    'pill.signal': 'ZASIĘG',
    'pill.uptime': 'CZAS',
    'pill.pad': 'PAD',
    'pill.armed': 'NAPĘD',

    'value.link.online': 'POŁĄCZONE',
    'value.link.offline': 'BRAK',
    'value.link.linking': 'ŁĄCZĘ',
    'value.link.sim': 'SYMULACJA',
    'value.net.router': 'WI-FI DOM',
    'value.net.hotspot': 'HOTSPOT',
    'value.armed.armed': 'UZBROJONY',
    'value.armed.safe': 'BEZPIECZNY',
    'value.none': 'brak',
    'value.noSensor': 'brak czujnika',
    'value.contact': 'kontakt',
    'value.clear': 'czysto',

    'drive.title': 'Napęd',
    'drive.port': 'Lewe',
    'drive.starboard': 'Prawe',
    'drive.throttle': 'Gaz',
    'drive.steer': 'Skręt',
    'drive.arm': 'Uzbrój napęd',
    'drive.disarm': 'Rozbrój napęd',
    'drive.stop': 'STOP',
    'drive.lights': 'Reflektory',
    'drive.tail': 'Tylne',
    'drive.beacon': 'Kogut',
    'drive.clear': 'Skasuj błąd',
    'drive.hint': 'WSAD / strzałki = jazda · Spacja = STOP · R = uzbrój · pad też działa',
    'drive.input.idle': 'napęd bezpieczny',
    'drive.input.none': 'czekam na sygnał',
    'drive.input.pad': 'pad',
    'drive.input.keyboard': 'klawiatura',
    'drive.input.touch': 'dotyk',

    'cam.title': 'Kamerka',
    'cam.notLinked': 'nie podłączona',
    'cam.emptyTitle': 'BRAK OBRAZU',
    'cam.emptyBody': 'Wpisz adres kamerki poniżej. Bez kamerki i tak można jeździć.',
    'cam.unreachableTitle': 'KAMERKA NIE ODPOWIADA',
    'cam.unreachableBody': 'Jazda i telemetria działają dalej. Sprawdź adres, port albo zasilanie kamerki.',
    'cam.placeholder': 'adres kamerki, np. 192.168.1.42:81/stream',
    'cam.link': 'Podłącz',
    'cam.unlink': 'Odłącz',
    'cam.hint': 'Opcjonalnie. Obraz idzie prosto z kamerki do przeglądarki.',
    'cam.pan': 'Obrót',
    'cam.tilt': 'Pochylenie',
    'cam.servoWip': 'serwa jeszcze nie podłączone',
    'cam.live': 'obraz jest',
    'cam.offline': 'nie odpowiada',
    'cam.linking': 'łączę…',

    'tele.title': 'Telemetria',
    'tele.live': 'na żywo',
    'tele.sim': 'symulacja',
    'tele.stale': 'cisza z łazika',
    'tele.ip': 'Adres',
    'tele.net': 'Sieć',
    'tele.signal': 'Zasięg',
    'tele.heap': 'Pamięć',
    'tele.clients': 'Podłączone panele',
    'tele.controller': 'Sterowanie',
    'tele.distance': 'Odległość',
    'tele.bump': 'Zderzaki',
    'tele.fw': 'Firmware',

    'log.title': 'Dziennik',
    'log.ready': 'panel gotowy',
    'log.linking': 'łączę z {host}',
    'log.linkOk': 'połączenie działa',
    'log.linkLost': 'połączenie zerwane',
    'log.notReachable': 'łazik nie odpowiada — tryb symulacji, sprawdź Ustawienia',
    'log.noAddress': 'brak adresu łazika — ustaw go w ⚙ Ustawienia',
    'log.claimed': 'panel przejął sterowanie',
    'log.fw': 'łazik ma firmware {fw}',
    'log.armed': 'napęd uzbrojony',
    'log.disarmed': 'napęd rozbrojony',
    'log.stopAck': 'STOP potwierdzony',
    'log.faultCleared': 'błąd skasowany',
    'log.fault': 'STOP: {reason}',
    'log.roverSays': 'łazik: {message}',
    'log.cameraLive': 'kamerka podłączona',
    'log.cameraFail': 'kamerka nie odpowiada',
    'log.cameraUnlinked': 'kamerka odłączona',
    'log.cameraBad': 'adres kamerki jest nieprawidłowy',
    'log.padConnected': 'pad podłączony: {name}',
    'log.padLost': 'pad odłączony',
    'log.badMessage': 'niezrozumiała wiadomość z łazika',
    'log.bound': '{action} = przycisk {button}',
    'log.boundAxis': 'oś skrętu {steer}, oś gazu {throttle}',
    'log.reset': 'mapowanie pada przywrócone',
    'log.simArmed': 'napęd uzbrojony (symulacja)',
    'log.simDisarmed': 'napęd rozbrojony (symulacja)',
    'log.simStop': 'STOP (symulacja)',
    'log.capture': 'naciśnij guzik na padzie…',

    'dock.touch': 'jazda dotykiem',
    'dock.arm': 'Uzbrój',
    'dock.disarm': 'Rozbrój',
    'dock.stop': 'STOP',

    'settings.title': 'Ustawienia',
    'settings.open': 'Ustawienia',
    'settings.rover': 'Łazik',
    'settings.pad': 'Pad',
    'settings.help': 'Pomoc',
    'rover.help': 'Panel otwierasz zwykle prosto z łazika, więc adres wykrywa się sam. Wpisz go tylko wtedy, gdy otwierasz plik z dysku.',
    'rover.addrLabel': 'Adres łazika',
    'rover.addrPlaceholder': '192.168.1.50 albo arturion-x1.local',
    'rover.useDetected': 'Wykryj automatycznie',
    'rover.connect': 'Połącz',
    'rover.detected': 'Panel otwarty z adresu {host} — to ten sam łazik.',
    'rover.notDetected': 'Panel otwarty z pliku, adres trzeba wpisać ręcznie.',
    'pad.device': 'Wybierz pada',
    'pad.note': 'GameSir T4n Lite i pady Xbox działają od razu. Podłącz pad i naciśnij dowolny przycisk.',
    'pad.steerAxis': 'Oś skrętu',
    'pad.throttleAxis': 'Oś gazu',
    'pad.invertSteer': 'Odwróć skręt',
    'pad.invertThrottle': 'Odwróć gaz',
    'pad.deadzone': 'Martwa strefa',
    'pad.bindArm': 'Uzbrój / rozbrój',
    'pad.bindStop': 'STOP',
    'pad.bindLights': 'Reflektory',
    'pad.bindClear': 'Skasuj błąd',
    'pad.bindHint': 'Kliknij przycisk po prawej, potem naciśnij guzik na padzie.',
    'pad.reset': 'Przywróć Xbox / GameSir',
    'pad.press': 'naciśnij…',
    'pad.button': 'przycisk {n}',
    'pad.axis': 'oś {n}',
    'pad.none': 'brak pada',
    'pad.pickFirst': 'pierwszy pad',
    'pad.live': 'Skręt {steer} · Gaz {throttle}',
    'pad.waiting': 'Podłącz pad i naciśnij dowolny guzik.',

    'help.link': 'ŁĄCZE pokazuje, czy panel gada z łazikiem, i pod jakim adresem.',
    'help.net': 'SIEĆ mówi, gdzie jest łazik: w Twoim Wi-Fi („WI-FI DOM") albo we własnym hotspocie.',
    'help.armed': 'NAPĘD „BEZPIECZNY" = silniki odłączone. Uzbrój, żeby ruszyć.',
    'help.watchdog': 'Jeśli panel przestanie wysyłać komendy na 0,3 s, łazik sam się zatrzyma.',
    'help.stop': 'STOP zawsze działa i trzeba potem uzbroić napęd od nowa.',
    'help.camera': 'Kamerka jest opcjonalna — bez niej jazda i telemetria działają normalnie.',

    'mission.sim': 'Tryb symulacji: możesz klikać i testować panel bez łazika.',
    'mission.noLink': 'Nie widzę łazika. Sprawdź Wi-Fi i adres w ⚙ Ustawienia.',
    'mission.offline': 'Łącze zerwane — próbuję połączyć ponownie.',
    'mission.fault': 'Zatrzymane: {reason}. Skasuj błąd i uzbrój jeszcze raz.',
    'mission.safe': 'Wszystko gotowe. Uzbrój napęd i ruszaj!',
    'mission.armed': 'Napęd uzbrojony — trzymaj gałkę, jedziemy!',
    'mission.moving': 'W ruchu! Uważaj na przeszkody.',

    'fault.command timeout': 'brak komend (timeout)',
    'fault.operator stop': 'STOP operatora',
    'fault.control link lost': 'utracono panel sterujący',
    'fault.control released': 'sterowanie oddane',
  },

  en: {
    'page.title': 'ARTURION-X1 · Mission Control',
    'brand.tagline': 'mission control · experimental rover',

    'pill.link': 'LINK',
    'pill.net': 'NETWORK',
    'pill.signal': 'SIGNAL',
    'pill.uptime': 'UPTIME',
    'pill.pad': 'PAD',
    'pill.armed': 'DRIVE',

    'value.link.online': 'ONLINE',
    'value.link.offline': 'OFFLINE',
    'value.link.linking': 'LINKING',
    'value.link.sim': 'SIMULATION',
    'value.net.router': 'HOME WI-FI',
    'value.net.hotspot': 'HOTSPOT',
    'value.armed.armed': 'ARMED',
    'value.armed.safe': 'SAFE',
    'value.none': 'none',
    'value.noSensor': 'no sensor',
    'value.contact': 'contact',
    'value.clear': 'clear',

    'drive.title': 'Drive',
    'drive.port': 'Left',
    'drive.starboard': 'Right',
    'drive.throttle': 'Throttle',
    'drive.steer': 'Steering',
    'drive.arm': 'Arm drive',
    'drive.disarm': 'Disarm drive',
    'drive.stop': 'STOP',
    'drive.lights': 'Headlights',
    'drive.tail': 'Tail',
    'drive.beacon': 'Beacon',
    'drive.clear': 'Clear fault',
    'drive.hint': 'WASD / arrows drive · Space stops · R arms · gamepad works too',
    'drive.input.idle': 'drive safe',
    'drive.input.none': 'waiting for input',
    'drive.input.pad': 'gamepad',
    'drive.input.keyboard': 'keyboard',
    'drive.input.touch': 'touch',

    'cam.title': 'Camera',
    'cam.notLinked': 'not linked',
    'cam.emptyTitle': 'NO VIDEO',
    'cam.emptyBody': 'Enter the camera address below. Everything works without it.',
    'cam.unreachableTitle': 'CAMERA UNREACHABLE',
    'cam.unreachableBody': 'Driving and telemetry keep working. Check the address, port or camera power.',
    'cam.placeholder': 'camera address, e.g. 192.168.1.42:81/stream',
    'cam.link': 'Link',
    'cam.unlink': 'Unlink',
    'cam.hint': 'Optional. The video goes straight from the camera to the browser.',
    'cam.pan': 'Pan',
    'cam.tilt': 'Tilt',
    'cam.servoWip': 'servos not wired yet',
    'cam.live': 'live',
    'cam.offline': 'offline',
    'cam.linking': 'linking…',

    'tele.title': 'Telemetry',
    'tele.live': 'live',
    'tele.sim': 'simulation',
    'tele.stale': 'rover silent',
    'tele.ip': 'Address',
    'tele.net': 'Network',
    'tele.signal': 'Signal',
    'tele.heap': 'Memory',
    'tele.clients': 'Panels connected',
    'tele.controller': 'Controller',
    'tele.distance': 'Distance',
    'tele.bump': 'Bumpers',
    'tele.fw': 'Firmware',

    'log.title': 'Log',
    'log.ready': 'panel ready',
    'log.linking': 'linking to {host}',
    'log.linkOk': 'link established',
    'log.linkLost': 'link lost',
    'log.notReachable': 'rover not reachable — simulation mode, check Settings',
    'log.noAddress': 'no rover address — set it in ⚙ Settings',
    'log.claimed': 'this panel took control',
    'log.fw': 'rover reports firmware {fw}',
    'log.armed': 'drive armed',
    'log.disarmed': 'drive disarmed',
    'log.stopAck': 'STOP confirmed',
    'log.faultCleared': 'fault cleared',
    'log.fault': 'STOP: {reason}',
    'log.roverSays': 'rover: {message}',
    'log.cameraLive': 'camera linked',
    'log.cameraFail': 'camera not reachable',
    'log.cameraUnlinked': 'camera unlinked',
    'log.cameraBad': 'camera address is not valid',
    'log.padConnected': 'gamepad connected: {name}',
    'log.padLost': 'gamepad disconnected',
    'log.badMessage': 'unreadable message from the rover',
    'log.bound': '{action} = button {button}',
    'log.boundAxis': 'steer axis {steer}, throttle axis {throttle}',
    'log.reset': 'gamepad mapping restored',
    'log.simArmed': 'drive armed (simulation)',
    'log.simDisarmed': 'drive disarmed (simulation)',
    'log.simStop': 'STOP (simulation)',
    'log.capture': 'press a button on the gamepad…',

    'dock.touch': 'touch drive',
    'dock.arm': 'Arm',
    'dock.disarm': 'Disarm',
    'dock.stop': 'STOP',

    'settings.title': 'Settings',
    'settings.open': 'Settings',
    'settings.rover': 'Rover',
    'settings.pad': 'Gamepad',
    'settings.help': 'Help',
    'rover.help': 'The panel is normally opened straight from the rover, so the address is detected automatically. Type one only when opening a file from disk.',
    'rover.addrLabel': 'Rover address',
    'rover.addrPlaceholder': '192.168.1.50 or arturion-x1.local',
    'rover.useDetected': 'Detect automatically',
    'rover.connect': 'Connect',
    'rover.detected': 'Panel opened from {host} — that is this rover.',
    'rover.notDetected': 'Panel opened from a file, so the address must be typed in.',
    'pad.device': 'Choose gamepad',
    'pad.note': 'GameSir T4n Lite and Xbox pads work out of the box. Connect the pad and press any button.',
    'pad.steerAxis': 'Steering axis',
    'pad.throttleAxis': 'Throttle axis',
    'pad.invertSteer': 'Invert steering',
    'pad.invertThrottle': 'Invert throttle',
    'pad.deadzone': 'Dead zone',
    'pad.bindArm': 'Arm / disarm',
    'pad.bindStop': 'STOP',
    'pad.bindLights': 'Headlights',
    'pad.bindClear': 'Clear fault',
    'pad.bindHint': 'Click a button on the right, then press a gamepad button.',
    'pad.reset': 'Restore Xbox / GameSir',
    'pad.press': 'press…',
    'pad.button': 'button {n}',
    'pad.axis': 'axis {n}',
    'pad.none': 'no gamepad',
    'pad.pickFirst': 'first gamepad',
    'pad.live': 'Steer {steer} · Throttle {throttle}',
    'pad.waiting': 'Connect a gamepad and press any button.',

    'help.link': 'LINK tells you whether the panel talks to the rover, and at which address.',
    'help.net': 'NETWORK tells you where the rover lives: on your Wi-Fi ("HOME WI-FI") or on its own hotspot.',
    'help.armed': 'DRIVE "SAFE" means the motors are disconnected. Arm it to move.',
    'help.watchdog': 'If commands stop arriving for 0.3 s the rover stops on its own.',
    'help.stop': 'STOP always works, and you must arm the drive again afterwards.',
    'help.camera': 'The camera is optional — driving and telemetry work without it.',

    'mission.sim': 'Simulation mode: click around and test the panel without a rover.',
    'mission.noLink': 'No rover in sight. Check Wi-Fi and the address in ⚙ Settings.',
    'mission.offline': 'Link lost — trying to reconnect.',
    'mission.fault': 'Stopped: {reason}. Clear the fault and arm again.',
    'mission.safe': 'All set. Arm the drive and roll!',
    'mission.armed': 'Drive armed — hold the stick, here we go!',
    'mission.moving': 'On the move! Watch out for obstacles.',

    'fault.command timeout': 'commands stopped (timeout)',
    'fault.operator stop': 'operator STOP',
    'fault.control link lost': 'controller panel lost',
    'fault.control released': 'control released',
  },
};

let currentLang = 'pl';

function detectLang() {
  const stored = localStorage.getItem('ui.lang');
  if (stored === 'pl' || stored === 'en') return stored;
  // The rover is a Polish family project: Polish is the default, English is
  // one click away, and a stored choice always wins.
  return 'pl';
}

function t(key, vars) {
  const table = I18N[currentLang] || I18N.pl;
  let text = table[key];
  if (text === undefined) text = I18N.pl[key];
  if (text === undefined) return key;
  if (vars) {
    for (const [name, value] of Object.entries(vars)) {
      text = text.split(`{${name}}`).join(String(value));
    }
  }
  return text;
}

function applyTranslations() {
  document.documentElement.lang = currentLang;
  document.title = t('page.title');
  for (const node of document.querySelectorAll('[data-i18n]')) {
    node.textContent = t(node.dataset.i18n);
  }
  for (const node of document.querySelectorAll('[data-i18n-ph]')) {
    node.placeholder = t(node.dataset.i18nPh);
  }
  for (const node of document.querySelectorAll('[data-i18n-title]')) {
    node.title = t(node.dataset.i18nTitle);
  }
  for (const node of document.querySelectorAll('.lang')) {
    node.classList.toggle('on', node.dataset.lang === currentLang);
  }
}
