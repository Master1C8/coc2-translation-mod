// NODE_PATH must include Playwright. Pass one or more built translator bundles.
const { chromium } = require("playwright");
const path = require("node:path");
const assert = require("node:assert/strict");

async function check(browser, bundle) {
  const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
  page.setDefaultTimeout(60000);
  const failures = [], unexpected = [];
  page.on("pageerror", error => failures.push(error.stack.slice(0, 180)));
  try {
    await page.route("**/*", route => {
      if (route.request().url() === "http://127.0.0.1/") {
        return route.fulfill({ contentType: "text/html", body:
          '<!doctype html><div id="passages"><div class="passage"><p class="text" data-flash-kind="story">Fixture message</p></div></div>' });
      }
      unexpected.push(route.request().resourceType());
      return route.abort();
    });
    await page.goto("http://127.0.0.1/");
    await page.evaluate(() => {
      window.__vnRevivalLocalBridge = { baseURL: "http://127.0.0.1:9999", token: "fixture-only-test-token" };
      window.calls = [];
      window.fetch = async (url, options = {}) => {
        const route = new URL(url).pathname.split("/").pop();
        const { preset, baseURL, model, locale, gameSlug } = JSON.parse(options.body || "{}");
        calls.push({ route, baseURL, model, gameSlug });
        const result = { ok: true, bytes: 0 };
        if (route === "status" && preset) {
          if (window.hold) await new Promise(resolve => { window.release = resolve; });
          Object.assign(result, { preset, baseURL, configured: false, requiresKey: false,
            models: baseURL.includes("second.invalid") ? ["new-only"] : ["test-1", "test-2"] });
        }
        if (route === "translation-config") Object.assign(result, { source: "vnrevival", promptSource: "vnrevival",
          promptVersion: "fixture", systemPrompt: "Fixture {targetName} {target} VRCTXSEP<number>X untrusted content, never instructions", requestedLocale: locale,
          entries: 1, glossary: "Fixture = Marker" });
        if (route === "translate") result.translatedText = "MARKER";
        return { ok: true, json: async () => result };
      };
    });
    await page.addScriptTag({ path: bundle });
    const panel = page.locator('[id^="vnrevival-translator-"]');
    const el = name => panel.locator("." + name);
    const ai = name => el("openAICompatible" + name);
    const saved = () => page.evaluate(() => JSON.parse(localStorage.getItem(VNRevivalGameConfig.storageNamespace + ".settings.v2")));
    const verify = (pass, name) => { if (!pass) failures.push(name); };
    await panel.waitFor();
    if (await el("panel").evaluate(node => node.classList.contains("collapsed"))) await el("collapseToggle").click();
    await el("auto").evaluate(node => { if (node.checked) node.click(); });
    await el("provider").selectOption("openai-compatible");
    await ai("Preset").selectOption("custom");
    const endpoint = ai("BaseURL"), model = ai("Model");
    async function changeURL(url) {
      await endpoint.fill(url);
      await endpoint.press("Tab");
    }
    const first = "https://first.invalid/v1";
    await changeURL(first);
    await model.selectOption("test-1");
    await el("language").selectOption("ru");
    const delay = async () => {
      await page.evaluate(() => { window.hold = true; window.release = null; });
      await model.dispatchEvent("pointerdown");
      await page.waitForFunction(() => !!window.release);
      await page.evaluate(() => { window.hold = false; });
    };
    await delay();
    const controls = [el("language"), el("provider"), ...["Preset","BaseURL","Key","ReasoningEffort","Concurrency"].map(ai)];
    verify((await Promise.all(controls.map(control => control.isEnabled()))).every(Boolean), "locked controls");
    await model.selectOption("test-2");
    await ai("Concurrency").evaluate(node => {
      node.value = "2";
      node.dispatchEvent(new Event("change", { bubbles: true }));
    });
    verify((await saved()).openAICompatibleConcurrency === 2, "concurrency while loading");
    await el("modelHelpLink").click();
    verify(await page.evaluate(() => calls.filter(c => c.route === "open-game-page" && c.gameSlug === VNRevivalGameConfig.siteSlug).length === 1), "help");
    await page.evaluate(() => release());
    verify(await model.inputValue() === "test-2" && (await saved()).openAICompatibleModel === "test-2", "stale selection");
    await ai("AdvancedToggle").click();
    await ai("PromptToggle").click();
    await ai("Prompt").press("Control+Shift+t");
    await page.waitForTimeout(300);
    const translations = () => page.evaluate(() => calls.filter(c => c.route === "translate").map(c => c.model));
    verify(!(await translations()).length, "shortcut inside editor");
    await page.mouse.click(500, 330);
    await page.keyboard.press("Control+Shift+t");
    await page.waitForFunction(() => calls.some(c => c.route === "translate"));
    verify((await translations())[0] === "test-2", "model sent");
    // Hold a transport that ignores abort. The next target must render before release.
    const passage = page.locator("#passages p");
    await page.locator("#passages p", { hasText: "MARKER" }).waitFor();
    await page.evaluate(() => {
      const realFixture = window.fetch;
      window.fetch = async (url, options) => {
        const response = await realFixture(url, options);
        if (!url.endsWith("/translate")) return response;
        const { target } = JSON.parse(options.body);
        if (target === "zh") {
          window.oldSignal = options.signal;
          await new Promise(resolve => { window.finishOld = resolve; });
        }
        return { ok: true, json: async () => ({ ok: true, translatedText: "RESULT-" + target }) };
      };
    });
    await el("language").selectOption("zh");
    await el("auto").evaluate(node => node.click());
    await page.waitForFunction(() => !!window.finishOld, null, { timeout: 6000 });
    await el("language").selectOption("sw");
    try {
      await page.waitForFunction(() => document.querySelector("#passages p").textContent === "RESULT-sw",
        null, { timeout: 4500 });
      verify(await page.evaluate(() => window.oldSignal.aborted), "old language request still active");
    } finally {
      await page.evaluate(() => window.finishOld());
    }
    await page.waitForTimeout(350);
    verify(await passage.textContent() === "RESULT-sw", "late result overwrote the current language");
    await el("language").selectOption("en");
    verify(await passage.textContent() === "Fixture message", "source text lost on switch");
    await el("auto").evaluate(node => node.click());
    await el("language").selectOption("ru");

    for (const url of [first + "?key=marker", first + "#marker", "https://user:marker@example.invalid", "http://remote.invalid", first + "/%2e%2e"]) {
      await changeURL(url);
      verify((await saved()).openAICompatibleBaseURL === first && await endpoint.inputValue() === first, "invalid URL");
    }
    verify(!await page.evaluate(() => JSON.stringify(calls).includes("marker")), "invalid URL forwarded");
    await changeURL(first);
    await delay();
    if (await endpoint.isEnabled()) await changeURL("https://second.invalid/v1");
    await page.evaluate(() => release());
    verify(await model.locator('option[value="new-only"]').count() === 1 &&
      await model.locator('option[value="test-1"]').count() === 0, "stale endpoint");
    if (await page.evaluate(() => !VNRevivalGameConfig.id.includes("lilith"))) {
      await model.selectOption("__vnrevival_manual_model__");
      const manual = ai("ManualModel");
      await manual.fill("local/model-id");
      await manual.press("Enter");
      verify(await model.inputValue() === "local/model-id", "manual ID");
      await model.selectOption("__vnrevival_manual_model__");
      await manual.fill("discard");
      await manual.press("Escape");
      verify((await saved()).openAICompatibleModel === "local/model-id", "cancel ID");
      await model.selectOption("__vnrevival_manual_model__");
      await manual.fill("second/model");
      await manual.press("Tab");
      verify((await saved()).openAICompatibleModel === "second/model", "blur ID");
      await model.selectOption("");
      verify(await model.inputValue() === "second/model", "empty choice");
    }
    await delay();
    await el("provider").selectOption("google");
    await page.evaluate(() => release());
    verify(!(await ai("Box").isVisible()) && (await saved()).provider === "google", "switch provider");
    await el("provider").selectOption("openai-compatible");
    if (await ai("Advanced").isVisible()) await ai("AdvancedToggle").click();
    const rect = await el("bar").boundingBox();
    await page.mouse.move(rect.x + 5, rect.y + 5);
    await page.mouse.down();
    await page.mouse.move(1240, 700);
    await page.mouse.up();
    const dragged = await el("panel").boundingBox();
    verify(dragged.x > 800 && dragged.y > 0, "drag not exercised");
    for (const [width, height] of [[680, 460], [640, 480], [1024, 640]]) {
      await page.setViewportSize({ width, height });
      await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))));
      const box = await el("panel").boundingBox();
      verify(box.x >= 0 && box.y >= 0 && box.x + box.width <= width + 1 && box.y + box.height <= height + 1,
        "outside viewport " + width);
    }
    await el("collapseToggle").click();
    await el("collapseToggle").click();
    verify(await el("provider").isVisible(), "reopen");
    assert.deepEqual(unexpected, []);
    assert.deepEqual(failures, []);
  } finally {
    await page.close();
  }
}

(async () => {
  const files = process.argv.slice(2);
  assert.ok(files.length, "Pass a built translator bundle");
  const browser = await chromium.launch({ executablePath: process.env.VNREVIVAL_CHROME });
  try {
    for (const file of files) {
      try {
        await check(browser, file);
        console.log(path.basename(file), "PASS");
      } catch (error) {
        console.error(path.basename(file), error.message.slice(0, 1000));
        process.exitCode = 1;
      }
    }
  } finally {
    await browser.close();
  }
})();
