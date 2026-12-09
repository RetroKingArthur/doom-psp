/* DOOM for PSP: the launcher's text, drawn with Freedoom's font.
 *
 * Every element with class "px" is redrawn in the Doom menu font
 * (img/font.png: Freedoom's STCFN glyphs in the launcher's colours, and the
 * PSP's buttons). Its colour is px-red (the font's own), px-gold, px-grey or
 * px-white; its size is its CSS font-size (a glyph is 8 font pixels high,
 * scaled by a whole number). The text stays in the page for screen readers
 * and search; without JavaScript it shows as plain text.
 *
 * In the text (or its data-px), the buttons are written as the characters
 * ✕ ○ □ △, or [START] [SELECT] [L] [R] [UPDOWN] [LEFTRIGHT]. A no-break
 * space keeps a button with its word.
 */
(function () {
  "use strict";
  var M = {"row":12,"top":2,"colours":["red","gold","grey","white"],"space":4,"glyphs":{"!":[0,4],"\"":[4,7],"#":[11,9],"$":[20,7],"%":[27,9],"&":[36,8],"'":[44,4],"(":[48,6],")":[54,6],"*":[60,8],"+":[68,7],",":[75,4],"-":[79,7],".":[86,4],"/":[90,7],"0":[97,7],"1":[104,5],"2":[109,7],"3":[116,7],"4":[123,7],"5":[130,7],"6":[137,7],"7":[144,7],"8":[151,8],"9":[159,7],":":[166,4],";":[170,4],"<":[174,6],"=":[180,7],">":[187,6],"?":[193,7],"@":[200,9],"A":[209,9],"B":[218,8],"C":[226,8],"D":[234,8],"E":[242,7],"F":[249,7],"G":[256,7],"H":[263,7],"I":[270,6],"J":[276,7],"K":[283,7],"L":[290,7],"M":[297,9],"N":[306,8],"O":[314,9],"P":[323,8],"Q":[331,9],"R":[340,7],"S":[347,8],"T":[355,8],"U":[363,8],"V":[371,9],"W":[380,9],"X":[389,8],"Y":[397,8],"Z":[405,7],"[":[412,6],"\\":[418,7],"]":[425,6],"^":[431,7],"_":[438,7],"`":[445,4]},"buttons":{"cross":[453,8,9],"circle":[462,8,9],"square":[471,8,9],"triangle":[480,8,9],"start":[489,23,25],"select":[513,27,29],"l":[541,11,12],"r":[553,11,12],"dpad":[565,8,9],"updown":[574,8,9],"leftright":[583,8,9],"up":[592,8,9],"down":[601,8,9],"left":[610,8,9],"right":[619,8,9]}};
  var SRC_Y = 1, H = 9; // the rows used of each strip: the text's top is 1 down
  var BUTTON_CHARS = { "✕": "cross", "○": "circle", "□": "square", "△": "triangle" };
  var atlas = new Image();
  var ready = false;

  function strip(el) {
    var c = el.classList;
    var name = c.contains("px-gold") ? "gold" : c.contains("px-grey") ? "grey" : c.contains("px-white") ? "white" : "red";
    return M.colours.indexOf(name);
  }

  // The text as words; each a list of [x, width, advance, fromButtons].
  function layout(text) {
    var words = [], word = [];
    var re = /\[(START|SELECT|L|R|UPDOWN|LEFTRIGHT|DPAD)\]|[\s\S]/g, m;
    function end() { if (word.length) { words.push(word); word = []; } }
    while ((m = re.exec(text))) {
      if (m[1]) {
        var b = M.buttons[m[1].toLowerCase()];
        word.push([b[0], b[1], b[2], true]);
        continue;
      }
      var ch = m[0];
      if (ch === " " || ch === "\n" || ch === "\t") { end(); continue; }
      if (ch === " ") { word.push(null); continue; }
      if (BUTTON_CHARS[ch]) {
        var g = M.buttons[BUTTON_CHARS[ch]];
        word.push([g[0], g[1], g[2], true]);
        continue;
      }
      var glyph = M.glyphs[ch.toUpperCase()];
      if (ch === "’") glyph = M.glyphs["'"];
      if (ch === "–" || ch === "—") glyph = M.glyphs["-"];
      word.push(glyph ? [glyph[0], glyph[1], glyph[1], false] : null);
    }
    end();
    return words;
  }

  function scaleOf(el) {
    var size = parseFloat(getComputedStyle(el).fontSize) || 16;
    return Math.max(1, Math.round(size / 8));
  }

  function render(el) {
    var scale = scaleOf(el);
    if (el._pxScale === scale) return;
    el._pxScale = scale;
    var text = el.getAttribute("data-px") || el._pxText || el.textContent;
    if (!el._pxText) el._pxText = text;
    var dpr = Math.max(1, Math.ceil(window.devicePixelRatio || 1));
    var k = scale * dpr;
    var row = strip(el);
    var holder = document.createElement("span");
    holder.className = "px-art";
    holder.setAttribute("aria-hidden", "true");
    layout(text).forEach(function (word, i) {
      var width = 0;
      word.forEach(function (g) { width += g ? g[2] : M.space; });
      var canvas = document.createElement("canvas");
      canvas.width = width * k;
      canvas.height = H * k;
      canvas.style.width = width * scale + "px";
      canvas.style.height = H * scale + "px";
      canvas.style.marginRight = M.space * scale + "px";
      var ctx = canvas.getContext("2d");
      ctx.imageSmoothingEnabled = false;
      var x = 0;
      word.forEach(function (g) {
        if (!g) { x += M.space; return; }
        var sy = (g[3] ? M.colours.length : row) * M.row + SRC_Y;
        ctx.drawImage(atlas, g[0], sy, g[1], H, x * k, 0, g[1] * k, H * k);
        x += g[2];
      });
      holder.appendChild(canvas);
    });
    var old = el.querySelector(":scope > .px-art");
    if (old) old.remove();
    if (!el.querySelector(":scope > .px-text")) {
      var keep = document.createElement("span");
      keep.className = "px-text";
      while (el.firstChild) keep.appendChild(el.firstChild);
      el.appendChild(keep);
    }
    el.appendChild(holder);
    el.classList.add("px-on");
  }

  function renderAll(force) {
    if (!ready) return;
    var els = document.querySelectorAll(".px");
    for (var i = 0; i < els.length; i++) {
      if (force) els[i]._pxScale = 0;
      render(els[i]);
    }
  }

  atlas.onload = function () {
    ready = true;
    // (A question open from the start: gold too.)
    var open = document.querySelectorAll(".faq details[open] summary .px");
    for (var i = 0; i < open.length; i++) open[i].classList.add("px-gold");
    renderAll();
  };
  atlas.src = (document.currentScript && document.currentScript.getAttribute("data-font")) || "img/font.png";

  var timer = 0;
  window.addEventListener("resize", function () {
    clearTimeout(timer);
    timer = setTimeout(function () { renderAll(false); }, 120);
  });
  window.pxFont = { refresh: renderAll };

  // The FAQ: a question opened turns gold (closed, red again).
  document.addEventListener("toggle", function (e) {
    var details = e.target;
    if (!details.closest || !details.closest(".faq")) return;
    var px = details.querySelector("summary .px");
    if (!px) return;
    px.classList.toggle("px-gold", details.open);
    px._pxScale = 0;
    if (ready) render(px);
  }, true);
})();

/* The tabs: the section in view is underlined, as the launcher's current
 * tab; L and R (on the bar, or the keyboard's L and R keys) go to the one
 * before and after; L from the first goes back to the top. */
(function () {
  "use strict";
  var tabs = Array.prototype.slice.call(document.querySelectorAll(".tabs a[data-tab]"));
  if (!tabs.length) return;
  var sections = tabs.map(function (a) { return document.getElementById(a.getAttribute("data-tab")); });
  var current = -1;
  function pick() {
    var mark = window.innerHeight * 0.35, best = -1;
    sections.forEach(function (s, i) { if (s && s.getBoundingClientRect().top <= mark) best = i; });
    if (best === current) return;
    current = best;
    tabs.forEach(function (a, i) {
      a.classList.toggle("current", i === best);
      if (i === best) {
        a.setAttribute("aria-current", "true");
        var strip = a.parentNode;
        var left = a.offsetLeft - (strip.clientWidth - a.offsetWidth) / 2;
        if (strip.scrollWidth > strip.clientWidth) strip.scrollTo({ left: left, behavior: "smooth" });
      } else {
        a.removeAttribute("aria-current");
      }
    });
  }
  function go(step) {
    var i = (current < 0 ? -1 : current) + step;
    if (i < 0) {
      window.scrollTo({ top: 0, behavior: "smooth" });
      return;
    }
    sections[Math.min(sections.length - 1, i)].scrollIntoView({ behavior: "smooth" });
  }
  var l = document.querySelector(".tabs .shoulder-l"), r = document.querySelector(".tabs .shoulder-r");
  if (l) l.addEventListener("click", function (e) { e.preventDefault(); go(-1); });
  if (r) r.addEventListener("click", function (e) { e.preventDefault(); go(1); });
  document.addEventListener("keydown", function (e) {
    if (e.metaKey || e.ctrlKey || e.altKey || e.repeat) return;
    var t = e.target;
    if (t && (t.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName))) return;
    var k = e.key.toLowerCase();
    if (k === "l") { e.preventDefault(); go(-1); }
    else if (k === "r") { e.preventDefault(); go(1); }
  });
  window.addEventListener("scroll", pick, { passive: true });
  pick();
})();
