/* PrimeChain Labs: the drawings on curves-live.html (Additional work, live).
   1. The semicircle: every counted curve's trace t as t / 2√q, against the curve the theory predicts.
   2. Growth: curves counted and distinct factor primes, by height.
   3. A small field: the same rule over a prime small enough to draw, in the browser, nothing loaded.
   Colors are the site's chart palette (charts.js): blue for counted data, orange for theory or the
   current step. No library. */
var CURVES = (function () {
  var NS = "http://www.w3.org/2000/svg";
  var BLUE = "#338ced", ORANGE = "#e76624", AQUA = "#00a888";
  var GRID = "#262c36", TEXT = "#e8e8e8", MUTED = "#9aa3b2", SURFACE = "#161a21";

  function el(tag, attrs, parent) {
    var e = document.createElementNS(NS, tag);
    for (var k in attrs) e.setAttribute(k, attrs[k]);
    if (parent) parent.appendChild(e);
    return e;
  }
  function txt(parent, x, y, s, attrs) {
    var a = { x: x, y: y, fill: MUTED, "font-size": 11 };
    for (var k in attrs || {}) a[k] = attrs[k];
    el("text", a, parent).textContent = s;
  }
  function tipBox(box) {
    var t = document.createElement("div");
    t.className = "pc-tip";
    t.style.display = "none";
    box.appendChild(t);
    return t;
  }
  function showTip(t, svg, ev, lines) {
    t.textContent = "";
    lines.forEach(function (l, i) {
      var d = document.createElement("div");
      d.className = i === 0 ? "pc-tip-title" : "pc-tip-row";
      d.textContent = l;
      t.appendChild(d);
    });
    var r = svg.getBoundingClientRect(), x = ev.clientX - r.left, y = ev.clientY - r.top;
    t.style.display = "block";
    t.style.left = Math.min(x + 14, r.width - t.offsetWidth - 4) + "px";
    t.style.top = Math.max(0, y - t.offsetHeight - 10) + "px";
  }
  function legend(box, items) {
    var d = document.createElement("div");
    d.className = "pc-legend";
    items.forEach(function (it) {
      var s = document.createElement("span");
      var k = document.createElement("span");
      k.className = "pc-key" + (it.line ? " line" : "");
      k.style.background = it.color;
      s.appendChild(k);
      s.appendChild(document.createTextNode(it.name));
      d.appendChild(s);
    });
    box.appendChild(d);
  }
  function tableView(box, head, rows, label) {
    var det = document.createElement("details");
    det.className = "pc-table";
    var sum = document.createElement("summary");
    sum.textContent = label || "Show as a table";
    det.appendChild(sum);
    var t = document.createElement("table");
    var tr = document.createElement("tr");
    head.forEach(function (h) { var th = document.createElement("th"); th.textContent = h; tr.appendChild(th); });
    t.appendChild(tr);
    rows.forEach(function (r) {
      var tr2 = document.createElement("tr");
      r.forEach(function (c, i) { var td = document.createElement("td"); if (i) td.className = "num"; td.textContent = c; tr2.appendChild(td); });
      t.appendChild(tr2);
    });
    det.appendChild(t);
    box.appendChild(det);
  }
  function fmt(x, d) { return Number(x).toLocaleString("en-US", { maximumFractionDigits: d || 0, minimumFractionDigits: d || 0 }); }
  function niceMax(v) {
    if (v <= 0) return 1;
    var p = Math.pow(10, Math.floor(Math.log10(v))), m = v / p;
    return (m <= 1 ? 1 : m <= 2 ? 2 : m <= 2.5 ? 2.5 : m <= 5 ? 5 : 10) * p;
  }

  // ------------------------------------------------------------ 1. the semicircle
  // The share of curves with t / 2√q in [x0, x1], if traces follow the semicircle (2/π)√(1 − x²).
  function semicircleShare(x0, x1) {
    function F(x) { x = Math.max(-1, Math.min(1, x)); return 0.5 + (x * Math.sqrt(1 - x * x) + Math.asin(x)) / Math.PI; }
    return F(x1) - F(x0);
  }
  // hist: counts in equal bins over [-r, r] (opts.range, default 1); latest: values of t / 2√q to mark under the axis;
  // opts.binLabel(i): the tooltip title of bin i
  function semicircle(box, hist, latest, opts) {
    opts = opts || {};
    box.textContent = "";
    box.classList.add("pc-chart");
    var total = hist.reduce(function (a, b) { return a + b; }, 0);
    if (!total) { box.textContent = "No curves yet."; return; }
    var nb = hist.length, W = 720, H = opts.height || 240, L = 52, R = 14, T = 12, B = latest && latest.length ? 58 : 32;
    var rr = opts.range || 1;
    var expect = hist.map(function (_, i) { return total * semicircleShare(-rr + 2 * rr * i / nb, -rr + 2 * rr * (i + 1) / nb); });
    var top = niceMax(Math.max(Math.max.apply(null, hist), Math.max.apply(null, expect)));
    var PH = H - T - B, band = (W - L - R) / nb, bw = Math.max(1, band - 2);
    var X = function (x) { return L + (x + rr) / (2 * rr) * (W - L - R); };
    var Y = function (v) { return T + (1 - v / top) * PH; };
    var svg = el("svg", { viewBox: "0 0 " + W + " " + H, role: "img", "aria-label": opts.label || "traces against the semicircle" }, box);
    for (var g = 0; g <= 4; g++) {
      var v = top * g / 4;
      el("line", { x1: L, x2: W - R, y1: Y(v), y2: Y(v), stroke: GRID }, svg);
      txt(svg, L - 8, Y(v) + 4, fmt(v), { "text-anchor": "end" });
    }
    [-1, -0.5, 0, 0.5, 1].forEach(function (x) { txt(svg, X(x), T + PH + 16, String(x), { "text-anchor": "middle" }); });
    var t = tipBox(box);
    hist.forEach(function (c, i) {
      var x = L + i * band + 1, y = Y(c), h = Y(0) - y, r = Math.min(4, bw / 2, h);
      var bar = el("path", { d: h <= 0 ? "" : "M" + x + " " + Y(0) + " V" + (y + r) + " Q" + x + " " + y + " " + (x + r) + " " + y + " H" + (x + bw - r) +
                             " Q" + (x + bw) + " " + y + " " + (x + bw) + " " + (y + r) + " V" + Y(0) + " Z", fill: BLUE }, svg);
      var hit = el("rect", { x: L + i * band, y: T, width: band, height: PH, fill: "transparent" }, svg);
      var x0 = -rr + 2 * rr * i / nb, x1 = x0 + 2 * rr / nb;
      hit.addEventListener("pointermove", function (ev) {
        bar.setAttribute("fill-opacity", 0.75);
        showTip(t, svg, ev, [opts.binLabel ? opts.binLabel(i) : "t / 2√q from " + x0.toFixed(2) + " to " + x1.toFixed(2), "counted: " + fmt(c), "the semicircle predicts: " + fmt(expect[i], 1)]);
      });
      hit.addEventListener("pointerleave", function () { bar.setAttribute("fill-opacity", 1); t.style.display = "none"; });
    });
    var d = "";
    for (var k = 0; k <= 200; k++) {
      var xx = -1 + 2 * k / 200, dens = (2 / Math.PI) * Math.sqrt(Math.max(0, 1 - xx * xx));
      d += (k ? " L" : "M") + X(xx).toFixed(1) + " " + Y(dens * total * 2 * rr / nb).toFixed(1);
    }
    el("path", { d: d, fill: "none", stroke: ORANGE, "stroke-width": 2, "pointer-events": "none" }, svg);
    if (latest && latest.length) {  // the latest curves, as dots in the Hasse window
      var yl = T + PH + 36;
      el("line", { x1: X(-1), x2: X(1), y1: yl, y2: yl, stroke: GRID, "stroke-width": 2 }, svg);
      txt(svg, X(-1) - 8, yl + 4, "latest", { "text-anchor": "end" });
      latest.forEach(function (p) {
        var c = el("circle", { cx: X(p.x), cy: yl, r: 5, fill: AQUA, stroke: SURFACE, "stroke-width": 2 }, svg);
        c.addEventListener("pointermove", function (ev) { showTip(t, svg, ev, [p.label, "t / 2√q = " + p.x.toFixed(3)]); });
        c.addEventListener("pointerleave", function () { t.style.display = "none"; });
      });
    }
    legend(box, [{ name: "curves counted", color: BLUE }, { name: "the semicircle (2/π)√(1 − x²)", color: ORANGE, line: true }]
      .concat(latest && latest.length ? [{ name: "the latest blocks' curves", color: AQUA }] : []));
    tableView(box, [opts.binLabel ? "trace" : "t / 2√q", "counted", "predicted"], hist.map(function (c, i) {
      return [opts.binLabel ? opts.binLabel(i) : (-rr + 2 * rr * i / nb).toFixed(2) + " to " + (-rr + 2 * rr * (i + 1) / nb).toFixed(2), fmt(c), fmt(expect[i], 1)];
    }));
  }

  // ------------------------------------------------------------ 2. growth by height
  // series: [{name, color, points: [[height, value]]}]
  function growth(box, series, opts) {
    opts = opts || {};
    box.textContent = "";
    box.classList.add("pc-chart");
    series = series.filter(function (s) { return s.points.length > 1; });
    if (!series.length) { box.textContent = "Not enough points yet."; return; }
    var W = 720, H = 220, L = 60, R = 14, T = 12, B = 28, h0 = Infinity, h1 = -Infinity, vmax = 0;
    series.forEach(function (s) { s.points.forEach(function (p) { h0 = Math.min(h0, p[0]); h1 = Math.max(h1, p[0]); vmax = Math.max(vmax, p[1]); }); });
    var top = niceMax(vmax);
    var X = function (h) { return L + (h - h0) / (h1 - h0) * (W - L - R); };
    var Y = function (v) { return T + (1 - v / top) * (H - T - B); };
    var svg = el("svg", { viewBox: "0 0 " + W + " " + H, role: "img", "aria-label": opts.label || "growth by height" }, box);
    for (var g = 0; g <= 4; g++) {
      var v = top * g / 4;
      el("line", { x1: L, x2: W - R, y1: Y(v), y2: Y(v), stroke: GRID }, svg);
      txt(svg, L - 8, Y(v) + 4, fmt(v), { "text-anchor": "end" });
    }
    for (var k = 0; k <= 4; k++) {
      var hh = h0 + (h1 - h0) * k / 4;
      txt(svg, X(hh), H - 8, "height " + fmt(Math.round(hh / 100) * 100), { "text-anchor": k === 0 ? "start" : k === 4 ? "end" : "middle" });
    }
    series.forEach(function (s) {
      el("path", { d: s.points.map(function (p, i) { return (i ? "L" : "M") + X(p[0]).toFixed(1) + " " + Y(p[1]).toFixed(1); }).join(" "),
                   fill: "none", stroke: s.color, "stroke-width": 2, "stroke-linejoin": "round" }, svg);
    });
    var t = tipBox(box), cross = el("line", { y1: T, y2: H - B, stroke: MUTED, "stroke-width": 1, display: "none" }, svg);
    var hit = el("rect", { x: L, y: T, width: W - L - R, height: H - T - B, fill: "transparent" }, svg);
    hit.addEventListener("pointermove", function (ev) {
      var r = svg.getBoundingClientRect(), hx = h0 + ((ev.clientX - r.left) * W / r.width - L) / (W - L - R) * (h1 - h0);
      var lines = [];
      series.forEach(function (s) {
        var best = s.points[0];
        s.points.forEach(function (p) { if (Math.abs(p[0] - hx) < Math.abs(best[0] - hx)) best = p; });
        if (!lines.length) { lines.push("height " + fmt(best[0])); cross.setAttribute("x1", X(best[0])); cross.setAttribute("x2", X(best[0])); }
        lines.push(s.name + ": " + fmt(best[1]));
      });
      cross.setAttribute("display", "inline");
      showTip(t, svg, ev, lines);
    });
    hit.addEventListener("pointerleave", function () { cross.setAttribute("display", "none"); t.style.display = "none"; });
    legend(box, series.map(function (s) { return { name: s.name, color: s.color, line: true }; }));
    tableView(box, ["height"].concat(series.map(function (s) { return s.name; })), series[0].points.map(function (p, i) {
      return [fmt(p[0])].concat(series.map(function (s) { return s.points[i] ? fmt(s.points[i][1]) : ""; }));
    }).reverse());
  }

  // ------------------------------------------------------------ 3. a small field
  function mod(a, p) { a %= p; return a < 0 ? a + p : a; }
  function inv(a, p) {  // p prime, a != 0
    var t = 0, nt = 1, r = p, nr = mod(a, p);
    while (nr) { var q = Math.floor(r / nr), x; x = t - q * nt; t = nt; nt = x; x = r - q * nr; r = nr; nr = x; }
    return mod(t, p);
  }
  // Points are [x, y]; null is the point at infinity O.
  function add(P, Q, a, p) {
    if (!P) return Q;
    if (!Q) return P;
    if (P[0] === Q[0] && mod(P[1] + Q[1], p) === 0) return null;
    var m = P[0] === Q[0] ? mod((3 * P[0] * P[0] + a) * inv(2 * P[1], p), p) : mod((Q[1] - P[1]) * inv(Q[0] - P[0], p), p);
    var x = mod(m * m - P[0] - Q[0], p);
    return [x, mod(m * (P[0] - x) - P[1], p)];
  }
  function points(p, a, b) {
    var roots = {}, out = [];
    for (var y = 0; y < p; y++) { var s = (y * y) % p; (roots[s] = roots[s] || []).push(y); }
    for (var x = 0; x < p; x++) (roots[mod(x * x * x + a * x + b, p)] || []).forEach(function (y) { out.push([x, y]); });
    return out;
  }
  function factor(n) {
    var f = [];
    for (var d = 2; d * d <= n; d++) { var e = 0; while (n % d === 0) { n /= d; e++; } if (e) f.push([d, e]); }
    if (n > 1) f.push([n, 1]);
    return f;
  }
  function factorText(f) { return f.map(function (x) { return x[1] > 1 ? x[0] + "^" + x[1] : String(x[0]); }).join(" × "); }
  function isPrime(n) { if (n < 2) return false; for (var d = 2; d * d <= n; d++) if (n % d === 0) return false; return true; }

  function toy(box) {
    var PRIMES = [];
    for (var k = 5; k <= 251; k++) if (isPrime(k)) PRIMES.push(k);
    box.innerHTML = "";
    var form = document.createElement("div");
    form.className = "toy-form";
    form.innerHTML = '<label>p <select id="toy-p"></select></label> <label>a <input id="toy-a" type="number" value="2"></label> ' +
      '<label>b <input id="toy-b" type="number" value="3"></label> <button id="toy-new" type="button">another curve</button> ' +
      '<button id="toy-step" type="button">next multiple</button> <button id="toy-all" type="button">all multiples</button>';
    box.appendChild(form);
    var sel = form.querySelector("#toy-p");
    PRIMES.forEach(function (q) { var o = document.createElement("option"); o.value = q; o.textContent = q; if (q === 101) o.selected = true; sel.appendChild(o); });
    var info = document.createElement("p");
    info.className = "toy-info";
    box.appendChild(info);
    var chart = document.createElement("div");
    chart.className = "pc-chart";
    box.appendChild(chart);
    var steps = document.createElement("p");
    steps.className = "small toy-steps";
    box.appendChild(steps);
    var st = { p: 101, a: 2, b: 3, P: null, k: 1, pts: [], N: 0 };

    function draw() {
      var p = st.p, a = st.a, b = st.b, W = 560, M = 34, S = (W - M - 10) / p, r = Math.max(2.2, Math.min(4.5, S * 0.42));
      chart.textContent = "";
      var svg = el("svg", { viewBox: "0 0 " + W + " " + W, role: "img", "aria-label": "the points of y² = x³ + " + a + "x + " + b + " over " + p }, chart);
      var X = function (x) { return M + (x + 0.5) * S; }, Y = function (y) { return W - M - (y + 0.5) * S; };
      el("rect", { x: M, y: 10, width: p * S, height: p * S, fill: "none", stroke: GRID }, svg);
      el("line", { x1: M, x2: M + p * S, y1: Y((p - 1) / 2), y2: Y((p - 1) / 2), stroke: GRID, "stroke-dasharray": "3 4" }, svg);
      txt(svg, M, W - M + 16, "0", {});
      txt(svg, M + p * S, W - M + 16, "x = " + (p - 1), { "text-anchor": "end" });
      txt(svg, M - 6, W - M, "0", { "text-anchor": "end" });
      txt(svg, M - 6, 20, "y = " + (p - 1), { "text-anchor": "end" });
      var t = tipBox(chart);
      var disc = mod(4 * a * a * a + 27 * b * b, p);
      if (disc === 0) {
        info.textContent = "4a³ + 27b² ≡ 0 (mod " + p + "): this curve is singular, not an elliptic curve. The chain refuses such a curve; choose another a or b.";
        steps.textContent = "";
        return;
      }
      // the multiples of P, up to the current k
      var mult = [], Q = null, order = 0;
      if (st.P) {
        for (var i = 1; i <= st.N; i++) {
          Q = add(Q, st.P, a, p);
          if (!Q) { order = i; break; }
          if (i === st.N) order = st.N;  // not reached for a true point; a guard
          if (i <= st.k) mult.push(Q);
        }
      }
      st.order = order;
      var path = mult.map(function (m, i) { return (i ? "L" : "M") + X(m[0]).toFixed(1) + " " + Y(m[1]).toFixed(1); }).join(" ");
      if (mult.length > 1) el("path", { d: path, fill: "none", stroke: ORANGE, "stroke-width": 1, "stroke-opacity": 0.55 }, svg);
      var onPath = {};
      mult.forEach(function (m, i) { onPath[m[0] + "," + m[1]] = i + 1; });
      st.pts.forEach(function (pt) {
        var key = pt[0] + "," + pt[1], k = onPath[key];
        var isP = st.P && pt[0] === st.P[0] && pt[1] === st.P[1];
        var c = el("circle", { cx: X(pt[0]), cy: Y(pt[1]), r: isP ? r + 2 : r, fill: k ? ORANGE : BLUE, stroke: isP ? TEXT : SURFACE,
                               "stroke-width": isP ? 2 : S < 4 ? 0 : 1, style: "cursor:pointer" }, svg);
        c.addEventListener("pointermove", function (ev) {
          showTip(t, svg, ev, ["(" + pt[0] + ", " + pt[1] + ")"].concat(k ? [k + "P"] : []).concat(["click: start from this point"]));
        });
        c.addEventListener("pointerleave", function () { t.style.display = "none"; });
        c.addEventListener("click", function () { st.P = pt; st.k = 1; draw(); });
      });
      var w = 2 * Math.sqrt(p), f = factor(st.N), tr = p + 1 - st.N;
      info.innerHTML = "";
      var lines = ["y² = x³ + " + a + "x + " + b + " over the field of " + p + ": " + st.pts.length + " dots, plus the point at infinity, so N = " + st.N + ".",
                   "Trace t = p + 1 − N = " + tr + "; Hasse allows N from " + Math.ceil(p + 1 - w) + " to " + Math.floor(p + 1 + w) +
                   " (t / 2√p = " + (tr / w).toFixed(3) + "). N = " + factorText(f) + "."];
      lines.forEach(function (l) { var s = document.createElement("span"); s.textContent = l; info.appendChild(s); info.appendChild(document.createElement("br")); });
      if (st.P) {
        var shown = (mult.length < order - 1 ? "P, 2P, …, " + mult.length + "P shown" : "all " + (order - 1) + " multiples shown") +
          " (orange: " + mult.length + " of the " + st.pts.length + " dots; blue: " + (st.pts.length - mult.length) + " not reached yet)";
        steps.textContent = "P = (" + st.P[0] + ", " + st.P[1] + "). " + shown + "; " + order + "P is the point at infinity, so P has order " + order +
          ", which divides N = " + st.N + (order === st.N ? " (P reaches every point)." : " (N / " + order + " = " + st.N / order + ").") +
          (countMultiples(order, p) === 1
            ? " Only one multiple of " + order + " lies in the Hasse window, so this point alone proves N."
            : " Several multiples of " + order + " lie in the Hasse window, so this point alone does not prove N; the chain would need a point of larger order.");
      } else {
        steps.textContent = "Click a dot to choose P, then step through its multiples.";
      }
    }
    function countMultiples(o, p) {
      var w = Math.floor(2 * Math.sqrt(p)), lo = p + 1 - w, hi = p + 1 + w;
      return Math.floor(hi / o) - Math.floor((lo - 1) / o);
    }
    function set() {
      st.p = Number(sel.value);
      st.a = mod(Math.round(Number(form.querySelector("#toy-a").value) || 0), st.p);
      st.b = mod(Math.round(Number(form.querySelector("#toy-b").value) || 0), st.p);
      st.pts = points(st.p, st.a, st.b);
      st.N = st.pts.length + 1;
      st.P = st.pts.filter(function (q) { return q[1] !== 0; })[0] || null;
      st.k = 1;
      draw();
    }
    sel.addEventListener("change", set);
    form.querySelector("#toy-a").addEventListener("change", set);
    form.querySelector("#toy-b").addEventListener("change", set);
    form.querySelector("#toy-new").addEventListener("click", function () {
      form.querySelector("#toy-a").value = Math.floor(Math.random() * st.p);
      form.querySelector("#toy-b").value = Math.floor(Math.random() * st.p);
      set();
    });
    form.querySelector("#toy-step").addEventListener("click", function () { if (st.P) { st.k = st.k + 1 >= (st.order || st.N) ? 1 : st.k + 1; draw(); } });
    form.querySelector("#toy-all").addEventListener("click", function () { if (st.P) { st.k = st.N; draw(); } });
    set();
    return { p: function () { return st.p; } };
  }

  // Every curve over a small field: the traces of all a, b, against the semicircle.
  function toyCensus(box, p) {
    // one bar per trace: t is a whole number from -⌊2√p⌋ to ⌊2√p⌋
    var w = 2 * Math.sqrt(p), wf = Math.floor(w), nb = 2 * wf + 1, hist = [];
    for (var i = 0; i < nb; i++) hist.push(0);
    var sq = {};
    for (var y = 0; y < p; y++) { var s = (y * y) % p; sq[s] = (sq[s] || 0) + 1; }
    var curves = 0;
    for (var a = 0; a < p; a++) for (var b = 0; b < p; b++) {
      if (mod(4 * a * a * a + 27 * b * b, p) === 0) continue;
      var N = 1;
      for (var x = 0; x < p; x++) N += sq[mod(x * x * x + a * x + b, p)] || 0;
      var t = p + 1 - N, bin = Math.min(nb - 1, Math.max(0, t + wf));
      hist[bin]++;
      curves++;
    }
    semicircle(box, hist, null, { height: 200, range: (wf + 0.5) / w, label: "traces of every curve over the field of " + p,
                                  binLabel: function (i) { return "t = " + (i - wf); } });
    return curves;
  }

  return { semicircle: semicircle, growth: growth, toy: toy, toyCensus: toyCensus, BLUE: BLUE, AQUA: AQUA, ORANGE: ORANGE };
})();
