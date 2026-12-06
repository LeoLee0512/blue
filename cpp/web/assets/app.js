async function show(path) {
  const out = document.getElementById("out");
  out.hidden = false;
  out.textContent = "加载中…";
  try {
    const res = await fetch(path);
    const text = await res.text();
    try {
      out.textContent = JSON.stringify(JSON.parse(text), null, 2);
    } catch {
      out.textContent = text;
    }
  } catch (err) {
    out.textContent = String(err);
  }
}

document.getElementById("healthBtn").addEventListener("click", () => show("/health"));
document.getElementById("metaBtn").addEventListener("click", () => show("/api/v1/meta"));
