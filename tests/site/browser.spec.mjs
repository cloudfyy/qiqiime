// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

import { test as base, expect } from "@playwright/test";
import { createHash, randomUUID } from "node:crypto";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";
import { createReleaseData } from "../../scripts/site_release.mjs";
import { makeDraft, parseTable } from "../../site/assets/wubi.js";
import { releaseFixture } from "./fixtures.mjs";

const release = createReleaseData(releaseFixture());
function contrastRatio(foreground, background) {
  const luminance = (color) => {
    const channels = color.match(/[\d.]+/g).slice(0, 3).map((value) => {
      const component = Number(value) / 255;
      return component <= 0.04045 ? component / 12.92 : ((component + 0.055) / 1.055) ** 2.4;
    });
    return channels[0] * 0.2126 + channels[1] * 0.7152 + channels[2] * 0.0722;
  };
  const values = [luminance(foreground), luminance(background)].sort((a, b) => b - a);
  return (values[0] + 0.05) / (values[1] + 0.05);
}
const test = base.extend({
  page: async ({ page, baseURL, javaScriptEnabled }, use, testInfo) => {
    const errors = [];
    const coverageDirectory = process.env.QIQI_SITE_COVERAGE_DIR;
    const collectCoverage = Boolean(coverageDirectory) && javaScriptEnabled !== false;
    if (collectCoverage) await page.coverage.startJSCoverage({ resetOnNavigation: false });
    page.on("pageerror", (error) => errors.push(error.message));
    await page.route("**/*", (route) =>
      new URL(route.request().url()).origin === new URL(baseURL).origin
        ? route.continue()
        : route.abort("blockedbyclient"));
    await page.route(new URL("release.json", baseURL).href, (route) => route.fulfill({ json: release }));
    try {
      await use(page);
      expect(errors, "unexpected page JavaScript errors").toEqual([]);
    } finally {
      if (collectCoverage) {
        const entries = await page.coverage.stopJSCoverage();
        await mkdir(coverageDirectory, { recursive: true });
        await writeFile(path.join(coverageDirectory, `${randomUUID()}.json`), JSON.stringify({
          project: testInfo.project.name, title: testInfo.title, entries,
        }));
      }
    }
  },
});

test("Wubi page resumes unmarked characters and locates editable draft marks", async ({ page }) => {
  const outline = {
    strokes: ["M 135 620 H 840 V 660 H 135 Z", "M 290 450 H 325 V 100 H 290 Z"],
    medians: [[[135, 640], [840, 640]], [[307, 450], [307, 100]]],
    radStrokes: [0],
  };
  const requests = [];
  await page.route("https://raw.githubusercontent.com/chanind/hanzi-writer-data/**", (route) => {
    requests.push(decodeURIComponent(new URL(route.request().url()).pathname.split("/").at(-1)));
    return route.fulfill({ json: outline, headers: { "Access-Control-Allow-Origin": "*" } });
  });
  await page.goto("index.html?lang=en");
  await page.getByRole("link", { name: "Wubi breakdown", exact: true }).click();
  await expect(page).toHaveURL(/\/qiqiime\/wubi\.html\?lang=en$/);
  await expect(page.locator("#status")).toContainText(/Loaded \d+ decomposition entries/);
  await expect(page.getByRole("button", { name: "Import annotation draft" })).toBeEnabled();
  await expect(page.locator("#draft-file")).toBeHidden();
  await expect(page.getByRole("contentinfo").getByRole("heading", { name: "Acknowledgments" })).toBeVisible();
  await expect(page.getByRole("contentinfo").getByRole("link", { name: "Arphic Public License" })).toBeVisible();

  const pickers = page.locator("#annotation-filter, #character");
  const pickerOpacity = () => pickers.evaluateAll(controls =>
    controls.map(control => Number(getComputedStyle(control).opacity)));
  const disabledPickers = page.locator("#annotation-filter:disabled, #character:disabled");
  await expect(disabledPickers).toHaveCount(2);
  const disabledOpacity = await pickerOpacity();

  await page.getByRole("searchbox", { name: "Filter characters" }).fill("优优，在石");
  await expect(page.locator("#character")).toHaveValue("优");
  await expect(disabledPickers).toHaveCount(0);
  const enabledOpacity = await pickerOpacity();
  for (const [index, opacity] of disabledOpacity.entries()) {
    expect(opacity, "disabled dropdown should look dimmer than enabled").toBeLessThan(enabledOpacity[index]);
  }
  await expect(page.locator("#status")).toHaveText("Loaded strokes for 优.");
  await page.getByRole("button", { name: "Stroke 1, unassigned" }).click();
  const strokeSummary = page.locator("#raw-data summary");
  const strokeData = page.locator("#raw-json");
  await expect(strokeSummary).toHaveText("Stroke data");
  await expect(strokeData).toHaveAccessibleName("Stroke data for the selected character");
  await expect(page.locator("#raw-json .raw-highlight")).toHaveCount(3);

  await page.locator(".appearance-details summary").click();
  for (const theme of ["light", "dark", "contrast"]) {
    await page.locator("#appearance-theme").selectOption(theme);
    await expect(page.locator("html")).toHaveAttribute("data-theme", theme);
    const { foreground, background, cardBackground } = await strokeData.evaluate((panel) => {
      const style = getComputedStyle(panel);
      return {
        foreground: style.color,
        background: style.backgroundColor,
        cardBackground: getComputedStyle(panel.closest(".card")).backgroundColor,
      };
    });
    expect(contrastRatio(background, cardBackground), `${theme}: stroke data matches its card's theme`).toBeLessThan(1.5);
    expect(contrastRatio(foreground, background), `${theme}: stroke data is legible`)
      .toBeGreaterThanOrEqual(theme === "contrast" ? 7 : 4.5);
  }

  const [download] = await Promise.all([
    page.waitForEvent("download"),
    page.getByRole("button", { name: "Export annotation draft" }).click(),
  ]);
  const draft = await readFile(await download.path());
  const saved = JSON.parse(draft.toString("utf8"));
  expect(saved.characters).toEqual(["优", "在", "石"]);
  expect(saved.entries[0].rootStrokes).toEqual([[1], [], []]);
  expect(requests).toEqual(["优.json"]);

  await page.getByRole("link", { name: "切换到简体中文" }).click();
  await expect(strokeSummary).toHaveText("笔画数据");
  const importDraft = page.getByRole("button", { name: "导入标注草稿" });
  await expect(importDraft).toBeEnabled();
  const [chooser] = await Promise.all([page.waitForEvent("filechooser"), importDraft.press("Enter")]);
  await chooser.setFiles({ name: "draft.json", mimeType: "application/json", buffer: draft });
  const character = page.locator("#character");
  const annotationFilter = page.getByRole("combobox", { name: "标注状态" });
  await expect(page.locator("#status")).toHaveText("已加载「在」的笔画。");
  await expect(character).toHaveValue("在");
  expect(requests).toEqual(["优.json", "优.json", "在.json"]);

  await annotationFilter.selectOption("unmarked");
  await expect(character.locator("option")).toHaveText(["请选择单字", "在", "石"]);
  await annotationFilter.selectOption("marked");
  await expect(character.locator("option")).toHaveText(["请选择单字", "优"]);
  await expect(character).toHaveValue("优");
  await expect(page.locator("#step")).toHaveText("1/3 个取码字根已分组（未复核草稿）");
  await strokeSummary.click();
  await expect(strokeData).toHaveAccessibleName("当前单字的笔画数据");

  await page.getByRole("button", { name: "第 1 笔，亻:W" }).click();
  await expect(character).toHaveValue("优");
  await expect(character.locator("option:checked")).toHaveText("优（正在编辑）");
  await page.getByRole("button", { name: "第 2 笔，未分组" }).click();
  await expect(character.locator("option:checked")).toHaveText("优");

  await annotationFilter.selectOption("all");
  await character.selectOption("在");
  const clear = page.getByRole("button", { name: "清除当前字标注" });
  await expect(clear).toBeDisabled();
  await page.getByRole("button", { name: "第 1 笔，未分组" }).click();
  await page.getByRole("button", { name: "丨:H · 0 笔" }).click();
  await page.getByRole("button", { name: "第 2 笔，未分组" }).click();
  await expect(page.locator("#step")).toHaveText("2/3 个取码字根已分组（未复核草稿）");
  await annotationFilter.selectOption("marked");
  await clear.click();
  await expect(character).toHaveValue("在");
  await expect(page.locator("#step")).toHaveText("0/3 个取码字根已分组（未复核草稿）");
  await expect(clear).toBeDisabled();
  await expect(page.locator("#strokes path")).toHaveCount(outline.strokes.length);

  const [updated] = await Promise.all([
    page.waitForEvent("download"),
    page.getByRole("button", { name: "导出标注草稿" }).click(),
  ]);
  const edited = JSON.parse(await readFile(await updated.path(), "utf8"));
  expect(edited.entries.find(entry => entry.character === "优").rootStrokes).toEqual([[2], [], []]);
  expect(edited.entries.find(entry => entry.character === "在").rootStrokes).toEqual([[], [], []]);
  expect(edited.characters).toEqual(["优", "在", "石"]);
  expect(requests).toEqual(["优.json", "优.json", "在.json"]);
});

test("Wubi renders distinct swatches for all eleven roots and uses them for strokes", async ({ page }) => {
  await page.route("https://raw.githubusercontent.com/chanind/hanzi-writer-data/**", (route) =>
    route.fulfill({
      json: { strokes: ["M 135 620 H 840 V 660 H 135 Z"] },
      headers: { "Access-Control-Allow-Origin": "*" },
    }));
  await page.goto("wubi.html?lang=en");
  await expect(page.locator("#status")).toContainText(/Loaded \d+ decomposition entries/);
  await page.getByRole("searchbox", { name: "Filter characters" }).fill("藏");
  await expect(page.locator("#status")).toHaveText("Loaded strokes for 藏.");
  const groups = page.locator("#roots button");
  await expect(groups).toHaveCount(11);
  const swatches = await groups.evaluateAll(buttons =>
    buttons.map(button => getComputedStyle(button, "::before").backgroundColor));
  expect(new Set(swatches).size).toBe(11);
  await groups.nth(6).click();
  await page.locator("#stroke-buttons button").first().click();
  await expect(page.locator("#strokes path")).toHaveCSS("fill", swatches[6]);
});

test("Wubi recovery downloads a separate draft without importing it", async ({ page }) => {
  const strokes = ["M 135 620 H 840 V 660 H 135 Z"];
  await page.route("https://raw.githubusercontent.com/chanind/hanzi-writer-data/**", (route) =>
    route.fulfill({ json: { strokes }, headers: { "Access-Control-Allow-Origin": "*" } }));
  const table = parseTable(await readFile(new URL("../../data/wubisplit.tsv", import.meta.url), "utf8"));
  const sha = createHash("sha256").update(JSON.stringify(strokes)).digest("hex");
  const draft = makeDraft(table, new Map([["在", { sha }], ["优", { sha: "0".repeat(64) }]]),
    new Map([["在", [[1], [], []]], ["优", [[1], [], []]]]), ["优", "石", "在"]);
  const upload = { name: "original.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(draft)) };
  const status = page.locator("#status");
  const character = page.locator("#character");
  const filter = page.getByRole("searchbox", { name: "Filter characters" });
  await page.goto("wubi.html?lang=en");
  await filter.fill("木");
  await expect(status).toHaveText("Loaded strokes for 木.");
  await page.getByRole("button", { name: "Stroke 1, unassigned" }).click();
  await expect(page.getByRole("button", { name: "Clear marks for current character" })).toBeEnabled();

  const [importPicker] = await Promise.all([page.waitForEvent("filechooser"),
    page.getByRole("button", { name: "Import annotation draft" }).click()]);
  await importPicker.setFiles(upload);
  await expect(status).toContainText("The stroke data for 优 does not match this draft.");
  await filter.fill("");
  await expect(character.locator("option")).toHaveText(["Select a character", "木"]);

  const [recoverPicker] = await Promise.all([page.waitForEvent("filechooser"),
    page.getByRole("button", { name: "Recover draft copy…" }).click()]);
  const [download] = await Promise.all([page.waitForEvent("download"), recoverPicker.setFiles(upload)]);
  expect(download.suggestedFilename()).toBe("wubi-stroke-draft-recovered.json");
  await expect(status).toContainText("Stale characters kept without marks: 优.");
  expect(JSON.parse(await readFile(await download.path(), "utf8")))
    .toEqual({ ...draft, entries: [draft.entries[0]] });
  await expect(character).toHaveValue("木");
  await expect(character.locator("option")).toHaveText(["Select a character", "木"]);
  await expect(page.getByRole("button", { name: "Clear marks for current character" })).toBeEnabled();
});

test("Wubi failed outline download leaves existing marks intact and permits retry", async ({ page }) => {
  const strokes = ["M 135 620 H 840 V 660 H 135 Z"];
  const table = parseTable(await readFile(new URL("../../data/wubisplit.tsv", import.meta.url), "utf8"));
  const sha = createHash("sha256").update(JSON.stringify(strokes)).digest("hex");
  const draft = makeDraft(table, new Map([["在", { sha }], ["优", { sha }]]),
    new Map([["在", [[1], [], []]], ["优", [[1], [], []]]]), ["在", "优"]);
  const upload = { name: "retry.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(draft)) };
  let unavailable = true;
  const headers = { "Access-Control-Allow-Origin": "*" };
  await page.route("https://raw.githubusercontent.com/chanind/hanzi-writer-data/**", (route) => {
    const value = decodeURIComponent(new URL(route.request().url()).pathname.split("/").at(-1));
    return value === "优.json" && unavailable
      ? route.fulfill({ status: 503, headers })
      : route.fulfill({ json: { strokes }, headers });
  });

  const status = page.locator("#status");
  const character = page.locator("#character");
  const filter = page.getByRole("searchbox", { name: "Filter characters" });
  const importButton = page.getByRole("button", { name: "Import annotation draft" });
  const importDraft = async () => {
    const [picker] = await Promise.all([page.waitForEvent("filechooser"), importButton.click()]);
    await picker.setFiles(upload);
  };
  await page.goto("wubi.html?lang=en");
  await filter.fill("木");
  await expect(status).toHaveText("Loaded strokes for 木.");
  await page.getByRole("button", { name: "Stroke 1, unassigned" }).click();
  await importDraft();
  await expect(status).toContainText("Could not load strokes for 优: HTTP 503");
  await expect(importButton).toBeEnabled();
  await filter.fill("");
  await expect(character.locator("option")).toHaveText(["Select a character", "木"]);
  await expect(page.getByRole("button", { name: "Clear marks for current character" })).toBeEnabled();

  unavailable = false;
  await importDraft();
  await expect(status).toHaveText("Imported a draft for 2 characters.");
  await expect(character.locator("option")).toHaveText(["Select a character", "木", "在", "优"]);
});

test("Wubi asks before importing over one changed character", async ({ page }) => {
  const outline = { strokes: ["M 2 2 H 50 V 10 H 2 Z"], medians: [[[2, 6], [50, 6]]] };
  await page.route("https://raw.githubusercontent.com/chanind/hanzi-writer-data/**", route =>
    route.fulfill({ json: outline, headers: { "Access-Control-Allow-Origin": "*" } }));
  const table = parseTable(await readFile(new URL("../../data/wubisplit.tsv", import.meta.url), "utf8"));
  const sha = createHash("sha256").update(JSON.stringify(outline.strokes)).digest("hex");
  const older = makeDraft(table, new Map([["一", { sha }]]), new Map([["一", [[]]]]), ["一"]);
  const upload = { name: "older.json", mimeType: "application/json", buffer: Buffer.from(JSON.stringify(older)) };
  await page.goto("wubi.html?lang=en");
  const importButton = page.getByRole("button", { name: "Import annotation draft" });
  await expect(importButton).toBeEnabled();
  await page.locator("#filter").fill("一");
  await page.locator("#stroke-buttons button").first().click();
  await expect(page.locator("#step")).toContainText("1/1");
  for (const overwrite of [false, true]) {
    const [picker] = await Promise.all([page.waitForEvent("filechooser"), importButton.click()]);
    const confirmation = page.waitForEvent("dialog").then(async dialog => {
      expect(dialog.message()).toContain("unexported marks for 一");
      if (overwrite) await dialog.accept();
      else await dialog.dismiss();
    });
    await Promise.all([picker.setFiles(upload), confirmation]);
    await expect(importButton).toBeEnabled();
    await expect(page.locator("#step")).toContainText(overwrite ? "0/1" : "1/1");
  }
});

for (const language of ["zh-CN", "en"]) {
  const english = language === "en";
  test.describe(language, () => {
    test("themes preserve readable contrast and follow system changes only when selected", async ({ page }) => {
      await page.goto(`index.html?lang=${language}`);
      await page.locator(".appearance-details summary").click();
      await expect(page.locator("#appearance-theme")).toHaveAccessibleName(english ? "Theme" : "界面主题");
      for (const theme of ["light", "dark", "contrast"]) {
        await page.locator("#appearance-theme").selectOption(theme);
        await expect(page.locator("html")).toHaveAttribute("data-theme", theme);
        await page.evaluate(() => Promise.all(document.getAnimations().map((animation) => animation.finished)));
        const samples = await page.evaluate(() => {
          const sample = (selector, background) => ({
            selector,
            foreground: getComputedStyle(document.querySelector(selector)).color,
            background: getComputedStyle(document.querySelector(background)).backgroundColor,
          });
          return [
            sample("body", "body"), sample(".hero-note", "body"),
            sample("nav a", ".header"), sample(".card p", ".card"),
            sample(".actions .button", ".actions .button"),
            sample(".band p", ".band"), sample(".band .button", ".band .button"),
          ];
        });
        for (const sample of samples) {
          expect(contrastRatio(sample.foreground, sample.background), `${theme}: ${sample.selector}`)
            .toBeGreaterThanOrEqual(theme === "contrast" ? 7 : 4.5);
        }
      }
      await page.emulateMedia({ colorScheme: "dark" });
      await expect(page.locator("html")).toHaveAttribute("data-theme", "contrast");
      await page.locator("#appearance-theme").selectOption("system");
      await expect(page.locator("html")).toHaveAttribute("data-theme", "dark");
      await page.emulateMedia({ colorScheme: "light" });
      await expect(page.locator("html")).toHaveAttribute("data-theme", "light");
    });

    test("easy reading and 200 percent text keep controls usable and persist across pages", async ({ page }) => {
      await page.goto(`index.html?lang=${language}`);
      await page.locator("#easy-reading").focus();
      await page.keyboard.press("Space");
      await expect(page.locator("#easy-reading")).toBeChecked();
      await expect(page.locator("html")).toHaveAttribute("data-font-scale", "150");
      await expect(page.locator(".demo")).toBeHidden();
      for (const button of await page.locator("a.button:visible").all()) {
        const bounds = await button.boundingBox();
        expect(bounds.width).toBeGreaterThanOrEqual(44);
        expect(bounds.height).toBeGreaterThanOrEqual(44);
      }
      const focused = await page.locator("#easy-reading").evaluate((input) => {
        const style = getComputedStyle(input);
        return { width: parseFloat(style.outlineWidth), style: style.outlineStyle };
      });
      expect(focused.width).toBeGreaterThanOrEqual(3);
      expect(focused.style).toBe("solid");
      await page.locator(".appearance-details summary").click();
      await page.locator("#appearance-theme").selectOption("contrast");
      for (const scale of ["100", "125", "150", "200"]) {
        await page.locator("#appearance-scale").selectOption(scale);
        for (const name of ["index.html", "install.html", "wubi.html", "develop.html", "feedback.html", "missing/deep/page"]) {
          await page.goto(`${name}?lang=${language}`);
          await expect(page.locator("html")).toHaveAttribute("data-font-scale", scale);
          expect(await page.locator("html").evaluate((root) => parseFloat(getComputedStyle(root).fontSize)))
            .toBe(Number(scale) * 0.16);
          await expect(page.locator("html")).toHaveAttribute("data-theme", "contrast");
          await expect(page.locator("#easy-reading")).toBeChecked();
          expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
        }
        await page.locator(".appearance-details summary").click();
        expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
        for (const control of await page.locator(".appearance-options select, .appearance-options button").all()) {
          const bounds = await control.boundingBox();
          expect(bounds.height).toBeGreaterThanOrEqual(44);
          expect(bounds.x).toBeGreaterThanOrEqual(0);
          expect(bounds.x + bounds.width).toBeLessThanOrEqual(page.viewportSize().width);
        }
      }
      await page.reload();
      await expect(page.locator("html")).toHaveAttribute("data-font-scale", "200");
      await page.locator(".appearance-details summary").click();
      await page.locator("#appearance-reset").click();
      await expect(page.locator("html")).toHaveAttribute("data-font-scale", "100");
      await expect(page.locator("html")).toHaveAttribute("data-theme", "light");
      await expect(page.locator("#easy-reading")).not.toBeChecked();
      expect(await page.evaluate(() => localStorage.getItem("qiqi-display-v1"))).toBeNull();
    });

    test("a failed storage reset applies defaults without claiming they were saved", async ({ page }) => {
      const saved = { theme: "dark", scale: 200, easy: true };
      await page.addInitScript((preferences) => {
        localStorage.setItem("qiqi-display-v1", JSON.stringify(preferences));
        const remove = Storage.prototype.removeItem;
        Storage.prototype.removeItem = function (key) {
          if (key === "qiqi-display-v1") throw new DOMException("Simulated reset denial", "SecurityError");
          return remove.call(this, key);
        };
      }, saved);
      await page.goto(`index.html?lang=${language}`);
      await expect(page.locator("html")).toHaveAttribute("data-theme", "dark");
      await expect(page.locator("html")).toHaveAttribute("data-font-scale", "200");
      await page.locator(".appearance-details summary").click();
      await page.locator("#appearance-reset").click();
      await expect(page.locator("html")).toHaveAttribute("data-theme", "light");
      await expect(page.locator("html")).toHaveAttribute("data-font-scale", "100");
      await expect(page.locator("#easy-reading")).not.toBeChecked();
      await expect(page.locator("#appearance-status")).toHaveText(english
        ? "Display preferences applied but could not be saved; they may be lost when you reopen the page."
        : "显示设置已生效，但无法保存；重新打开页面后可能丢失。");
      expect(await page.evaluate(() => JSON.parse(localStorage.getItem("qiqi-display-v1")))).toEqual(saved);
    });

    test("navigation, translated metadata, screenshots, and viewport layout", async ({ page, baseURL }) => {
      for (const name of ["index.html", "install.html", "develop.html", "feedback.html"]) {
        const response = await page.goto(`${name}?source=test&lang=${language}#main`);
        expect(response.status()).toBe(200);
        await expect(page.locator("html")).toHaveAttribute("lang", language);
        await expect(page.locator('meta[property="og:title"]')).toHaveAttribute("content", await page.title());
        await expect(page.locator('meta[property="og:description"]')).toHaveAttribute(
          "content", await page.locator('meta[name="description"]').getAttribute("content"));
        await expect(page.locator("nav [aria-current=page]")).toHaveCount(1);
        const links = await page.locator("a[data-site-link]").evaluateAll((anchors) => anchors.map((a) => a.href));
        for (const href of links) {
          expect(href.startsWith(baseURL)).toBe(true);
          if (english) expect(new URL(href).searchParams.get("lang")).toBe("en");
        }
        for (const image of await page.locator(".software-shot img").all()) {
          await image.scrollIntoViewIfNeeded();
          await expect(image).toHaveJSProperty("complete", true);
          expect(await image.evaluate((img) => img.naturalWidth)).toBeGreaterThan(0);
        }
        expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
      }
      const current = new URL(page.url());
      current.searchParams.set("lang", english ? "zh-CN" : "en");
      await page.locator("#language-switch").click();
      await expect(page).toHaveURL(current.href);
      await expect(page.locator("html")).toHaveAttribute("lang", english ? "zh-CN" : "en");
      await page.getByRole("navigation").getByRole("link", {
        name: english ? "软件安装" : "Install", exact: true,
      }).click();
      const destination = new URL(page.url());
      expect(destination.pathname).toBe("/qiqiime/install.html");
      expect(destination.searchParams.get("lang")).toBe(english ? null : "en");
    });

    test("downloads retain exact URLs and put the preferred installer first", async ({ page }) => {
      await page.goto(`install.html?lang=${language}`);
      await expect(page.locator("#latest-release")).toHaveAttribute("aria-busy", "false");
      await expect(page.locator("#release-downloads")).toBeVisible();
      await expect(page.locator("#release-version")).toHaveText(release.tag);
      await expect(page.locator("#latest-release-link")).toHaveAttribute("href", release.releaseUrl);
      const locale = english ? "en-US" : "zh-CN";
      const date = new Intl.DateTimeFormat(locale, { dateStyle: "medium", timeZone: "UTC" })
        .format(new Date(release.publishedAt));
      await expect(page.locator("#release-status")).toHaveText(english ? `Published ${date}` : `发布于 ${date}`);
      for (const installer of release.installers) {
        await expect(page.locator(`[data-installer="${installer.architecture}/${installer.language}"]`))
          .toHaveAttribute("href", installer.url);
      }
      for (const group of await page.locator(".installer-links").all()) {
        const first = group.locator("[data-installer]").first();
        await expect(first).toHaveAttribute("data-installer", new RegExp(`/${locale}$`));
        await expect(first).not.toHaveClass(/\bsecondary\b/);
        await expect(group.locator("[data-installer]").last()).toHaveClass(/\bsecondary\b/);
        await first.focus();
        await page.keyboard.press("Tab");
        await expect(group.locator("[data-installer]").last()).toBeFocused();
      }
    });

    test("download failures keep a localized message and the official fallback", async ({ page, baseURL }) => {
      const invalid = createReleaseData(releaseFixture());
      invalid.installers[0].url = "https://example.test/installer.msi";
      const failures = [
        (route) => route.fulfill({ status: 503, body: "Unavailable" }),
        (route) => route.fulfill({ contentType: "application/json", body: "{" }),
        (route) => route.fulfill({ json: invalid }),
        (route) => route.abort("timedout"),
      ];
      const url = new URL("release.json", baseURL).href;
      for (const failure of failures) {
        await page.unroute(url);
        await page.route(url, failure);
        await page.goto(`install.html?lang=${language}`);
        await expect(page.locator("#latest-release")).toHaveAttribute("aria-busy", "false");
        await expect(page.locator("#release-downloads")).toBeHidden();
        await expect(page.locator("#release-status")).toHaveText(english
          ? "Quick downloads are unavailable. Use the official release page above to download the installer."
          : "快捷下载信息暂时不可用，请使用上方官方发布页下载安装包。");
        await expect(page.locator("#latest-release-link"))
          .toHaveAttribute("href", "https://github.com/cloudfyy/qiqiime/releases/latest");
        await expect(page.locator("[data-installer][href]")).toHaveCount(0);
      }
    });

    test("copy reports success and failure with one handler per click", async ({ page }) => {
      await page.addInitScript(() => {
        window.copyAttempts = [];
        window.rejectCopy = false;
        Object.defineProperty(navigator, "clipboard", {
          configurable: true,
          value: {
            writeText: async (text) => {
              window.copyAttempts.push(text);
              if (window.rejectCopy) throw new Error("Simulated clipboard permission denial");
            },
          },
        });
      });
      await page.goto(`develop.html?lang=${language}`);
      await page.locator('[data-copy-target="clone-command"]').click();
      await expect(page.locator("#copy-status")).toHaveText(english ? "Command copied." : "命令已复制。");
      expect(await page.evaluate(() => window.copyAttempts))
        .toEqual([await page.locator("#clone-command").textContent()]);
      await page.evaluate(() => { window.rejectCopy = true; });
      await page.locator('[data-copy-target="build-command"]').click();
      await expect(page.locator("#copy-status")).toHaveText(english
        ? "Copy failed. Select the command and copy it manually."
        : "复制失败，请选中命令并手动复制。");
      expect(await page.evaluate(() => window.copyAttempts.length)).toBe(2);
      await page.evaluate(() => Object.defineProperty(navigator, "clipboard", { value: undefined }));
      await page.locator('[data-copy-target="clone-command"]').click();
      await expect(page.locator("#copy-status")).toHaveText(english
        ? "Copy failed. Select the command and copy it manually."
        : "复制失败，请选中命令并手动复制。");
      expect(await page.evaluate(() => window.copyAttempts.length)).toBe(2);
    });

    test("nested 404 preserves status, language, assets, and keyboard recovery", async ({ page, baseURL }) => {
      const response = await page.goto(`missing/deep/page?source=test&lang=${language}`);
      expect(response.status()).toBe(404);
      await expect(page.locator("html")).toHaveAttribute("lang", language);
      await expect(page.locator('meta[name="robots"]')).toHaveAttribute("content", "noindex, follow");
      await expect(page.locator("nav [aria-current]")).toHaveCount(0);
      expect(await page.locator('link[rel="stylesheet"]').evaluate((link) => Boolean(link.sheet))).toBe(true);
      expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
      await page.locator(".skip").focus();
      await page.keyboard.press("Enter");
      expect(new URL(page.url()).hash).toBe("#main");
      await page.getByRole("link", { name: english ? "Back to overview" : "返回项目首页", exact: true }).focus();
      await page.keyboard.press("Enter");
      await expect(page).toHaveURL(new URL(`index.html${english ? "?lang=en" : ""}`, baseURL).href);
      await expect(page.locator("html")).toHaveAttribute("lang", language);
    });
  });
}

test("enlarged text also reflows without enabling easy reading", async ({ page }) => {
  await page.goto("index.html?lang=en");
  await page.locator(".appearance-details summary").click();
  for (const scale of ["125", "150", "200"]) {
    await page.locator("#appearance-scale").selectOption(scale);
    for (const name of ["index.html", "install.html", "develop.html", "feedback.html", "missing/deep/page"]) {
      await page.goto(`${name}?lang=en`);
      await expect(page.locator("#easy-reading")).not.toBeChecked();
      expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
    }
    await page.locator(".appearance-details summary").click();
  }
});

test("OS forced colors and reduced motion take priority over display preferences", async ({ page }) => {
  await page.emulateMedia({ forcedColors: "active", reducedMotion: "reduce" });
  await page.goto("index.html?lang=en");
  await page.locator(".appearance-details summary").click();
  await page.locator("#appearance-theme").selectOption("dark");
  const state = await page.locator("body").evaluate((body) => {
    const sample = document.createElement("span");
    sample.style.backgroundColor = "Canvas";
    sample.style.color = "CanvasText";
    body.append(sample);
    const colors = {
      background: getComputedStyle(body).backgroundColor,
      expectedBackground: getComputedStyle(sample).backgroundColor,
      foreground: getComputedStyle(body).color,
      expectedForeground: getComputedStyle(sample).color,
      adjustment: getComputedStyle(body).forcedColorAdjust,
      transition: getComputedStyle(document.querySelector(".button")).transitionDuration,
    };
    sample.remove();
    return colors;
  });
  expect(state.background).toBe(state.expectedBackground);
  expect(state.foreground).toBe(state.expectedForeground);
  expect(state.adjustment).toBe("auto");
  expect(state.transition).toBe("0s");
});

test("corrupt stored display preferences produce a visible default-state warning", async ({ page }) => {
  await page.addInitScript(() => localStorage.setItem("qiqi-display-v1", "{"));
  await page.goto("index.html?lang=en");
  await expect(page.locator("html")).toHaveAttribute("data-theme", "light");
  await expect(page.locator("#appearance-status")).toContainText("could not be read");
  await page.locator("#easy-reading").check();
  await expect(page.locator("html")).toHaveAttribute("data-easy", "true");
  await expect(page.locator("#appearance-status")).toContainText("saved in this browser");
});

test("blocked storage does not prevent display changes and explicitly reports lost persistence", async ({ page }) => {
  await page.addInitScript(() => Object.defineProperty(window, "localStorage", {
    get() { throw new DOMException("Simulated storage denial", "SecurityError"); },
  }));
  await page.goto("index.html?lang=en");
  await expect(page.locator("#appearance-status")).toContainText("could not be read");
  await page.locator("#easy-reading").check();
  await expect(page.locator("html")).toHaveAttribute("data-font-scale", "150");
  await expect(page.locator("#appearance-status")).toContainText("could not be saved");
});

test.describe("without JavaScript", () => {
  test.use({ javaScriptEnabled: false });
  test("Chinese navigation and official downloads remain usable", async ({ page, baseURL }) => {
    const response = await page.goto("missing/deep/page?lang=en");
    expect(response.status()).toBe(404);
    await expect(page.locator("html")).toHaveAttribute("lang", "zh-CN");
    await page.getByRole("link", { name: "返回项目首页", exact: true }).click();
    await expect(page).toHaveURL(new URL("index.html", baseURL).href);
    await page.getByRole("navigation").getByRole("link", { name: "软件安装", exact: true }).click();
    await expect(page.locator("#release-downloads")).toBeHidden();
    await expect(page.locator("#latest-release-link"))
      .toHaveAttribute("href", "https://github.com/cloudfyy/qiqiime/releases/latest");
    await expect(page.locator("noscript")).toBeVisible();
  });
});
