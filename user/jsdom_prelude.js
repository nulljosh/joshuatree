// jsdom_prelude.js (26.2.0): the DOM a page's scripts see, over user/jsdom.c's __dom calls (node numbers in and out).
// Built into user/jsdom_prelude.h by tools/gen/js2c.py. What is here is what the sites Joshua reads ask for first:
// finding, making and moving elements, their text, attributes, classes and inline style, document.write, events
// (listeners and dispatch, with bubbling), timers (a clock that jumps to the next one), and a little of window.
(function (G) {
  "use strict";
  const D0 = __dom, D = Object.create(D0), wrap = new Map();   // 26.14.0: D is __dom with its changes watched for custom elements (below)
  const VOID = new Set(["area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"]);
  function node(h) {
    if (h < 0) return null;
    let o = wrap.get(h);
    if (o) return o;
    const t = D.type(h);
    o = Object.create(h === 0 ? Document.prototype : t === 2 ? Text.prototype : t === 11 ? DocumentFragment.prototype : HTMLElement.prototype);
    Object.defineProperty(o, "_h", { value: h });
    wrap.set(h, o);
    return o;
  }
  const H = n => { if (!n || n._h === undefined) throw new TypeError("not a Node"); return n._h; };
  const camel = s => s.replace(/-([a-z])/g, (_, c) => c.toUpperCase());
  const kebab = s => s.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
  const esc = s => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  function asNodes(args) {   // append, prepend, before, after: strings become text nodes
    const f = D.fragment();
    for (const a of args) D.insert(f, typeof a === "object" && a ? H(a) : D.textnode(String(a)), -1);
    return f;
  }

  // ---- events ----
  class Event {
    constructor(type, init) { init = init || {}; this.type = String(type); this.bubbles = !!init.bubbles; this.cancelable = !!init.cancelable;
      this.defaultPrevented = false; this.target = null; this.currentTarget = null; this._stop = false; this.timeStamp = clock; this.detail = init.detail; }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    stopPropagation() { this._stop = true; }
    stopImmediatePropagation() { this._stop = this._now = true; }
  }
  class CustomEvent extends Event {}
  const listeners = new WeakMap();
  class EventTarget {
    addEventListener(type, fn, opt) {
      if (!fn) return;
      if (CLICKISH.has(type)) clickish = true;
      let m = listeners.get(this); if (!m) listeners.set(this, m = {});
      const l = m[type] || (m[type] = []);
      if (!l.some(x => x.fn === fn)) l.push({ fn, once: !!(opt && opt.once) });
    }
    removeEventListener(type, fn) { const m = listeners.get(this); if (m && m[type]) m[type] = m[type].filter(x => x.fn !== fn); }
    dispatchEvent(e) {
      e.target = this;
      const path = [this];
      if (this._h !== undefined) { for (let p = D.parent(this._h); p >= 0; p = D.parent(p)) path.push(node(p)); if (path[path.length - 1] === document) path.push(G); }
      for (const t of e.bubbles ? path : [this]) {
        e.currentTarget = t;
        const m = listeners.get(t), on = t["on" + e.type];
        if (typeof on === "function") try { if (on.call(t, e) === false) e.preventDefault(); } catch (x) { report(x); }
        for (const l of (m && m[e.type] || []).slice()) {
          if (l.once) t.removeEventListener(e.type, l.fn);
          try { typeof l.fn === "function" ? l.fn.call(t, e) : l.fn.handleEvent(e); } catch (x) { report(x); }
          if (e._now) break;
        }
        if (e._stop) break;
      }
      return !e.defaultPrevented;
    }
  }
  const CLICKISH = new Set(["click", "mousedown", "mouseup", "pointerdown", "pointerup",
    "input", "change", "submit", "keydown", "keyup", "keypress"]);   // 26.7.0: a script watching fields hears typing too
  let clickish = false;   // 26.4.0: some script listens for clicks, so Blackcomb sends them here
  function report(x) { D.log("uncaught " + (x && x.stack ? x + "\n" + x.stack : x)); }

  // ---- nodes ----
  class Node extends EventTarget {
    get nodeType() { const t = D.type(this._h); return this._h === 0 ? 9 : t === 2 ? 3 : t; }
    get nodeName() { const t = this.nodeType; return t === 1 ? D.tag(this._h).toUpperCase() : t === 3 ? "#text" : t === 9 ? "#document" : "#document-fragment"; }
    get parentNode() { return node(D.parent(this._h)); }
    get parentElement() { const p = this.parentNode; return p && p.nodeType === 1 ? p : null; }
    get firstChild() { return node(D.first(this._h)); }
    get lastChild() { return node(D.last(this._h)); }
    get nextSibling() { return node(D.next(this._h)); }
    get previousSibling() { return node(D.prev(this._h)); }
    get childNodes() { const a = []; for (let c = D.first(this._h); c >= 0; c = D.next(c)) a.push(node(c)); return a; }
    get isConnected() { let h = this._h; while (h > 0) h = D.parent(h); return h === 0; }
    get ownerDocument() { return this._h === 0 ? null : document; }
    get textContent() { return this._h === 0 ? null : D.text(this._h); }
    set textContent(s) { D.settext(this._h, s == null ? "" : String(s)); }
    get nodeValue() { return this.nodeType === 3 ? D.text(this._h) : null; }
    set nodeValue(s) { if (this.nodeType === 3) D.settext(this._h, String(s)); }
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
  class CharacterData extends Node {
    get data() { return D.text(this._h); }
    set data(s) { D.settext(this._h, String(s)); }
    get length() { return this.data.length; }
    remove() { D.remove(this._h); }
  }
  class Text extends CharacterData { get wholeText() { return this.data; } }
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
    set innerHTML(s) { while (D.first(this._h) >= 0) D.remove(D.first(this._h)); D.parse(String(s), this._h, -1); }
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
    focus() {} blur() {} scrollIntoView() {}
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
    let o = upgrading; upgrading = null;
    if (o) Object.setPrototypeOf(o, new.target.prototype);
    else { const h = D0.element(def.name); o = Object.create(new.target.prototype); Object.defineProperty(o, "_h", { value: h }); wrap.set(h, o); custom.add(h); done.add(h); }
    return o;
  }
  HTMLElement.prototype = Object.create(Element.prototype, { constructor: { value: HTMLElement, writable: true, configurable: true } });
  const connected = h => { for (let p = h; p >= 0; p = D0.parent(p)) if (p === 0) return true; return false; };
  const each = (h, f) => {   // h and the elements below it as they are now: a callback that changes the tree does not change the list
    const l = D0.type(h) === 1 ? [h] : []; walk(h, c => { l.push(c); }); for (const c of l) f(c);
  };
  const cb = (fn, o, ...a) => { if (typeof fn === "function") try { fn.call(o, ...a); } catch (x) { report(x); } };
  function upgrade(h, parsed) {   // the constructor on an element of a defined name, then its attributes, then connected
    const def = defs.get(D0.tag(h));
    if (!def || done.has(h)) return false;
    const o = node(h);
    // parsed: the page's parser made it after the define, and Chrome's parser runs the constructor before the element
    // has its attributes; an upgrade (at define, innerHTML, a clone) runs it with them
    const keep = parsed ? D0.names(h).map(n => [n, D0.attr(h, n)]) : [];
    for (const [n] of keep) D0.rmattr(h, n);
    upgrading = o;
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
  D.parse = (s, p, ref) => { const r = D0.parse(s, p, ref); sweep(p, false); return r; };   // innerHTML and the like: upgraded at once, in the page or not, as in Chrome
  D.clone = (h, deep) => { const r = D0.clone(h, deep); sweep(r, false); return r; };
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
  const customElements = {
    define(name, C) {
      name = String(name);
      if (!/^[a-z][-.0-9_a-z·À-￿]*-[-.0-9_a-z·À-￿]*$/.test(name)) throw new SyntaxError("'" + name + "' is not a valid custom element name");
      if (typeof C !== "function") throw new TypeError("the constructor is not a function");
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
    if (p >= 0) D.parse(s, p, -1); else D.log("document.write after the page loaded is ignored");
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
    createComment() { return node(D.fragment()); }
    createDocumentFragment() { return node(D.fragment()); }
    createEvent() { return new Event(""); }
    write(...s) { written(s.join("")); }
    writeln(...s) { written(s.join("") + "\n"); }
    open() {} close() {}
    hasFocus() { return true; }
    get activeElement() { return this.body; }
  }

  // ---- window ----
  let state = "loading", cookies = "", clock = 0, timers = [], seq = 1;
  function resolve(u) {
    u = String(u);
    if (/^[a-z][a-z0-9+.-]*:/i.test(u)) return u;
    const base = String(__url), m = /^([a-z]+:\/\/[^/]*)(\/[^?#]*)?/i.exec(base);
    if (!m) return u;
    if (u.startsWith("//")) return base.split(":")[0] + ":" + u;
    if (u.startsWith("/")) return m[1] + u;
    if (u.startsWith("#") || u.startsWith("?")) return base.replace(u[0] === "#" ? /#.*$/ : /[?#].*$/, "") + u;
    return m[1] + (m[2] || "/").replace(/[^/]*$/, "") + u;
  }
  const location = {
    get href() { return String(__url); },
    get protocol() { return (/^[a-z]+:/i.exec(__url) || ["about:"])[0]; },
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
  const store = () => { const m = new Map(); return {
    getItem: k => m.has(String(k)) ? m.get(String(k)) : null, setItem: (k, v) => void m.set(String(k), String(v)),
    removeItem: k => void m.delete(String(k)), clear: () => m.clear(), key: i => [...m.keys()][i] ?? null, get length() { return m.size; } }; };
  const doc = Object.create(Document.prototype);
  Object.defineProperty(doc, "_h", { value: 0 });
  wrap.set(0, doc);
  const document = doc;
  const win = {
    window: G, self: G, globalThis: G, document, location, top: G, parent: G, frames: G,
    navigator: { userAgent: "Mozilla/5.0 (Joshua Tree; arm64) Blackcomb/26 QuickJS", language: "en-CA", languages: ["en-CA", "en"], platform: "Joshua Tree", onLine: true, cookieEnabled: true },
    screen: { width: 1920, height: 1080, availWidth: 1920, availHeight: 1080, colorDepth: 24 },
    innerWidth: 784, innerHeight: 600, outerWidth: 784, outerHeight: 600, devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
    Node, Element, HTMLElement, customElements, Text, Document, DocumentFragment, Event, CustomEvent, EventTarget,
    setTimeout: (f, ms, ...a) => addTimer(f, ms, a, false), setInterval: (f, ms, ...a) => addTimer(f, ms, a, true),
    clearTimeout: id => { timers = timers.filter(t => t.id !== id); }, clearInterval: id => { timers = timers.filter(t => t.id !== id); },
    requestAnimationFrame: f => addTimer(() => f(clock), 16, [], false), cancelAnimationFrame: id => { timers = timers.filter(t => t.id !== id); },
    queueMicrotask: f => Promise.resolve().then(f),
    getComputedStyle: el => el.style, matchMedia: q => ({ matches: media(String(q)), media: String(q), addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {} }),
    localStorage: store(), sessionStorage: store(),
    console: { log: D.log, info: D.log, warn: D.log, error: D.log, debug: D.log, trace: D.log, dir: D.log, table: D.log, group() {}, groupEnd() {}, time() {}, timeEnd() {}, assert(c, ...m) { if (!c) D.log("assertion failed", ...m); } },
    performance: { now: () => clock, mark() {}, measure() {} },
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
  Object.defineProperty(G, "location", { get() { return location; }, set(v) { navigate(v); }, configurable: true });   // 26.6.0: window.location = ...
  for (const m of ["addEventListener", "removeEventListener", "dispatchEvent"]) G[m] = EventTarget.prototype[m];

  // ---- the run, called from jsdom.c ----
  G.__before = h => { current = node(h); sweep(0, false, true); return true; };   // 26.14.0: what the parser added since, upgraded
  G.__after = () => { current = null; return true; };
  G.__loaded = () => {
    sweep(0, false, true);
    state = "interactive";
    document.dispatchEvent(new Event("readystatechange"));
    document.dispatchEvent(new Event("DOMContentLoaded", { bubbles: true }));
    state = "complete";
    document.dispatchEvent(new Event("readystatechange"));
    G.dispatchEvent(new Event("load"));
    return true;
  };
  // 26.4.0: a click the browser sends back, by element number (document order, as __stamp numbered them) or, from the
  // host's checks, a selector. 1 when the page's scripts prevented its default action (a link not followed).
  G.__event = line => {
    const tab = line.indexOf("\t"), spec = tab < 0 ? line : line.slice(0, tab);
    const els = []; walk(0, h => { els.push(h); });
    const h = /^\d+$/.test(spec) ? els[+spec] : (() => { const e = document.querySelector(spec); return e ? e._h : undefined; })();
    if (h === undefined) { D.log("event on element " + spec + " that is not there"); return false; }
    const t = node(h);
    if (tab >= 0) {   // 26.7.0: "TARGET<TAB>TEXT", text typed into a field (% escapes undone): its value, then input and change, as a person typing then leaving it
      let v = line.slice(tab + 1); try { v = decodeURIComponent(v.replace(/%(?![0-9A-Fa-f]{2})/g, "%25")); } catch (x) {}
      t.value = v;
      t.dispatchEvent(new Event("input", { bubbles: true }));
      t.dispatchEvent(new Event("change", { bubbles: true }));
      return false;
    }
    for (const type of ["mousedown", "mouseup"]) t.dispatchEvent(new Event(type, { bubbles: true, cancelable: true }));
    const e = new Event("click", { bubbles: true, cancelable: true });
    const tag = D.tag(h), box = tag === "input" && /^(checkbox|radio)$/i.test(D.attr(h, "type") || "");
    const was = box && D.attr(h, "checked") !== null;
    const radio = box && /^radio$/i.test(D.attr(h, "type") || ""), name = D.attr(h, "name");
    const group = radio && name !== null ? [...(t.form || document).querySelectorAll("input")].filter(r => r !== t && /^radio$/i.test(D.attr(r._h, "type") || "") && D.attr(r._h, "name") === name && r.form === t.form) : [];
    const had = group.filter(r => r.checked);
    if (box) { t.checked = radio ? true : !was; for (const r of group) r.checked = false; }   // a box flips, a radio is picked and its group lets go, before the listeners hear it
    t.dispatchEvent(e);
    if (box && e.defaultPrevented) { t.checked = was; for (const r of had) r.checked = true; }
    if (radio && was) return e.defaultPrevented;   // a radio already picked: nothing changed, no change event
    if (box && !e.defaultPrevented) { t.dispatchEvent(new Event("input", { bubbles: true })); t.dispatchEvent(new Event("change", { bubbles: true })); }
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
  G.__stamp = prevented => {   // before the page goes back: every element numbered when anything listens for clicks
    const root0 = document.documentElement;
    if (go && root0) D.setattr(root0._h, "data-jt-go", go);   // 26.6.0: where a script sent the page
    if (!clickish && !document.querySelector("[onclick],[oninput],[onchange],[onsubmit]")) return false;
    let n = 0; walk(0, h => { D.setattr(h, "data-jt-n", String(n++)); });
    const root = document.documentElement;
    if (root) { D.setattr(root._h, "data-jt-click", "1"); if (prevented) D.setattr(root._h, "data-jt-prevented", "1"); }
    return true;
  };
  G.__tick = () => {   // the earliest timer, then the clock is its time
    if (!timers.length) return false;
    let k = 0; for (let i = 1; i < timers.length; i++) if (timers[i].at < timers[k].at || timers[i].at === timers[k].at && timers[i].n < timers[k].n) k = i;
    const t = timers[k];
    clock = Math.max(clock, t.at);
    if (t.repeat && ++t.runs < 50) { t.at += t.repeat; t.n = seq++; } else timers.splice(k, 1);   // an interval runs 50 times at most
    try { t.fn(...t.args); } catch (x) { report(x); }
    return true;
  };
  delete G.__dom;
})(globalThis);
