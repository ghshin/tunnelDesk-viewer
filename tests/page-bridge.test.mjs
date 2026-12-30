import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/core/page-bridge.js', import.meta.url), 'utf8');
const settle = () => new Promise((resolve) => setImmediate(resolve));

function openPage({ platform = 'macos', initialStatus, webkit = false, beforeLoad } = {}) {
  const sent = [];
  const keys = [];
  const listeners = {};
  const elements = {};
  const addElement = (id, hidden) => {
    elements[id] = {
      id, hidden,
      contains: (other) => other === elements[id],
      focus() { document.activeElement = this; },
      dispatchEvent: (event) => keys.push(event),
    };
  };
  addElement('viewer', false);
  addElement('connection', false);
  addElement('authForm', false);
  addElement('stage', false);
  elements.screen = { id: 'screen', volume: 1, muted: false };
  let mutate;
  const document = {
    activeElement: null, documentElement: {}, body: {},
    getElementById: (id) => elements[id] ?? null,
    addEventListener: (name, handler) => { listeners[name] = handler; },
  };
  const window = {
    chrome: { webview: {
      postMessage: (text) => sent.push(text),
      addEventListener: (name, handler) => { listeners[name] = handler; },
    } },
    fetch: async () => Response.json({ platform }),
    addEventListener: (name, handler) => { listeners[`window:${name}`] = handler; },
  };
  if (webkit) {
    delete window.chrome;
    window.webkit = { messageHandlers: { viewer: { postMessage: (text) => sent.push(text) } } };
  }
  window.top = window;
  const navigator = { keyboard: { lock: async () => { throw new Error('브라우저가 키를 잠갔다'); } } };
  vm.runInNewContext(source, {
    window, document, navigator, URL, DOMException,
    location: { href: 'http://10.0.0.2:7445/' },
    KeyboardEvent: class { constructor(type, init) { Object.assign(this, { type }, init); } },
    MutationObserver: class { constructor(callback) { mutate = callback; } observe() {} },
  });
  if (initialStatus) window.__trInitialStatus = initialStatus;
  beforeLoad?.({ window, elements });
  listeners.DOMContentLoaded();
  return { sent, keys, elements, window, navigator, document, mutate: () => mutate(), receive: (data) => listeners.message({ data }), fire: (name, event) => listeners[`window:${name}`](event) };
}

test('연결 안내나 접속 코드 입력칸이 보이는 동안에는 키를 가로채지 않는다', () => {
  const page = openPage();
  assert.deepEqual(page.sent, ['state\tlocal\t']);
  page.elements.authForm.hidden = true;
  page.mutate();
  assert.equal(page.sent.length, 1);
  page.elements.connection.hidden = true;
  page.mutate();
  page.mutate();
  assert.deepEqual(page.sent, ['state\tlocal\t', 'state\tremote\t']);
});

test('화면이 요청하는 상태에서 호스트의 종류를 알아낸다', async () => {
  const page = openPage();
  const response = await page.window.fetch('/api/status');
  assert.equal((await response.json()).platform, 'macos');
  await settle();
  assert.equal(page.sent.at(-1), 'state\tlocal\tmac');
});

test('로그인된 상태로 열려 상태가 HTML에 들어 있어도 호스트의 종류를 알아낸다', () => {
  const page = openPage({ initialStatus: { platform: 'macos' } });
  assert.equal(page.sent.at(-1), 'state\tlocal\tmac');
  assert.equal(page.window.__trInitialStatus.platform, 'macos');
  page.window.__trInitialStatus = null;
  assert.equal(page.window.__trInitialStatus, null);
});

test('앱이 물으면 바뀐 것이 없어도 상태를 다시 알린다', () => {
  const page = openPage();
  page.receive('state?');
  assert.deepEqual(page.sent, ['state\tlocal\t', 'state\tlocal\t']);
});

test('키를 누른 채 클릭하면 마우스 이벤트에도 수정자가 있다', () => {
  const page = openPage();
  const click = () => { const event = { shiftKey: false, metaKey: false }; page.fire('mousedown', event); return event; };
  page.receive('key\tdown\tMetaLeft\t8\t0');
  assert.deepEqual([click().metaKey, click().shiftKey], [true, false]);
  page.fire('blur');
  assert.equal(click().metaKey, false);
});

test('받은 키를 원격 화면에 전달한다', () => {
  const page = openPage();
  page.receive('key\tdown\tTab\t4\t0');
  page.receive('key\tup\tAltLeft\t0\t0');
  const [down, up] = page.keys;
  assert.equal(page.document.activeElement, page.elements.stage);
  assert.deepEqual([down.type, down.code, down.altKey, down.ctrlKey, down.repeat], ['keydown', 'Tab', true, false, false]);
  assert.deepEqual([up.type, up.code, up.altKey], ['keyup', 'AltLeft', false]);
});

test('클립보드는 앱을 거치고, 탭과 줄바꿈이 있는 글자도 그대로 전한다', async () => {
  const page = openPage();
  const text = 'a\tb\n한글';
  const written = page.navigator.clipboard.writeText(text);
  assert.equal(page.sent.at(-1), `write\t1\t${text}`);
  page.receive('clipboard\t1\tok\t');
  assert.equal(await written, undefined);

  const read = page.navigator.clipboard.readText();
  assert.equal(page.sent.at(-1), 'read\t2');
  page.receive(`clipboard\t2\tok\t${text}`);
  assert.equal(await read, text);
});

test('macOS에서는 WebKit의 방식으로 같은 메시지를 주고받는다', () => {
  const page = openPage({ webkit: true });
  assert.deepEqual(page.sent, ['state\tlocal\t']);
  page.window.__viewerReceive('key\tdown\tMetaLeft\t8\t0');
  assert.equal(page.keys[0].code, 'MetaLeft');
});

test('앱이 거절하면 읽지 못한다', async () => {
  const page = openPage();
  const read = page.navigator.clipboard.readText();
  page.receive('clipboard\t1\tdenied\t');
  await assert.rejects(read, { name: 'NotAllowedError' });
});

const displays = [
  { id: '\\\\.\\DISPLAY1', name: '\\\\.\\DISPLAY1', width: 1536, height: 864, pixelWidth: 1920, pixelHeight: 1080 },
  { id: '7', name: 'Studio\tDisplay', width: 2560, height: 1440 },
];
const displaysMessage = 'displays\t%5C%5C.%5CDISPLAY1\tDISPLAY1 (1920×1080)\t7\tStudio Display (2560×1440)';

test('호스트의 화면 목록을 앱에 알리고, 바뀌지 않으면 다시 알리지 않는다', () => {
  const page = openPage({ initialStatus: { platform: 'windows', displays } });
  const messages = () => page.sent.filter((text) => text.startsWith('displays'));
  assert.deepEqual(messages(), [displaysMessage]);
  page.window.__trInitialStatus = { platform: 'windows', displays };
  assert.equal(messages().length, 1);
  page.window.__trInitialStatus = { platform: 'windows', displays: [] };
  assert.equal(messages().at(-1), 'displays');
});

test('앱이 물으면 화면 목록도 다시 알린다', () => {
  const page = openPage({ initialStatus: { platform: 'windows', displays } });
  page.receive('state?');
  assert.equal(page.sent.filter((text) => text === displaysMessage).length, 2);
});

test('호스트의 이름을 앱에 한 번 알리고, 앱이 물으면 다시 알린다', () => {
  const page = openPage({ initialStatus: { platform: 'windows', name: 'Office\tPC' } });
  const messages = () => page.sent.filter((text) => text.startsWith('host\t'));
  assert.deepEqual(messages(), ['host\tOffice PC']);
  page.window.__trInitialStatus = { platform: 'windows', name: 'Office\tPC' };
  assert.equal(messages().length, 1);
  page.receive('state?');
  assert.equal(messages().length, 2);
});

test('이 창의 소리만 끄고 접속 화면의 소리 설정은 바꾸지 않는다', () => {
  const page = openPage({ webkit: true });
  page.window.__viewerReceive('mute\t1');
  assert.deepEqual([page.elements.screen.volume, page.elements.screen.muted], [0, false]);
  page.window.__viewerReceive('mute\t0');
  assert.deepEqual([page.elements.screen.volume, page.elements.screen.muted], [1, false]);
});

test('영상 칸이 생기기 전에 받은 소리 끄기도 지킨다', () => {
  const page = openPage({ webkit: true, beforeLoad: ({ window, elements }) => {
    const { screen } = elements;
    delete elements.screen;
    window.__viewerReceive('mute\t1');
    elements.screen = screen;
  } });
  assert.equal(page.elements.screen.volume, 0);
});

test('전체 화면에서도 브라우저가 키를 잠그지 않아 앱의 단축키가 동작한다', async () => {
  await openPage().navigator.keyboard.lock();
});
