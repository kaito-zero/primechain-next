/* PrimeChain Labs: small SVG charts for the live pages (explorer.html, economy.html, rings.html).
   No library, nothing loaded from other sites. Dark surface only, like the site.
   Marks: 2px lines with a 10% wash, columns <= 24px with a 4px rounded top and a 2px gap, recessive
   hairline grid, a crosshair tooltip on line charts and a tooltip per bar; every chart gets a table view.
   Series colors are the reference palette's dark steps (blue, orange, aqua, yellow, magenta), in order. */
var PC = (function () {
  var COLORS = ["#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b"];
  var NS = "http://www.w3.org/2000/svg";
  var GRID = "#262c36", TEXT = "#e8e8e8", MUTED = "#9aa3b2", SURFACE = "#161a21";

  function el(tag, attrs, parent) {
    var e = document.createElementNS(NS, tag);
    for (var k in attrs) e.setAttribute(k, attrs[k]);
    if (parent) parent.appendChild(e);
    return e;
  }
  function html(tag, cls, text, parent) {
    var e = document.createElement(tag);
    if (cls) e.className = cls;
    if (text !== undefined) e.textContent = text;
    if (parent) parent.appendChild(e);
    return e;
  }
  function n(x, digits) {
    return Number(x).toLocaleString("en-US", { maximumFractionDigits: digits === undefined ? 0 : digits });
  }
  function compact(x) {
    var a = Math.abs(x);
    if (a >= 1e9) return n(x / 1e9, 1) + "B";
    if (a >= 1e6) return n(x / 1e6, 1) + "M";
    if (a >= 1e4) return n(x / 1e3, 0) + "K";
    if (a >= 10) return n(x, 0);
    return n(x, a >= 1 ? 1 : 3);
  }
  function niceStep(v) {
    if (v <= 0) return 1;
    var p = Math.pow(10, Math.floor(Math.log10(v))), m = v / p;
    return (m <= 1 ? 1 : m <= 2 ? 2 : m <= 2.5 ? 2.5 : m <= 5 ? 5 : 10) * p;
  }
  function niceMax(v) {
    if (v <= 0) return 1;
    var p = Math.pow(10, Math.floor(Math.log10(v))), m = v / p;
    return (m <= 1 ? 1 : m <= 2 ? 2 : m <= 2.5 ? 2.5 : m <= 5 ? 5 : 10) * p;
  }
  function when(t) {
    var d = new Date(t * 1000);
    return d.toISOString().slice(5, 16).replace("T", " ") + " UTC";
  }
  function tip(box) {
    var t = html("div", "pc-tip", undefined, box);
    t.style.display = "none";
    return t;
  }
  function showTip(t, x, y, title, rows) {
    t.textContent = "";
    html("div", "pc-tip-title", title, t);
    rows.forEach(function (r) {
      var row = html("div", "pc-tip-row", undefined, t);
      if (r.color) { var k = html("span", "pc-key", undefined, row); k.style.background = r.color; }
      html("strong", "", r.value, row);
      html("span", "pc-tip-name", " " + r.name, row);
    });
    t.style.display = "block";
    var w = t.parentNode.clientWidth;
    t.style.left = Math.min(Math.max(0, x + 12), w - t.offsetWidth - 4) + "px";
    t.style.top = Math.max(0, y - 10) + "px";
  }
  function legend(box, series, kind) {
    if (series.length < 2) return;
    var l = html("div", "pc-legend", undefined, box);
    series.forEach(function (s, i) {
      var item = html("span", "pc-legend-item", undefined, l);
      var k = html("span", kind === "line" ? "pc-key" : "pc-swatch", undefined, item);
      k.style.background = s.color || COLORS[i];
      html("span", "", s.name, item);
    });
  }
  function table(box, head, rows) {
    var d = html("details", "pc-table", undefined, box);
    html("summary", "", "Show as a table", d);
    var t = html("table", "", undefined, d), tr = html("tr", "", undefined, t);
    head.forEach(function (h) { html("th", "", h, tr); });
    rows.forEach(function (r) {
      var row = html("tr", "", undefined, t);
      r.forEach(function (c) { html("td", "", c, row); });
    });
  }

  // Lines over time. series: [{name, points: [[t, v], ...]}]; opts: {unit, height, digits, fit}
  // fit: the scale fits the data (for a value that only grows, like the frontier) and no wash is drawn;
  // otherwise it starts at 0.
  function lines(box, series, opts) {
    opts = opts || {};
    box.textContent = "";
    box.classList.add("pc-chart");
    series = series.filter(function (s) { return s.points.length; });
    if (!series.length) { html("p", "small", "No data yet.", box); return; }
    series.forEach(function (s, i) { s.color = s.color || COLORS[i]; });
    var W = 720, H = opts.height || 220, L = 52, R = 14, T = 12, B = 26;
    var t0 = Infinity, t1 = -Infinity, vmax = 0, vmin = Infinity;
    series.forEach(function (s) {
      s.points.forEach(function (p) {
        t0 = Math.min(t0, p[0]); t1 = Math.max(t1, p[0]); vmax = Math.max(vmax, p[1]); vmin = Math.min(vmin, p[1]);
      });
    });
    if (t1 === t0) t1 = t0 + 1;
    var bottom = 0, top = niceMax(vmax), step = top / 4;
    if (opts.fit && vmax > vmin) {
      step = niceStep((vmax - vmin) / 4);
      bottom = Math.floor(vmin / step) * step;
      top = Math.ceil(vmax / step) * step;
      if (top === bottom) top = bottom + step;
    }
    var full = opts.fit && top >= 1e4 && step < top / 50;  // a narrow range of big numbers: ticks in full
    var X = function (t) { return L + (t - t0) / (t1 - t0) * (W - L - R); };
    var Y = function (v) { return T + (1 - (v - bottom) / (top - bottom)) * (H - T - B); };
    if (full) L = 64;
    var svg = el("svg", { viewBox: "0 0 " + W + " " + H, role: "img", "aria-label": opts.label || "chart" }, box);
    for (var v = bottom; v <= top + step / 2; v += step) {
      var y = Y(v);
      el("line", { x1: L, x2: W - R, y1: y, y2: y, stroke: GRID, "stroke-width": 1 }, svg);
      el("text", { x: L - 8, y: y + 4, "text-anchor": "end", fill: MUTED, "font-size": 11 }, svg).textContent = full ? n(v) : compact(v);
    }
    [t0, (t0 + t1) / 2, t1].forEach(function (t, i) {
      el("text", { x: X(t), y: H - 6, "text-anchor": i === 0 ? "start" : i === 2 ? "end" : "middle", fill: MUTED, "font-size": 11 }, svg)
        .textContent = when(t).slice(0, 11);
    });
    series.forEach(function (s) {
      var d = s.points.map(function (p, i) { return (i ? "L" : "M") + X(p[0]).toFixed(1) + " " + Y(p[1]).toFixed(1); }).join(" ");
      var last = s.points[s.points.length - 1];
      if (!opts.fit)
        el("path", { d: d + " L" + X(last[0]).toFixed(1) + " " + Y(0) + " L" + X(s.points[0][0]).toFixed(1) + " " + Y(0) + " Z",
                     fill: s.color, "fill-opacity": 0.1, stroke: "none" }, svg);
      el("path", { d: d, fill: "none", stroke: s.color, "stroke-width": 2, "stroke-linejoin": "round", "stroke-linecap": "round" }, svg);
      el("circle", { cx: X(last[0]), cy: Y(last[1]), r: 4, fill: s.color, stroke: SURFACE, "stroke-width": 2 }, svg);
    });
    // Crosshair: snaps to the nearest sample of the first series; the readout lists every series.
    var cross = el("line", { y1: T, y2: H - B, stroke: MUTED, "stroke-width": 1, visibility: "hidden" }, svg);
    var t = tip(box);
    var hit = el("rect", { x: L, y: T, width: W - L - R, height: H - T - B, fill: "transparent", tabindex: 0 }, svg);
    function at(px) {
      var ref = series[0].points, best = 0;
      for (var i = 1; i < ref.length; i++) if (Math.abs(X(ref[i][0]) - px) < Math.abs(X(ref[best][0]) - px)) best = i;
      return ref[best][0];
    }
    function valueAt(s, time) {
      var best = s.points[0];
      s.points.forEach(function (p) { if (Math.abs(p[0] - time) < Math.abs(best[0] - time)) best = p; });
      return best[1];
    }
    function move(ev) {
      var r = svg.getBoundingClientRect(), px = (ev.clientX - r.left) * W / r.width;
      var time = at(px), x = X(time);
      cross.setAttribute("x1", x); cross.setAttribute("x2", x); cross.setAttribute("visibility", "visible");
      showTip(t, x * r.width / W, (ev.clientY - r.top), when(time), series.map(function (s) {
        return { color: s.color, name: s.name, value: n(valueAt(s, time), opts.digits || 0) + (opts.unit ? " " + opts.unit : "") };
      }));
    }
    hit.addEventListener("pointermove", move);
    hit.addEventListener("pointerleave", function () { cross.setAttribute("visibility", "hidden"); t.style.display = "none"; });
    legend(box, series, "line");
    var rows = series[0].points.slice(-48).map(function (p) {
      return [when(p[0])].concat(series.map(function (s) { return n(valueAt(s, p[0]), opts.digits || 0); }));
    }).reverse();
    table(box, ["time"].concat(series.map(function (s) { return s.name + (opts.unit ? " (" + opts.unit + ")" : ""); })), rows);
  }

  // Columns, one series. items: [{label, value, title}]; opts: {unit, height}
  function columns(box, items, opts) {
    opts = opts || {};
    box.textContent = "";
    box.classList.add("pc-chart");
    if (!items.length) { html("p", "small", "No data yet.", box); return; }
    var W = 720, H = opts.height || 200, L = 52, R = 14, T = 12, B = 26;
    var top = niceMax(Math.max.apply(null, items.map(function (i) { return i.value; })));
    var band = (W - L - R) / items.length, bw = Math.min(24, Math.max(1, band - 2));
    var Y = function (v) { return T + (1 - v / top) * (H - T - B); };
    var svg = el("svg", { viewBox: "0 0 " + W + " " + H, role: "img", "aria-label": opts.label || "chart" }, box);
    for (var g = 0; g <= 4; g++) {
      var v = top * g / 4, y = Y(v);
      el("line", { x1: L, x2: W - R, y1: y, y2: y, stroke: GRID, "stroke-width": 1 }, svg);
      el("text", { x: L - 8, y: y + 4, "text-anchor": "end", fill: MUTED, "font-size": 11 }, svg).textContent = compact(v);
    }
    var t = tip(box);
    items.forEach(function (it, i) {
      var x = L + i * band + (band - bw) / 2, y = Y(it.value), h = Y(0) - y, r = Math.min(4, bw / 2, h);
      var d = h <= 0 ? "" : "M" + x + " " + Y(0) + " V" + (y + r) + " Q" + x + " " + y + " " + (x + r) + " " + y +
              " H" + (x + bw - r) + " Q" + (x + bw) + " " + y + " " + (x + bw) + " " + (y + r) + " V" + Y(0) + " Z";
      var bar = el("path", { d: d, fill: opts.color || COLORS[0] }, svg);
      var hit = el("rect", { x: L + i * band, y: T, width: band, height: H - T - B, fill: "transparent", tabindex: 0 }, svg);
      hit.addEventListener("pointermove", function (ev) {
        var r2 = svg.getBoundingClientRect();
        bar.setAttribute("fill-opacity", 0.75);
        showTip(t, (ev.clientX - r2.left), (ev.clientY - r2.top), it.title || it.label,
                [{ name: opts.unit || "", value: n(it.value, opts.digits || 0) }]);
      });
      hit.addEventListener("pointerleave", function () { bar.setAttribute("fill-opacity", 1); t.style.display = "none"; });
      if (items.length <= 12 || i === 0 || i === items.length - 1)
        el("text", { x: L + i * band + band / 2, y: H - 6, "text-anchor": items.length <= 12 ? "middle" : i === 0 ? "start" : "end",
                     fill: MUTED, "font-size": 11 }, svg).textContent = it.label;
    });
    table(box, ["", opts.unit || "value"], items.map(function (it) { return [it.title || it.label, n(it.value, opts.digits || 0)]; }).reverse());
  }

  // Horizontal bars, one series, value at the tip. items: [{label, value}]; opts: {unit, unitOne (for 1), digits}
  function bars(box, items, opts) {
    opts = opts || {};
    box.textContent = "";
    box.classList.add("pc-chart");
    if (!items.length) { html("p", "small", "No data yet.", box); return; }
    var W = 720, row = 30, L = 170, R = 90, H = items.length * row + 8;
    var top = Math.max.apply(null, items.map(function (i) { return i.value; })) || 1;
    var svg = el("svg", { viewBox: "0 0 " + W + " " + H, role: "img", "aria-label": opts.label || "chart" }, box);
    items.forEach(function (it, i) {
      var y = 4 + i * row + (row - 18) / 2, w = (W - L - R) * it.value / top, r = Math.min(4, w / 2);
      el("text", { x: L - 10, y: y + 13, "text-anchor": "end", fill: TEXT, "font-size": 12 }, svg).textContent = it.label;
      if (w > 0)
        el("path", { d: "M" + L + " " + y + " H" + (L + w - r) + " Q" + (L + w) + " " + y + " " + (L + w) + " " + (y + r) + " V" + (y + 18 - r) +
                     " Q" + (L + w) + " " + (y + 18) + " " + (L + w - r) + " " + (y + 18) + " H" + L + " Z", fill: opts.color || COLORS[0] }, svg);
      var unit = it.value === 1 && opts.unitOne ? opts.unitOne : opts.unit;
      el("text", { x: L + w + 8, y: y + 13, fill: TEXT, "font-size": 12 }, svg).textContent = n(it.value, opts.digits || 0) + (unit ? " " + unit : "");
    });
    table(box, ["", opts.unit || "value"], items.map(function (it) { return [it.label, n(it.value, opts.digits || 0)]; }));
  }

  function load(url) {
    return fetch(url + "?" + Math.floor(Date.now() / 60000), { cache: "no-store" }).then(function (r) {
      if (!r.ok) throw new Error(url + ": " + r.status);
      return r.json();
    });
  }
  function ago(seconds) {
    if (seconds < 90) return Math.max(0, Math.round(seconds)) + " seconds ago";
    if (seconds < 5400) return Math.round(seconds / 60) + " minutes ago";
    return Math.round(seconds / 3600) + " hours ago";
  }
  function short(a) { return a && a.length > 16 ? a.slice(0, 10) + "…" + a.slice(-4) : a; }
  return { lines: lines, columns: columns, bars: bars, load: load, n: n, compact: compact, ago: ago, short: short, when: when, html: html };
})();
