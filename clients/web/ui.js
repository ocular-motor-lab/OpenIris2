// Small DOM helpers.
export const $ = (id) => document.getElementById(id);

export function h(tag, props = {}, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v === false || v === null || v === undefined) continue;
    if (k === "class") e.className = v;
    else if (k === "style") Object.assign(e.style, v);
    else if (k.startsWith("data-") || k.startsWith("aria-")) e.setAttribute(k, v);
    else e[k] = v;
  }
  e.append(...kids.flat().filter((k) => k !== null && k !== undefined && k !== false));
  return e;
}

export const fmt = (v, d = 1) => (v === null || v === undefined || Number.isNaN(v)) ? "–" : Number(v).toFixed(d);
export const css = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
export const eyeColor = (eye) => css(eye === "left" ? "--left" : eye === "right" ? "--right" : "--ink");

export function toast(text, bad = true) {
  const t = $("toast"); t.textContent = text; t.className = "show" + (bad ? " bad" : "");
  clearTimeout(toast.t); toast.t = setTimeout(() => (t.className = ""), 6000);
}

// A small dialog: fields and buttons, resolved with the button chosen (or null).
export function ask(title, body, buttons) {
  return new Promise((resolve) => {
    const dlg = h("dialog", { class: "ask" }, h("h3", {}, title), body,
      h("div", { class: "buttons" }, buttons.map((b) => h("button", {
        class: b.primary ? "primary" : "", textContent: b.label, onclick: () => { dlg.close(b.value); },
      }))));
    dlg.onclose = () => { resolve(dlg.returnValue || null); dlg.remove(); };
    document.body.append(dlg); dlg.showModal();
  });
}
