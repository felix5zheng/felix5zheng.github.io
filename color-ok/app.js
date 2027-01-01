(function () {
  if (window.top !== window.self) return;   // 不讓別的網站嵌入
  var a = document.getElementById('dl');
  var meta = document.getElementById('meta');
  fetch('latest.json', { cache: 'no-store' })
    .then(function (r) { if (!r.ok) throw new Error(r.status); return r.json(); })
    .then(function (j) {
      if (!j || !j.file) return;
      a.href = j.file;
      a.textContent = '下載 ' + j.version + ' 版';
      a.removeAttribute('aria-disabled');
      meta.textContent = 'Mac 版，macOS 13、Premiere Pro 25.6 以上｜' + j.size + '｜' + j.date;
    })
    .catch(function () { /* 還沒發版：維持「即將開放下載」 */ });
})();
