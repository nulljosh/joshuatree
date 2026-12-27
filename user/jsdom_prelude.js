// jsdom_prelude.js (26.2.0): the DOM a page's scripts see, over user/jsdom.c's __dom calls (node numbers in and out).
// Built into user/jsdom_prelude.h by tools/gen/js2c.py. What is here is what the sites Joshua reads ask for first:
// finding, making and moving elements, their text, attributes, classes and inline style, document.write, events
// (listeners and dispatch, with bubbling), timers (a clock that jumps to the next one), and a little of window.
(function (G) {
  "use strict";
  const D0 = __dom, D = Object.create(D0), wrap = new Map();   // 26.14.0: D is __dom with its changes watched for custom elements (below)
  const shadowOf = new Map(), hostOf = new Map();   // 26.15.0: host -> { r: its shadow root's node, mode }, and root -> host
  const inDoc = h => { for (;;) { if (h === 0) return true; const p = D0.parent(h); if (p >= 0) { h = p; continue; } if (!hostOf.has(h)) return false; h = hostOf.get(h); } };   // connected, through shadow roots
  function incl(h, l) {   // the elements of h's subtree in shadow-including tree order (an element, its shadow tree, its children); a loop, not recursion, for trees thousands deep
    const st = [h];
    while (st.length) {
      const x = st.pop(), n = st.length;
      for (let c = D0.first(x); c >= 0; c = D0.next(c)) st.push(c);
      st.splice(n, st.length - n, ...st.slice(n).reverse());
      if (D0.type(x) === 1) { l.push(x); const sh = shadowOf.get(x); if (sh) st.push(sh.r); }
    }
    return l;
  }
  const VOID = new Set(["area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"]);
  function node(h) {
    if (h < 0) return null;
    let o = wrap.get(h);
    if (o) return o;
    const t = D.type(h);
    o = Object.create(h === 0 ? Document.prototype : t === 2 ? Text.prototype : t === 8 ? Comment.prototype : t === 11 ? (hostOf.has(h) ? ShadowRoot.prototype : DocumentFragment.prototype) : D.tag(h) === "canvas" ? HTMLCanvasElement.prototype : KINDS[D.tag(h)] || HTMLElement.prototype);
    Object.defineProperty(o, "_h", { value: h });
    wrap.set(h, o);
    return o;
  }
  const H = n => { if (!n || n._h === undefined) throw new TypeError("not a Node"); return n._h; };
  const camel = s => s.replace(/-([a-z])/g, (_, c) => c.toUpperCase());
  const kebab = s => s.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
  const esc = s => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  function asNodes(args) {   // append, prepend, before, after: strings become text nodes
    if (args.length === 1) return typeof args[0] === "object" && args[0] ? H(args[0]) : D.textnode(String(args[0]));   // one is moved only if the move is allowed
    const f = D.fragment();
    for (const a of args) D.insert(f, typeof a === "object" && a ? H(a) : D.textnode(String(a)), -1);
    return f;
  }

  // ---- events ----
  class Event {
    constructor(type, init) { init = init || {}; this.type = String(type); this.bubbles = !!init.bubbles; this.cancelable = !!init.cancelable;
      this.defaultPrevented = false; this.target = null; this.currentTarget = null; this._stop = false; this.timeStamp = clock; this.detail = init.detail; this.composed = !!init.composed; this._path = []; this.eventPhase = 0; }
    get srcElement() { return this.target; }
    composedPath() { return this._path.slice(); }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    stopPropagation() { this._stop = true; }
    stopImmediatePropagation() { this._stop = this._now = true; }
    // 30.60.1: the old way to make one, document.createEvent then init, which polyfills still try first
    initEvent(type, bubbles, cancelable) { this.type = String(type); this.bubbles = !!bubbles; this.cancelable = !!cancelable; this.defaultPrevented = this._stop = this._now = false; }
  }
  for (const C of [Event, Event.prototype]) Object.assign(C, { NONE: 0, CAPTURING_PHASE: 1, AT_TARGET: 2, BUBBLING_PHASE: 3 });
  class ErrorEvent extends Event { constructor(t, i) { super(t, i); take(this, i, { message: "", filename: "", lineno: 0, colno: 0, error: undefined }); } }
  class CustomEvent extends Event {
    constructor(t, i) { super(t, i); this.detail = i && i.detail !== undefined ? i.detail : null; }
    initCustomEvent(type, bubbles, cancelable, detail) { this.initEvent(type, bubbles, cancelable); this.detail = detail === undefined ? null : detail; }
  }
  class MessageEvent extends Event { constructor(t, i) { super(t, i); take(this, i, { data: null, origin: "", lastEventId: "", source: null, ports: [] }); } }
  class UIEvent extends Event { constructor(t, i) { super(t, i); this.view = G; this.ctrlKey = !!(i && i.ctrlKey); this.shiftKey = !!(i && i.shiftKey); this.altKey = !!(i && i.altKey); this.metaKey = !!(i && i.metaKey); } getModifierState() { return false; } }
  const take = (e, i, o) => { for (const k in o) e[k] = i && i[k] !== undefined ? i[k] : o[k]; };
  class MouseEvent extends UIEvent {
    constructor(t, i) { super(t, i); take(this, i, { clientX: 0, clientY: 0, movementX: 0, movementY: 0, button: 0, buttons: 0, relatedTarget: null }); this.detail = i && i.detail || 0; }
    get x() { return this.clientX; } get y() { return this.clientY; } get screenX() { return this.clientX; } get screenY() { return this.clientY; }
    get pageX() { return this.clientX + G.scrollX; } get pageY() { return this.clientY + G.scrollY; } get which() { return this.button + 1; }
    get offsetX() { const r = this.target && this.target.getBoundingClientRect ? this.target.getBoundingClientRect() : { left: 0 }; return this.clientX - r.left; }
    get offsetY() { const r = this.target && this.target.getBoundingClientRect ? this.target.getBoundingClientRect() : { top: 0 }; return this.clientY - r.top; }
  }
  class PointerEvent extends MouseEvent { constructor(t, i) { super(t, i); take(this, i, { pointerId: 0, pointerType: "", isPrimary: false, pressure: 0, width: 1, height: 1, tiltX: 0, tiltY: 0 }); } getCoalescedEvents() { return [this]; } }
  class WheelEvent extends MouseEvent { constructor(t, i) { super(t, i); take(this, i, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 }); } }
  class KeyboardEvent extends UIEvent { constructor(t, i) { super(t, i); take(this, i, { key: "", code: "", location: 0, repeat: false }); } get keyCode() { return KEYCODE[this.key] || (this.key.length === 1 ? this.key.toUpperCase().charCodeAt(0) : 0); } get which() { return this.keyCode; } }
  const KEYCODE = { Enter: 13, Escape: 27, Shift: 16, Control: 17, Alt: 18, Tab: 9, Backspace: 8, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40 };
  class InputEvent extends UIEvent { constructor(t, i) { super(t, i); take(this, i, { data: null, inputType: "", isComposing: false }); } }
  class FocusEvent extends UIEvent { constructor(t, i) { super(t, i); take(this, i, { relatedTarget: null }); } }
  class SubmitEvent extends Event { constructor(t, i) { super(t, i); this.submitter = i && i.submitter || null; } }
  const listeners = new WeakMap();
  class EventTarget {
    addEventListener(type, fn, opt) {
      if (!fn) return;
      if (CLICKISH.has(type)) clickish = true; if (type === "wheel" || type === "mousewheel") wheelish = true;
      let m = listeners.get(this); if (!m) listeners.set(this, m = {});
      const l = m[type] || (m[type] = []);
      const cap = opt === true || !!(opt && opt.capture);
      if (!l.some(x => x.fn === fn && x.cap === cap)) l.push({ fn, cap, once: !!(opt && opt.once) });
    }
    removeEventListener(type, fn, opt) { const m = listeners.get(this), cap = opt === true || !!(opt && opt.capture); if (m && m[type]) m[type] = m[type].filter(x => x.fn !== fn || x.cap !== cap); }
    dispatchEvent(e) {
      e.target = this;
      const path = [this], tgt = [this];   // 26.15.0: a shadow root's host is next when the event is composed, and listeners past it see the host as the target
      if (this._h !== undefined) {
        let at = this;
        for (let h = this._h; ;) {
          const p = D.parent(h);
          if (p >= 0) { h = p; path.push(node(p)); tgt.push(at); continue; }
          if (!hostOf.has(h) || !e.composed) break;
          h = hostOf.get(h); at = node(h); path.push(at); tgt.push(at);
        }
        if (path[path.length - 1] === document) { path.push(G); tgt.push(at); }
      }
      e._path = path;
      // 30.60.1: down first, from the window, to those that asked to capture, then at the target and back up to the rest. A shadow
      // tree's host is a target of its own (tgt changes there), so it hears one that does not bubble
      const hop = (i, cap) => {
        const t = path[i], at = !i || tgt[i] !== tgt[i - 1]; if (!cap && !at && !e.bubbles) return false;
        e.target = tgt[i]; e.currentTarget = t; e.eventPhase = at ? 2 : cap ? 1 : 3;
        const m = listeners.get(t), on = cap ? null : t["on" + e.type];
        if (typeof on === "function") try { if (on.call(t, e) === false) e.preventDefault(); } catch (x) { report(x); }
        for (const l of (m && m[e.type] || []).slice()) {
          if (l.cap !== cap) continue;
          if (l.once) t.removeEventListener(e.type, l.fn, cap);
          try { typeof l.fn === "function" ? l.fn.call(t, e) : l.fn.handleEvent(e); } catch (x) { report(x); }
          if (e._now) break;
        }
        return e._stop;
      };
      let ended = e._stop;
      for (let i = path.length; i-- && !ended;) ended = hop(i, true);
      for (let i = 0; i < path.length && !ended; i++) ended = hop(i, false);
      e.eventPhase = 0; e.currentTarget = null; e._stop = e._now = false;
      return !e.defaultPrevented;
    }
  }
  // 30.60.1: MessageChannel. A message is copied as it is sent and heard later, as a task of its own; a port keeps what comes until it is
  // started, which setting onmessage does and addEventListener does not
  let making = false;
  class MessagePort extends EventTarget {
    constructor() { if (!making) throw new TypeError("Illegal constructor"); super(); Object.defineProperty(this, "_p", { value: { to: null, on: null, open: false, wait: [] } }); }
    postMessage(v, opt) { const to = this._p.to, list = handed(opt); if (list.includes(this)) throw new DOMException("a port cannot be sent through itself", "DataCloneError"); const data = clone(v, list); if (to) { to._p.wait.push([data, list.filter(x => x instanceof MessagePort)]); if (to._p.open) hear(to); } }
    start() { if (this._p.open) return; this._p.open = true; for (const m of this._p.wait) hear(this); }
    close() { const to = this._p.to; this._p.to = null; if (to) to._p.to = null; this._p.wait = []; this._p.shut = true; }
    get onmessage() { return this._p.on; } set onmessage(f) { this._p.on = typeof f === "function" ? f : null; this.start(); }
  }
  const hear = p => addTimer(() => { const m = p._p.wait.shift(); if (m && !p._p.shut) p.dispatchEvent(new MessageEvent("message", { data: m[0], ports: m[1] })); }, 0, [], false);
  const handed = o => Array.isArray(o) ? o : o && o.transfer ? [...o.transfer] : [];
  class MessageChannel { constructor() { making = true; try { this.port1 = new MessagePort(); this.port2 = new MessagePort(); } finally { making = false; } this.port1._p.to = this.port2; this.port2._p.to = this.port1; } }
  const CLICKISH = new Set(["click", "mousedown", "mouseup", "pointerdown", "pointerup",
    "input", "change", "submit", "keydown", "keyup", "keypress"]);   // 26.7.0: a script watching fields hears typing too
  let clickish = false;   // 26.4.0: some script listens for clicks, so Blackcomb sends them here
  function report(x) { D.log("uncaught " + (x && x.stack ? x + "\n" + x.stack : x)); }

  // ---- nodes ----
  class Node extends EventTarget {
    get nodeType() { const t = D.type(this._h); return this._h === 0 ? 9 : t === 2 ? 3 : t; }
    get nodeName() { const t = this.nodeType; return t === 1 ? D.tag(this._h).toUpperCase() : t === 3 ? "#text" : t === 8 ? "#comment" : t === 9 ? "#document" : "#document-fragment"; }
    get parentNode() { return node(D.parent(this._h)); }
    get parentElement() { const p = this.parentNode; return p && p.nodeType === 1 ? p : null; }
    get firstChild() { return node(D.first(this._h)); }
    get lastChild() { return node(D.last(this._h)); }
    get nextSibling() { return node(D.next(this._h)); }
    get previousSibling() { return node(D.prev(this._h)); }
    get childNodes() { const a = []; for (let c = D.first(this._h); c >= 0; c = D.next(c)) a.push(node(c)); return a; }
    get isConnected() { return inDoc(this._h); }
    getRootNode(o) { let h = this._h; for (;;) { const p = D0.parent(h); if (p >= 0) { h = p; continue; } if (o && o.composed && hostOf.has(h)) { h = hostOf.get(h); continue; } return node(h); } }
    get assignedSlot() { const p = D0.parent(this._h), sh = p >= 0 && shadowOf.get(p); if (!sh) return null; const t = D0.type(this._h), n = t === 1 ? D0.attr(this._h, "slot") || "" : "";
      const sl = slotFor(sh.r, n); return sl >= 0 && sh.mode === "open" ? node(sl) : null; }
    get ownerDocument() { return this._h === 0 ? null : document; }
    get textContent() { return this._h === 0 ? null : D.text(this._h); }
    set textContent(s) { D.settext(this._h, s == null ? "" : String(s)); }
    get nodeValue() { const t = this.nodeType; return t === 3 || t === 8 ? D.text(this._h) : null; }
    set nodeValue(s) { const t = this.nodeType; if (t === 3 || t === 8) D.settext(this._h, s == null ? "" : String(s)); }
    hasChildNodes() { return D.first(this._h) >= 0; }
    contains(n) { if (!n) return false; for (let h = H(n); h >= 0; h = D.parent(h)) if (h === this._h) return true; return false; }
    appendChild(c) { D.insert(this._h, H(c), -1); return c; }
    insertBefore(c, ref) { D.insert(this._h, H(c), ref ? H(ref) : -1); return c; }
    removeChild(c) { if (D.parent(H(c)) !== this._h) throw new TypeError("NotFoundError: not a child"); D.remove(c._h); return c; }
    replaceChild(n, old) { this.insertBefore(n, old); return this.removeChild(old); }
    cloneNode(deep) { return node(D.clone(this._h, !!deep)); }
    isSameNode(n) { return n === this; }
    compareDocumentPosition(n) { return this === n ? 0 : this.contains(n) ? 20 : n.contains(this) ? 10 : 4; }
  }
  // ---- <canvas> (26.25.0) ----
  const GL0 = G.__gl, gls = []; let gljs = null, frames = 0, glAt = 0, wheelish = false;
  // 26.23.0: a page with a picture stays up (G.__stay, set by a host that can keep it): its clock is real from __golive on
  let live = false, rafs = [], liveBase = 0, liveMs = 0; const rects = new Map();
  const now = () => live ? liveBase + D0.ms() - liveMs : clock;
  const gl = () => gljs || (gljs = GL0.js(m => D.log(m)));
  const ctxOf = new WeakMap();
  function canvasSize(el, k, v) {   // width and height, as numbers and as attributes; setting one clears the picture
    if (v === undefined) { const a = parseInt(D.attr(el._h, k), 10); return a >= 0 ? a : k === "width" ? 300 : 150; }
    D.setattr(el._h, k, String(Math.max(0, v | 0))); const c = ctxOf.get(el); if (c) c._size(canvasSize(el, "width"), canvasSize(el, "height"));
  }
  function getContext(el, type, o) {
    type = String(type); if (type !== "webgl" && type !== "experimental-webgl") return null;
    let c = ctxOf.get(el); if (!c) { c = new (gl().WebGLRenderingContext)(el, canvasSize(el, "width"), canvasSize(el, "height"), o); ctxOf.set(el, c); if (!gls.length) glAt = clock; gls.push(c); D0.setattr(el._h, "data-jt-canvas", String(c._c)); }
    return c;
  }
  class CharacterData extends Node {
    get data() { return D.text(this._h); }
    set data(s) { D.settext(this._h, String(s)); }
    get length() { return this.data.length; }
    remove() { D.remove(this._h); }
    get nextElementSibling() { for (let c = D.next(this._h); c >= 0; c = D.next(c)) if (D.type(c) === 1) return node(c); return null; }
    get previousElementSibling() { for (let c = D.prev(this._h); c >= 0; c = D.prev(c)) if (D.type(c) === 1) return node(c); return null; }
    before(...a) { const p = D.parent(this._h); if (p >= 0) D.insert(p, asNodes(a), this._h); }
    after(...a) { const p = D.parent(this._h); if (p >= 0) D.insert(p, asNodes(a), D.next(this._h)); }
    replaceWith(...a) { this.before(...a); this.remove(); }
    appendData(s) { this.data += s; } substringData(i, n) { return this.data.substr(i, n); }
  }
  class Text extends CharacterData { get wholeText() { return this.data; }
    splitText(i) { const s = this.data, t = node(D.textnode(s.slice(i))); this.data = s.slice(0, i); const p = D.parent(this._h); if (p >= 0) D.insert(p, t._h, D.next(this._h)); return t; } }
  class Comment extends CharacterData {}
  class CDATASection extends Text {} class ProcessingInstruction extends CharacterData {}   // 30.60.1: an HTML page has neither, but polyfills patch both
  class ParentNode extends Node {
    get children() { const a = []; for (let c = D.first(this._h); c >= 0; c = D.next(c)) if (D.type(c) === 1) a.push(node(c)); return a; }
    get childElementCount() { return this.children.length; }
    get firstElementChild() { for (let c = D.first(this._h); c >= 0; c = D.next(c)) if (D.type(c) === 1) return node(c); return null; }
    get lastElementChild() { for (let c = D.last(this._h); c >= 0; c = D.prev(c)) if (D.type(c) === 1) return node(c); return null; }
    append(...a) { D.insert(this._h, asNodes(a), -1); }
    prepend(...a) { D.insert(this._h, asNodes(a), D.first(this._h)); }
    replaceChildren(...a) { while (D.first(this._h) >= 0) D.remove(D.first(this._h)); this.append(...a); }
    querySelectorAll(sel) { const m = compile(sel), out = []; walk(this._h, h => { if (m(h)) out.push(node(h)); }); return out; }
    querySelector(sel) { const m = compile(sel); let hit = null; walk(this._h, h => { if (!hit && m(h)) hit = node(h); return !!hit; }); return hit; }
    getElementsByTagName(t) { t = String(t).toLowerCase(); const out = []; walk(this._h, h => { if (t === "*" || D.tag(h) === t) out.push(node(h)); }); return out; }
    getElementsByClassName(c) { const want = String(c).split(/\s+/).filter(Boolean), out = [];
      walk(this._h, h => { const have = (D.attr(h, "class") || "").split(/\s+/); if (want.every(w => have.includes(w))) out.push(node(h)); }); return out; }
  }
  function walk(h, f) {   // elements below h in document order; f returns true to stop
    for (let c = D.first(h); c >= 0; c = D.next(c)) if (D.type(c) === 1) { if (f(c) || walk(c, f)) return true; }
    return false;
  }
  class DocumentFragment extends ParentNode {
    getElementById(id) { return this.querySelector("#" + cssEscape(id)); }
  }

  // ---- elements ----
  class DOMTokenList {
    constructor(el, attr) { this._el = el; this._a = attr; }
    _get() { return (D.attr(this._el._h, this._a) || "").split(/\s+/).filter(Boolean); }
    _set(l) { D.setattr(this._el._h, this._a, l.join(" ")); }
    get length() { return this._get().length; }
    get value() { return D.attr(this._el._h, this._a) || ""; }
    item(i) { return this._get()[i] ?? null; }
    contains(c) { return this._get().includes(c); }
    add(...c) { const l = this._get(); for (const x of c) if (!l.includes(x)) l.push(x); this._set(l); }
    remove(...c) { this._set(this._get().filter(x => !c.includes(x))); }
    toggle(c, force) { const has = this.contains(c), want = force === undefined ? !has : !!force; if (want !== has) want ? this.add(c) : this.remove(c); return want; }
    replace(a, b) { const l = this._get(), i = l.indexOf(a); if (i < 0) return false; l[i] = b; this._set(l); return true; }
    forEach(f, t) { this._get().forEach(f, t); }
    [Symbol.iterator]() { return this._get()[Symbol.iterator](); }
    toString() { return this.value; }
  }
  function styleOf(el) {   // the inline style, read from and written back to the style attribute
    const read = () => { const m = new Map(); for (const d of (D.attr(el._h, "style") || "").split(";")) { const i = d.indexOf(":"); if (i > 0) m.set(d.slice(0, i).trim().toLowerCase(), d.slice(i + 1).trim()); } return m; };
    const write = m => { const s = [...m].filter(([, v]) => v !== "").map(([k, v]) => k + ": " + v).join("; "); s ? D.setattr(el._h, "style", s + ";") : D.rmattr(el._h, "style"); };
    const api = {
      getPropertyValue: k => read().get(String(k).toLowerCase()) || "",
      setProperty: (k, v) => { const m = read(); m.set(String(k).toLowerCase(), v == null ? "" : String(v)); write(m); },
      removeProperty: k => { const m = read(), v = m.get(k) || ""; m.delete(k); write(m); return v; },
    };
    return new Proxy(api, {
      get(t, k) {
        if (k in t) return t[k];
        if (k === "cssText") return D.attr(el._h, "style") || "";
        if (k === "length") return read().size;
        return typeof k === "string" ? read().get(kebab(k)) || "" : undefined;
      },
      set(t, k, v) { if (k === "cssText") { v ? D.setattr(el._h, "style", String(v)) : D.rmattr(el._h, "style"); return true; } t.setProperty(kebab(String(k)), v); return true; },
    });
  }
  const REFLECT = ["id", "title", "lang", "dir", "name", "type", "alt", "rel", "target", "placeholder", "action", "method", "for", "role", "width", "height", "colspan", "rowspan"];
  const BOOL = ["hidden", "disabled", "checked", "selected", "readonly", "required", "multiple", "autofocus", "open"];
  class Element extends ParentNode {
    get tagName() { return D.tag(this._h).toUpperCase(); }
    get localName() { return D.tag(this._h); }
    get className() { return D.attr(this._h, "class") || ""; }
    set className(v) { D.setattr(this._h, "class", String(v)); }
    get classList() { return new DOMTokenList(this, "class"); }
    get style() { return styleOf(this); }
    get dataset() { const el = this;
      return new Proxy({}, { get: (_, k) => typeof k === "string" ? D.attr(el._h, "data-" + kebab(k)) ?? undefined : undefined,
                             set: (_, k, v) => { D.setattr(el._h, "data-" + kebab(String(k)), String(v)); return true; },
                             deleteProperty: (_, k) => { D.rmattr(el._h, "data-" + kebab(String(k))); return true; } }); }
    get attributes() { return D.names(this._h).map(n => ({ name: n, value: D.attr(this._h, n) })); }
    getAttribute(n) { return D.attr(this._h, String(n)); }
    setAttribute(n, v) { D.setattr(this._h, String(n), String(v)); }
    removeAttribute(n) { D.rmattr(this._h, String(n)); }
    hasAttribute(n) { return D.attr(this._h, String(n)) !== null; }
    toggleAttribute(n, f) { const has = this.hasAttribute(n), want = f === undefined ? !has : !!f; want ? D.setattr(this._h, n, "") : D.rmattr(this._h, n); return want; }
    getAttributeNames() { return D.names(this._h); }
    get innerHTML() { return D.html(this._h, false); }
    set innerHTML(s) { const h = D.tag(this._h) === "template" ? D.content(this._h) : this._h; while (D.first(h) >= 0) D.remove(D.first(h)); D.parse(String(s), h, -1); }   // a template's markup goes into its content
    get outerHTML() { return D.html(this._h, true); }
    set outerHTML(s) { const p = D.parent(this._h); if (p < 0) return; D.parse(String(s), p, this._h); D.remove(this._h); }
    insertAdjacentHTML(where, s) {
      const w = String(where).toLowerCase(), p = D.parent(this._h);
      if (w === "beforebegin" && p >= 0) D.parse(String(s), p, this._h);
      else if (w === "afterbegin") D.parse(String(s), this._h, D.first(this._h));
      else if (w === "beforeend") D.parse(String(s), this._h, -1);
      else if (w === "afterend" && p >= 0) D.parse(String(s), p, D.next(this._h));
    }
    insertAdjacentElement(where, el) { const f = D.fragment(); D.insert(f, H(el), -1); const w = String(where).toLowerCase(), p = D.parent(this._h);
      if (w === "beforebegin") D.insert(p, f, this._h); else if (w === "afterbegin") D.insert(this._h, f, D.first(this._h));
      else if (w === "beforeend") D.insert(this._h, f, -1); else D.insert(p, f, D.next(this._h)); return el; }
    insertAdjacentText(where, s) { this.insertAdjacentHTML(where, esc(s)); }
    get innerText() { return D.text(this._h); }
    set innerText(s) { D.settext(this._h, String(s)); }
    get nextElementSibling() { for (let c = D.next(this._h); c >= 0; c = D.next(c)) if (D.type(c) === 1) return node(c); return null; }
    get previousElementSibling() { for (let c = D.prev(this._h); c >= 0; c = D.prev(c)) if (D.type(c) === 1) return node(c); return null; }
    remove() { D.remove(this._h); }
    before(...a) { const p = D.parent(this._h); if (p >= 0) D.insert(p, asNodes(a), this._h); }
    after(...a) { const p = D.parent(this._h); if (p >= 0) D.insert(p, asNodes(a), D.next(this._h)); }
    replaceWith(...a) { this.before(...a); this.remove(); }
    matches(sel) { return compile(sel)(this._h); }
    closest(sel) { const m = compile(sel); for (let h = this._h; h > 0; h = D.parent(h)) if (D.type(h) === 1 && m(h)) return node(h); return null; }
    click() { this.dispatchEvent(new Event("click", { bubbles: true, cancelable: true })); }
    submit() { if (D.tag(this._h) === "form") submit_get(this); }   // 26.6.0: no submit event, as in a browser
    requestSubmit() { if (D.tag(this._h) !== "form") return; const e = new Event("submit", { bubbles: true, cancelable: true }); this.dispatchEvent(e); if (!e.defaultPrevented) submit_get(this); }
    focus() {} blur() {} select() {} setSelectionRange() {} checkValidity() { return true; } reportValidity() { return true; } setCustomValidity() {} scrollIntoView() {} scroll() {} scrollTo() {} scrollBy() {} animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {}, addEventListener() {} }; } getAnimations() { return []; }
    get scrollTop() { return 0; } set scrollTop(v) {} get scrollLeft() { return 0; } set scrollLeft(v) {} get offsetTop() { return 0; } get offsetLeft() { return 0; } get offsetWidth() { return 0; } get offsetHeight() { return 0; } get offsetParent() { return document.body; }
    get scrollWidth() { return 0; } get scrollHeight() { return 0; } getClientRects() { return []; } setAttributeNS(_, n, v) { this.setAttribute(n, v); } getAttributeNS(_, n) { return this.getAttribute(n); } removeAttributeNS(_, n) { this.removeAttribute(n); }
    hasAttributes() { return D.names(this._h).length > 0; } getAttributeNode(n) { const value = this.getAttribute(n); return value === null ? null : { name: String(n), value }; }
    setPointerCapture() {} releasePointerCapture() {} hasPointerCapture() { return false; }
    getBoundingClientRect() { return { x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 }; }
    get value() {
      const t = D.tag(this._h);
      if (t === "select") { const o = this.querySelector("option[selected]") || this.querySelector("option"); return o ? o.value : ""; }   // 26.8.0
      if (t === "option") { const v = D.attr(this._h, "value"); return v ?? D.text(this._h).trim(); }
      return t === "textarea" ? D.text(this._h) : D.attr(this._h, "value") ?? "";
    }
    set value(v) {
      const t = D.tag(this._h); v = String(v);
      if (t === "select") { for (const o of this.querySelectorAll("option")) o.value === v ? D.setattr(o._h, "selected", "") : D.rmattr(o._h, "selected"); return; }   // 26.8.0: the option chosen
      t === "textarea" ? D.settext(this._h, v) : D.setattr(this._h, "value", v);
    }
    get options() { return this.querySelectorAll("option"); }   // 26.8.0
    get selectedIndex() { const a = [...this.querySelectorAll("option")], i = a.findIndex(o => D.attr(o._h, "selected") !== null); return i < 0 && a.length ? 0 : i; }
    get href() { const v = D.attr(this._h, "href"); return v === null ? "" : resolve(v); }
    set href(v) { D.setattr(this._h, "href", String(v)); }
    get src() { const v = D.attr(this._h, "src"); return v === null ? "" : resolve(v); }
    set src(v) { D.setattr(this._h, "src", String(v)); }
    get htmlFor() { return D.attr(this._h, "for") || ""; }
    get elements() { const a = this.querySelectorAll("input,select,textarea,button"); for (const c of a) { const n = D.attr(c._h, "name") || D.attr(c._h, "id"); if (n && !(n in a)) a[n] = c; } return a; }
    get form() { return this.closest("form"); }
    get content() { return D.tag(this._h) === "template" ? node(D.content(this._h)) : undefined; }
  }
  for (const a of REFLECT) if (!(a in Element.prototype))
    Object.defineProperty(Element.prototype, a, { get() { return D.attr(this._h, a) || ""; }, set(v) { D.setattr(this._h, a, String(v)); } });
  for (const a of BOOL)
    Object.defineProperty(Element.prototype, a, { get() { return D.attr(this._h, a) !== null; }, set(v) { v ? D.setattr(this._h, a, "") : D.rmattr(this._h, a); } });
  for (const ev of ["click", "load", "submit", "change", "input", "keydown", "keyup", "focus", "blur", "error"])
    for (const P of [Element.prototype])
      Object.defineProperty(P, "on" + ev, {
        get() {   // 26.4.0: an on-attribute in the page (onclick="...") is compiled the first time it is asked for
          if (this["_on" + ev] === undefined) { const a = D.attr(this._h, "on" + ev); this["_on" + ev] = null;
            if (a !== null) try { this["_on" + ev] = new Function("event", a); } catch (x) { report(x); } }
          return this["_on" + ev];
        },
        set(f) { this["_on" + ev] = f; if (CLICKISH.has(ev)) clickish = true; }, configurable: true });

  // ---- custom elements (26.14.0): customElements.define, the constructor run on elements already in the page (an
  // upgrade) or made by createElement, and the callbacks for connected, disconnected and observed attributes. Every
  // change to the tree goes through D, so D's insert, remove, parse, settext, clone, setattr and rmattr are wrapped here;
  // with nothing defined they are __dom's own. The page's parser (in C) adds elements between scripts, so the page is
  // swept before each script and once it is loaded. ----
  const defs = new Map(), byCtor = new Map(), waiting = new Map(), custom = new Set(), done = new Set();   // custom: its callbacks run; done: never upgraded again (custom, or failed)
  let upgrading = null;
  function HTMLElement() {
    const def = byCtor.get(new.target);
    if (!def) throw new TypeError("Illegal constructor");
    // the element being upgraded, only for its own class: a constructor that makes another custom element before its
    // super() must not hand that one the element (the upgrade would then fail and the other be the wrong node)
    let o = null; if (upgrading && upgrading.C === new.target) { o = upgrading.o; upgrading = null; }
    if (o) Object.setPrototypeOf(o, new.target.prototype);
    else { const h = D0.element(def.name); o = Object.create(new.target.prototype); Object.defineProperty(o, "_h", { value: h }); wrap.set(h, o); custom.add(h); done.add(h); }
    return o;
  }
  HTMLElement.prototype = Object.create(Element.prototype, { constructor: { value: HTMLElement, writable: true, configurable: true } });
  // the element kinds scripts test for with instanceof; what they can do is Element's, a dialog's own calls aside
  const KINDS = Object.create(null), kinds = {};
  for (const [name, tags] of Object.entries({ Anchor: "a", Area: "area", Audio: "audio", Body: "body", BR: "br", Button: "button", DataList: "datalist", Details: "details", Dialog: "dialog", Div: "div", DList: "dl", FieldSet: "fieldset", Form: "form", Head: "head", Heading: "h1 h2 h3 h4 h5 h6", HR: "hr", Html: "html",
    IFrame: "iframe", Image: "img", Input: "input", Label: "label", Legend: "legend", LI: "li", Link: "link", Map: "map", Media: "", Menu: "menu", Meta: "meta", Meter: "meter", Object: "object", OList: "ol", OptGroup: "optgroup", Option: "option", Output: "output", Paragraph: "p", Picture: "picture", Pre: "pre", Progress: "progress",
    Quote: "blockquote q", Script: "script", Select: "select", Slot: "slot", Source: "source", Span: "span", Style: "style", Table: "table", TableCaption: "caption", TableCell: "td th", TableRow: "tr", TableSection: "tbody thead tfoot", Template: "template", TextArea: "textarea", Time: "time", Title: "title", Track: "track", UList: "ul", Video: "video", Unknown: "" })) {
    const C = { [name]: function () { throw new TypeError("Illegal constructor"); } }[name]; Object.defineProperty(C, "name", { value: "HTML" + name + "Element" });
    C.prototype = Object.create(HTMLElement.prototype, { constructor: { value: C, writable: true, configurable: true }, [Symbol.toStringTag]: { value: "HTML" + name + "Element", configurable: true } });
    kinds["HTML" + name + "Element"] = C; for (const t of tags.split(" ")) if (t) KINDS[t] = C.prototype;
  }
  // 30.60.1: a drawing's elements are SVGElements, not HTMLElements; polyfills reach for the prototype by name as they start
  function SVGElement() { throw new TypeError("Illegal constructor"); }
  SVGElement.prototype = Object.create(Element.prototype, { constructor: { value: SVGElement, writable: true, configurable: true }, [Symbol.toStringTag]: { value: "SVGElement", configurable: true } });
  kinds.SVGElement = SVGElement; for (const t of "svg g path circle ellipse rect line polyline polygon defs use symbol mask pattern clippath lineargradient radialgradient stop filter foreignobject tspan".split(" ")) KINDS[t] = SVGElement.prototype;
  const own = (P, o) => Object.defineProperties(P, Object.getOwnPropertyDescriptors(o));
  const modals = new Set();   // dialogs opened over the page, the last on top; one whose open attribute went is closed
  own(KINDS.dialog, { returnValue: "", show() { this.open = true; }, showModal() { if (this.open) throw new DOMException("the dialog is already open", "InvalidStateError"); if (!this.isConnected) throw new DOMException("the dialog is not in the page", "InvalidStateError"); this.open = true; modals.delete(this._h); modals.add(this._h); },
    close(v) { if (!this.open) return; this.open = false; if (v !== undefined) this.returnValue = String(v); addTimer(() => this.dispatchEvent(new Event("close")), 0, [], false); }, requestClose(v) { const e = new Event("cancel", { cancelable: true }); this.dispatchEvent(e); if (!e.defaultPrevented) this.close(v); } });
  own(KINDS.slot, { assignedNodes(o) { if (!hostOf.has(topOf(this._h))) return []; const a = assigned(this._h); return (a.length || !(o && o.flatten) ? a : kidsOf(this._h)).map(node); }, assignedElements(o) { return this.assignedNodes(o).filter(n => n.nodeType === 1); } });
  for (const [t, a] of [["iframe", "sandbox"], ["a", "rel"], ["link", "rel"], ["output", "for"]]) Object.defineProperty(KINDS[t], a === "rel" ? "relList" : a === "for" ? "htmlFor" : a, { get() { return new DOMTokenList(this, a); }, set(v) { D.setattr(this._h, a, String(v)); }, configurable: true });
  own(KINDS.style, { get sheet() { const s = new CSSStyleSheet(); s.replaceSync(D.text(this._h)); return s; } });
  const sized = tag => function (w, h) { const e = node(D.element(tag)); if (w !== undefined) e.width = w; if (h !== undefined) e.height = h; return e; };
  const Image = sized("img"); Image.prototype = KINDS.img;
  class HTMLCanvasElement extends HTMLElement {
    get width() { return canvasSize(this, "width"); } set width(v) { canvasSize(this, "width", v); }
    get height() { return canvasSize(this, "height"); } set height(v) { canvasSize(this, "height", v); }
    getContext(t, o) { return getContext(this, t, o); }
    getBoundingClientRect() { const c = ctxOf.get(this), r = c && rects.get(c._c) || { x: 0, y: 0, w: this.clientWidth, h: this.clientHeight }, x = r.x - G.scrollX, y = r.y - G.scrollY; return { x, y, left: x, top: y, width: r.w, height: r.h, right: x + r.w, bottom: y + r.h }; }
    get clientWidth() { return parseFloat(this.style.width) || this.width; } get clientHeight() { return parseFloat(this.style.height) || this.height; }
    _pixels() { const c = ctxOf.get(this), w = this.width, h = this.height; if (!c) return { width: w, height: h, data: new Uint8Array(w * h * 4) }; const d = new Uint8Array(w * h * 4), o = new Uint8Array(w * h * 4), f = c._fb; c._fb = null; c.readPixels(0, 0, w, h, 6408, 5121, d); c._fb = f; for (let y = 0; y < h; y++) o.set(d.subarray((h - 1 - y) * w * 4, (h - y) * w * 4), y * w * 4); return { width: w, height: h, data: o }; }
  }
  const connected = inDoc;
  const each = (h, f) => { for (const c of incl(h, [])) f(c); };   // h and below, shadow trees too, as they are now: a callback that changes the tree does not change the list
  const cb = (fn, o, ...a) => { if (typeof fn === "function") try { fn.call(o, ...a); } catch (x) { report(x); } };
  function upgrade(h, parsed) {   // the constructor on an element of a defined name, then its attributes, then connected
    const def = defs.get(D0.tag(h));
    if (!def || done.has(h)) return false;
    const o = node(h);
    // parsed: the page's parser made it after the define, and Chrome's parser runs the constructor before the element
    // has its attributes; an upgrade (at define, innerHTML, a clone) runs it with them
    const keep = parsed ? D0.names(h).map(n => [n, D0.attr(h, n)]) : [];
    for (const [n] of keep) D0.rmattr(h, n);
    upgrading = { o, C: def.C };
    try { const r = new def.C(); if (r !== o) throw new TypeError("a custom element constructor returned another object"); }
    catch (x) { upgrading = null; done.add(h); for (const [n, v] of keep) D0.setattr(h, n, v); report(x); return true; }   // failed: never tried again, as in Chrome
    for (const [n, v] of keep) D0.setattr(h, n, v);
    custom.add(h); done.add(h);
    for (const n of D0.names(h)) if (def.observed.has(n)) cb(def.attr, o, n, null, D0.attr(h, n));
    if (connected(h)) cb(def.conn, o);
    return true;
  }
  function sweep(h, conn, parsed) {   // below h: upgrade what can be, and when conn, the connected callback of those already custom
    if (!defs.size) return;
    each(h, c => { if (!upgrade(c, parsed) && conn && custom.has(c)) { const d = defs.get(D0.tag(c)); if (d) cb(d.conn, node(c)); } });
  }
  function gone(list) { for (const c of list) { const d = defs.get(D0.tag(c)); if (d) cb(d.disc, node(c)); } }
  const customIn = h => { const l = []; if (defs.size && connected(h)) each(h, c => { if (custom.has(c)) l.push(c); }); return l; };
  D.insert = (p, c, ref) => {
    if (hostOf.size && (shadowOf.has(c) || D0.first(c) >= 0)) {   // 26.25.0: not into itself by way of its own shadow tree: a ring, and every walk of the page would go round it for ever
      const up = new Set(); for (let h = p; ;) { up.add(h); const q = D0.parent(h); if (q >= 0) { h = q; continue; } if (!hostOf.has(h)) break; h = hostOf.get(h); }
      if (D0.type(c) === 11 ? kidsOf(c).some(k => up.has(k)) : up.has(c)) throw new DOMException("the new child holds the parent", "HierarchyRequestError");
    }
    if (!defs.size) return D0.insert(p, c, ref);
    const kids = []; if (D0.type(c) === 11) for (let k = D0.first(c); k >= 0; k = D0.next(k)) kids.push(k); else kids.push(c);
    const was = D0.type(c) === 11 ? [] : customIn(c);
    const r = D0.insert(p, c, ref);
    gone(was);   // a move: disconnected, then connected where it lands
    if (connected(p)) for (const k of kids) sweep(k, true);
    return r;
  };
  D.remove = h => { const was = customIn(h), r = D0.remove(h); gone(was); return r; };
  D.settext = (h, v) => { const was = []; if (D0.type(h) === 1) for (let k = D0.first(h); k >= 0; k = D0.next(k)) was.push(...customIn(k)); const r = D0.settext(h, v); gone(was); return r; };
  let anyDsd = false;   // 26.15.0: a <template shadowrootmode> has been seen; until then nothing below walks for them
  const inertIn = h => { for (const t of incl(h, [])) if (D0.tag(t) === "template" && D0.attr(t, "shadowrootmode") !== null) inert.add(t); };
  D.parse = (s, p, ref) => { const r = D0.parse(s, p, ref); if (/shadowrootmode/i.test(s)) { anyDsd = true; inertIn(p); } sweep(p, false); return r; };   // innerHTML and the like: upgraded at once, in the page or not, as in Chrome
  D.clone = (h, deep) => { const r = D0.clone(h, deep); if (anyDsd) inertIn(r); sweep(r, false); return r; };
  D.setattr = (h, n, v) => {
    const d = defs.size && custom.has(h) ? defs.get(D0.tag(h)) : null;
    if (!d || !d.observed.has(n)) return D0.setattr(h, n, v);
    const old = D0.attr(h, n), r = D0.setattr(h, n, v); cb(d.attr, node(h), n, old, String(v)); return r;
  };
  D.rmattr = (h, n) => {
    const d = defs.size && custom.has(h) ? defs.get(D0.tag(h)) : null, old = d ? D0.attr(h, n) : null, r = D0.rmattr(h, n);
    if (d && old !== null && d.observed.has(n)) cb(d.attr, node(h), n, old, null);
    return r;
  };
  // ---- shadow DOM (26.15.0): attachShadow, the shadow roots a page's HTML declares (<template shadowrootmode>, as
  // server-rendered components such as MDN's write them), slots, and the page drawn as Chrome composes it: at the end
  // each host's light children go into its shadow tree's slots (or the slot's own content when none fit) and the
  // shadow tree takes the host's place in the tree that goes back. A root is a fragment outside the tree; inDoc and
  // incl above go through it to its host. ----
  const HOSTS = new Set(["article", "aside", "blockquote", "body", "div", "footer", "h1", "h2", "h3", "h4", "h5", "h6", "header", "main", "nav", "p", "section", "span"]);
  function attach(h, mode) {
    const tag = D0.tag(h);
    if (mode !== "open" && mode !== "closed") throw new TypeError("attachShadow: mode must be open or closed");
    if (!HOSTS.has(tag) && !/^[a-z][^A-Z]*-/.test(tag)) throw new Error("NotSupportedError: <" + tag + "> cannot hold a shadow root");
    const had = shadowOf.get(h);
    if (had && had.declared && had.mode === mode) { while (D0.first(had.r) >= 0) D.remove(D0.first(had.r)); had.declared = false; return had.r; }   // a declared root: emptied and handed over, as Chrome does
    if (had) throw new Error("NotSupportedError: <" + tag + "> already has a shadow root");
    const r = D0.fragment(); shadowOf.set(h, { r, mode, declared: false }); hostOf.set(r, h); return r;
  }
  const inert = new Set();   // templates innerHTML or a clone made: Chrome never turns those into shadow roots
  class ShadowRoot extends DocumentFragment {
    get host() { return node(hostOf.get(this._h)); }
    get mode() { return shadowOf.get(hostOf.get(this._h)).mode; }
    get innerHTML() { return D.html(this._h, false); }
    set innerHTML(v) { while (D.first(this._h) >= 0) D.remove(D.first(this._h)); D.parse(String(v), this._h, -1); }
    get activeElement() { return null; }
    get delegatesFocus() { return false; }
  }
  Element.prototype.attachShadow = function (init) { return node(attach(this._h, init && init.mode)); };
  Object.defineProperty(Element.prototype, "shadowRoot", { get() { const sh = shadowOf.get(this._h); return sh && sh.mode === "open" ? node(sh.r) : null; }, configurable: true });
  Object.defineProperty(Element.prototype, "slot", { get() { return D.attr(this._h, "slot") || ""; }, set(v) { D.setattr(this._h, "slot", String(v)); }, configurable: true });
  function slotFor(r, name) {   // the first <slot> of that name in root r's tree, or -1
    let hit = -1; walk(r, x => { if (D0.tag(x) === "slot" && (D0.attr(x, "name") || "") === name) { hit = x; return true; } return false; }); return hit;
  }
  function assigned(sl) {   // the host's children that go in this slot: those whose slot attribute names it, text into the unnamed one
    let r = sl; while (D0.parent(r) >= 0) r = D0.parent(r);
    const host = hostOf.get(r), name = D0.attr(sl, "name") || "";
    if (host === undefined || slotFor(r, name) !== sl) return [];
    const out = [];
    for (let c = D0.first(host); c >= 0; c = D0.next(c)) { const t = D0.type(c); if ((t === 1 ? D0.attr(c, "slot") || "" : t === 2 ? "" : null) === name) out.push(c); }
    return out;
  }
  Element.prototype.assignedNodes = function (o) {
    if (D0.tag(this._h) !== "slot") return [];
    const a = assigned(this._h);
    if (!a.length && o && o.flatten) return [...this.childNodes];
    return a.map(node);
  };
  Element.prototype.assignedElements = function (o) { return this.assignedNodes(o).filter(n => n.nodeType === 1); };
  function dsd(h) {   // <template shadowrootmode> below h becomes its parent's shadow root, as Chrome's parser does
    for (const t of incl(h, [])) {
      if (D0.tag(t) !== "template") continue;
      if (D0.attr(t, "shadowrootmode") === null) continue;
      anyDsd = true;
      const mode = String(D0.attr(t, "shadowrootmode")).toLowerCase(), p = D0.parent(t);
      if ((mode !== "open" && mode !== "closed") || p < 0 || D0.type(p) !== 1 || shadowOf.has(p)) continue;
      if (inert.has(t)) continue;
      let r; try { r = attach(p, mode); } catch (x) { continue; }   // not a host that can hold one: Chrome leaves the template be
      shadowOf.get(p).declared = true;
      const c = D0.content(t);
      while (D0.first(c) >= 0) D0.insert(r, D0.first(c), -1);
      D0.remove(t);
      dsd(r);
    }
  }
  const topOf = h => { while (D0.parent(h) >= 0) h = D0.parent(h); return h; };
  const kidsOf = x => { const l = []; for (let c = D0.first(x); c >= 0; c = D0.next(c)) l.push(c); return l; };
  const expand = c => {   // a <slot> in a shadow tree becomes what compose() puts in its place; anything else is itself
    if (D0.type(c) !== 1 || D0.tag(c) !== "slot" || !hostOf.has(topOf(c))) return [c];
    const a = assigned(c); return a.length ? a.flatMap(expand) : fillOf(c);
  };
  const fillOf = x => kidsOf(x).flatMap(expand);
  function drawn(h, out) {   // the elements as the page is drawn, in order: each host's shadow tree with its slots filled, at any depth
    const under = x => { const sh = shadowOf.get(x); return fillOf(sh ? sh.r : x).filter(c => D0.type(c) === 1).reverse(); };
    const st = under(h);
    while (st.length) { const c = st.pop(); out.push(c); st.push(...under(c)); }
    return out;
  }
  function scopeCss(css, pre) {   // a shadow tree's CSS kept to its host once composed: each selector under pre, :host as pre itself
    const close = (i, o, c) => { let d = 0, q = 0; for (; i < css.length; i++) { const ch = css[i];
      if (q) { if (ch === "\\") i++; else if (ch === q) q = 0; } else if (ch === '"' || ch === "'") q = ch; else if (ch === o) d++; else if (ch === c && --d === 0) return i; } return css.length; };
    const one = sel => {
      sel = sel.trim(); if (!sel) return sel;
      const t = sel.replace(/::slotted\(([^)]*)\)/g, "$1").replace(/:host-context\(([^)]*)\)/g, "$1 " + pre)
                   .replace(/:host\(([^)]*)\)/g, pre + "$1").replace(/:host(?![-\w])/g, pre);
      return t.includes(pre) ? t : pre + " " + t;
    };
    const list = l => { const out = []; let d = 0, st = 0; for (let i = 0; i <= l.length; i++) { const ch = l[i];
      if (ch === "(" || ch === "[") d++; else if (ch === ")" || ch === "]") d--; else if ((ch === "," && !d) || i === l.length) { out.push(one(l.slice(st, i))); st = i + 1; } } return out.join(","); };
    let out = "", i = 0;
    while (i < css.length) {
      let b = i, q = 0; for (; b < css.length; b++) { const ch = css[b]; if (q) { if (ch === "\\") b++; else if (ch === q) q = 0; } else if (ch === '"' || ch === "'") q = ch; else if (ch === "{") break; }
      if (b >= css.length) { out += css.slice(i); break; }
      const head = css.slice(i, b), e = close(b, "{", "}"), body = css.slice(b + 1, e), at = head.trim();
      if (at.startsWith("@")) out += head + "{" + (/^@(media|supports|container|layer|document)\b/i.test(at) ? scopeCss(body, pre) : body) + "}";
      else out += list(head.replace(/\/\*[\s\S]*?\*\//g, "")) + "{" + body + "}";
      i = e + 1;
    }
    return out;
  }
  // A page that stays up is drawn again and again: what compose() moves is noted first and put back after (uncompose), and
  // a host keeps its number, so the CSS scoped to it is worked out once.
  let undo = null; const numOf = new Map(), scoped = new Map();
  const note = h => { if (undo && !undo.kids.has(h)) undo.kids.set(h, kidsOf(h)); };
  const sheetEl = (p, css) => { const e = sheetOf.get(css) || D0.element("style"); if (!sheetOf.has(css)) { D0.settext(e, css); if (undo && sheetOf.size < 512) sheetOf.set(css, e); } D0.insert(p, e, -1); };
  const sheetOf = new Map();   // an adopted sheet's <style>, kept for the next time the page is drawn (one adopter's scoped text, so one place)
  function scopedCss(css, pre) { const k = pre + css; let v = scoped.get(k); if (v === undefined) { v = scopeCss(css, pre); if (undo && scoped.size < 2048) scoped.set(k, v); } return v; }
  function uncompose() {   // every noted parent emptied, then given the children it had: nothing is left where compose() put it
    const u = undo; undo = null; if (!u) return;
    for (const h of u.kids.keys()) while (D0.first(h) >= 0) D0.remove(D0.first(h));
    for (const [h, l] of u.kids) for (const c of l) D0.insert(h, c, -1);
    for (const [x, css] of u.css) { D0.settext(x, css); D0.rmattr(x, "data-jt-scoped"); }
  }
  function raise() {   // an open modal dialog is drawn before the page, where the browser then brings the view: its layout has no layer over the page
    const body = document.body, root = document.documentElement; let up = false;
    if (body) for (const m of modals) {
      if (D0.attr(m, "open") === null || !inDoc(m)) { modals.delete(m); continue; }
      const host = hostOf.get(topOf(m)); up = [...(up || []), [m, host]];
    }
    return () => { if (!root) return; if (!up) { D0.rmattr(root._h, "data-jt-modal"); return; }
      D0.setattr(root._h, "data-jt-modal", "1");
      for (const [m, host] of up) { const w = D0.element("div"), s = host === undefined ? null : D0.attr(host, "data-jt-s"); if (s !== null) D0.setattr(w, "data-jt-s", s);   // the CSS of the shadow tree it came from still finds it
        note(D0.parent(m)); note(body._h); D0.insert(w, m, -1); D0.insert(body._h, w, D0.first(body._h)); } };
  }
  function compose() {   // the tree that goes back to be drawn: every shadow tree in its host's place, slots filled
    const hosts = incl(0, []).filter(h => shadowOf.has(h)).reverse();   // innermost first
    let n = 0;
    for (const h of hosts) {
      const r = shadowOf.get(h).r, slots = [];
      if (undo) { note(h); note(r); if (!numOf.has(h)) numOf.set(h, numOf.size + 1); n = numOf.get(h); } else n++;
      const pre = '[data-jt-s="' + n + '"]';   // its <style>s kept to it: Chrome scopes them, and drawn flat they would restyle the page
      D0.setattr(h, "data-jt-s", String(n));
      walk(r, x => { if (D0.tag(x) === "style") { const css = D0.text(x); if (undo) undo.css.push([x, css]); D0.settext(x, scopedCss(css, pre)); D0.setattr(x, "data-jt-scoped", ""); } return false; });
      for (const s of adopted.get(r) || []) if (s && s._t) { const css = scopedCss(s._t, pre); sheetEl(r, css); D0.setattr(D0.last(r), "data-jt-scoped", ""); }
      walk(r, x => { if (D0.tag(x) === "slot") slots.push(x); return false; });
      const plan = slots.map(sl => [sl, assigned(sl)]);
      for (const [sl, a] of plan) {
        const p = D0.parent(sl); note(p); note(sl);
        if (a.length) for (const n of a) D0.insert(p, n, sl);
        else while (D0.first(sl) >= 0) D0.insert(p, D0.first(sl), sl);
        D0.remove(sl);
      }
      while (D0.first(h) >= 0) D0.remove(D0.first(h));   // light children no slot took are not drawn
      while (D0.first(r) >= 0) D0.insert(h, D0.first(r), -1);
    }
  }

  const customElements = {
    define(name, C) {
      name = String(name);
      if (!/^[a-z][-.0-9_a-z·À-￿]*-[-.0-9_a-z·À-￿]*$/.test(name)) throw new SyntaxError("'" + name + "' is not a valid custom element name");
      if (typeof C !== "function" || C === HTMLElement) throw new TypeError("the constructor is not a custom element class");
      if (defs.has(name) || byCtor.has(C)) throw new Error("NotSupportedError: '" + name + "' is already defined");
      const P = C.prototype;
      const def = { name, C, observed: new Set([...(C.observedAttributes || [])].map(String)),
                    conn: P.connectedCallback, disc: P.disconnectedCallback, attr: P.attributeChangedCallback };
      defs.set(name, def); byCtor.set(C, def);
      each(0, h => { if (D0.tag(h) === name) upgrade(h); });   // the page's own, in document order
      const w = waiting.get(name); if (w) { waiting.delete(name); for (const r of w) r(C); }
    },
    get(name) { const d = defs.get(String(name)); return d ? d.C : undefined; },
    getName(C) { const d = byCtor.get(C); return d ? d.name : null; },
    whenDefined(name) {
      name = String(name); const d = defs.get(name);
      return d ? Promise.resolve(d.C) : new Promise(r => { if (!waiting.has(name)) waiting.set(name, []); waiting.get(name).push(r); });
    },
    upgrade(root) { each(H(root), h => { upgrade(h); }); },
  };

  // ---- selectors: type, #id, .class, [attr], [attr=v] (^= $= *= ~= |=), *, :first-child, :last-child, :not(), and the
  // descendant, > , + and ~ combinators, in comma lists ----
  function cssEscape(s) { return String(s).replace(/([^\w-])/g, "\\$1"); }
  const cache = new Map();
  function compile(sel) {
    sel = String(sel);
    let f = cache.get(sel);
    if (f) return f;
    const alts = splitTop(sel, ",").map(s => s.trim()).filter(Boolean).map(complex);
    if (!alts.length) throw new SyntaxError("'" + sel + "' is not a valid selector");
    f = h => alts.some(m => m(h));
    cache.set(sel, f);
    return f;
  }
  function splitTop(s, ch) { const out = []; let depth = 0, q = "", from = 0;
    for (let i = 0; i < s.length; i++) { const c = s[i];
      if (q) { if (c === q) q = ""; continue; } if (c === '"' || c === "'") q = c;
      else if (c === "(" || c === "[") depth++; else if (c === ")" || c === "]") depth--;
      else if (c === ch && !depth) { out.push(s.slice(from, i)); from = i + 1; } }
    out.push(s.slice(from)); return out; }
  function complex(s) {   // right to left: the last compound must match h, then each combinator walks out from it
    const parts = []; let i = 0, cur = "", depth = 0, q = "";
    for (; i < s.length; i++) {
      const c = s[i];
      if (q) { cur += c; if (c === q) q = ""; continue; }
      if (c === '"' || c === "'") { q = c; cur += c; continue; }
      if (c === "(" || c === "[") depth++; if (c === ")" || c === "]") depth--;
      if (!depth && (c === ">" || c === "+" || c === "~" || /\s/.test(c))) {
        if (cur) parts.push(cur), cur = "";
        if (!/\s/.test(c)) parts.push(c); else if (parts.length && !/^[>+~ ]$/.test(parts[parts.length - 1])) parts.push(" ");
        continue;
      }
      cur += c;
    }
    if (cur) parts.push(cur);
    while (parts.length && /^[>+~ ]$/.test(parts[parts.length - 1])) parts.pop();
    const seq = []; for (let k = 0; k < parts.length; k++) {
      if (/^[>+~ ]$/.test(parts[k])) { if (seq.length) seq[seq.length - 1].comb = parts[k]; continue; }
      if (seq.length && seq[seq.length - 1].comb === undefined) seq[seq.length - 1].comb = " ";
      seq.push({ m: compound(parts[k]) });
    }
    const prevEl = h => { for (let c = D.prev(h); c >= 0; c = D.prev(c)) if (D.type(c) === 1) return c; return -1; };
    function from(k, h) {
      if (!seq[k].m(h)) return false;
      if (k === 0) return true;
      const comb = seq[k - 1].comb;
      if (comb === ">") { const p = D.parent(h); return p > 0 && D.type(p) === 1 && from(k - 1, p); }
      if (comb === "+") { const p = prevEl(h); return p >= 0 && from(k - 1, p); }
      if (comb === "~") { for (let p = prevEl(h); p >= 0; p = prevEl(p)) if (from(k - 1, p)) return true; return false; }
      for (let p = D.parent(h); p > 0; p = D.parent(p)) if (D.type(p) === 1 && from(k - 1, p)) return true;
      return false;
    }
    return h => D.type(h) === 1 && from(seq.length - 1, h);
  }
  function compound(s) {
    const tests = []; let i = 0;
    const ident = () => { let o = ""; while (i < s.length && /[\w\-\\\u0080-\uffff]/.test(s[i])) { if (s[i] === "\\") i++; o += s[i++]; } return o; };
    if (s[i] === "*") i++;
    else if (/[a-zA-Z]/.test(s[i])) { const t = ident().toLowerCase(); tests.push(h => D.tag(h) === t); }
    while (i < s.length) {
      const c = s[i++];
      if (c === "#") { const id = ident(); tests.push(h => D.attr(h, "id") === id); }
      else if (c === ".") { const k = ident(); tests.push(h => (D.attr(h, "class") || "").split(/\s+/).includes(k)); }
      else if (c === "[") {
        const end = s.indexOf("]", i), body = s.slice(i, end); i = end + 1;
        const m = /^\s*([\w\-:]+)\s*(?:([~|^$*]?=)\s*(?:"([^"]*)"|'([^']*)'|([^\s\]]*))\s*(i)?)?\s*$/.exec(body);
        if (!m) throw new SyntaxError("bad attribute selector [" + body + "]");
        const name = m[1].toLowerCase(), op = m[2], v = m[3] ?? m[4] ?? m[5] ?? "";
        tests.push(h => { const a = D.attr(h, name); if (a === null) return false; if (!op) return true;
          return op === "=" ? a === v : op === "~=" ? a.split(/\s+/).includes(v) : op === "|=" ? a === v || a.startsWith(v + "-")
               : op === "^=" ? v !== "" && a.startsWith(v) : op === "$=" ? v !== "" && a.endsWith(v) : v !== "" && a.includes(v); });
      }
      else if (c === ":") {
        const name = ident().toLowerCase();
        let arg = null;
        if (s[i] === "(") { let depth = 1, j = i + 1; for (; j < s.length && depth; j++) { if (s[j] === "(") depth++; if (s[j] === ")") depth--; } arg = s.slice(i + 1, j - 1); i = j; }
        const els = h => { const p = D.parent(h), a = []; for (let c = p >= 0 ? D.first(p) : h; c >= 0; c = D.next(c)) if (D.type(c) === 1) a.push(c); return a; };
        if (name === "first-child") tests.push(h => els(h)[0] === h);
        else if (name === "last-child") tests.push(h => { const a = els(h); return a[a.length - 1] === h; });
        else if (name === "only-child") tests.push(h => els(h).length === 1);
        else if (name === "not") { const m = compile(arg); tests.push(h => !m(h)); }
        else if (name === "is" || name === "where") { const m = compile(arg); tests.push(h => m(h)); }
        else if (name === "nth-child") { const n = parseInt(arg, 10); tests.push(h => arg.trim() === "odd" ? els(h).indexOf(h) % 2 === 0 : arg.trim() === "even" ? els(h).indexOf(h) % 2 === 1 : els(h).indexOf(h) + 1 === n); }
        else if (name === "checked") tests.push(h => D.attr(h, "checked") !== null || D.attr(h, "selected") !== null);
        else if (name === "disabled") tests.push(h => D.attr(h, "disabled") !== null);
        else if (name === "root") tests.push(h => D.parent(h) === 0);
        else if (name === "empty") tests.push(h => D.first(h) < 0);
        else tests.push(() => false);   // :hover, :focus and the rest never match a page that is not being touched
      }
      else throw new SyntaxError("'" + s + "' is not a valid selector");
    }
    return h => tests.every(t => t(h));
  }

  // ---- the document ----
  let current = null;
  function written(s) {   // parsed at once, where the parser is: the end of the running script's parent (the rest is not back yet)
    const p = current ? D.parent(current._h) : -1;
    if (p >= 0) { D0.parse(s, p, -1); sweep(p, false, true); }   // 26.14.0: the page's parser, so a custom element in it is made before its attributes
    else D.log("document.write after the page loaded is ignored");
  }
  class Document extends ParentNode {
    get documentElement() { return this.firstElementChild || null; }
    get head() { return this.querySelector("head"); }
    get body() { return this.querySelector("body"); }
    get title() { const t = this.querySelector("title"); return t ? t.textContent.trim().replace(/\s+/g, " ") : ""; }
    set title(v) { let t = this.querySelector("title"); if (!t) { t = this.createElement("title"); (this.head || this.documentElement || this).appendChild(t); } t.textContent = v; }
    get readyState() { return state; }
    get currentScript() { return current; }
    get cookie() { return cookies; }
    set cookie(v) { const kv = String(v).split(";")[0]; const k = kv.split("=")[0].trim(); cookies = cookies.split("; ").filter(c => c && c.split("=")[0] !== k).concat(kv.trim()).join("; "); }
    get location() { return location; } set location(v) { navigate(v); }
    get defaultView() { return G; }
    get URL() { return location.href; }
    get referrer() { return ""; }
    get forms() { return this.getElementsByTagName("form"); }
    get images() { return this.getElementsByTagName("img"); }
    get links() { return this.querySelectorAll("a[href],area[href]"); }
    get scripts() { return this.getElementsByTagName("script"); }
    get hidden() { return false; }
    get visibilityState() { return "visible"; }
    getElementById(id) { id = String(id); let hit = null; walk(0, h => { if (D.attr(h, "id") === id) hit = node(h); return !!hit; }); return hit; }
    getElementsByName(n) { return this.querySelectorAll("[name=\"" + String(n).replace(/"/g, "\\\"") + "\"]"); }
    createElement(t) {   // 26.14.0: a defined name runs its constructor; one that throws or makes something else is reported, and a plain element comes back
      t = String(t).toLowerCase(); const d = defs.get(t);
      if (!d) return node(D.element(t));
      try { const r = new d.C(); if (!r || r._h === undefined || !custom.has(r._h) || D0.tag(r._h) !== t || D0.parent(r._h) >= 0) throw new TypeError("NotSupportedError: the constructor of " + t + " made something else"); return r; }
      catch (x) { report(x); const h = D.element(t); done.add(h); return node(h); }
    }
    createElementNS(_, t) { return this.createElement(t); }
    createTextNode(s) { return node(D.textnode(String(s))); }
    createComment(s) { return node(D.comment(String(s))); }
    createDocumentFragment() { return node(D.fragment()); }
    createRange() { return new Range(); } getSelection() { return selection; }
    createTreeWalker(r, show, f) { return new TreeWalker(r, show, f); } createNodeIterator(r, show, f) { return new TreeWalker(r, show, f); }
    importNode(n, deep) { return n.cloneNode(deep); } adoptNode(n) { if (D.parent(H(n)) >= 0) D.remove(n._h); return n; }
    get defaultView() { return G; } get implementation() { return { createHTMLDocument: () => { const d = node(D.element("html")); d.body = d.appendChild(node(D.element("body"))); return d; } }; }
    createEvent(k) {   // 30.60.1: of the kind asked for, by its old names too
      const C = { event: Event, events: Event, htmlevents: Event, customevent: CustomEvent, uievent: UIEvent, uievents: UIEvent, mouseevent: MouseEvent, mouseevents: MouseEvent, keyboardevent: KeyboardEvent, focusevent: FocusEvent, messageevent: MessageEvent,
        svgevents: Event, compositionevent: UIEvent, textevent: UIEvent, touchevent: UIEvent, dragevent: MouseEvent, hashchangeevent: Event, storageevent: Event, beforeunloadevent: Event, devicemotionevent: Event, deviceorientationevent: Event }[String(k).toLowerCase()];
      if (!C) throw new DOMException("no such kind of event: " + k, "NotSupportedError"); return new C(""); }
    write(...s) { written(s.join("")); }
    writeln(...s) { written(s.join("") + "\n"); }
    open() {} close() {}
    hasFocus() { return true; }
    get activeElement() { return this.body; }
  }

  // ---- window ----
  let state = "loading", cookies = "", clock = 0, timers = [], seq = 1;
  // an address taken apart and put together as the URL Standard does for the web's own schemes (names are ASCII: no IDN)
  const PORTS = { "http:": "80", "https:": "443", "ws:": "80", "wss:": "443", "ftp:": "21" };
  const pct = (s, keep) => encodeURI(s).replace(/%25/g, "%").replace(/%5B/g, "[").replace(/%5D/g, "]").replace(keep, c => "%" + c.charCodeAt(0).toString(16).toUpperCase());
  function parseUrl(u, base) {   // { scheme, user, pass, host, port, path, query, frag }, or null when it is no address
    u = String(u).replace(/^[\0- ]+|[\0- ]+$/g, "").replace(/[\t\n\r]/g, "");
    let frag = "", query = ""; const m = /^([a-z][a-z0-9+.-]*:)(.*)$/is.exec(u);
    let rest = m ? m[2] : u, scheme = m ? m[1].toLowerCase() : "";
    let k = rest.indexOf("#"); if (k >= 0) { frag = pct(rest.slice(k), /[<>"`]/g); rest = rest.slice(0, k); }
    const special = scheme ? scheme in PORTS : !!base && base.scheme in PORTS;
    if (scheme && !special) { k = rest.indexOf("?"); if (k >= 0) { query = rest.slice(k); rest = rest.slice(0, k); }
      const a = /^\/\/([^/]*)(.*)$/s.exec(rest); return { scheme, user: "", pass: "", host: a ? a[1] : "", port: "", path: a ? a[2] : rest, query, frag, bare: !a, opaque: rest[0] !== "/" }; }
    if (scheme && base && base.scheme === scheme && !/^[/\\]/.test(rest)) scheme = "";   // "http:page.html", as browsers read it
    if (!scheme && !base) return null;
    if (!scheme && base.opaque) return u[0] === "#" ? Object.assign({}, base, { frag }) : null;
    k = rest.indexOf("?"); const asked = k >= 0; if (asked) { query = pct(rest.slice(k), /[<>"']/g); rest = rest.slice(0, k); }
    if (special) rest = rest.replace(/\\/g, "/");
    const o = { scheme: scheme || base.scheme, user: "", pass: "", host: "", port: "", path: "/", query: query === "?" ? "" : query, frag: frag === "#" ? "" : frag };
    const a = /^\/\/+([^/]*)(.*)$/s.exec(scheme && !/^\//.test(rest) ? "//" + rest : scheme && /^\/[^/]/.test(rest) ? "/" + rest : rest);
    let path = "";
    if (a) {
      let au = a[1]; path = a[2]; k = au.lastIndexOf("@");
      if (k >= 0) { const c = au.slice(0, k), q = c.indexOf(":"); o.user = pct(q < 0 ? c : c.slice(0, q), /[@/:;=?#]/g); o.pass = q < 0 ? "" : pct(c.slice(q + 1), /[@/:;=?#]/g); au = au.slice(k + 1); }
      const p = /^(\[[0-9a-f:.]+\]|[^:]*)(?::(\d*))?$/i.exec(au); if (!p || !p[1] && o.scheme !== "file:" || +p[2] > 65535) return null;
      o.host = p[1].toLowerCase(); if (/[\s#%<>?@\\^|]/.test(o.host)) return null;
      o.port = p[2] && String(+p[2]) !== PORTS[o.scheme] ? String(+p[2]) : "";
    } else {
      o.user = base.user; o.pass = base.pass; o.host = base.host; o.port = base.port; o.bare = base.bare;
      if (!rest) { o.path = base.path; if (!asked) o.query = base.query; return o; }
      path = rest[0] === "/" ? rest : base.path.replace(/[^/]*$/, "") + rest;
    }
    const seg = [], parts = path.replace(/^\//, "").split("/");
    parts.forEach((x, n) => { const y = x.replace(/%2e/gi, "."), end = n === parts.length - 1;
      if (y === "..") { seg.pop(); if (end) seg.push(""); } else if (y === ".") { if (end) seg.push(""); } else seg.push(x); });
    o.path = "/" + pct(seg.join("/"), /[<>"`{}?#]/g); return o;
  }
  const auth = o => (o.user || o.pass ? o.user + (o.pass ? ":" + o.pass : "") + "@" : "") + o.host + (o.port ? ":" + o.port : "");
  const unparse = o => o.scheme + (o.bare ? "" : "//" + auth(o)) + o.path + o.query + o.frag;
  const originOf = o => o.scheme in PORTS ? o.scheme + "//" + o.host + (o.port ? ":" + o.port : "") : "null";
  const formEnc = s => encodeURIComponent(String(s)).replace(/%20/g, "+").replace(/[!'()~]/g, c => "%" + c.charCodeAt(0).toString(16).toUpperCase());
  const formDec = s => { s = s.replace(/\+/g, " "); try { return decodeURIComponent(s); } catch (x) { return s; } };
  class URLSearchParams {
    constructor(i) { this._l = []; this._u = null;
      if (i === undefined || i === null) return;
      if (typeof i === "object" && typeof i[Symbol.iterator] === "function") for (const [k, v] of i) this._l.push([String(k), String(v)]);
      else if (typeof i === "object") for (const k of Object.keys(i)) this._l.push([k, String(i[k])]);
      else this._read(String(i)); }
    _read(s) { this._l = s.replace(/^\?/, "").split("&").filter(Boolean).map(p => { const k = p.indexOf("="); return k < 0 ? [formDec(p), ""] : [formDec(p.slice(0, k)), formDec(p.slice(k + 1))]; }); }
    _wrote() { if (this._u) { const s = this.toString(); this._u._o.query = s ? "?" + s : ""; } }
    get size() { return this._l.length; }
    append(k, v) { this._l.push([String(k), String(v)]); this._wrote(); }
    delete(k, v) { this._l = this._l.filter(e => e[0] !== String(k) || v !== undefined && e[1] !== String(v)); this._wrote(); }
    get(k) { const e = this._l.find(e => e[0] === String(k)); return e ? e[1] : null; }
    getAll(k) { return this._l.filter(e => e[0] === String(k)).map(e => e[1]); }
    has(k, v) { return this._l.some(e => e[0] === String(k) && (v === undefined || e[1] === String(v))); }
    set(k, v) { k = String(k); const i = this._l.findIndex(e => e[0] === k); if (i < 0) this._l.push([k, String(v)]); else { this._l[i][1] = String(v); this._l = this._l.filter((e, n) => n <= i || e[0] !== k); } this._wrote(); }
    sort() { this._l.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0); this._wrote(); }
    forEach(f, t) { for (const [k, v] of this._l.slice()) f.call(t, v, k, this); }
    keys() { return this._l.map(e => e[0])[Symbol.iterator](); } values() { return this._l.map(e => e[1])[Symbol.iterator](); }
    entries() { return this._l.map(e => e.slice())[Symbol.iterator](); } [Symbol.iterator]() { return this.entries(); }
    toString() { return this._l.map(e => formEnc(e[0]) + "=" + formEnc(e[1])).join("&"); }
  }
  class URL {
    constructor(u, base) {
      const b = base === undefined ? null : parseUrl(base, null); if (base !== undefined && !b) throw new TypeError("Failed to construct 'URL': Invalid base URL");
      const o = parseUrl(u, b); if (!o) throw new TypeError("Failed to construct 'URL': Invalid URL");
      Object.defineProperty(this, "_o", { value: o, writable: true }); const q = new URLSearchParams(o.query); q._u = this; Object.defineProperty(this, "_q", { value: q });
    }
    static canParse(u, base) { try { new URL(u, base); return true; } catch (x) { return false; } }
    static parse(u, base) { try { return new URL(u, base); } catch (x) { return null; } }
    static createObjectURL() { return "blob:null/0"; } static revokeObjectURL() {}
    get href() { return unparse(this._o); } set href(v) { const o = parseUrl(v, null); if (!o) throw new TypeError("Invalid URL"); this._o = o; this._q._read(o.query); }
    get origin() { return originOf(this._o); } get protocol() { return this._o.scheme; } set protocol(v) { const s = String(v).replace(/:.*$/, "").toLowerCase() + ":"; if (s in PORTS && this._o.scheme in PORTS) this._o.scheme = s; }
    get username() { return this._o.user; } get password() { return this._o.pass; }
    get host() { return this._o.host + (this._o.port ? ":" + this._o.port : ""); } set host(v) { this._put("//" + v); }
    get hostname() { return this._o.host; } set hostname(v) { this._put("//" + v + (this._o.port ? ":" + this._o.port : "")); }
    get port() { return this._o.port; } set port(v) { this._o.port = v === "" || String(+v) === PORTS[this._o.scheme] ? "" : String(+v); }
    _put(a) { const o = parseUrl(this._o.scheme + a, null); if (o) { this._o.host = o.host; this._o.port = o.port; } }
    get pathname() { return this._o.path; } set pathname(v) { const o = parseUrl((String(v)[0] === "/" ? "" : "/") + String(v).replace(/[?#]/g, encodeURIComponent), this._o); if (o) this._o.path = o.path; }
    get search() { return this._o.query; } set search(v) { v = String(v).replace(/^\?/, ""); this._o.query = v ? pct("?" + v, /[<>"'#]/g) : ""; this._q._read(this._o.query); }
    get hash() { return this._o.frag; } set hash(v) { v = String(v).replace(/^#/, ""); this._o.frag = v ? pct("#" + v, /[<>"`]/g) : ""; }
    get searchParams() { return this._q; }
    toString() { return this.href; } toJSON() { return this.href; }
  }
  const here = () => parseUrl(__url, null);
  function resolve(u, from) { const b = from === undefined ? here() : parseUrl(from, here()), o = parseUrl(u, b); return o ? unparse(o) : String(u); }
  G.__modurl = (base, name) => {   // what a module names: an address, or a path that starts with / ./ or ../
    const b = parseUrl(base, here());
    if (!/^(\.{0,2}\/|[a-z][a-z0-9+.-]*:)/i.test(name) && base !== __url) { const hit = imports(name); if (hit) return hit; throw new TypeError("Failed to resolve module specifier \"" + name + "\""); }
    const o = parseUrl(name, b); if (!o) throw new TypeError("Failed to resolve module specifier \"" + name + "\"");
    o.frag = ""; return unparse(o);
  };
  let importMap = null;
  function imports(name) {   // <script type="importmap">: the bare names a page gives its modules
    if (!importMap) { importMap = {}; const s = document.querySelector("script[type=importmap]"); if (s) try { importMap = JSON.parse(D.text(s._h)).imports || {}; } catch (x) { report(x); } }
    if (Object.hasOwn(importMap, name)) return resolve(importMap[name]);
    let best = ""; for (const k of Object.keys(importMap)) if (k.endsWith("/") && name.startsWith(k) && k.length > best.length) best = k;
    return best ? resolve(name.slice(best.length), resolve(importMap[best])) : null;
  }
  // ---- fetch: the page's own site only, with GET or HEAD; the kernel asks and holds to the same rule. The answer is whole
  // before the call returns, so the promise it gives is already kept. ----
  class DOMException extends Error { constructor(m, n) { super(m === undefined ? "" : String(m)); Object.defineProperty(this, "name", { value: n === undefined ? "Error" : String(n) }); } get code() { return this.name === "AbortError" ? 20 : 0; } }
  class TextEncoder { get encoding() { return "utf-8"; }
    encode(s) { const o = []; for (const c of String(s === undefined ? "" : s)) { let p = c.codePointAt(0); if (p >= 0xD800 && p < 0xE000) p = 0xFFFD;
      if (p < 0x80) o.push(p); else if (p < 0x800) o.push(0xC0 | p >> 6, 0x80 | p & 63); else if (p < 0x10000) o.push(0xE0 | p >> 12, 0x80 | p >> 6 & 63, 0x80 | p & 63); else o.push(0xF0 | p >> 18, 0x80 | p >> 12 & 63, 0x80 | p >> 6 & 63, 0x80 | p & 63); }
      return new Uint8Array(o); } }
  const bytesOf = b => b instanceof ArrayBuffer ? new Uint8Array(b) : ArrayBuffer.isView(b) ? new Uint8Array(b.buffer, b.byteOffset, b.byteLength) : new TextEncoder().encode(b);
  const textOf = u => { let n = u.byteLength, at = u.byteOffset; if (n >= 3 && u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) { n -= 3; at += 3; } return D0.utf8(u.buffer, at, n); };
  class TextDecoder { constructor(l) { if (l !== undefined && !/^utf-?8$/i.test(String(l).trim())) throw new RangeError("TextDecoder: only utf-8"); } get encoding() { return "utf-8"; } decode(b) { return b === undefined ? "" : textOf(bytesOf(b)); } }
  class Headers {
    constructor(i) { this._m = new Map(); if (i) { if (typeof i[Symbol.iterator] === "function") for (const [k, v] of i) this.append(k, v); else for (const k of Object.keys(i)) this.append(k, i[k]); } }
    append(k, v) { k = String(k).toLowerCase(); v = String(v).trim(); this._m.set(k, this._m.has(k) ? this._m.get(k) + ", " + v : v); }
    set(k, v) { this._m.set(String(k).toLowerCase(), String(v).trim()); } get(k) { return this._m.get(String(k).toLowerCase()) ?? null; }
    has(k) { return this._m.has(String(k).toLowerCase()); } delete(k) { this._m.delete(String(k).toLowerCase()); }
    entries() { return [...this._m].sort((a, b) => a[0] < b[0] ? -1 : 1)[Symbol.iterator](); } [Symbol.iterator]() { return this.entries(); }
    keys() { return [...this.entries()].map(e => e[0])[Symbol.iterator](); } values() { return [...this.entries()].map(e => e[1])[Symbol.iterator](); }
    forEach(f, t) { for (const [k, v] of this.entries()) f.call(t, v, k, this); }
  }
  class Blob { constructor(parts, o) { const l = (parts || []).map(p => p instanceof Blob ? p._b : bytesOf(typeof p === "object" ? p : String(p))); this._b = new Uint8Array(l.reduce((n, x) => n + x.length, 0)); let at = 0; for (const x of l) { this._b.set(x, at); at += x.length; } this.type = String(o && o.type || "").toLowerCase(); }
    get size() { return this._b.length; } text() { return Promise.resolve(textOf(this._b)); } arrayBuffer() { return Promise.resolve(this._b.slice().buffer); } slice(a, b, t) { return new Blob([this._b.slice(a, b)], { type: t }); } }
  class Body {
    _take() { if (this.bodyUsed) return Promise.reject(new TypeError("Body has already been consumed")); if (this._b === null) return Promise.resolve(new Uint8Array(0)); this.bodyUsed = true; return Promise.resolve(this._b); }
    text() { return this._take().then(textOf); } json() { return this._take().then(b => JSON.parse(textOf(b))); }
    arrayBuffer() { return this._take().then(b => b.slice().buffer); } blob() { return this._take().then(b => new Blob([b], { type: this.headers.get("content-type") || "" })); }
  }
  const bodyFrom = b => b === undefined || b === null ? null : b instanceof Blob ? b._b : b instanceof URLSearchParams ? bytesOf(b.toString()) : bytesOf(typeof b === "object" && !(b instanceof ArrayBuffer) && !ArrayBuffer.isView(b) ? String(b) : b);
  class Response extends Body {
    constructor(b, i) { super(); i = i || {}; this._b = bodyFrom(b); this.bodyUsed = false; this.status = i.status === undefined ? 200 : +i.status; this.statusText = String(i.statusText || ""); this.headers = new Headers(i.headers); this.url = ""; this.redirected = false; this.type = "default"; this.body = null; }
    get ok() { return this.status >= 200 && this.status < 300; }
    clone() { if (this.bodyUsed) throw new TypeError("Response body is already used"); const r = new Response(this._b, this); r.url = this.url; r.type = this.type; return r; }
    static json(v, i) { const r = new Response(JSON.stringify(v), i); if (!r.headers.has("content-type")) r.headers.set("content-type", "application/json"); return r; }
    static error() { const r = new Response(null); r.status = 0; r.type = "error"; return r; }
  }
  class Request extends Body {
    constructor(u, i) { super(); const was = u instanceof Request ? u : {}; i = i || {}; this.url = u instanceof Request ? u.url : (() => { const o = parseUrl(u, here()); if (!o || o.user || o.pass) throw new TypeError("Failed to construct 'Request': bad address"); return unparse(o); })();
      this.method = String(i.method || was.method || "GET"); if (/^(get|head|post|put|delete|options)$/i.test(this.method)) this.method = this.method.toUpperCase();
      this.headers = new Headers(i.headers || was.headers); this.signal = i.signal || was.signal || new AbortController().signal; this.credentials = i.credentials || was.credentials || "same-origin"; this.mode = i.mode || was.mode || "cors"; this._b = i.body !== undefined ? bodyFrom(i.body) : was._b || null; this.bodyUsed = false;
      if (this._b !== null && /^(GET|HEAD)$/.test(this.method)) throw new TypeError("Request with GET/HEAD method cannot have body."); }
    clone() { return new Request(this); }
  }
  class AbortSignal extends EventTarget {
    constructor() { super(); this.aborted = false; this.reason = undefined; this.onabort = null; }
    throwIfAborted() { if (this.aborted) throw this.reason; }
    _abort(r) { if (this.aborted) return; this.aborted = true; this.reason = r === undefined ? new DOMException("signal is aborted without reason", "AbortError") : r; this.dispatchEvent(new Event("abort")); }
    static abort(r) { const s = new AbortSignal(); s._abort(r); return s; }
    static timeout(ms) { const s = new AbortSignal(); addTimer(() => s._abort(new DOMException("signal timed out", "TimeoutError")), ms, [], false); return s; }
    static any(l) { const s = new AbortSignal(); for (const a of l) { if (a.aborted) { s._abort(a.reason); break; } a.addEventListener("abort", () => s._abort(a.reason)); } return s; }
  }
  class AbortController { constructor() { this.signal = new AbortSignal(); } abort(r) { this.signal._abort(r); } }
  const TYPES = { json: "application/json", html: "text/html", js: "text/javascript", mjs: "text/javascript", css: "text/css", svg: "image/svg+xml", txt: "text/plain", xml: "application/xml" };
  function fetch(u, i) {
    try {
      const q = new Request(u, i); q.signal.throwIfAborted();
      const o = parseUrl(q.url, null), me = here(), fail = why => { D.log("fetch " + q.url.replace(/[?#].*$/, "") + ": " + why); return Promise.reject(new TypeError("Failed to fetch")); };
      if (!/^https?:$/.test(o.scheme)) return fail("not http or https");
      if (!me || originOf(o) !== originOf(me)) return fail("another site's");
      if (q.method !== "GET" && q.method !== "HEAD") return fail(q.method + " is not sent yet");
      o.frag = ""; const got = D0.get(unparse(o)); if (!got) return fail("nothing came");
      const ext = (/\.([a-z]+)$/i.exec(o.path) || ["", ""])[1].toLowerCase();
      const r = new Response(q.method === "HEAD" ? null : got[1], { status: got[0], headers: Object.hasOwn(TYPES, ext) ? { "content-type": TYPES[ext] } : {} }); r.url = unparse(o); r.type = "basic"; return Promise.resolve(r);
    } catch (x) { return Promise.reject(x); }
  }
  // ---- observers. A change to the tree reaches a MutationObserver as a promise job, as in a browser; what an
  // IntersectionObserver watches is always in view, for the page is laid out whole; sizes are not known to scripts here. ----
  const watchers = new Set(); let telling = false;
  class MutationObserver {
    constructor(f) { if (typeof f !== "function") throw new TypeError("MutationObserver: not a function"); this._f = f; this._w = new Map(); this._r = []; }
    observe(n, o) { o = Object.assign({}, o); if (o.attributes === undefined && (o.attributeOldValue || o.attributeFilter)) o.attributes = true; if (o.characterData === undefined && o.characterDataOldValue) o.characterData = true;
      if (!o.childList && !o.attributes && !o.characterData) throw new TypeError("MutationObserver.observe: nothing to watch"); this._w.set(H(n), o); watchers.add(this); }
    disconnect() { this._w.clear(); this._r = []; watchers.delete(this); }
    takeRecords() { const r = this._r; this._r = []; return r; }
  }
  function mutated(type, h, more) {
    for (const w of watchers) for (let x = h; x >= 0; x = D0.parent(x)) {
      const o = w._w.get(x); if (!o || (x !== h && !o.subtree) || !o[type]) continue;
      if (type === "attributes" && o.attributeFilter && !o.attributeFilter.includes(more.attributeName)) continue;
      const r = Object.assign({ type, target: node(h), addedNodes: [], removedNodes: [], previousSibling: null, nextSibling: null, attributeName: null, attributeNamespace: null, oldValue: null }, more);
      if (!(type === "attributes" ? o.attributeOldValue : o.characterDataOldValue)) r.oldValue = null;
      w._r.push(r); break;
    }
    if (telling || ![...watchers].some(w => w._r.length)) return;
    telling = true; Promise.resolve().then(() => { telling = false; for (const w of [...watchers]) { const r = w.takeRecords(); if (r.length) try { w._f.call(w, r, w); } catch (x) { report(x); } } });
  }
  const nodesOf = h => kidsOf(h).map(node);
  { const { insert, remove, settext, parse, setattr, rmattr } = D;
    D.insert = (p, c, ref) => { if (!watchers.size) return insert(p, c, ref); const l = D0.type(c) === 11 ? nodesOf(c) : [node(c)], was = D0.parent(c), r = insert(p, c, ref);
      if (was >= 0) mutated("childList", was, { removedNodes: l }); if (l.length) mutated("childList", p, { addedNodes: l, nextSibling: node(ref) }); return r; };
    D.remove = h => { if (!watchers.size) return remove(h); const p = D0.parent(h), b = D0.prev(h), a = D0.next(h), r = remove(h); if (p >= 0) mutated("childList", p, { removedNodes: [node(h)], previousSibling: node(b), nextSibling: node(a) }); return r; };
    D.settext = (h, v) => { if (!watchers.size) return settext(h, v); const el = D0.type(h) === 1 || D0.type(h) === 11, was = el ? nodesOf(h) : D0.text(h), r = settext(h, v); if (el) { const now = nodesOf(h); if (was.length || now.length) mutated("childList", h, { addedNodes: now, removedNodes: was }); } else mutated("characterData", h, { oldValue: was }); return r; };
    D.parse = (s, p, ref) => { if (!watchers.size) return parse(s, p, ref); const was = new Set(nodesOf(p)), r = parse(s, p, ref), l = nodesOf(p).filter(n => !was.has(n)); if (l.length) mutated("childList", p, { addedNodes: l }); return r; };
    D.setattr = (h, n, v) => { if (!watchers.size) return setattr(h, n, v); const old = D0.attr(h, n), r = setattr(h, n, v); mutated("attributes", h, { attributeName: n, oldValue: old }); return r; };
    D.rmattr = (h, n) => { if (!watchers.size) return rmattr(h, n); const old = D0.attr(h, n), r = rmattr(h, n); if (old !== null) mutated("attributes", h, { attributeName: n, oldValue: old }); return r; };
  }
  class IntersectionObserver {
    constructor(f, o) { this._f = f; this._s = new Set(); this._d = []; this.root = o && o.root || null; this.rootMargin = o && o.rootMargin || "0px"; this.thresholds = [].concat(o && o.threshold || 0); }
    observe(t) { if (this._s.has(t)) return; this._s.add(t); this._d.push(t); if (this._d.length === 1) addTimer(() => { const l = this._d.filter(t => this._s.has(t)); this._d = [];
      if (l.length) this._f.call(this, l.map(t => { const r = t.getBoundingClientRect(); return { target: t, isIntersecting: true, intersectionRatio: 1, boundingClientRect: r, intersectionRect: r, rootBounds: null, time: now() }; }), this); }, 0, [], false); }
    unobserve(t) { this._s.delete(t); } disconnect() { this._s.clear(); this._d = []; } takeRecords() { return []; }
  }
  class ResizeObserver { constructor(f) { this._f = f; } observe() {} unobserve() {} disconnect() {} }
  // a walk over nodes in document order, held to whatToShow and a filter
  const NodeFilter = { FILTER_ACCEPT: 1, FILTER_REJECT: 2, FILTER_SKIP: 3, SHOW_ALL: 0xFFFFFFFF, SHOW_ELEMENT: 1, SHOW_TEXT: 4, SHOW_COMMENT: 128, SHOW_DOCUMENT: 256, SHOW_DOCUMENT_FRAGMENT: 1024 };
  class TreeWalker {
    constructor(root, show, filter) { this.root = root; this.whatToShow = show === undefined || show === null ? 0xFFFFFFFF : show >>> 0; this.filter = filter || null; this.currentNode = root; }
    _ok(h) { if (!(this.whatToShow >>> (node(h).nodeType - 1) & 1)) return 3; const f = this.filter; return f ? (typeof f === "function" ? f(node(h)) : f.acceptNode(node(h))) : 1; }
    nextNode() {
      let h = H(this.currentNode), r = 1;
      for (;;) {
        let n = r === 2 ? -1 : D0.first(h);
        while (n < 0) { if (h === this.root._h || h < 0) return null; n = D0.next(h); if (n < 0) h = D0.parent(h); }
        h = n; r = this._ok(h); if (r === 1) return this.currentNode = node(h);
      }
    }
    previousNode() {
      let h = H(this.currentNode);
      while (h !== this.root._h) {
        let p = D0.prev(h);
        if (p >= 0) { while (D0.last(p) >= 0 && this._ok(p) !== 2) p = D0.last(p); h = p; if (this._ok(h) === 1) return this.currentNode = node(h); continue; }
        h = D0.parent(h); if (h < 0) return null; if (this._ok(h) === 1) return this.currentNode = node(h);
      }
      return null;
    }
    parentNode() { for (let h = H(this.currentNode); h !== this.root._h && (h = D0.parent(h)) >= 0; ) if (this._ok(h) === 1) return this.currentNode = node(h); return null; }
    firstChild() { for (let c = D0.first(H(this.currentNode)); c >= 0; c = D0.next(c)) if (this._ok(c) === 1) return this.currentNode = node(c); return null; }
    nextSibling() { for (let c = D0.next(H(this.currentNode)); c >= 0; c = D0.next(c)) if (this._ok(c) === 1) return this.currentNode = node(c); return null; }
  }
  // a sheet a script makes: its text, shared by what adopts it; each adopter gets it as a <style> when the page is drawn
  class CSSStyleSheet {
    constructor() { this._t = ""; this.disabled = false; this.media = { mediaText: "" }; }
    replaceSync(t) { this._t = String(t); } replace(t) { this._t = String(t); return Promise.resolve(this); }
    get cssRules() { return (this._t.match(/[^{}]+\{(?:[^{}]|\{[^{}]*\})*\}/g) || []).map(cssText => ({ cssText })); }
    insertRule(r, i) { const l = this.cssRules.map(x => x.cssText); l.splice(i || 0, 0, String(r)); this._t = l.join("\n"); return i || 0; } deleteRule(i) { const l = this.cssRules.map(x => x.cssText); l.splice(i, 1); this._t = l.join("\n"); }
  }
  const adopted = new Map();   // root's node -> its sheets
  const adopts = P => Object.defineProperty(P, "adoptedStyleSheets", { get() { if (!adopted.has(this._h)) adopted.set(this._h, []); return adopted.get(this._h); }, set(l) { adopted.set(this._h, [...l]); }, configurable: true });
  adopts(ShadowRoot.prototype); adopts(Document.prototype);
  // Intl, in Canadian English whatever the page asks for: numbers, plurals, dates and sorting as the sites here use them
  const opts = o => ({ resolvedOptions: () => Object.assign({ locale: "en-CA", timeZone: "UTC" }, o) });
  const MONTHS = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"], DAYS = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
  class NumberFormat { constructor(l, o) { this._o = Object.assign({}, o); Object.assign(this, opts(this._o)); this.format = this.format.bind(this); }
    format(v) { const o = this._o, pc = o.style === "percent", cur = o.style === "currency"; v = typeof v === "bigint" ? v : Number(v); if (v !== v) return "NaN"; if (v === Infinity || v === -Infinity) return (v < 0 ? "-" : "") + "\u221e"; if (pc) v = Number(v) * 100;
      const lo = o.minimumFractionDigits ?? (cur ? 2 : 0), hi = o.maximumFractionDigits ?? Math.max(lo, cur ? 2 : pc ? 0 : 3);
      let [w, f] = typeof v === "bigint" ? [String(v < 0 ? -v : v), ""] : Math.abs(v).toFixed(Math.min(hi, 20)).split("."); f = f || ""; while (f.length > lo && f.endsWith("0")) f = f.slice(0, -1);
      w = w.padStart(o.minimumIntegerDigits || 1, "0"); if (o.useGrouping !== false) w = w.replace(/\B(?=(\d{3})+$)/g, ",");
      const neg = v < 0 && /[1-9]/.test(w + f); return (neg ? "-" : "") + (cur ? ({ CAD: "$", USD: "US$", EUR: "\u20ac", GBP: "\u00a3" }[o.currency] || o.currency + "\u00a0") : "") + w + (f ? "." + f : "") + (pc ? "%" : ""); } }
  class PluralRules { constructor(l, o) { this._o = Object.assign({ type: "cardinal" }, o); Object.assign(this, opts(this._o)); }
    select(n) { n = Math.abs(n); if (this._o.type !== "ordinal") return n === 1 ? "one" : "other"; const t = n % 10, h = n % 100; return t === 1 && h !== 11 ? "one" : t === 2 && h !== 12 ? "two" : t === 3 && h !== 13 ? "few" : "other"; } }
  class DateTimeFormat { constructor(l, o) { this._o = Object.assign({}, o); Object.assign(this, opts(this._o)); this.format = this.format.bind(this); }
    format(d) { const o = this._o, t = d === undefined ? new Date() : new Date(d); if (isNaN(t)) throw new RangeError("Invalid time value"); const p2 = n => String(n).padStart(2, "0"), ds = o.dateStyle, has = o.year || o.month || o.day || o.weekday || ds, tm = o.hour || o.minute || o.timeStyle;
      const Y = t.getUTCFullYear(), M = t.getUTCMonth(), D = t.getUTCDate(), long = ds === "full" || ds === "long" || o.month === "long", mid = ds === "medium" || o.month === "short", wd = ds === "full" || o.weekday; let s = "";
      if (has || !tm) s = long || mid ? [(wd ? (o.weekday === "short" ? DAYS[t.getUTCDay()].slice(0, 3) : DAYS[t.getUTCDay()]) : ""), MONTHS[M].slice(0, long || MONTHS[M].length < 5 ? 9 : 3) + (mid && !long && MONTHS[M].length > 4 ? "." : "") + (o.day || ds ? " " + D : ""), o.year || ds ? String(Y) : ""].filter(Boolean).join(", ").replace(/^(\w+\.?), (\d{4})$/, "$1 $2") : Y + "-" + p2(M + 1) + "-" + p2(D);
      if (tm) { const h = t.getUTCHours(); s += (s ? ", " : "") + (o.hour12 === false || o.hourCycle === "h23" ? p2(h) : h % 12 || 12) + ":" + p2(t.getUTCMinutes()) + (o.second || o.timeStyle === "medium" ? ":" + p2(t.getUTCSeconds()) : "") + (o.hour12 === false || o.hourCycle === "h23" ? "" : h < 12 ? " a.m." : " p.m."); }
      return s; } }
  class Collator { constructor(l, o) { this._o = Object.assign({}, o); Object.assign(this, opts(this._o)); this.compare = this.compare.bind(this); }
    compare(a, b) { a = String(a); b = String(b); if (this._o.numeric) { const A = a.split(/(\d+)/), B = b.split(/(\d+)/); for (let i = 0; i < Math.min(A.length, B.length); i++) { const c = i & 1 ? A[i] - B[i] : this._c(A[i], B[i]); if (c) return c < 0 ? -1 : 1; } return Math.sign(A.length - B.length); } return this._c(a, b); }
    _c(a, b) { const f = s => s.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase(), x = f(a), y = f(b); if (x !== y) return x < y ? -1 : 1; if (/^(base|accent)$/.test(this._o.sensitivity || "")) return 0; return a === b ? 0 : a > b ? -1 : 1; } }
  // Nothing can be selected on a drawn page yet: the selection is always empty, and a range has ends but no place on the screen.
  // Editors (CodeMirror) ask for both as they start, and fail whole without them.
  class Range { constructor() { this.setStart(document, 0); this.setEnd(document, 0); }
    setStart(n, o) { this.startContainer = n; this.startOffset = o; } setEnd(n, o) { this.endContainer = n; this.endOffset = o; }
    selectNodeContents(n) { this.setStart(n, 0); this.setEnd(n, n.nodeType === 3 || n.nodeType === 8 ? n.data.length : n.childNodes.length); }
    collapse(start) { if (start) this.setEnd(this.startContainer, this.startOffset); else this.setStart(this.endContainer, this.endOffset); }
    cloneRange() { const r = new Range(); r.setStart(this.startContainer, this.startOffset); r.setEnd(this.endContainer, this.endOffset); return r; }
    get collapsed() { return this.startContainer === this.endContainer && this.startOffset === this.endOffset; }
    getClientRects() { return []; } getBoundingClientRect() { return { x: 0, y: 0, left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0 }; } detach() {}
    createContextualFragment(h) { const t = document.createElement("template"); t.innerHTML = h; return t.content; }
    toString() { return this.startContainer === this.endContainer && this.startContainer.data !== undefined ? this.startContainer.data.slice(this.startOffset, this.endOffset) : ""; } }
  const selection = { anchorNode: null, anchorOffset: 0, focusNode: null, focusOffset: 0, rangeCount: 0, isCollapsed: true, type: "None", toString: () => "", getRangeAt() { throw new DOMException("nothing is selected", "IndexSizeError"); } };
  for (const m of ["addRange", "removeRange", "removeAllRanges", "empty", "collapse", "extend", "setBaseAndExtent", "selectAllChildren", "modify"]) selection[m] = () => {};
  const getSelection = () => selection;
  class Window extends EventTarget { constructor() { super(); throw new TypeError("Illegal constructor"); } static [Symbol.hasInstance](x) { return x === G; } }
  const Intl = { NumberFormat, PluralRules, DateTimeFormat, Collator, getCanonicalLocales: l => [].concat(l || []) };
  for (const C of [NumberFormat, PluralRules, DateTimeFormat, Collator]) C.supportedLocalesOf = l => [].concat(l || []);
  Object.defineProperty(Number.prototype, "toLocaleString", { value: function (l, o) { return new NumberFormat(l, o).format(+this); }, writable: true, configurable: true });
  Object.defineProperty(String.prototype, "localeCompare", { value: function (b, l, o) { return new Collator(l, o).compare(this, b); }, writable: true, configurable: true });
  Object.defineProperty(Date.prototype, "toLocaleDateString", { value: function (l, o) { return new DateTimeFormat(l, o).format(this); }, writable: true, configurable: true });
  const location = {
    get href() { return String(__url); },
    get protocol() { return (/^[a-z]+:/i.exec(__url) || ["about:"])[0]; }, get ancestorOrigins() { return []; },
    get host() { return (/^[a-z]+:\/\/([^/?#]*)/i.exec(__url) || ["", ""])[1]; },
    get hostname() { return this.host.split(":")[0]; },
    get port() { return this.host.split(":")[1] || ""; },
    get pathname() { return (/^[a-z]+:\/\/[^/?#]*([^?#]*)/i.exec(__url) || ["", "/"])[1] || "/"; },
    get search() { return (/\?[^#]*/.exec(__url) || [""])[0]; },
    get hash() { return (/#.*$/.exec(__url) || [""])[0]; },
    get origin() { return this.protocol + "//" + this.host; },
    set href(v) { navigate(v); },
    toString() { return this.href; }, assign(u) { navigate(u); }, replace(u) { navigate(u); }, reload() {},
  };
  // 26.6.0: where a script sent the page (location.href = ..., assign, replace, form.submit() of a GET form). The last one
  // wins; Blackcomb follows it once the page comes back (data-jt-go). Only http and https: a javascript: or data: address
  // goes nowhere.
  let go = null;
  function navigate(u) { const r = resolve(u); if (/^https?:/i.test(r)) go = r; else D.log("navigation to " + r.slice(0, 40) + " not followed"); }
  function submit_get(f) {   // a GET form's address with its fields, as a browser builds it; a POST one is not followed yet
    if (String(D.attr(f._h, "method") || "get").toLowerCase() !== "get") { D.log("a script submitted a POST form; not followed"); return; }
    const q = [];
    for (const c of f.querySelectorAll("input,select,textarea")) {
      const n = D.attr(c._h, "name"), t = String(D.attr(c._h, "type") || "").toLowerCase();
      if (!n || D.attr(c._h, "disabled") !== null || /^(submit|button|reset|image|file)$/.test(t)) continue;
      if (/^(checkbox|radio)$/.test(t) && D.attr(c._h, "checked") === null) continue;
      const v = D.tag(c._h) === "select" ? ((c.querySelector("option[selected]") || c.querySelector("option") || { value: "" }).value) : (/^(checkbox|radio)$/.test(t) && D.attr(c._h, "value") === null ? "on" : c.value);
      q.push(encodeURIComponent(n).replace(/%20/g, "+") + "=" + encodeURIComponent(v).replace(/%20/g, "+"));
    }
    navigate((D.attr(f._h, "action") || String(__url)).replace(/[?#].*$/, "") + "?" + q.join("&"));
  }
  function media(q) {   // a light screen, no motion preference, innerWidth by innerHeight; "and" joins, "," or "not" are read plainly
    return q.split(",").some(part => { let not = /^\s*not\s/.test(part); const ok = (part.match(/\(([^)]*)\)/g) || []).every(f => {
      const m = /\(\s*([a-z-]+)\s*(?::\s*([^)]*))?\)/.exec(f); if (!m) return false;
      const k = m[1], v = (m[2] || "").trim(), px = parseFloat(v) * (v.endsWith("em") ? 16 : 1);
      if (k === "prefers-color-scheme") return v === "light";
      if (k === "prefers-reduced-motion") return v === "no-preference";
      if (k === "min-width") return G.innerWidth >= px; if (k === "max-width") return G.innerWidth <= px;
      if (k === "min-height") return G.innerHeight >= px; if (k === "max-height") return G.innerHeight <= px;
      if (k === "orientation") return v === "landscape"; if (k === "hover" || k === "pointer") return v !== "none";
      return false; }); return not ? !ok : ok; });
  }
  function addTimer(fn, ms, args, repeat) {
    if (typeof fn !== "function") return 0;
    const id = seq++;
    timers.push({ id, at: clock + Math.max(0, +ms || 0), fn, args, repeat: repeat ? Math.max(1, +ms || 0) : 0, n: seq, runs: 0 });
    return id;
  }
  // what a message or structuredClone copies; what is handed over (a port, a buffer) goes as it is
  const clone = (v, list) => { const seen = new Map(list.map(x => [x, x])), c = x => { if (typeof x === "function" || typeof x === "symbol") throw new DOMException("could not be cloned", "DataCloneError"); if (x === null || typeof x !== "object") return x; if (seen.has(x)) return seen.get(x);
      let o; if (x instanceof Date) return new Date(+x); if (x instanceof RegExp) return new RegExp(x); if (x instanceof ArrayBuffer) return x.slice(0); if (ArrayBuffer.isView(x)) return new x.constructor(x);
      if (x instanceof Map) { seen.set(x, o = new Map()); for (const [k, v] of x) o.set(c(k), c(v)); } else if (x instanceof Set) { seen.set(x, o = new Set()); for (const v of x) o.add(c(v)); }
      else { seen.set(x, o = Array.isArray(x) ? [] : {}); for (const k of Object.keys(x)) o[k] = c(x[k]); } return o; }; return c(v); };
  const store = () => { const m = new Map(); return {
    getItem: k => m.has(String(k)) ? m.get(String(k)) : null, setItem: (k, v) => void m.set(String(k), String(v)),
    removeItem: k => void m.delete(String(k)), clear: () => m.clear(), key: i => [...m.keys()][i] ?? null, get length() { return m.size; } }; };
  // 30.60.1: performance.timing and the marks. The page is here before its scripts are, so all of its fetch reads as the start
  const T0 = Date.now(), TIMING = { navigationStart: T0, unloadEventStart: 0, unloadEventEnd: 0, redirectStart: 0, redirectEnd: 0, fetchStart: T0, domainLookupStart: T0, domainLookupEnd: T0, connectStart: T0, connectEnd: T0, secureConnectionStart: 0,
    requestStart: T0, responseStart: T0, responseEnd: T0, domLoading: T0, domInteractive: 0, domContentLoadedEventStart: 0, domContentLoadedEventEnd: 0, domComplete: 0, loadEventStart: 0, loadEventEnd: 0 };
  const reached = (...k) => { for (const x of k) TIMING[x] = T0 + Math.round(now()); };
  let marks = [];
  const entry = (entryType, name, startTime, duration, detail) => { const e = { name: String(name), entryType, startTime, duration, detail: detail === undefined ? null : detail, toJSON() { return { name: this.name, entryType, startTime, duration }; } }; marks.push(e); if (marks.length > 2000) marks.shift(); return e; };   // the newest are kept: what a measure names
  const markAt = m => { if (typeof m === "number") return m; for (let i = marks.length; i--;) if (marks[i].entryType === "mark" && marks[i].name === String(m)) return marks[i].startTime; if (TIMING[m]) return TIMING[m] - T0; throw new DOMException("no mark named " + m, "SyntaxError"); };
  const PERF = Object.assign(new EventTarget(), { now, timeOrigin: T0, timing: TIMING, navigation: { type: 0, redirectCount: 0 },
    mark: (n, o) => entry("mark", n, o && o.startTime !== undefined ? +o.startTime : now(), 0, o && o.detail),
    measure(n, a, b) { const o = a && typeof a === "object" ? a : { start: a, end: b }, from = o.start === undefined ? 0 : markAt(o.start), to = o.end !== undefined ? markAt(o.end) : o.duration !== undefined ? from + o.duration : now(); return entry("measure", n, from, to - from, o.detail); },
    clearMarks(n) { marks = marks.filter(e => e.entryType !== "mark" || n !== undefined && e.name !== String(n)); }, clearMeasures(n) { marks = marks.filter(e => e.entryType !== "measure" || n !== undefined && e.name !== String(n)); },
    getEntries: () => marks.slice().sort((a, b) => a.startTime - b.startTime), getEntriesByType: t => PERF.getEntries().filter(e => e.entryType === t), getEntriesByName: (n, t) => PERF.getEntries().filter(e => e.name === String(n) && (t === undefined || e.entryType === t)),
    clearResourceTimings() {}, setResourceTimingBufferSize() {}, toJSON: () => ({ timeOrigin: T0, timing: TIMING }) });
  const doc = Object.create(Document.prototype);
  Object.defineProperty(doc, "_h", { value: 0 });
  wrap.set(0, doc);
  const document = doc;
  const win = {
    window: G, self: G, globalThis: G, document, location, top: G, parent: G, frames: G,
    navigator: { userAgent: "Mozilla/5.0 (Joshua Tree; arm64) Blackcomb/26 QuickJS", language: "en-CA", languages: ["en-CA", "en"], platform: "Joshua Tree", onLine: true, cookieEnabled: true, sendBeacon: () => false, hardwareConcurrency: 1, maxTouchPoints: 0, vendor: "", doNotTrack: "1" },
    screen: { width: 1920, height: 1080, availWidth: 1920, availHeight: 1080, colorDepth: 24 },
    innerWidth: 784, innerHeight: 600, outerWidth: 784, outerHeight: 600, devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
    Node, Element, HTMLElement, HTMLCanvasElement, customElements, ShadowRoot, Text, Comment, CDATASection, ProcessingInstruction, CharacterData, Document, DocumentFragment, Event, CustomEvent, ErrorEvent, MessageEvent, MessagePort, MessageChannel, EventTarget, UIEvent, MouseEvent, PointerEvent, WheelEvent, KeyboardEvent, InputEvent, FocusEvent, SubmitEvent,
    setTimeout: (f, ms, ...a) => addTimer(f, ms, a, false), setInterval: (f, ms, ...a) => addTimer(f, ms, a, true),
    clearTimeout: id => { timers = timers.filter(t => t.id !== id); }, clearInterval: id => { timers = timers.filter(t => t.id !== id); },
    // a page that draws in 3D gets two frames in a run that ends (one when it stays up), and the rest wait for __step
    requestAnimationFrame: f => { if (typeof f !== "function") return 0; if (live) { rafs.push({ id: seq, f }); return seq++; }
      const id = addTimer(() => { if (gls.length && ++frames > (G.__stay ? 1 : 2)) rafs.push({ id, f }); else f(clock); }, 16, [], false); return id; },
    cancelAnimationFrame: id => { timers = timers.filter(t => t.id !== id); for (const r of rafs) if (r.id === id) r.f = null; },
    queueMicrotask: f => Promise.resolve().then(f),
    getComputedStyle: el => el.style, matchMedia: q => ({ matches: media(String(q)), media: String(q), addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {} }),
    localStorage: store(), sessionStorage: store(), URL, URLSearchParams, fetch, Headers, Request, Response, Blob, AbortController, AbortSignal, DOMException, TextEncoder, TextDecoder,
    crypto: { getRandomValues(a) { if (!ArrayBuffer.isView(a) || a instanceof Float32Array || a instanceof Float64Array || a instanceof DataView) throw new DOMException("not an integer array", "TypeMismatchError"); if (a.byteLength > 65536) throw new DOMException("more than 65536 bytes", "QuotaExceededError"); new Uint8Array(a.buffer, a.byteOffset, a.byteLength).set(new Uint8Array(D0.random(a.byteLength))); return a; },
      randomUUID() { const b = this.getRandomValues(new Uint8Array(16)); b[6] = b[6] & 15 | 64; b[8] = b[8] & 63 | 128; const h = [...b].map(x => x.toString(16).padStart(2, "0")).join(""); return h.slice(0, 8) + "-" + h.slice(8, 12) + "-" + h.slice(12, 16) + "-" + h.slice(16, 20) + "-" + h.slice(20); } },
    Intl, Range, Window, getSelection, ...kinds, Image, MutationObserver, IntersectionObserver, ResizeObserver, NodeFilter, TreeWalker, CSSStyleSheet, isSecureContext: String(__url).startsWith("https:"), origin: location.origin,
    history: { length: 1, state: null, scrollRestoration: "auto", pushState(s) { this.state = s; }, replaceState(s) { this.state = s; }, back() {}, forward() {}, go() {} },
    structuredClone: (v, o) => clone(v, handed(o)),
    requestIdleCallback: f => addTimer(() => f({ didTimeout: false, timeRemaining: () => 10 }), 1, [], false), cancelIdleCallback: id => { timers = timers.filter(t => t.id !== id); },
    console: { log: D.log, info: D.log, warn: D.log, error: D.log, debug: D.log, trace: D.log, dir: D.log, table: D.log, group() {}, groupEnd() {}, time() {}, timeEnd() {}, assert(c, ...m) { if (!c) D.log("assertion failed", ...m); } },
    performance: PERF,
    postMessage(v, to, list) {   // 30.60.1: the page to itself; to is "*", "/" or an address, or the options
      const o = to && typeof to === "object" ? to : { targetOrigin: to, transfer: list }, at = o.targetOrigin === undefined ? "/" : String(o.targetOrigin), l = handed(o), data = clone(v, l);
      if (at !== "*" && at !== "/") { let u; try { u = new URL(at); } catch (x) { throw new DOMException("not an origin: " + at, "SyntaxError"); } if (u.origin !== location.origin) return; }
      addTimer(() => G.dispatchEvent(new MessageEvent("message", { data, origin: location.origin, source: G, ports: l.filter(x => x instanceof MessagePort) })), 0, [], false); },
    alert: m => D.log("alert: " + m), confirm: () => false, prompt: () => null,
    scrollTo() {}, scrollBy() {}, scroll() {}, focus() {}, blur() {}, open: () => null, close() {}, print() {},
    atob: s => { const A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; let o = "", b = 0, n = 0;
      for (const c of String(s).replace(/[\s=]/g, "")) { const v = A.indexOf(c); if (v < 0) throw new Error("InvalidCharacterError"); b = b << 6 | v; n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode(b >> n & 255); } } return o; },
    btoa: s => { const A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; s = String(s); let o = "";
      for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), c = s.charCodeAt(i + 2), n = a << 16 | (b || 0) << 8 | (c || 0);
        o += A[n >> 18 & 63] + A[n >> 12 & 63] + (i + 1 < s.length ? A[n >> 6 & 63] : "=") + (i + 2 < s.length ? A[n & 63] : "="); } return o; },
    CSS: { escape: cssEscape, supports: () => false },
  };
  for (const k of Object.keys(win)) Object.defineProperty(G, k, Object.getOwnPropertyDescriptor(win, k));
  Object.setPrototypeOf(G, Window.prototype);   // 30.60.1: a window is an EventTarget, and polyfills wrap its methods where they are inherited from
  Object.defineProperty(G, "location", { get() { return location; }, set(v) { navigate(v); }, configurable: true });   // 26.6.0: window.location = ...
  for (const m of ["addEventListener", "removeEventListener", "dispatchEvent"]) G[m] = (...a) => EventTarget.prototype[m].apply(G, a);   // 26.23.0: called bare, too: addEventListener("load", f)

  // ---- the run, called from jsdom.c ----
  G.__before = h => { current = node(h); dsd(0); sweep(0, false, true); return true; };   // what the parser added since: declared shadow roots (26.15.0) first, so a host has its root when it upgrades (26.14.0)
  G.__after = () => { current = null; return true; };
  G.__parsed = () => {   // the page is whole: deferred scripts and modules run after this and before DOMContentLoaded
    dsd(0); sweep(0, false, true);
    state = "interactive"; reached("domInteractive");
    document.dispatchEvent(new Event("readystatechange"));
    return true;
  };
  G.__loaded = () => {
    dsd(0); sweep(0, false, true);
    reached("domContentLoadedEventStart"); document.dispatchEvent(new Event("DOMContentLoaded", { bubbles: true })); reached("domContentLoadedEventEnd");
    state = "complete"; reached("domComplete");
    document.dispatchEvent(new Event("readystatechange"));
    reached("loadEventStart"); G.dispatchEvent(new Event("load")); reached("loadEventEnd");
    return true;
  };
  // 26.4.0: a click the browser sends back, by element number (document order, as __stamp numbered them) or, from the
  // host's checks, a selector. 1 when the page's scripts prevented its default action (a link not followed).
  G.__event = line => {
    const tab = line.indexOf("\t"), spec = tab < 0 ? line : line.slice(0, tab);
    const els = live && sent || drawn(0, []);   // 26.15.0: numbered as drawn, shadow trees and slots composed, as __stamp numbers them
    const h = /^\d+$/.test(spec) ? els[+spec] : (() => { const e = document.querySelector(spec); return e ? e._h : undefined; })();
    if (h === undefined) { D.log("event on element " + spec + " that is not there"); return false; }
    const t = node(h);
    if (tab >= 0) {   // 26.7.0: "TARGET<TAB>TEXT", text typed into a field (% escapes undone): its value, then input and change, as a person typing then leaving it
      let v = line.slice(tab + 1); try { v = decodeURIComponent(v.replace(/%(?![0-9A-Fa-f]{2})/g, "%25")); } catch (x) {}
      t.value = v;
      t.dispatchEvent(new InputEvent("input", { bubbles: true, composed: true, data: v, inputType: "insertText" }));
      t.dispatchEvent(new Event("change", { bubbles: true }));
      return false;
    }
    for (const type of ["mousedown", "mouseup"]) t.dispatchEvent(new Event(type, { bubbles: true, cancelable: true, composed: true }));
    const e = new Event("click", { bubbles: true, cancelable: true, composed: true });
    const tag = D.tag(h), box = tag === "input" && /^(checkbox|radio)$/i.test(D.attr(h, "type") || "");
    const was = box && D.attr(h, "checked") !== null;
    const radio = box && /^radio$/i.test(D.attr(h, "type") || ""), name = D.attr(h, "name");
    const group = radio && name !== null ? [...(t.form || document).querySelectorAll("input")].filter(r => r !== t && /^radio$/i.test(D.attr(r._h, "type") || "") && D.attr(r._h, "name") === name && r.form === t.form) : [];
    const had = group.filter(r => r.checked);
    if (box) { t.checked = radio ? true : !was; for (const r of group) r.checked = false; }   // a box flips, a radio is picked and its group lets go, before the listeners hear it
    t.dispatchEvent(e);
    if (box && e.defaultPrevented) { t.checked = was; for (const r of had) r.checked = true; }
    if (radio && was) return e.defaultPrevented;   // a radio already picked: nothing changed, no change event
    if (box && !e.defaultPrevented) { t.dispatchEvent(new Event("input", { bubbles: true, composed: true })); t.dispatchEvent(new Event("change", { bubbles: true })); }
    // 26.6.0: a submit button's click, not prevented, submits its form: the form hears submit, and a listener that
    // prevents it keeps the page (a form handled in the page, as most are now); else a GET form goes to its address
    const sb = node(h).closest("button,input"), ty = sb ? String(D.attr(sb._h, "type") || (D.tag(sb._h) === "button" ? "submit" : "")).toLowerCase() : "";
    if (!e.defaultPrevented && sb && (ty === "submit" || ty === "image") && sb.form) {
      const se = new Event("submit", { bubbles: true, cancelable: true });
      sb.form.dispatchEvent(se);
      if (se.defaultPrevented) return true;
      submit_get(sb.form);
    }
    return e.defaultPrevented;
  };
  let sent = null;   // the elements as they were last numbered: a page that stays up may have changed since the person saw it
  const stays = () => !!G.__stay && (gls.length > 0 || G.__mods > 0);   // 26.25.0: a page in 3D, or one built of modules, whose start is too long to go through again at each click
  G.__unstamp = () => { const head = undo && undo.head; uncompose(); if (head) for (const e of head) D0.remove(e); return true; };
  G.__stamp = prevented => {   // before the page goes back: every element numbered when anything listens for clicks
    undo = stays() ? { kids: new Map(), css: [], head: [] } : null;
    const root0 = document.documentElement;
    if (go && root0) D.setattr(root0._h, "data-jt-go", go);   // 26.6.0: where a script sent the page
    if (wheelish && gls.length && root0) D0.setattr(root0._h, "data-jt-wheel", "1");   // 26.23.0: over its canvas the wheel is the page's
    let stamped = false;
    if (clickish || document.querySelector("[onclick],[oninput],[onchange],[onsubmit]")) {
      let n = 0; sent = drawn(0, []); for (const h of sent) D0.setattr(h, "data-jt-n", String(n++));
      const root = document.documentElement;
      if (root) { D.setattr(root._h, "data-jt-click", "1"); if (prevented) D0.setattr(root._h, "data-jt-prevented", "1"); else D0.rmattr(root._h, "data-jt-prevented"); }
      stamped = true;
    }
    for (const s of adopted.get(0) || []) if (s && s._t && document.documentElement) { const e = D0.element("style"); D0.settext(e, s._t); D0.insert((document.head || document.documentElement)._h, e, -1); if (undo) undo.head.push(e); }
    const lift = raise();
    if (shadowOf.size) try { compose(); } catch (x) { report(x); }   // 26.15.0: after the numbers, which follow the drawn order compose() makes; a page too deep for it still goes back
    lift();
    return stamped;
  };
  G.__tick = () => {   // the earliest timer, then the clock is its time
    if (!timers.length) return false;
    let k = 0; for (let i = 1; i < timers.length; i++) if (timers[i].at < timers[k].at || timers[i].at === timers[k].at && timers[i].n < timers[k].n) k = i;
    const t = timers[k], stay = stays();
    if (stay && t.at > (gls.length ? glAt + 100 : 3000)) return false;   // the rest in real time, once the page is up
    clock = Math.max(clock, t.at);
    if (t.repeat && (stay || ++t.runs < 50)) { t.at += t.repeat; t.n = seq++; } else timers.splice(k, 1);   // an interval runs 50 times at most
    try { t.fn(...t.args); } catch (x) { report(x); }
    return true;
  };
  // ---- a page that stays up (26.23.0) ----
  G.__golive = () => { if (!stays() || gls.length && shadowOf.size) return false; liveBase = clock; liveMs = D0.ms(); live = true; return true; };
  G.__step = frame => {   // every timer that is due, then, when the last picture has been shown, the next frame: ms until there is more to do
    clock = now();
    for (const t of timers.filter(t => t.at <= clock).sort((a, b) => a.at - b.at || a.n - b.n)) {
      if (!timers.includes(t)) continue;
      if (t.repeat) { t.at = Math.max(t.at + t.repeat, clock); t.n = seq++; } else timers.splice(timers.indexOf(t), 1);
      try { t.fn(...t.args); } catch (x) { report(x); }
    }
    if (frame && rafs.length) { const r = rafs; rafs = []; for (const c of r) if (c.f) try { c.f(clock); } catch (x) { report(x); } }
    let ms = rafs.length ? 0 : 1000; for (const t of timers) ms = Math.min(ms, Math.max(0, t.at - clock));
    return Math.ceil(ms);
  };
  // what the person does, a line each: "V w h scroll" the view, "C k x y w h" where canvas k is on the page, "P d|m|u x y buttons"
  // the mouse (page px), "W x y dy" the wheel, "K d|u key|code" a key
  let held = null, lastX = 0, lastY = 0;
  const under = (x, y) => { let best = null; for (const c of gls) { const r = rects.get(c._c); if (r && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h && D.parent(c.canvas._h) >= 0) best = c.canvas; } return best || document.body || document.documentElement; };
  G.__input = line => {
    clock = now();
    const [op, ...a] = line.split(" "), n = a.map(Number);
    if (op === "V") {
      const sized = n[0] !== G.innerWidth || n[1] !== G.innerHeight, moved = n[2] !== G.scrollY;
      G.innerWidth = G.outerWidth = n[0]; G.innerHeight = G.outerHeight = n[1]; G.scrollY = G.pageYOffset = n[2];
      if (sized) G.dispatchEvent(new Event("resize")); if (moved) document.dispatchEvent(new Event("scroll", { bubbles: true }));
    } else if (op === "C") rects.set(n[0], { x: n[1], y: n[2], w: n[3], h: n[4] });
    else if (op === "P") {
      const x = n[1], y = n[2], t = under(x, y), b = n[3], what = a[0];
      const i = { bubbles: true, cancelable: true, composed: true, clientX: x - G.scrollX, clientY: y - G.scrollY, movementX: x - lastX, movementY: y - lastY, button: what === "m" ? -1 : 0, buttons: b, pointerId: 1, pointerType: "mouse", isPrimary: true, pressure: b ? .5 : 0, width: 1, height: 1, detail: what === "m" ? 0 : 1 };
      const go = (k, to) => { const p = new PointerEvent("pointer" + k, i); to.dispatchEvent(p); to.dispatchEvent(new MouseEvent("mouse" + k, Object.assign({}, i, { button: 0 }))); };
      lastX = x; lastY = y;
      if (what === "d") { held = t; go("down", t); }
      else if (what === "m") go("move", held || t);
      else { const h = held || t; held = null; go("up", h); if (h === t) t.dispatchEvent(new PointerEvent("click", Object.assign({}, i, { button: 0 }))); }
    } else if (op === "W") under(n[0], n[1]).dispatchEvent(new WheelEvent("wheel", { bubbles: true, cancelable: true, composed: true, clientX: n[0] - G.scrollX, clientY: n[1] - G.scrollY, deltaY: n[2] }));
    else if (op === "K") { const [key, code] = line.slice(4).split("|"); (document.body || document).dispatchEvent(new KeyboardEvent(a[0] === "d" ? "keydown" : "keyup", { bubbles: true, cancelable: true, composed: true, key: key === "Space" ? " " : key, code })); }
    return true;
  };
  for (const k of ["WebGLRenderingContext", "WebGLBuffer", "WebGLTexture", "WebGLProgram", "WebGLShader", "WebGLFramebuffer", "WebGLRenderbuffer", "WebGLUniformLocation"]) Object.defineProperty(G, k, { get: () => gl()[k], configurable: true });
  delete G.__gl;
  delete G.__dom;
})(globalThis);
