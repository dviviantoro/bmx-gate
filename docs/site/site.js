// BMX Gate build guide: step navigation, previous/next links, copy buttons and
// remembered checklists. Every page is complete without this file; this only adds
// the navigation and conveniences.
(function () {
  "use strict";

  // The order of the guide. `step` is the number shown to the reader.
  var PAGES = [
    { slug: "index", title: "Overview and flow", group: "Start here" },
    { slug: "materials", step: 1, title: "Materials and tools", group: "Prepare" },
    { slug: "software", step: 2, title: "Prepare your computer", group: "Prepare" },
    { slug: "simulation", step: 3, title: "Run the simulation", group: "Prepare" },
    { slug: "light-wiring", step: 4, title: "Light indicator: wire it", group: "Light indicator, first" },
    { slug: "light-flash", step: 5, title: "Light indicator: flash it, note its MAC", group: "Light indicator, first" },
    { slug: "gate-wiring", step: 6, title: "Gate controller: wire it", group: "Gate controller, second" },
    { slug: "gate-audio", step: 7, title: "Gate controller: test the audio", group: "Gate controller, second" },
    { slug: "gate-flash", step: 8, title: "Gate controller: flash it and pair it", group: "Gate controller, second" },
    { slug: "integration", step: 9, title: "Put the two gates together", group: "Finish" },
    { slug: "testing", step: 10, title: "Real testing", group: "Finish" },
    { slug: "reference", title: "Reference and troubleshooting", group: "Reference" }
  ];

  var here = document.body.getAttribute("data-page") || "index";

  function store(action, key, value) {
    try {
      if (action === "get") return window.localStorage.getItem(key);
      if (action === "set") window.localStorage.setItem(key, value);
      if (action === "remove") window.localStorage.removeItem(key);
    } catch (e) { /* private window or blocked storage: carry on without it */ }
    return null;
  }

  function href(slug) { return slug === "index" ? "index.html" : slug + ".html"; }

  // ----- side navigation -----
  function buildNav() {
    var nav = document.getElementById("steps");
    if (!nav) return;
    nav.textContent = "";
    var group = null, list = null;
    PAGES.forEach(function (p) {
      if (p.group !== group) {
        group = p.group;
        var h = document.createElement("h2");
        h.textContent = group;
        list = document.createElement("ul");
        nav.appendChild(h);
        nav.appendChild(list);
      }
      var li = document.createElement("li");
      var a = document.createElement("a");
      a.href = href(p.slug);
      var num = document.createElement("span");
      num.className = "num";
      num.textContent = p.step ? String(p.step) : (p.slug === "index" ? "★" : "?");
      var label = document.createElement("span");
      label.textContent = p.title;
      a.appendChild(num);
      a.appendChild(label);
      if (p.slug === here) a.setAttribute("aria-current", "page");
      else if (p.step && store("get", "bmxguide:done:" + p.slug) === "1") a.className = "done";
      li.appendChild(a);
      list.appendChild(li);
    });
  }

  // ----- previous / next -----
  function buildPager() {
    var host = document.querySelector(".pager");
    if (!host) return;
    var i = PAGES.findIndex(function (p) { return p.slug === here; });
    if (i < 0) return;
    function card(p, cls, dir) {
      var a = document.createElement("a");
      a.className = cls;
      a.href = href(p.slug);
      var small = document.createElement("small");
      small.textContent = dir + (p.step ? " · step " + p.step : "");
      var t = document.createElement("span");
      t.textContent = p.title;
      a.appendChild(small);
      a.appendChild(t);
      return a;
    }
    if (i > 0) host.appendChild(card(PAGES[i - 1], "prev", "Previous"));
    if (i < PAGES.length - 1) host.appendChild(card(PAGES[i + 1], "next", "Next"));
  }

  // ----- copy buttons on command blocks -----
  function addCopyButtons() {
    document.querySelectorAll("pre.cmd").forEach(function (pre) {
      var b = document.createElement("button");
      b.type = "button";
      b.className = "copy";
      b.textContent = "Copy";
      b.addEventListener("click", function () {
        var text = pre.innerText.replace(/\n$/, "");
        function done() { b.textContent = "Copied"; setTimeout(function () { b.textContent = "Copy"; }, 1500); }
        if (navigator.clipboard && navigator.clipboard.writeText) {
          navigator.clipboard.writeText(text).then(done, function () { b.textContent = "Select and copy"; });
        } else {
          var range = document.createRange();
          range.selectNodeContents(pre);
          var sel = window.getSelection();
          sel.removeAllRanges();
          sel.addRange(range);
          b.textContent = "Press Ctrl+C";
        }
      });
      pre.appendChild(b);
    });
  }

  // ----- checklists that remember what was ticked -----
  function setupChecklists() {
    var boxes = document.querySelectorAll("ul.check input[type=checkbox]");
    if (!boxes.length) return;
    var progress = document.querySelector(".progress");

    function update() {
      var n = 0;
      boxes.forEach(function (b) { if (b.checked) n++; });
      if (progress) progress.textContent = n + " of " + boxes.length + " done on this page";
      if (n === boxes.length) store("set", "bmxguide:done:" + here, "1");
      else store("remove", "bmxguide:done:" + here);
    }

    boxes.forEach(function (b, i) {
      var key = "bmxguide:" + here + ":" + i;
      b.checked = store("get", key) === "1";
      b.addEventListener("change", function () {
        if (b.checked) store("set", key, "1"); else store("remove", key);
        update();
        buildNav();
      });
    });
    update();
  }

  // ----- menu button on small screens -----
  function setupMenu() {
    var btn = document.querySelector(".menu");
    if (!btn) return;
    btn.addEventListener("click", function () {
      var open = document.body.classList.toggle("nav-open");
      btn.setAttribute("aria-expanded", open ? "true" : "false");
    });
  }

  buildNav();
  buildPager();
  addCopyButtons();
  setupChecklists();
  setupMenu();
})();
