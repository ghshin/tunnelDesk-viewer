// 호스트의 접속 화면에 넣는 스크립트. 앱과 탭으로 나눈 문자열을 주고받는다.
// 앱 -> 화면: key, down|up, code, modifiers, repeat / clipboard, id, ok|denied, text
// 화면 -> 앱: state, remote|local, platform / write, id, text / read, id
(() => {
  const app = window.chrome?.webview;
  if (!app || window.top !== window) return;

  let platform = '';
  let lastState = '';
  let nextRequest = 1;
  const pending = new Map();

  const isShown = (id) => {
    const element = document.getElementById(id);
    return Boolean(element) && !element.hidden;
  };

  // 접속 코드 입력칸이 보이면 글자를 내 PC에서 입력해야 하므로 키를 가로채지 않는다.
  function reportState() {
    const isRemote = isShown('viewer') && !(isShown('connection') && isShown('authForm'));
    const state = `state\t${isRemote ? 'remote' : 'local'}\t${platform}`;
    if (state === lastState) return;
    lastState = state;
    app.postMessage(state);
  }

  function dispatchKey(type, code, modifiers, repeat) {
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
    if (kind === 'key') {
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
      response.clone().json().then((status) => {
        platform = status?.platform === 'macos' ? 'mac' : 'windows';
        reportState();
      }, () => {});
    }
    return response;
  };

  document.addEventListener('DOMContentLoaded', () => {
    reportState();
    new MutationObserver(reportState).observe(document.documentElement, {
      subtree: true, attributes: true, attributeFilter: ['hidden'],
    });
  });
})();
