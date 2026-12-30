// 호스트의 접속 화면에 넣는 스크립트. 앱과 탭으로 나눈 문자열을 주고받는다.
// 앱 -> 화면: state? / mute, 0|1 / key, down|up, code, modifiers, repeat / clipboard, id, ok|denied, text
// 화면 -> 앱: state, remote|local, platform / write, id, text / read, id / displays, (주소용 번호, 이름)... / host, 이름
(() => {
  // Windows의 WebView2와 macOS의 WKWebView는 메시지를 주고받는 방법만 다르다.
  const webkit = window.webkit?.messageHandlers?.viewer;
  const app = window.chrome?.webview ?? (webkit && {
    postMessage: (text) => webkit.postMessage(text),
    addEventListener: (_name, listener) => {
      window.__viewerReceive = (data) => listener({ data });
    },
  });
  if (!app || window.top !== window) return;

  // 접속 화면은 전체 화면에서 키를 잠근다(HTTPS에서만). 키는 앱이 직접 가로채므로, 앱의 단축키까지 막히지 않게 한다.
  if (navigator.keyboard) navigator.keyboard.lock = async () => {};

  let platform = '';
  let lastState = '';
  const reported = new Map(); // 바뀌었을 때만 알리는 것
  let heldModifiers = 0;
  let isMuted = false;
  let nextRequest = 1;
  const pending = new Map();

  const isShown = (id) => {
    const element = document.getElementById(id);
    return Boolean(element) && !element.hidden;
  };

  // 연결 안내나 접속 코드 입력칸이 보이면 받을 원격 화면이 없으므로 키를 가로채지 않는다.
  function reportState() {
    const isRemote = isShown('viewer') && !isShown('connection');
    const state = `state\t${isRemote ? 'remote' : 'local'}\t${platform}`;
    if (state === lastState) return;
    lastState = state;
    app.postMessage(state);
  }

  const oneLine = (text) => String(text).replace(/[\t\r\n]/g, ' ');

  function report(kind, ...fields) {
    const message = [kind, ...fields].join('\t');
    if (reported.get(kind) === message) return;
    reported.set(kind, message);
    app.postMessage(message);
  }

  function displayLabel({ id, name, width, height, pixelWidth, pixelHeight }) {
    const shortName = oneLine(name || id).replace(/^\\\\\.\\/, '');
    return `${shortName} (${pixelWidth || width}×${pixelHeight || height})`;
  }

  function setDisplays(list) {
    if (!Array.isArray(list)) return;
    report('displays', ...list.flatMap((display) => [encodeURIComponent(display.id), displayLabel(display)]));
  }

  function setStatus(status) {
    if (!status?.platform) return;
    platform = status.platform === 'macos' ? 'mac' : 'windows';
    reportState();
    if (status.name) report('host', oneLine(status.name));
    setDisplays(status.displays);
  }

  // WKWebView에는 창의 소리를 끄는 기능이 없다. 접속 화면은 muted만 쓰므로 volume을 바꾸면 그 설정과 부딪히지 않는다.
  function applyMute() {
    const screen = document.getElementById('screen');
    if (screen) screen.volume = isMuted ? 0 : 1;
  }

  function dispatchKey(type, code, modifiers, repeat) {
    heldModifiers = modifiers;
    const stage = document.getElementById('stage');
    if (stage && !stage.contains(document.activeElement)) stage.focus({ preventScroll: true });
    const target = stage?.contains(document.activeElement) ? document.activeElement : (stage ?? document.body);
    target?.dispatchEvent(new KeyboardEvent(`key${type}`, {
      code,
      key: code,
      repeat,
      shiftKey: Boolean(modifiers & 1),
      ctrlKey: Boolean(modifiers & 2),
      altKey: Boolean(modifiers & 4),
      metaKey: Boolean(modifiers & 8),
      bubbles: true,
      cancelable: true,
      composed: true,
    }));
  }

  function request(kind, text) {
    const id = String(nextRequest++);
    app.postMessage(text === undefined ? `${kind}\t${id}` : `${kind}\t${id}\t${text}`);
    return new Promise((resolve, reject) => pending.set(id, { resolve, reject }));
  }

  app.addEventListener('message', ({ data }) => {
    if (typeof data !== 'string') return;
    const [kind, first, second, ...rest] = data.split('\t');
    if (kind === 'state?') {
      lastState = '';
      reportState();
      for (const message of reported.values()) app.postMessage(message);
    } else if (kind === 'mute') {
      isMuted = first === '1';
      applyMute();
    } else if (kind === 'key') {
      dispatchKey(first, second, Number(rest[0]), rest[1] === '1');
    } else if (kind === 'clipboard') {
      const waiting = pending.get(first);
      pending.delete(first);
      if (second === 'ok') waiting?.resolve(rest.join('\t'));
      else waiting?.reject(new DOMException('Clipboard is not available', 'NotAllowedError'));
    }
  });

  // HTTP에서는 브라우저가 navigator.clipboard를 주지 않는다. 읽기는 붙여넣을 때만 앱이 허락한다.
  Object.defineProperty(navigator, 'clipboard', {
    configurable: true,
    value: {
      writeText: (text) => request('write', String(text)).then(() => undefined),
      readText: () => request('read'),
    },
  });

  // 화면이 이미 요청하는 상태에서 호스트의 종류를 알아내 요청을 늘리지 않는다.
  const originalFetch = window.fetch;
  window.fetch = async (...args) => {
    const response = await originalFetch.apply(window, args);
    const url = new URL(args[0]?.url ?? args[0], location.href);
    if (response.ok && url.pathname === '/api/status') {
      response.clone().json().then(setStatus, () => {});
    }
    return response;
  };

  // 로그인된 상태로 열면 호스트가 상태를 HTML에 넣어 주므로 위의 요청이 일어나지 않는다.
  let initialStatus;
  Object.defineProperty(window, '__trInitialStatus', {
    configurable: true,
    get: () => initialStatus,
    set: (status) => {
      initialStatus = status;
      setStatus(status);
    },
  });

  // 가로챈 키는 Windows의 키 상태에 남지 않아 마우스 이벤트가 Shift나 Win이 눌린 줄 모른다.
  for (const type of ['mousedown', 'mousemove', 'mouseup', 'click', 'dblclick', 'wheel', 'pointerdown', 'pointermove', 'pointerup']) {
    window.addEventListener(type, (event) => {
      for (const [bit, name] of [[1, 'shiftKey'], [2, 'ctrlKey'], [4, 'altKey'], [8, 'metaKey']]) {
        if (heldModifiers & bit) Object.defineProperty(event, name, { value: true });
      }
    }, { capture: true, passive: true });
  }
  window.addEventListener('blur', () => { heldModifiers = 0; });

  document.addEventListener('DOMContentLoaded', () => {
    if (isMuted) applyMute(); // 영상 칸이 생기기 전에 받은 명령
    reportState();
    new MutationObserver(reportState).observe(document.documentElement, {
      subtree: true, attributes: true, attributeFilter: ['hidden'],
    });
  });
})();
