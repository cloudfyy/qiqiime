// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import test from "node:test";
import {
    parseTable, filterCharacters, parseGlyph, medianPath, sourceJsonParts,
    toggleStroke, previewSteps, makeDraft, parseDraft,
} from "../../site/assets/wubi.js";

const table = parseTable(await readFile(new URL("../../data/wubisplit.tsv", import.meta.url), "utf8"));
const glyphs = new Map([["优", { sha: "glyph-revision", strokes: Array(6).fill("unused") }]]);
const getGlyph = character => glyphs.get(character);

test("filters pasted text to unique table characters in their first-seen order", () => {
    assert.deepEqual(filterCharacters("优，器 优A𠮷在！器", table), ["优", "器", "在"]);
    assert.deepEqual(filterCharacters(" abc，𠮷 ", table), []);
});

test("uses the recorded take order rather than every root or every key", () => {
    assert.deepEqual(previewSteps(table.get("器")), [{ root: 0 }, { root: 1 }, { root: 2 }, { root: 4 }]);
    assert.deepEqual(previewSteps(table.get("鼎")), [{ root: 0 }, { root: 1 }, { root: 2 }, { root: 3 }]);
    assert.deepEqual(previewSteps(table.get("在")),
        [{ root: 0 }, { root: 1 }, { root: 2 }, { identifier: "D" }]);
    assert.deepEqual(previewSteps(table.get("木")), [{ root: 0 }]);
});

test("round trips disjoint strokes and moves a stroke without assigning it twice", async () => {
    const assigned = [[1, 2], [3, 4, 6], [5]];
    assert.deepEqual(toggleStroke(assigned, 2, 6), [[1, 2], [3, 4], [5, 6]]);
    assert.deepEqual(toggleStroke(assigned, 1, 4), [[1, 2], [3, 6], [5]]);
    const draft = makeDraft(table, glyphs, new Map([["优", assigned]]), ["在", "优", "石"]);
    const requested = [];
    const restored = await parseDraft(JSON.stringify(draft), table, character => {
        requested.push(character);
        return getGlyph(character);
    });
    assert.deepEqual(restored.characters, ["在", "优", "石"]);
    assert.deepEqual([...restored.assignments], [["优", assigned]]);
    assert.deepEqual(requested, ["优"]);

    const { characters, ...oldDraft } = draft;
    const legacy = await parseDraft(JSON.stringify(oldDraft), table, getGlyph);
    assert.deepEqual(legacy.characters, ["优"]);
    assert.deepEqual(legacy.assignments, restored.assignments);
});

test("rejects drafts for different outlines, root orders, or overlapping strokes", async () => {
    const draft = makeDraft(table, glyphs, new Map([["优", [[1, 2], [3, 4, 6], [5]]]]), ["优"]);
    const [entry] = draft.entries;
    for (const [changed, expected] of [
        [{ outlineSha256: "older" }, /已变化/],
        [{ positions: "1,2" }, /已变化/],
        [{ rootStrokes: [[1, 2], [3, 4, 6], [6]] }, /重复或越界/],
        [{ rootStrokes: [[1, 2], [3, 4, 7], [5]] }, /重复或越界/],
    ]) {
        await assert.rejects(parseDraft(JSON.stringify({ ...draft, entries: [{ ...entry, ...changed }] }), table, getGlyph),
            expected);
    }
    await assert.rejects(parseDraft(JSON.stringify({ ...draft, characters: ["优", "优"] }), table, getGlyph), /字清单/);
    await assert.rejects(parseDraft(JSON.stringify({ ...draft, characters: ["在"] }), table, getGlyph), /不在字清单内/);
});

test("keeps the full glyph JSON for inspection and rejects non-outline input", () => {
    const strokes = ["M 1 1 L 2 2 L 3 1 Z"];
    const source = { strokes, medians: [[[1, 1], [3, 1]]], radStrokes: [0], sourceNote: "example" };
    assert.deepEqual(parseGlyph(JSON.stringify(source), "一.json"), { character: "一", strokes, source });
    assert.throws(() => parseGlyph(JSON.stringify({ strokes }), "unknown.json"), /单字/);
    assert.throws(() => parseGlyph('{"strokes":["<text>"]}', "在.json"), /笔画路径/);
    assert.throws(() => parseGlyph('{"strokes":["MLZ"]}', "在.json"), /笔画路径/);
});

test("identifies source items by stroke index without changing the JSON text", () => {
    const path = "M 1 1 L 2 2 L 3 1 Z";
    const median = [[1, 1], [3, 1]];
    const source = {
        strokes: [path, path],
        medians: [median, median],
        radStrokes: [1],
        metadata: { strokes: [path, path], label: "literal\nvalue" },
    };
    const parts = sourceJsonParts(source);
    assert.equal(parts.map(part => part.text).join(""), JSON.stringify(source, null, 2));
    const items = index => parts.filter(part => part.strokeIndex === index)
        .map(part => [part.field, JSON.parse(part.text)]);
    assert.deepEqual(items(0), [["strokes", path], ["medians", median]]);
    assert.deepEqual(items(1), [["strokes", path], ["medians", median], ["radStrokes", 1]]);
});

test("reads a writing path at the corresponding stroke index or falls back to a whole stroke", () => {
    const source = { medians: [null, [[90, 300], [33, -5], [10, -20]], [[2, 2], [2, 2]], [[2, 2], ["3", 4]]] };
    assert.equal(medianPath(source, 1), "M 90 300 L 33 -5 L 10 -20");
    for (const index of [0, 2, 3, 4]) assert.equal(medianPath(source, index), null);
    assert.equal(medianPath({}, 0), null);
});
