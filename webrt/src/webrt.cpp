#include "ultra/net/cors.hpp"
#include "ultra/file_service.hpp"
#include "ultra/thread_pool.hpp"
// ultra::webrt — التطبيق. الـ polyfill نص JS أصيل مُضمّن هنا (مخطوط واحد يُقيَّم عند Install)؛
// المؤقتات C++ أصيلة على Ultra EventLoop. لا استبدال ولا محاكاة.
#include "ultra/webrt/webrt.hpp"
#include "../../core/include/ultra/log.hpp"
#include "../../net/include/ultra/net/net.hpp"
#include "webrt_net_helpers.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace ultra::webrt {

namespace {

// ------------------- أدوات داخلية -------------------
inline std::string Base64EncodeLocal(const std::string& in) {
  static const char* kAlph = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((in.size() + 2) / 3) * 4);
  for (size_t i = 0; i < in.size(); i += 3) {
    const uint32_t b0 = static_cast<unsigned char>(in[i]);
    const uint32_t b1 = (i + 1 < in.size()) ? static_cast<unsigned char>(in[i + 1]) : 0;
    const uint32_t b2 = (i + 2 < in.size()) ? static_cast<unsigned char>(in[i + 2]) : 0;
    const uint32_t n = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlph[(n >> 18) & 63]);
    out.push_back(kAlph[(n >> 12) & 63]);
    out.push_back((i + 1 < in.size()) ? kAlph[(n >> 6) & 63] : '=');
    out.push_back((i + 2 < in.size()) ? kAlph[n & 63] : '=');
  }
  return out;
}

// فك base64 صارم — يرفض الأحرف الخارجة والتبطين الفاسد. false عند الفشل.
inline bool Base64DecodeLocal(const std::string& in, std::string* out) {
  out->clear();
  if (in.empty() || in.size() % 4 != 0) return false;
  if (in.size() > 24u * 1024u * 1024u) return false;
  static const auto de = [] {
    std::array<signed char, 256> table{};
    table.fill(-1);
    const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i)
      table[static_cast<unsigned char>(alphabet[i])] = static_cast<signed char>(i);
    return table;
  }();
  size_t pad = 0;
  if (in[in.size() - 1] == '=') {
    ++pad;
    if (in[in.size() - 2] == '=') ++pad;
  }
  for (size_t i = 0; i < in.size() - pad; ++i)
    if (de[static_cast<unsigned char>(in[i])] < 0) return false;
  if (pad > 0 && (in.size() - pad < 2 ||
                  (pad == 2 && (de[static_cast<unsigned char>(in[in.size() - 3])] & 15)) ||
                  (pad == 1 && (de[static_cast<unsigned char>(in[in.size() - 2])] & 3))))
    return false;
  out->reserve((in.size() / 4) * 3);
  for (size_t i = 0; i < in.size(); i += 4) {
    int v[4];
    bool ok = true;
    for (int j = 0; j < 4; ++j) {
      const unsigned char c = static_cast<unsigned char>(in[i + j]);
      if (c == '=') {
        v[j] = 0;
      } else if (de[c] >= 0)
        v[j] = de[c];
      else {
        ok = false;
        break;
      }
    }
    if (!ok) return false;
    const uint32_t n = (static_cast<uint32_t>(v[0]) << 18) | (static_cast<uint32_t>(v[1]) << 12) |
                       (static_cast<uint32_t>(v[2]) << 6) | static_cast<uint32_t>(v[3]);
    out->push_back(static_cast<char>((n >> 16) & 0xFF));
    if (in[i + 2] != '=') out->push_back(static_cast<char>((n >> 8) & 0xFF));
    if (in[i + 3] != '=') out->push_back(static_cast<char>(n & 0xFF));
  }
  (void)pad;
  return true;
}

inline std::string JsonEscapeLocal(const std::string& in) {
  std::string out;
  out.reserve(in.size() + 16);
  for (const unsigned char c : in) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out;
}

constexpr size_t kStorageQuotaBytes =
    2 * 1024 * 1024;  // سقف localStorage (≈2 MiB مفاتيح+قيم UTF-8)

// حمولة النتيجة إلى JS. blocked≠"" ⇒ رفض CORS قسري قبل تسليم أي جسم/ترويسة للنص البرمجي.
std::string BuildFetchPayload(
    const ultra::net::HttpResponse& r,
    const std::vector<std::pair<std::string, std::string>>& visible_headers,
    const std::string& blocked = {}, const std::string& blocked_reason = {}) {
  std::string out = "{";
  out += "\"transport_ok\":";
  out += r.transport_ok ? "true" : "false";
  out += ",\"status\":" + std::to_string(r.status);
  out += ",\"status_text\":\"" + JsonEscapeLocal(r.status_text) + "\"";
  out += ",\"headers\":[";
  for (size_t i = 0; i < visible_headers.size(); ++i) {
    if (i) out += ",";
    out += "[\"" + JsonEscapeLocal(visible_headers[i].first) + "\",\"" +
           JsonEscapeLocal(visible_headers[i].second) + "\"]";
  }
  out += "]";
  out += ",\"body_b64\":\"" + Base64EncodeLocal(r.body) + "\"";
  out += ",\"final_url\":\"" + JsonEscapeLocal(r.final_url) + "\"";
  out += ",\"redirects\":" + std::to_string(r.redirects);
  out += ",\"blocked\":\"" + JsonEscapeLocal(blocked) + "\"";
  out += ",\"blocked_reason\":\"" + JsonEscapeLocal(blocked_reason) + "\"";
  if (r.error == ultra::net::NetError::kNone) {
    out += ",\"error\":null,\"error_detail\":\"\"";
  } else {
    out += ",\"error\":\"";
    out += ultra::net::NetErrorName(r.error);
    out += "\",\"error_detail\":\"" + JsonEscapeLocal(r.error_detail) + "\"";
  }
  out += "}";
  return out;
}

// ------------------- مضمّن: Web APIs (JavaScript أصيل، بلا اعتماديات خارجية) -------------------
constexpr const char* kWebRuntimeJs = R"JS(
(function () {
  'use strict';

  // ===== atob / btoa — base64 =====
  var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  var B64I = Object.create(null);
  for (var i = 0; i < B64.length; ++i) B64I[B64[i]] = i;

  globalThis.btoa = function btoa(input) {
    input = String(input);
    for (var i = 0; i < input.length; ++i)
      if (input.charCodeAt(i) > 255)
        throw new TypeError('btoa: character out of Latin1 range at index ' + i);
    var out = '';
    for (var j = 0; j < input.length; j += 3) {
      var b0 = input.charCodeAt(j);
      var b1 = j + 1 < input.length ? input.charCodeAt(j + 1) : 0;
      var b2 = j + 2 < input.length ? input.charCodeAt(j + 2) : 0;
      var n = (b0 << 16) | (b1 << 8) | b2;
      out += B64[(n >> 18) & 63] + B64[(n >> 12) & 63] +
             (j + 1 < input.length ? B64[(n >> 6) & 63] : '=') +
             (j + 2 < input.length ? B64[n & 63] : '=');
    }
    return out;
  };

  globalThis.atob = function atob(input) {
    input = String(input).replace(/[\t\n\f\r ]/g, '');   // WHATWG: يُجرّد ASCII whitespace
    if (input.length % 4 !== 0) throw new TypeError('atob: length is not a multiple of 4');
    if (input.length === 0) return '';
    var pad = 0;
    if (input.charCodeAt(input.length - 1) === 61 /* = */) pad++;
    if (input.charCodeAt(input.length - 2) === 61) pad++;
    var core = input.slice(0, input.length - pad);
    for (var k = 0; k < core.length; ++k) {
      var ch = core[k];
      if (ch === '=' || B64I[ch] === undefined)
        throw new TypeError('atob: invalid character at index ' + k);
    }
    var out = '';
    for (var p = 0; p < core.length; p += 4) {
      var e0 = B64I[core[p]];
      var e1 = B64I[core[p + 1]];
      var e2 = p + 2 < core.length ? B64I[core[p + 2]] : 0;
      var e3 = p + 3 < core.length ? B64I[core[p + 3]] : 0;
      var m = (e0 << 18) | (e1 << 12) | (e2 << 6) | e3;
      out += String.fromCharCode((m >> 16) & 255);
      if (p + 2 < core.length) out += String.fromCharCode((m >> 8) & 255);
      if (p + 3 < core.length) out += String.fromCharCode(m & 255);
    }
    return out;
  };

  // ===== TextEncoder / TextDecoder — UTF-8 =====
  globalThis.TextEncoder = class TextEncoder {
    constructor() { this.encoding = 'utf-8'; }
    encode(input) {
      input = String(input);
      var bytes = [];
      for (var i = 0; i < input.length; ++i) {
        var cp = input.charCodeAt(i);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < input.length) {
          var lo = input.charCodeAt(i + 1);
          if (lo >= 0xDC00 && lo <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            ++i;
          }
        }
        if (cp < 0x80) bytes.push(cp);
        else if (cp < 0x800) bytes.push(0xC0 | (cp >> 6), 0x80 | (cp & 0x3F));
        else if (cp < 0x10000) bytes.push(0xE0 | (cp >> 12), 0x80 | ((cp >> 6) & 0x3F), 0x80 | (cp & 0x3F));
        else bytes.push(0xF0 | (cp >> 18), 0x80 | ((cp >> 12) & 0x3F), 0x80 | ((cp >> 6) & 0x3F), 0x80 | (cp & 0x3F));
      }
      return new Uint8Array(bytes);
    }
  };

  globalThis.TextDecoder = class TextDecoder {
    constructor(label) {
      var l = String(label === undefined ? 'utf-8' : label).toLowerCase().replace(/^\s+|\s+$/g, '');
      if (l !== 'utf-8' && l !== 'utf8' && l !== 'unicode-1-1-utf-8')
        throw new RangeError("TextDecoder: encoding '" + l + "' is not supported (Ultra WebRuntime supports utf-8 only)");
      this.encoding = 'utf-8';
      this.fatal = false;
      this.ignoreBOM = false;
    }
    decode(input) {
      var bytes = input === undefined ? new Uint8Array(0)
                : input instanceof Uint8Array ? input
                : ArrayBuffer.isView(input) ? new Uint8Array(input.buffer, input.byteOffset, input.byteLength)
                : new Uint8Array(0);
      var out = '';
      var i = 0;
      while (i < bytes.length) {
        var b0 = bytes[i];
        var cp = 0, len = 0;
        if (b0 < 0x80) { cp = b0; len = 1; }
        else if ((b0 & 0xE0) === 0xC0) { cp = b0 & 0x1F; len = 2; }
        else if ((b0 & 0xF0) === 0xE0) { cp = b0 & 0x0F; len = 3; }
        else if ((b0 & 0xF8) === 0xF0) { cp = b0 & 0x07; len = 4; }
        else { out += '�'; ++i; continue; }
        var ok = len === 1;
        if (len > 1) {
          ok = true;
          for (var k = 1; k < len; ++k) {
            var bk = bytes[i + k];
            if (bk === undefined || (bk & 0xC0) !== 0x80) { ok = false; break; }
          }
        }
        if (!ok) { out += '�'; ++i; continue; }
        for (var k2 = 1; k2 < len; ++k2) cp = (cp << 6) | (bytes[i + k2] & 0x3F);
        var overlong = (len === 2 && cp < 0x80) || (len === 3 && cp < 0x800) || (len === 4 && cp < 0x10000);
        if (overlong || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) { out += '�'; ++i; continue; }
        if (cp >= 0x10000) {
          cp -= 0x10000;
          out += String.fromCharCode(0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
        } else {
          out += String.fromCharCode(cp);
        }
        i += len;
      }
      return out;
    }
  };

  // ===== URL — مجموعة فرعية مُعلنة: URLs مطلقة فقط =====
  // غير مدعوم (يُرمى TypeError): تحليل نسبي بقاعدة، IDNA/punycode، تطبيع percent-encoding،
  // ترميز تلقائي للمسارات الفارغة في المخططات غير الخاصة. هذا موثّق في webrt.hpp.
  var URL_RE = /^([A-Za-z][A-Za-z0-9+.-]*):(\/\/[^\/?#]*)?([^?#]*)?(\?[^#]*)?(#[^]*)?$/;
  globalThis.URL = class URL {
    constructor(input, base) {
      if (base !== undefined)
        throw new TypeError('URL: base resolution is NOT IMPLEMENTED in Ultra WebRuntime (absolute URLs only)');
      var raw = String(input);
      var m = URL_RE.exec(raw);
      if (!m) throw new TypeError("Invalid URL: '" + raw + "'");
      var scheme = m[1].toLowerCase();
      var authorityPart = m[2] || '';
      var path = m[3] || '';
      this.protocol = scheme + ':';
      this.hash = m[5] || '';
      this.search = m[4] || '';

      if (authorityPart === '') {
        // مخطط بلا authority (mailto:… / data:… / urn:…)
        if (path === '') throw new TypeError("Invalid URL: '" + raw + "'");
        this.username = ''; this.password = ''; this.host = ''; this.hostname = ''; this.port = '';
        this.pathname = path;
        this.origin = 'null';
        this.href = this.protocol + path + this.search + this.hash;
        return;
      }
      var authority = authorityPart.slice(2);
      var rawUserinfo = null;
      var at = authority.lastIndexOf('@');
      if (at >= 0) { rawUserinfo = authority.slice(0, at); authority = authority.slice(at + 1); }

      var hostname = authority, port = '';
      var v6 = /^\[([0-9A-Fa-f:.]+)\](?::([0-9]*))?$/.exec(authority);
      if (v6) {
        hostname = '[' + v6[1] + ']';
        port = v6[2] || '';
      } else {
        var ci = authority.lastIndexOf(':');
        if (ci >= 0) {
          if (!/^[0-9]+$/.test(authority.slice(ci + 1)))
            throw new TypeError("Invalid URL (bad port): '" + raw + "'");
          hostname = authority.slice(0, ci);
          port = authority.slice(ci + 1);
        }
      }
      if (!hostname) throw new TypeError("Invalid URL (empty host): '" + raw + "'");
      if (port !== '' && Number(port) > 65535)
        throw new TypeError("Invalid URL (port out of range): '" + raw + "'");

      this.hostname = hostname.toLowerCase();
      this.port = port;
      this.host = this.hostname + (this.port !== '' ? ':' + this.port : '');
      if (rawUserinfo !== null) {
        var colon = rawUserinfo.indexOf(':');
        var rawUser = colon < 0 ? rawUserinfo : rawUserinfo.slice(0, colon);
        var rawPass = colon < 0 ? '' : rawUserinfo.slice(colon + 1);
        try { this.username = decodeURIComponent(rawUser); } catch (e) { this.username = rawUser; }
        try { this.password = decodeURIComponent(rawPass); } catch (e) { this.password = rawPass; }
      } else { this.username = ''; this.password = ''; }

      var special = (scheme === 'http' || scheme === 'https' || scheme === 'ws' || scheme === 'wss' ||
                     scheme === 'ftp' || scheme === 'file');
      this.pathname = path === '' && special ? '/' : path;
      this.origin = special ? this.protocol + '//' + this.host : 'null';
      var ui = rawUserinfo !== null
        ? (this.username + (this.password !== '' || rawUserinfo.indexOf(':') >= 0 ? ':' + this.password : '') + '@')
        : '';
      this.href = this.protocol + '//' + ui + this.host + this.pathname + this.search + this.hash;
    }
    toString() { return this.href; }
    toJSON() { return this.href; }
  };


  // ===== Headers (مجموعة جزئية صادقة) =====
  function hdrLower(n) { return String(n).toLowerCase(); }
  globalThis.Headers = class Headers {
    constructor(init) {
      this._map = Object.create(null);
      if (!init) return;
      var i, ks;
      if (Array.isArray(init)) {
        for (i = 0; i < init.length; ++i)
          if (init[i] && init[i].length >= 2) this.append(String(init[i][0]), String(init[i][1]));
      } else if (typeof init === 'object') {
        ks = Object.keys(init);
        for (i = 0; i < ks.length; ++i) this.append(ks[i], String(init[ks[i]]));
      }
    }
    append(name, value) {
      var k = hdrLower(name);
      var v = String(value);
      this._map[k] = this._map[k] === undefined ? v : this._map[k] + ', ' + v;
    }
    set(name, value) { this._map[hdrLower(name)] = String(value); }
    get(name) { var v = this._map[hdrLower(name)]; return v === undefined ? null : v; }
    has(name) { return this._map[hdrLower(name)] !== undefined; }
    delete(name) { delete this._map[hdrLower(name)]; }
    keys() { return Object.keys(this._map); }
    forEach(cb, thisArg) {
      var ks = Object.keys(this._map);
      for (var i = 0; i < ks.length; ++i) cb.call(thisArg, this._map[ks[i]], ks[i], this);
    }
  };

  // ===== base64 bytes helpers (fetch bodies ثنائية عبر btoa/atob) =====
  function bytesToBase64(bytes) {
    var s = '';
    for (var i = 0; i < bytes.length; ++i) s += String.fromCharCode(bytes[i]);
    return btoa(s);
  }
  function base64ToBytes(b64) {
    var bin = atob(b64 || '');
    var bytes = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; ++i) bytes[i] = bin.charCodeAt(i);
    return bytes;
  }

  // ===== Response =====
  globalThis.Response = class Response {
    constructor(init) {
      this.status = init.status | 0;
      this.statusText = String(init.status_text || '');
      this.ok = this.status >= 200 && this.status < 300;
      this.url = String(init.final_url || '');
      this.redirected = (init.redirects | 0) > 0;
      this.headers = new Headers(init.headers || []);
      this._bodyBytes = base64ToBytes(init.body_b64 || '');
      this.bodyUsed = false;
      this.type = 'basic';
    }
    _consume() {
      if (this.bodyUsed) throw new TypeError('Body has already been consumed.');
      this.bodyUsed = true;
      return this._bodyBytes;
    }
    text() {
      var bytes = this._consume();
      return Promise.resolve().then(function () { return new TextDecoder('utf-8').decode(bytes); });
    }
    json() {
      var bytes = this._consume();
      return Promise.resolve().then(function () { return JSON.parse(new TextDecoder('utf-8').decode(bytes)); });
    }
    arrayBuffer() {
      var bytes = this._consume();
      return Promise.resolve().then(function () { return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength); });
    }
  };

  // ===== fetch — شبكة حقيقية عبر Ultra net runtime (لا محاكاة) =====
  globalThis.__ultra_fetch_pending = {};
  globalThis.fetch = function fetch(input, init) {
    init = init || {};
    var url = typeof input === 'string' ? input : (input && input.url !== undefined ? String(input.url) : String(input));
    var method = String(init.method || (input && input.method) || 'GET').toUpperCase();
    var headers = [];
    var h = init.headers !== undefined ? init.headers : (input && input.headers);
    if (h) {
      var i;
      if (Array.isArray(h)) {
        for (i = 0; i < h.length; ++i)
          if (h[i] && h[i].length >= 2) headers.push([String(h[i][0]), String(h[i][1])]);
      } else if (typeof h === 'object') {
        var ks = Object.keys(h);
        for (i = 0; i < ks.length; ++i) headers.push([ks[i], String(h[ks[i]])]);
      }
    }
    var bodyVal = init.body !== undefined ? init.body : (input && input.body);
    if (bodyVal !== undefined && typeof bodyVal !== 'string')
      return Promise.reject(new TypeError('fetch: body must be a string (binary bodies NOT IMPLEMENTED this round)'));
    var redirect = String(init.redirect || 'follow');
    if (redirect !== 'follow' && redirect !== 'error' && redirect !== 'manual')
      return Promise.reject(new TypeError("fetch: redirect must be 'follow' | 'error' | 'manual'"));
    var credentials = String(init.credentials || 'same-origin');
    if (credentials !== 'omit' && credentials !== 'same-origin' && credentials !== 'include')
      return Promise.reject(new TypeError("fetch: credentials must be 'omit' | 'same-origin' | 'include'"));
    var timeout = Number(init.ultraTimeoutMs);
    if (!(timeout > 0)) timeout = 30000;
    var maxRedirects = redirect === 'follow' ? 5 : 0;
    return new Promise(function (resolve, reject) {
      var id = __ultra_fetch_start(url, method, headers, bodyVal === undefined ? undefined : bodyVal,
                                    timeout, maxRedirects, credentials);
      if (id < 0) {
        reject(new TypeError('fetch: request could not start (unsupported method or invalid arguments, or denied by platform policy)'));
        return;
      }
      globalThis.__ultra_fetch_pending[id] = { resolve: resolve, reject: reject, redirect: redirect };
    });
  };
  globalThis.__ultraFetchDeliver = function (id, payloadJson) {
    var p = globalThis.__ultra_fetch_pending[id];
    if (!p) return;
    delete globalThis.__ultra_fetch_pending[id];
    var r;
    try { r = JSON.parse(payloadJson); } catch (e) { p.reject(new TypeError('fetch: corrupt response payload')); return; }
    if (r.blocked === 'cors') { p.reject(new TypeError('CORS policy blocked the request: ' + (r.blocked_reason || 'cross-origin access denied'))); return; }
    if (r.error) { p.reject(new TypeError('fetch failed: ' + r.error + (r.error_detail ? ' — ' + r.error_detail : ''))); return; }
    if (p.redirect === 'error' && r.status >= 300 && r.status < 400) {
      p.reject(new TypeError('fetch failed: unexpected redirect (redirect:error)'));
      return;
    }
    p.resolve(new Response(r));
  };

  // ===== WebSocket — RFC 6455 فوق Ultra net =====
  var WS_CONNECTING = 0, WS_OPEN = 1, WS_CLOSING = 2, WS_CLOSED = 3;
  globalThis.__ultra_ws_registry = {};
  globalThis.WebSocket = function WebSocket(url) {
    if (!(this instanceof WebSocket)) return new WebSocket(url);
    if (typeof url !== 'string' || url.length === 0) throw new TypeError('WebSocket: url must be a non-empty string');
    var self = this;
    this.url = url;
    this.readyState = WS_CONNECTING;
    this.bufferedAmount = 0;
    this.binaryType = 'arraybuffer';  // 'blob' غير منفّذ — arraybuffer فقط (موثّق)
    this.protocol = '';
    this.extensions = '';
    this.onopen = null; this.onmessage = null; this.onerror = null; this.onclose = null;
    this._listeners = { open: [], message: [], error: [], close: [] };
    var id = __ultra_ws_open(url, 15000);
    if (id < 0) {
      this.readyState = WS_CLOSED;
      var msg = 'WebSocket: handshake failed or connection refused';
      setTimeout(function () {
        self._fire('error', { type: 'error', message: msg });
        self._fire('close', { type: 'close', code: 1006, reason: msg, wasClean: false });
      }, 0);
      return;
    }
    this._id = id;
    this.readyState = WS_OPEN;
    globalThis.__ultra_ws_registry[id] = this;
    setTimeout(function () { self._fire('open', { type: 'open' }); }, 0);
  };
  globalThis.WebSocket.CONNECTING = WS_CONNECTING;
  globalThis.WebSocket.OPEN = WS_OPEN;
  globalThis.WebSocket.CLOSING = WS_CLOSING;
  globalThis.WebSocket.CLOSED = WS_CLOSED;
  globalThis.WebSocket.prototype.CONNECTING = WS_CONNECTING;
  globalThis.WebSocket.prototype.OPEN = WS_OPEN;
  globalThis.WebSocket.prototype.CLOSING = WS_CLOSING;
  globalThis.WebSocket.prototype.CLOSED = WS_CLOSED;
  globalThis.WebSocket.prototype._fire = function (type, event) {
    var handler = this['on' + type];
    if (typeof handler === 'function') { try { handler.call(this, event); } catch (e) { /* يُبلَّغ للـ loop عبر console */ } }
    var list = this._listeners[type] || [];
    for (var i = 0; i < list.length; ++i) { try { list[i].call(this, event); } catch (e) {} }
  };
  globalThis.WebSocket.prototype.addEventListener = function (type, cb) {
    if (typeof cb === 'function' && this._listeners[type]) this._listeners[type].push(cb);
  };
  globalThis.WebSocket.prototype.removeEventListener = function (type, cb) {
    if (!this._listeners[type]) return;
    var i = this._listeners[type].indexOf(cb);
    if (i >= 0) this._listeners[type].splice(i, 1);
  };
  globalThis.WebSocket.prototype.send = function (data) {
    if (this.readyState !== WS_OPEN) throw new Error('WebSocket: send() while not OPEN');
    if (typeof data === 'string') {
      var utf8 = new TextEncoder().encode(data);   // UTF-8 صحيح لأي نص (عربي وغيره)
      if (!__ultra_ws_send(this._id, bytesToBase64(utf8), 0))
        throw new Error('WebSocket: send failed');
      return;
    }
    var bytes = null;
    if (data instanceof ArrayBuffer) bytes = new Uint8Array(data);
    else if (ArrayBuffer.isView && ArrayBuffer.isView(data)) bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    if (!bytes) throw new TypeError('WebSocket.send: string or BufferSource required');
    if (!__ultra_ws_send(this._id, bytesToBase64(bytes), 1)) throw new Error('WebSocket: send failed');
  };
  globalThis.WebSocket.prototype.close = function (code, reason) {
    if (this.readyState === WS_CLOSING || this.readyState === WS_CLOSED) return;
    this.readyState = WS_CLOSING;
    __ultra_ws_close(this._id);
    var self = this;
    setTimeout(function () {
      if (self.readyState !== WS_CLOSED) {
        self.readyState = WS_CLOSED;
        delete globalThis.__ultra_ws_registry[self._id];
        self._fire('close', { type: 'close', code: code || 1000, reason: reason || '', wasClean: true });
      }
    }, 0);
  };
  globalThis.__ultraWsDeliver = function (id, opcode, b64) {
    var ws = globalThis.__ultra_ws_registry[id];
    if (!ws) return;
    var bytes = base64ToBytes(b64);
    var data = (opcode === 1) ? new TextDecoder('utf-8').decode(bytes) : bytes.buffer;
    ws._fire('message', { type: 'message', data: data });
  };
  globalThis.__ultraWsClosed = function (id, code) {
    var ws = globalThis.__ultra_ws_registry[id];
    if (!ws) return;
    delete globalThis.__ultra_ws_registry[id];
    ws.readyState = WS_CLOSED;
    ws._fire('close', { type: 'close', code: code || 1000, reason: '', wasClean: code === 1000 });
  };
  globalThis.__ultraWsError = function (id, msg) {
    var ws = globalThis.__ultra_ws_registry[id];
    if (!ws) return;
    ws._fire('error', { type: 'error', message: String(msg || 'WebSocket error') });
  };

  // ===== localStorage — فوق الأصليات C++ مع سياسة Permission::kLocalStorage =====
  (function () {
    function securityError(msg) {
      var e = new Error(msg); e.name = 'SecurityError'; return e;
    }
    function quotaError() {
      var e = new Error('localStorage quota exceeded (2 MiB)'); e.name = 'QuotaExceededError'; return e;
    }
    function checkDenied() {
      if (__ultra_ls_len() < 0)
        throw securityError('localStorage denied by platform policy (Permission::kLocalStorage)');
    }
    globalThis.localStorage = {
      get length() {
        var n = __ultra_ls_len();
        if (n < 0) throw securityError('localStorage denied by platform policy (Permission::kLocalStorage)');
        return n;
      },
      key: function (index) {
        checkDenied();
        var k = __ultra_ls_item(Number(index) | 0);
        return (k === undefined) ? null : String(k);
      },
      getItem: function (key) {
        checkDenied();
        var v = __ultra_ls_get(String(key));
        return (v === undefined) ? null : String(v);
      },
      setItem: function (key, value) {
        var r = __ultra_ls_set(String(key), String(value));
        if (r === 0) throw securityError('localStorage denied by platform policy (Permission::kLocalStorage)');
        if (r === 1) throw quotaError();
      },
      removeItem: function (key) {
        checkDenied();
        __ultra_ls_remove(String(key));
      },
      clear: function () {
        checkDenied();
        __ultra_ls_clear();
      }
    };
  })();

  // ===== المؤقتات — الواجهة فوق الأصليات C++ (__ultra_timer_*) =====
  globalThis.setTimeout = function setTimeout(fn, delay) {
    if (typeof fn !== 'function') throw new TypeError('setTimeout: callback must be a function');
    var args = Array.prototype.slice.call(arguments, 2);
    var d = Number(delay);
    if (!(d > 0)) d = 0;                 // NaN/negative → 0
    if (!isFinite(d)) d = 2147483647;    // Infinity → الحد الأعلى
    var id = __ultra_timer_schedule(function () { fn.apply(undefined, args); }, d, false);
    if (id < 0) throw new RangeError('setTimeout: too many active timers');
    return id;
  };
  globalThis.setInterval = function setInterval(fn, delay) {
    if (typeof fn !== 'function') throw new TypeError('setInterval: callback must be a function');
    var args = Array.prototype.slice.call(arguments, 2);
    var d = Number(delay);
    if (!(d > 0)) d = 0;
    if (!isFinite(d)) d = 2147483647;
    var id = __ultra_timer_schedule(function () { fn.apply(undefined, args); }, d, true);
    if (id < 0) throw new RangeError('setInterval: too many active timers');
    return id;
  };
  globalThis.clearTimeout = function clearTimeout(id) { __ultra_timer_cancel(id | 0); };
  globalThis.clearInterval = function clearInterval(id) { __ultra_timer_cancel(id | 0); };
})();
)JS";

}  // namespace

// ------------------- مؤقتات C++ أصيلة على Ultra EventLoop -------------------

struct WebRuntime::Impl {
  struct WsEntry {
    uint64_t id = 0;
    std::shared_ptr<ultra::net::WebSocket> ws;
    std::atomic<bool> stop{false};
  };
  ultra::js::Context* ctx = nullptr;  // لا تملك — قد تُلغى في ~WebRuntime
  ultra::EventLoop* loop = nullptr;
  uint32_t max_active_timers = 1024;
  ultra::PermissionPolicy permissions;
  std::weak_ptr<void> ctx_lifetime, loop_lifetime;
  std::thread::id owner;
  std::function<bool(ultra::Task)> post;
  uint64_t hook_registration = 0, fetch_guard_id = 0;
  std::shared_ptr<ultra::net::NetworkPolicy> network;
  std::unique_ptr<ultra::net::CorsClient> cors;
  std::unique_ptr<ultra::ThreadPool> fetch_pool;
  std::vector<std::pair<std::thread, std::shared_ptr<std::atomic<bool>>>> ws_workers;
  std::shared_ptr<ultra::FileService> storage_files;
  bool storage_corrupt = false;
  bool Alive() const {
    return ctx && !ctx_lifetime.expired() && !loop_lifetime.expired() && !stop_all.load() &&
           owner == std::this_thread::get_id();
  }
  void ReapWorkers() {
    for (auto it = ws_workers.begin(); it != ws_workers.end();)
      if (it->second->load()) {
        if (it->first.joinable()) it->first.join();
        it = ws_workers.erase(it);
      } else
        ++it;
  }
  void Stop() {
    stop_all.store(true);
    if (!loop_lifetime.expired()) {
      for (const auto& timer : timers) loop->CancelTimer(timer.task_id);
      loop->CancelTimer(fetch_guard_id);
    }
    if (fetch_pool) fetch_pool->Shutdown(ultra::ThreadPool::StopMode::CancelPending);
    std::vector<std::shared_ptr<WsEntry>> entries;
    {
      std::lock_guard<std::mutex> lock(ws_mu);
      entries = ws_conns;
    }
    for (auto& e : entries) {
      e->stop.store(true);
      if (e->ws) e->ws->Close();
    }
    for (auto& w : ws_workers)
      if (w.first.joinable()) w.first.join();
    ws_workers.clear();
    ws_conns.clear();
    timers.clear();
    fetch_pool.reset();
    cookies.clear();
    storage_items.clear();
    storage_bytes = 0;
  }
  std::string app_origin =
      "null";  // أصل التطبيق (تُرسل كـ Origin؛ opaque origin في التطبيقات الأصلية)
  bool allow_opaque_origin = false;
  CorsPolicy cors_policy = CorsPolicy::kEnforce;
  std::string storage_path;  // فارغ ⇒ تخزين جلسة فقط
  // ملفات تعريف الارتباط — ذاكرة جلسة فقط (تُمسح مع التطبيق؛ لا شيء على القرص)
  std::vector<WebrtCookie> cookies;
  std::mutex cookies_mu;
  // localStorage — الخريطة المصدَّرة للحقيقة؛ الذاكرة مع حفظ اختياري لملف JSON
  std::vector<std::pair<std::string, std::string>> storage_items;
  std::mutex storage_mu;
  size_t storage_bytes = 0;  // مجموع (key+value) UTF-8 — لمراقبة السقف
  // شبكة (fetch/WebSocket): عمّال خيوط حقيقية — بلا محاكاة
  std::atomic<int> inflight_fetches{0};
  std::atomic<bool> stop_all{false};
  std::mutex ws_mu;
  std::vector<std::shared_ptr<WsEntry>> ws_conns;
  uint64_t next_fetch_id = 1;
  uint64_t next_ws_id = 1;

  ~Impl() { Stop(); }
  struct TimerEntry {
    uint64_t id = 0;
    uint64_t task_id = 0;
    bool repeat = false;
    uint64_t interval_ms = 0;
    ultra::js::Value fn;
    bool cleared = false;
  };
  std::vector<TimerEntry> timers;  // ids متزايدة؛ لا تُعاد استخدامها بعد clear
  uint64_t next_id = 1;

  size_t ActiveCount() const {
    size_t n = 0;
    for (const auto& t : timers)
      if (!t.cleared) ++n;
    return n;
  }
  TimerEntry* Find(uint64_t id) {
    for (auto& t : timers)
      if (t.id == id) return &t;
    return nullptr;
  }
  void CompactCleared() {
    timers.erase(
        std::remove_if(timers.begin(), timers.end(), [](const TimerEntry& t) { return t.cleared; }),
        timers.end());
  }
};

// ---------------- localStorage persistence ----------------
static void StorageLoadFromDisk(const std::shared_ptr<WebRuntime::Impl>& module) {
  if (module->storage_path.empty() ||
      !module->permissions.IsGranted(ultra::Permission::kLocalStorage))
    return;
  std::vector<uint8_t> bytes;
  std::string error;
  if (!module->storage_files->Read(module->storage_path, 4u * 1024u * 1024u, &bytes, &error))
    return;
  std::string text(bytes.begin(), bytes.end());
  if (text.empty()) return;
  std::vector<std::pair<std::string, std::string>> parsed;
  if (!LsParse(text, &parsed)) {
    module->storage_corrupt = true;
    return;
  }  // preserve untrusted file unchanged
  size_t count = 0;
  for (const auto& kv : parsed) count += kv.first.size() + kv.second.size();
  if (count > kStorageQuotaBytes) {
    module->storage_corrupt = true;
    return;
  }
  module->storage_items = std::move(parsed);
  module->storage_bytes = count;
}
static bool StorageSaveToDisk(const std::shared_ptr<WebRuntime::Impl>& module) {
  if (module->storage_path.empty()) return true;
  if (module->storage_corrupt) return false;
  auto data = LsSerialize(module->storage_items);
  if (data.size() > 4u * 1024u * 1024u) return false;
  std::string error;
  return module->storage_files->Write(module->storage_path,
                                      std::vector<uint8_t>(data.begin(), data.end()), &error);
}

// ------------------- تسليم نتائج الشبكة إلى JS (عبر مهام الـ EventLoop) -------------------
static bool CallGlobalVoid(const std::shared_ptr<WebRuntime::Impl>& module, const char* name,
                           const std::vector<ultra::js::Value>& args) {
  if (!module || !module->Alive()) return false;  // ~WebRuntime أوقف ctx — التسليم بلا محرك ممنوع
  ultra::js::Value fn;
  if (!module->ctx->GetProperty(module->ctx->GlobalObject(), name, &fn) || !fn.IsFunction())
    return false;
  std::string err;
  ultra::js::Value out;
  const bool ok = module->ctx->Call(fn, module->ctx->GlobalObject(), args, &out, &err);
  if (!ok && !err.empty()) ULTRA_LOG_ERROR("webrt", "%s threw: %s", name, err.c_str());
  module->ctx->PumpMicrotasks(1024);  // .then/.catch تُنفذ داخل نفس الدورة — حتمية
  return ok;
}
static void DeliverFetch(const std::shared_ptr<WebRuntime::Impl>& module, uint64_t id,
                         const std::string& payload) {
  if (!module->Alive()) return;
  ultra::js::Value v_id, v_payload;
  if (!module->ctx->CreateNumber(static_cast<double>(id), &v_id)) return;
  if (!module->ctx->CreateString(payload, &v_payload)) return;
  CallGlobalVoid(module, "__ultraFetchDeliver", {v_id, v_payload});
}
static void DeliverWsMessage(const std::shared_ptr<WebRuntime::Impl>& module, uint64_t id,
                             int opcode, const std::string& b64) {
  if (!module->Alive()) return;
  ultra::js::Value v_id, v_op, v_b64;
  module->ctx->CreateNumber(static_cast<double>(id), &v_id);
  module->ctx->CreateNumber(static_cast<double>(opcode), &v_op);
  module->ctx->CreateString(b64, &v_b64);
  CallGlobalVoid(module, "__ultraWsDeliver", {v_id, v_op, v_b64});
}
static void DeliverWsClosed(const std::shared_ptr<WebRuntime::Impl>& module, uint64_t id,
                            uint16_t code) {
  if (!module->Alive()) return;
  {
    std::lock_guard<std::mutex> lock(module->ws_mu);
    module->ws_conns.erase(std::remove_if(module->ws_conns.begin(), module->ws_conns.end(),
                                          [id](const auto& e) { return e->id == id; }),
                           module->ws_conns.end());
  }
  ultra::js::Value v_id, v_code;
  module->ctx->CreateNumber(static_cast<double>(id), &v_id);
  module->ctx->CreateNumber(static_cast<double>(code), &v_code);
  CallGlobalVoid(module, "__ultraWsClosed", {v_id, v_code});
}
static void DeliverWsError(const std::shared_ptr<WebRuntime::Impl>& module, uint64_t id,
                           const std::string& message) {
  if (!module->Alive()) return;
  ultra::js::Value v_id, v_msg;
  module->ctx->CreateNumber(static_cast<double>(id), &v_id);
  module->ctx->CreateString(message, &v_msg);
  CallGlobalVoid(module, "__ultraWsError", {v_id, v_msg});
}
// حربة تُبقي الـ loop حيًا أثناء وجود fetches معلّقة (Run يهدأ بعد ~100ms بلا مهام — هذا مقصود)
static void ScheduleFetchGuard(const std::shared_ptr<WebRuntime::Impl>& module) {
  if (module->loop_lifetime.expired() || module->stop_all.load() || module->fetch_guard_id) return;
  module->fetch_guard_id = module->loop->Schedule(
      [module]() {
        module->fetch_guard_id = 0;
        if (module->stop_all.load(std::memory_order_acquire)) return;
        if (module->inflight_fetches.load(std::memory_order_acquire) > 0)
          ScheduleFetchGuard(module);
      },
      50);
}
static void WsWorkerLoop(const std::shared_ptr<WebRuntime::Impl>& module, uint64_t id,
                         const std::shared_ptr<WebRuntime::Impl::WsEntry> entry) {
  ultra::net::WsMessage msg;
  std::string err;
  while (!module->stop_all.load(std::memory_order_acquire) &&
         !entry->stop.load(std::memory_order_acquire)) {
    if (!entry->ws->Recv(1000, &msg, &err)) {
      if (err.rfind("Timeout", 0) == 0) continue;  // لا رسائل — إيقاظ دوري للفحص فقط
      if (module->stop_all.load(std::memory_order_acquire) ||
          entry->stop.load(std::memory_order_acquire))
        break;
      const std::string e = err;
      module->post([module, id, e]() {
        DeliverWsError(module, id, e);
        DeliverWsClosed(module, id, 1006);
      });
      break;
    }
    if (msg.opcode == ultra::net::WsOpcode::kClose) {
      uint16_t code = 1000;
      if (msg.payload.size() >= 2)
        code = static_cast<uint16_t>((static_cast<unsigned char>(msg.payload[0]) << 8) |
                                     static_cast<unsigned char>(msg.payload[1]));
      module->post([module, id, code]() { DeliverWsClosed(module, id, code); });
      break;
    }
    const int opcode = msg.opcode == ultra::net::WsOpcode::kText ? 1 : 2;
    const std::string b64 = Base64EncodeLocal(msg.payload);
    module->post([module, id, opcode, b64]() { DeliverWsMessage(module, id, opcode, b64); });
  }
}

static uint64_t SafeId(double value) {
  return std::isfinite(value) && value >= 1 && value <= 9007199254740991.0 &&
                 value == std::floor(value)
             ? static_cast<uint64_t>(value)
             : 0;
}

static void FireTimer(const std::shared_ptr<WebRuntime::Impl>& impl, uint64_t id);  // fwd

std::unique_ptr<WebRuntime> WebRuntime::Install(ultra::js::Context* ctx, ultra::EventLoop& loop,
                                                const WebRuntimeOptions& options) {
  if (!ctx) {
    ULTRA_LOG_ERROR("webrt", "Install: null Context");
    return nullptr;
  }
  if (!ctx->CheckThreadAffinity()) {
    ULTRA_LOG_ERROR("webrt", "Install: Context من خيط أجنبي — مرفوض");
    return nullptr;
  }
  if (options.cors_policy != CorsPolicy::kEnforce || !options.install_base64 ||
      !options.install_textcodec || !options.install_url || !options.install_timers ||
      options.network_workers == 0 || options.network_workers > 8 ||
      options.max_pending_fetches == 0 || options.max_pending_fetches > 1024)
    return nullptr;
  ultra::net::Origin origin;
  if (options.app_origin != "null" && !ultra::net::Origin::Parse(options.app_origin, &origin))
    return nullptr;
  auto impl = std::make_shared<Impl>();
  impl->ctx = ctx;
  impl->ctx_lifetime = ctx->Lifetime();
  impl->loop_lifetime = loop.Lifetime();
  impl->owner = std::this_thread::get_id();
  impl->post = loop.Poster();
  impl->loop = &loop;
  impl->max_active_timers = options.max_active_timers ? options.max_active_timers : 1;
  if (options.permissions) impl->permissions = *options.permissions;
  impl->app_origin = options.app_origin == "null" ? "null" : origin.Serialize();
  impl->allow_opaque_origin = options.allow_opaque_origin;
  impl->cors_policy = options.cors_policy;
  impl->storage_path = options.storage_path;
  if (!options.storage_path.empty() && !ultra::FileService::ValidPath(options.storage_path))
    return nullptr;
  impl->storage_files =
      std::make_shared<ultra::FileService>(options.storage_root, impl->permissions);
  if (!options.storage_path.empty() && !impl->storage_files->Ready()) return nullptr;
  impl->cors =
      std::make_unique<ultra::net::CorsClient>(options.app_origin, options.allow_opaque_origin);
  impl->network = std::make_shared<ultra::net::NetworkPolicy>();
  impl->network->permissions = impl->permissions;
  std::weak_ptr<Impl> weak = impl;
  impl->network->cancelled = [weak] {
    auto m = weak.lock();
    return !m || m->stop_all.load();
  };
  impl->ws_workers.reserve(16);
  impl->ws_conns.reserve(16);
  impl->fetch_pool =
      std::make_unique<ultra::ThreadPool>(options.network_workers, options.max_pending_fetches);
  StorageLoadFromDisk(impl);
  // تصريف الـ JS microtasks أثناء خمول الـ loop — بدونه: promise تُرفض خارج مسار native
  // (مثل fetch مرفوض بالسياسة) لا تُنفذ معالجاتها أبدًا والحلقة تخرج صامتة.

  // 1) المضمّن (base64/textcodec/URL) — مخطوط واحد؛ أي فشل يُسجَّل ويرفض التثبيت
  std::string eval_out, eval_err;
  if (!ctx->EvalScript(kWebRuntimeJs, &eval_out, &eval_err)) {
    ULTRA_LOG_ERROR("webrt", "embedded runtime script failed: %s", eval_err.c_str());
    return nullptr;
  }

  impl->hook_registration = loop.SetMicrotaskHook([weak]() -> size_t {
    auto m = weak.lock();
    return m && m->Alive() ? m->ctx->PumpMicrotasks(1024) : 0;
  });

  // 2) الأصليات C++ للمؤقتات — الدالة تستلم المقبض (ctx) من الـ engine عبر trampoline
  auto module = std::shared_ptr<Impl>(impl);  // نفس الكائن، ملكية مشتركة مع اللامبدات

  ctx->DefineNativeFunction(
      "__ultra_timer_schedule",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (args.size() != 3 || !args[0].IsFunction()) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        if (module->ActiveCount() >= module->max_active_timers) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        const double d_raw = args[1].AsNumber();
        uint64_t delay = 0;
        if (std::isfinite(d_raw) && d_raw > 0.0)
          delay = d_raw > 2147483647.0 ? 2147483647ull : static_cast<uint64_t>(d_raw);
        const bool repeat = args[2].AsBoolean();
        Impl::TimerEntry entry;
        entry.id = module->next_id++;
        entry.repeat = repeat;
        entry.interval_ms = delay;
        entry.fn = args[0];
        const uint64_t id = entry.id;
        module->timers.push_back(std::move(entry));
        module->Find(id)->task_id =
            module->loop->Schedule([module, id]() { FireTimer(module, id); }, delay);
        if (!module->Find(id)->task_id) {
          module->timers.pop_back();
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        ultra::js::Value ret;
        module->ctx->CreateNumber(static_cast<double>(id), &ret);
        return ret;
      },
      /*arity=*/3);

  ctx->DefineNativeFunction(
      "__ultra_timer_cancel",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        bool found = false;
        if (args.size() == 1) {
          const double raw = args[0].AsNumber();
          if (std::isfinite(raw) && raw >= 1.0) {
            const uint64_t id = SafeId(raw);
            if (auto* t = module->Find(id)) {
              t->cleared = true;
              module->loop->CancelTimer(t->task_id);
              found = true;
            }
          }
        }
        module->CompactCleared();
        ultra::js::Value ret;
        module->ctx->CreateBoolean(found, &ret);
        return ret;
      },
      /*arity=*/1);

  // Bounded owned worker pool; policy and CORS are enforced in the native client.
  ctx->DefineNativeFunction(
      "__ultra_fetch_start",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        auto fail = [&]() {
          module->ctx->CreateNumber(-1, &out);
          return out;
        };
        if (args.size() < 5 || module->permissions.Check(ultra::Permission::kNetwork) !=
                                   ultra::PermissionDecision::kGranted)
          return fail();
        ultra::net::HttpRequest req;
        req.policy = module->network;
        req.url = args[0].AsString();
        if (!ultra::net::ParseHttpMethod(args[1].AsString(), &req.method)) return fail();
        if (args[2].IsObject()) {
          ultra::js::Value len;
          if (!module->ctx->GetProperty(args[2], "length", &len)) return fail();
          double raw = len.AsNumber();
          if (!std::isfinite(raw) || raw < 0 || raw > 256 || raw != std::floor(raw)) return fail();
          for (int i = 0; i < static_cast<int>(raw); ++i) {
            ultra::js::Value item, key, value;
            if (!module->ctx->GetProperty(args[2], std::to_string(i), &item) || !item.IsObject() ||
                !module->ctx->GetProperty(item, "0", &key) ||
                !module->ctx->GetProperty(item, "1", &value))
              return fail();
            req.headers.emplace_back(key.AsString(), value.AsString());
          }
        }
        if (!ultra::net::ValidateFetchHeaders(req.headers)) return fail();
        if (!args[3].IsUndefined() && !args[3].IsNull()) req.body = args[3].AsString();
        if (req.body.size() > 16u * 1024u * 1024u) return fail();
        double timeout = args[4].AsNumber();
        req.timeout_ms = std::isfinite(timeout) && timeout > 0
                             ? static_cast<uint32_t>(std::min(timeout, 120000.0))
                             : 30000;
        if (args.size() >= 6) {
          double r = args[5].AsNumber();
          if (!std::isfinite(r) || r < 0 || r > 10) return fail();
          req.max_redirects = static_cast<uint32_t>(r);
        }
        auto credentials = ultra::net::Credentials::SameOrigin;
        if (args.size() >= 7) {
          auto c = args[6].AsString();
          if (c == "include")
            credentials = ultra::net::Credentials::Include;
          else if (c == "omit")
            credentials = ultra::net::Credentials::Omit;
          else if (c != "same-origin")
            return fail();
        }
        auto id = module->next_fetch_id++;
        module->inflight_fetches.fetch_add(1);
        bool accepted = module->fetch_pool->Post([module, id, req = std::move(req),
                                                  credentials]() mutable {
          struct Done {
            std::shared_ptr<Impl> m;
            ~Done() { m->inflight_fetches.fetch_sub(1); }
          } done{module};
          if (module->stop_all.load()) return;
          try {
            std::string cookie;
            if (module->permissions.IsGranted(ultra::Permission::kCookies) &&
                credentials != ultra::net::Credentials::Omit) {
              std::lock_guard<std::mutex> lock(module->cookies_mu);
              cookie = BuildCookieHeader(module->cookies, req.url);
            }
            auto response = module->cors->Fetch(req, credentials, cookie);
            if (module->stop_all.load()) return;
            bool same = module->cors->SameOrigin(response.final_url);
            bool with_credentials = credentials == ultra::net::Credentials::Include ||
                                    (credentials == ultra::net::Credentials::SameOrigin && same);
            if (with_credentials && module->permissions.IsGranted(ultra::Permission::kCookies) &&
                response.error == ultra::net::NetError::kNone) {
              std::lock_guard<std::mutex> lock(module->cookies_mu);
              StoreCookies(module->cookies, response.final_url,
                           HeaderGetAll(response.headers, "set-cookie"));
            }
            auto visible = ultra::net::CorsVisibleHeaders(response.headers, with_credentials, same);
            auto payload = BuildFetchPayload(response, visible);
            module->post(
                [module, id, payload = std::move(payload)] { DeliverFetch(module, id, payload); });
          } catch (...) {
            ultra::net::HttpResponse failed;
            failed.error = ultra::net::NetError::kIoError;
            failed.error_detail = "fetch worker exception";
            try {
              auto payload = BuildFetchPayload(failed, {});
              module->post([module, id, payload] { DeliverFetch(module, id, payload); });
            } catch (...) {
            }
          }
        });
        if (!accepted) {
          module->inflight_fetches.fetch_sub(1);
          return fail();
        }
        ScheduleFetchGuard(module);
        module->ctx->CreateNumber(static_cast<double>(id), &out);
        return out;
      },
      7);

  // ===== localStorage — تخزين تطبيقي محلي (سياسة Permission::kLocalStorage) =====
  auto ls_denied = [weak = std::weak_ptr<Impl>(module)] {
    auto module = weak.lock();
    return !module || !module->permissions.IsGranted(ultra::Permission::kLocalStorage) ||
           (!module->storage_path.empty() &&
            !module->permissions.IsGranted(ultra::Permission::kFileSystemRead));
  };
  auto ls_write_denied = [weak = std::weak_ptr<Impl>(module), ls_denied] {
    auto module = weak.lock();
    return !module || ls_denied() || module->storage_corrupt ||
           (!module->storage_path.empty() &&
            !module->permissions.IsGranted(ultra::Permission::kFileSystemWrite));
  };
  ctx->DefineNativeFunction(
      "__ultra_ls_len",
      [weak = std::weak_ptr<Impl>(module),
       ls_denied](const std::vector<ultra::js::Value>&) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (ls_denied()) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        std::lock_guard<std::mutex> lock(module->storage_mu);
        module->ctx->CreateNumber(static_cast<double>(module->storage_items.size()), &out);
        return out;
      },
      /*arity=*/0);
  ctx->DefineNativeFunction(
      "__ultra_ls_item",
      [weak = std::weak_ptr<Impl>(module),
       ls_denied](const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (ls_denied() || args.empty()) {
          module->ctx->CreateUndefined(&out);
          return out;
        }
        const double raw = args[0].AsNumber();
        const size_t idx =
            std::isfinite(raw) && raw >= 0 && raw < 4096 ? static_cast<size_t>(raw) : SIZE_MAX;
        std::lock_guard<std::mutex> lock(module->storage_mu);
        if (idx < module->storage_items.size())
          module->ctx->CreateString(module->storage_items[idx].first, &out);
        else
          module->ctx->CreateUndefined(&out);
        return out;
      },
      /*arity=*/1);
  ctx->DefineNativeFunction(
      "__ultra_ls_get",
      [weak = std::weak_ptr<Impl>(module),
       ls_denied](const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (ls_denied() || args.empty()) {
          module->ctx->CreateUndefined(&out);
          return out;
        }
        const std::string key = args[0].AsString();
        std::lock_guard<std::mutex> lock(module->storage_mu);
        bool found = false;
        for (const auto& kv : module->storage_items)
          if (kv.first == key) {
            module->ctx->CreateString(kv.second, &out);
            found = true;
            break;
          }
        if (!found) module->ctx->CreateUndefined(&out);
        return out;
      },
      /*arity=*/1);
  // __ultra_ls_set → 0=denied, 1=quota, 2=ok
  ctx->DefineNativeFunction(
      "__ultra_ls_set",
      [weak = std::weak_ptr<Impl>(module),
       ls_write_denied](const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (ls_write_denied()) {
          module->ctx->CreateNumber(0, &out);
          return out;
        }
        if (args.size() < 2) {
          module->ctx->CreateNumber(0, &out);
          return out;
        }
        const std::string key = args[0].AsString();
        const std::string value = args[1].AsString();
        std::lock_guard<std::mutex> lock(module->storage_mu);
        size_t new_bytes = key.size() + value.size();
        size_t old_bytes = 0;
        for (const auto& kv : module->storage_items)
          if (kv.first == key) old_bytes = kv.first.size() + kv.second.size();
        if (module->storage_bytes - old_bytes + new_bytes > kStorageQuotaBytes) {
          module->ctx->CreateNumber(1, &out);
          return out;
        }
        auto previous = module->storage_items;
        auto previous_bytes = module->storage_bytes;
        bool replaced = false;
        for (auto& kv : module->storage_items) {
          if (kv.first == key) {
            kv.second = value;
            replaced = true;
            break;
          }
        }
        if (!replaced) {
          if (module->storage_items.size() >= 4096) {
            module->ctx->CreateNumber(1, &out);
            return out;
          }
          module->storage_items.emplace_back(key, value);
        }
        module->storage_bytes = module->storage_bytes - old_bytes + new_bytes;
        if (!StorageSaveToDisk(module)) {
          module->storage_items = std::move(previous);
          module->storage_bytes = previous_bytes;
          module->ctx->CreateNumber(0, &out);
          return out;
        }
        module->ctx->CreateNumber(2, &out);
        return out;
      },
      /*arity=*/2);
  ctx->DefineNativeFunction(
      "__ultra_ls_remove",
      [weak = std::weak_ptr<Impl>(module),
       ls_write_denied](const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        bool removed = false;
        if (!ls_write_denied() && !args.empty()) {
          const std::string key = args[0].AsString();
          std::lock_guard<std::mutex> lock(module->storage_mu);
          auto previous = module->storage_items;
          auto previous_bytes = module->storage_bytes;
          for (auto it = module->storage_items.begin(); it != module->storage_items.end();) {
            if (it->first == key) {
              module->storage_bytes -= it->first.size() + it->second.size();
              it = module->storage_items.erase(it);
              removed = true;
            } else
              ++it;
          }
          if (removed && !StorageSaveToDisk(module)) {
            module->storage_items = std::move(previous);
            module->storage_bytes = previous_bytes;
            removed = false;
          }
        }
        module->ctx->CreateBoolean(removed, &out);
        return out;
      },
      /*arity=*/1);
  ctx->DefineNativeFunction(
      "__ultra_ls_clear",
      [weak = std::weak_ptr<Impl>(module),
       ls_write_denied](const std::vector<ultra::js::Value>&) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (!ls_write_denied()) {
          std::lock_guard<std::mutex> lock(module->storage_mu);
          auto previous = module->storage_items;
          auto previous_bytes = module->storage_bytes;
          module->storage_items.clear();
          module->storage_bytes = 0;
          if (!StorageSaveToDisk(module)) {
            module->storage_items = std::move(previous);
            module->storage_bytes = previous_bytes;
            module->ctx->CreateBoolean(false, &out);
            return out;
          }
        }
        module->ctx->CreateBoolean(true, &out);
        return out;
      },
      /*arity=*/0);

  // ===== WebSocket (مصافحة متزامنة؛ الرسائل تصل عبر عامل + EventLoop) =====
  ctx->DefineNativeFunction(
      "__ultra_ws_open",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        if (args.size() < 1) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        if (!module->permissions.IsGranted(ultra::Permission::kNetwork) ||
            (module->app_origin == "null" && !module->allow_opaque_origin)) {
          ULTRA_LOG_ERROR("webrt", "ws: Permission::kNetwork denied by attached policy");
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        const std::string url = args[0].AsString();
        double tmo = args.size() >= 2 ? args[1].AsNumber() : 15000.0;
        uint32_t timeout = (std::isfinite(tmo) && tmo > 0.0)
                               ? static_cast<uint32_t>(std::min<double>(tmo, 120000.0))
                               : 15000u;
        auto ws = std::make_shared<ultra::net::WebSocket>();
        std::string err;
        module->ReapWorkers();
        if (module->ws_workers.size() >= 16) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        ultra::net::Url parsed;
        if (!ultra::net::ParseUrl(url, &parsed, &err) || !parsed.userinfo.empty()) {
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        if (!ws->Connect(url, timeout, &err, "", module->network, module->app_origin)) {
          ULTRA_LOG_ERROR("webrt", "WebSocket connect failed: %s", err.c_str());
          module->ctx->CreateNumber(-1, &out);
          return out;
        }
        const uint64_t id = module->next_ws_id++;
        auto entry = std::make_shared<Impl::WsEntry>();
        entry->id = id;
        entry->ws = ws;
        {
          std::lock_guard<std::mutex> lock(module->ws_mu);
          module->ws_conns.push_back(entry);
        }
        auto done = std::make_shared<std::atomic<bool>>(false);
        module->ws_workers.emplace_back(std::thread([module, id, entry, done] {
                                          try {
                                            WsWorkerLoop(module, id, entry);
                                          } catch (...) {
                                          }
                                          done->store(true);
                                        }),
                                        done);
        module->ctx->CreateNumber(static_cast<double>(id), &out);
        return out;
      },
      /*arity=*/2);

  ctx->DefineNativeFunction(
      "__ultra_ws_send",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        ultra::js::Value out;
        bool ok = false;
        if (args.size() >= 3) {
          const uint64_t id = SafeId(args[0].AsNumber());
          std::string bytes;
          if (Base64DecodeLocal(args[1].AsString(), &bytes)) {
            std::shared_ptr<Impl::WsEntry> entry;
            {
              std::lock_guard<std::mutex> lock(module->ws_mu);
              for (auto& e : module->ws_conns)
                if (e->id == id) {
                  entry = e;
                  break;
                }
            }
            if (entry && entry->ws) {
              std::string err;
              ok = args[2].AsBoolean() ? entry->ws->SendBinary(bytes, &err)
                                       : entry->ws->SendText(bytes, &err);
              if (!ok) ULTRA_LOG_ERROR("webrt", "WebSocket send failed: %s", err.c_str());
            }
          }
        }
        module->ctx->CreateBoolean(ok, &out);
        return out;
      },
      /*arity=*/3);

  ctx->DefineNativeFunction(
      "__ultra_ws_close",
      [weak = std::weak_ptr<Impl>(module)](
          const std::vector<ultra::js::Value>& args) -> ultra::js::Value {
        auto module = weak.lock();
        if (!module || !module->Alive()) return {};
        if (args.size() >= 1) {
          const uint64_t id = SafeId(args[0].AsNumber());
          std::lock_guard<std::mutex> lock(module->ws_mu);
          for (auto& e : module->ws_conns)
            if (e->id == id) {
              e->stop.store(true, std::memory_order_release);
              if (e->ws) e->ws->Close();
            }
        }
        ultra::js::Value out;
        module->ctx->CreateBoolean(true, &out);
        return out;
      },
      /*arity=*/1);

  ULTRA_LOG_INFO("webrt",
                 "WebRuntime installed: atob/btoa, TextEncoder/TextDecoder, URL, timers (max %u), "
                 "fetch, WebSocket",
                 options.max_active_timers);
  return std::unique_ptr<WebRuntime>(new WebRuntime(impl));
}

static void FireTimer(const std::shared_ptr<WebRuntime::Impl>& impl, uint64_t id) {
  if (!impl) return;
  auto* entry = impl->Find(id);
  if (!entry || entry->cleared) return;  // أُلغي قبل الإطلاق
  if (!impl->Alive()) {                  // الـ Context أُلغي — تنظيف صامت
    entry->cleared = true;
    impl->CompactCleared();
    return;
  }
  const uint64_t interval_ms = entry->interval_ms;
  const bool repeat = entry->repeat;
  // نسخ احتياطية من المقبض قبل الاستدعاء (الكولباك قد يلغي/يحذف الإدخالات)
  ultra::js::Value fn_copy = entry->fn;
  if (!repeat) entry->cleared = true;

  ultra::js::Value out;
  std::string err;
  if (!impl->ctx->Call(fn_copy, impl->ctx->GlobalObject(), {}, &out, &err)) {
    if (!err.empty())
      ULTRA_LOG_ERROR("webrt", "timer %llu callback error: %s", (unsigned long long)id,
                      err.c_str());
    else
      ULTRA_LOG_ERROR("webrt", "timer %llu callback failed (no exception text)",
                      (unsigned long long)id);
  }
  // setInterval: أعد التسليح فقط إن لم يُلغِ الكولباك المؤقت نفسه
  if (repeat) {
    if (auto* after = impl->Find(id)) {
      if (!after->cleared) {
        after->task_id = impl->loop->Schedule([impl, id]() { FireTimer(impl, id); }, interval_ms);
        if (!after->task_id) after->cleared = true;
      }
    }
  }
  impl->CompactCleared();
}

WebRuntime::~WebRuntime() {
  if (!impl_) return;
  if (std::this_thread::get_id() != impl_->owner) std::terminate();
  impl_->Stop();
  if (!impl_->loop_lifetime.expired()) impl_->loop->ClearMicrotaskHook(impl_->hook_registration);
  impl_->ctx = nullptr;
}

}  // namespace ultra::webrt
