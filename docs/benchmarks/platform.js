const alternate = document.querySelector(".cpu a:not([aria-current])");
function syncPlatform() {
  if (!alternate) return;
  const target = new URL(alternate.href);
  const controls = document.getElementById("controls");
  if (controls) target.search = new URLSearchParams(new FormData(controls));
  target.hash = location.hash;
  alternate.href = target.href;
}
function showSection() {
  const target = document.getElementById(location.hash.slice(1));
  const section = target?.closest("details.study");
  if (section && !section.open) {
    section.open = true;
    target.scrollIntoView();
  }
  syncPlatform();
}
window.addEventListener("DOMContentLoaded", showSection);
window.addEventListener("hashchange", showSection);
document.getElementById("controls")?.addEventListener("change", syncPlatform);
if (location.protocol === "file:") {
  const scriptUrl = document.currentScript.src;
  for (const a of document.querySelectorAll("a[data-reference]"))
    a.href = new URL("../../bench/reference/" + a.dataset.reference, scriptUrl);
}
