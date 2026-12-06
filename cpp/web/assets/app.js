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

function yuan(fen) {
  const whole = Math.floor(fen / 100);
  const part = String(fen % 100).padStart(2, "0");
  return `¥${whole}.${part}`;
}

async function loadOffers() {
  const box = document.getElementById("offers");
  try {
    const res = await fetch("/api/v1/billing/offers");
    const body = await res.json();
    const offers = Array.isArray(body.offers) ? body.offers : [];
    box.replaceChildren();
    const lead = document.createElement("p");
    lead.textContent = "习作免费，限一本。付款由收款方确认，页面不能把自己标成已付款。";
    box.appendChild(lead);
    for (const offer of offers) {
      const row = document.createElement("p");
      const name = document.createElement("strong");
      name.textContent = `${offer.title} ${yuan(offer.amountFen)}`;
      row.append(name, document.createTextNode(` · ${offer.days} 天 · ${offer.detail}`));
      box.appendChild(row);
    }
    if (!offers.length) {
      const empty = document.createElement("p");
      empty.textContent = "价目暂时没有。";
      box.appendChild(empty);
    }
  } catch (err) {
    box.textContent = String(err);
  }
}

document.getElementById("healthBtn").addEventListener("click", () => show("/health"));
document.getElementById("metaBtn").addEventListener("click", () => show("/api/v1/meta"));
document.getElementById("offersBtn").addEventListener("click", () => loadOffers());
loadOffers();
