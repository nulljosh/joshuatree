// The book page: copy buttons, the chapter list following you, a reading bar. Plain DOM, no state, and the page reads the same with all of it off.
(function () {
  document.querySelectorAll("pre.code, pre.shell").forEach(function (pre) {
    var b = document.createElement("button"); b.type = "button"; b.className = "copy"; b.textContent = "Copy";
    b.onclick = function () {
      navigator.clipboard.writeText(pre.querySelector("code").textContent).then(function () {
        b.textContent = "Copied"; setTimeout(function () { b.textContent = "Copy"; }, 1400);
      });
    };
    pre.appendChild(b);
  });

  // the chapter list marks the one you are in
  var links = {};
  document.querySelectorAll(".toc a").forEach(function (a) { links[a.hash.slice(1)] = a; });
  var seen = new IntersectionObserver(function (es) {
    es.forEach(function (e) {
      if (!e.isIntersecting) return;
      var id = e.target.querySelector("h1").id;
      Object.keys(links).forEach(function (k) { links[k].classList.toggle("here", k === id); });
    });
  }, { rootMargin: "-40% 0px -55% 0px" });
  document.querySelectorAll(".chapter").forEach(function (c) { seen.observe(c); });

  var bar = document.getElementById("progress"), ticking = false;
  addEventListener("scroll", function () {
    if (ticking) return; ticking = true;
    requestAnimationFrame(function () {
      var h = document.documentElement; bar.style.transform = "scaleX(" + (h.scrollTop / Math.max(1, h.scrollHeight - h.clientHeight)) + ")";
      ticking = false;
    });
  }, { passive: true });
})();
