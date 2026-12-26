"use strict";
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const assert = require("node:assert/strict");

const project = path.resolve(__dirname, "..");
const html = fs.readFileSync(path.join(project, "docs/index.html"), "utf8");
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
function element() {
  return {
    textContent: "", dataset: {}, events: {},
    style: { setProperty(key, value) { this[key] = value; } },
    setAttribute(key, value) { this[key] = value; },
    addEventListener(key, fn) { this.events[key] = fn; },
    replaceChildren(...children) { this.children = children; },
    append(...children) { this.children = children; }
  };
}
const elements = {};
const providers = ["gemini", "claude", "openai", "server"].map(
  provider => Object.assign(element(), {dataset: {provider}}));
const document = {
  documentElement: {},
  getElementById(id) { return elements[id] ??= element(); },
  createElement: element,
  querySelectorAll() { return providers; }
};
vm.runInNewContext(script, { document, URLSearchParams, location: {search: "?lang=tr"} });
assert.equal(document.documentElement.lang, "tr");
assert.equal(elements.value.textContent, "84%");
providers[1].events.click();
assert.equal(elements.value.textContent, "66%");
assert.equal(elements.rows.children.length, 2);
providers[2].events.click();
assert.equal(elements.value.textContent, "72%");
providers[3].events.click();
assert.equal(elements.value.textContent, "24%");
assert.equal(elements.rows.children.length, 3);
elements.simulate.events.click();
assert.equal(elements.value.textContent, "—");
assert.equal(elements.simulate["aria-pressed"], "true");
elements.simulate.events.click();
assert.equal(elements.value.textContent, "24%");
elements.language.events.click();
assert.equal(document.documentElement.lang, "en");
assert.equal(elements.server.textContent, "Health");
assert(!/\b(fetch|XMLHttpRequest|WebSocket)\s*\(/.test(script));
assert(fs.existsSync(path.join(project, "docs/faces.png")));
console.log("Demo states: all providers, unknown/restore, EN/TR, no backend calls and existing asset — passed.");
