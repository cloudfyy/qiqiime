// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

const header = "字符\t规则\t字根序\t取根位置\t末笔\t字型\t识别键\t笔画键序\t全码\t简码\t提示";
const versionLine = "# QiQi Wubi 86 Decomposition 1";
const draftFormat = "qiqi-wubi-stroke-draft";
const draftOutlineConcurrency = 4;
const maxDraftStrokeIndex = 64; // The portable draft limit used by the native annotator.
const svgNamespace = "http://www.w3.org/2000/svg";
const outlineSource = "https://raw.githubusercontent.com/chanind/hanzi-writer-data/68d10a4b21150cae5e1ebbd223eed289cf32d90c/data/";
const t = (zh, en) => globalThis.document?.documentElement?.lang === "en" ? en : zh;

function singleCharacter(value) {
    return typeof value === "string" && /^\p{Unified_Ideograph}$/u.test(value);
}

function parseRoots(rootOrder, positions) {
    if (typeof rootOrder !== "string" || typeof positions !== "string") return null;
    const roots = rootOrder.split("|");
    if (roots.some(root => !/^[^:\t\r\n\0]+:[A-Y]$/.test(root))) return null;
    const taken = positions === "-" && roots.length === 1
        ? [0]
        : positions.split(",").map(value => value === "末" ? roots.length - 1 :
            /^[1-9]\d*$/.test(value) ? Number(value) - 1 : -1);
    if (taken.some((root, i) => root < 0 || root >= roots.length || (i > 0 && root <= taken[i - 1]))) return null;
    return { roots, taken };
}

function parseTable(text) {
    const lines = text.split(/\r?\n/);
    if (lines[0] !== versionLine || !lines[1]?.startsWith("# ") || lines[2] !== header) {
        throw new Error(t("不是受支持的五笔拆字 TSV（版本 1）。", "Expected a version 1 Wubi decomposition TSV."));
    }
    if (lines.at(-1) === "") lines.pop();
    const rows = new Map();
    for (let index = 3; index < lines.length; ++index) {
        const fields = lines[index].split("\t");
        const [character, rule, rootOrder, positions, , , identifier, , full, short, note] = fields;
        const invalid = () => new Error(t(`TSV 第 ${index + 1} 行的字根、取码位置或编码无效。`,
            `Invalid roots, take positions, or code on TSV line ${index + 1}.`));
        if (fields.length !== 11 || fields.some(field => !field) || !singleCharacter(character) ||
            rows.has(character) || !/^[A-Y]{1,4}$/.test(full) || !/^(-|[A-Y])$/.test(identifier)) {
            throw invalid();
        }
        const split = parseRoots(rootOrder, positions);
        if (!split) throw invalid();
        rows.set(character, { character, rule, ...split, rootOrder, positions, identifier, full, short, note });
    }
    if (rows.size === 0) throw new Error(t("拆字表没有数据行。", "The decomposition table is empty."));
    return rows;
}

function filterCharacters(text, rows) {
    return [...new Set(text)].filter(character => rows.has(character));
}

function parseGlyph(text, filename) {
    const data = JSON.parse(text);
    const character = data?.character ?? filename.replace(/\.json$/i, "");
    if (!singleCharacter(character)) {
        throw new Error(t("笔画文件应命名为「单字.json」，或包含单字 character 字段。",
            "Expected a single character in the JSON filename or character field."));
    }
    const strokes = data?.strokes;
    if (!Array.isArray(strokes) || strokes.length === 0 ||
        strokes.some(path => typeof path !== "string" ||
            !/^\s*[Mm]\s*[-+\d.][\d.,+\-EeMmZzLlHhVvCcSsQqTtAa\s]*[Zz]\s*$/.test(path))) {
        throw new Error(t(`「${character}」没有有效的 Hanzi Writer 笔画路径。`,
            `No valid Hanzi Writer stroke paths for ${character}.`));
    }
    return { character, strokes, source: data };
}

function medianPath(source, index) {
    const points = Array.isArray(source.medians) ? source.medians[index] : undefined;
    if (!Array.isArray(points) || points.length < 2 ||
        points.some(point => !Array.isArray(point) || point.length !== 2 || !point.every(Number.isFinite))) {
        return null;
    }
    const [startX, startY] = points[0];
    if (!points.some(([x, y]) => x !== startX || y !== startY)) return null;
    return `M ${points.map(point => point.join(" ")).join(" L ")}`;
}

function sourceJsonParts(source) {
    const parts = [{ text: "{\n" }];
    const fields = Object.entries(source);
    const format = (value, indent) => JSON.stringify(value, null, 2).replaceAll("\n", `\n${indent}`);
    fields.forEach(([field, value], fieldIndex) => {
        const prefix = `  ${JSON.stringify(field)}: `;
        const end = fieldIndex + 1 < fields.length ? ",\n" : "\n";
        if (!["strokes", "medians", "radStrokes"].includes(field) || !Array.isArray(value) || !value.length) {
            parts.push({ text: `${prefix}${format(value, "  ")}${end}` });
            return;
        }
        parts.push({ text: `${prefix}[\n` });
        value.forEach((item, index) => {
            const strokeIndex = field === "radStrokes" ? item : index;
            const text = `    ${format(item, "    ")}`;
            parts.push(Number.isInteger(strokeIndex) && strokeIndex >= 0 && strokeIndex < source.strokes.length
                ? { text, field, strokeIndex } : { text });
            parts.push({ text: index + 1 < value.length ? ",\n" : "\n" });
        });
        parts.push({ text: `  ]${end}` });
    });
    parts.push({ text: "}" });
    return parts;
}

function toggleStroke(groups, root, stroke) {
    const remove = groups[root].includes(stroke);
    return groups.map((group, index) => {
        const next = group.filter(value => value !== stroke);
        if (index === root && !remove) next.push(stroke);
        return next.sort((left, right) => left - right);
    });
}

function hasMarks(assignment) {
    return assignment?.some(group => group.length > 0) ?? false;
}

function sameAssignment(left, right) {
    return left.length === right.length && left.every((group, index) =>
        group.length === right[index].length && group.every((stroke, offset) => stroke === right[index][offset]));
}

function previewSteps(row) {
    const steps = row.taken.map(root => ({ root }));
    if (row.identifier !== "-") steps.push({ identifier: row.identifier });
    return steps;
}

function makeDraft(rows, glyphs, groups, characters) {
    return {
        format: draftFormat,
        version: 1,
        characters: [...characters],
        entries: [...glyphs].map(([character, glyph]) => {
            const row = rows.get(character);
            return {
                character, outlineSha256: glyph.sha,
                rootOrder: row.rootOrder, positions: row.positions,
                rootStrokes: groups.get(character),
            };
        }),
    };
}

async function validateDraft(text, rows, getGlyph, recover) {
    const draft = JSON.parse(text);
    if (draft?.format !== draftFormat || draft.version !== 1 || !Array.isArray(draft.entries)) {
        throw new Error(t("不是受支持的五笔笔画标注草稿。", "Unsupported Wubi annotation draft."));
    }
    const characters = draft.characters === undefined ? draft.entries.map(entry => entry?.character) : draft.characters;
    if (!Array.isArray(characters) || characters.length === 0 || characters.length > rows.size) {
        throw new Error(t("草稿的字清单无效。", "The draft has an invalid character list."));
    }
    const listed = new Set(characters);
    if (listed.size !== characters.length || characters.some(character => !rows.has(character))) {
        throw new Error(t("草稿字清单含有重复或拆字表未收录的字。",
            "The draft character list contains duplicates or characters outside the decomposition table."));
    }
    const seen = new Set();
    const entries = draft.entries.map(entry => {
        const { character, rootOrder, positions, outlineSha256, rootStrokes } = entry ?? {};
        if (!listed.has(character)) {
            throw new Error(t("草稿中有标注记录不在字清单内。", "The draft contains an annotation outside its character list."));
        }
        if (seen.has(character)) {
            throw new Error(t(`草稿有重复的「${character}」记录。`, `The draft contains duplicate entries for ${character}.`));
        }
        seen.add(character);
        const split = parseRoots(rootOrder, positions);
        if (!split || typeof outlineSha256 !== "string" || !/^[0-9a-f]{64}$/.test(outlineSha256)) {
            throw new Error(t(`「${character}」的字根、取码位置或笔画哈希无效。`,
                `Invalid roots, take positions, or outline hash in the draft for ${character}.`));
        }
        const row = rows.get(character);
        const assigned = new Set();
        let lastStroke = 0;
        if (!Array.isArray(rootStrokes) || rootStrokes.length !== split.roots.length ||
            rootStrokes.some(group => !Array.isArray(group) || group.some(stroke => {
                if (!Number.isInteger(stroke) || stroke < 1 || stroke > maxDraftStrokeIndex || assigned.has(stroke)) {
                    return true;
                }
                assigned.add(stroke);
                lastStroke = Math.max(lastStroke, stroke);
                return false;
            }))) {
            throw invalidDraftStrokes(character);
        }
        return {
            record: { character, outlineSha256, rootOrder, positions, rootStrokes }, lastStroke,
            rootsChanged: rootOrder !== row.rootOrder || positions !== row.positions,
        };
    });
    const changedRoots = !recover && entries.find(({ rootsChanged }) => rootsChanged);
    if (changedRoots) {
        const { character } = changedRoots.record;
        throw new Error(t(`「${character}」的字根或取码顺序已变化，不能使用此草稿。`,
            `The roots or take order for ${character} have changed.`));
    }

    let next = 0;
    let failure;
    async function worker() {
        while (!failure && next < entries.length) {
            const index = next++;
            const entry = entries[index];
            const { character, outlineSha256 } = entry.record;
            try {
                const glyph = await getGlyph(character);
                if (!glyph) {
                    throw new Error(t(`缺少「${character}」的笔画。`, `The outline for ${character} is missing.`));
                }
                const outlineChanged = outlineSha256 !== glyph.sha;
                if (outlineChanged && !recover) {
                    throw new Error(t(`「${character}」的笔画版本已变化，不能使用此草稿。`,
                        `The stroke data for ${character} does not match this draft.`));
                }
                // A changed outline cannot supply the old stroke count.
                if (!outlineChanged && entry.lastStroke > glyph.strokes.length) throw invalidDraftStrokes(character);
                entry.stale = entry.rootsChanged || outlineChanged;
            } catch (error) {
                if (!failure || index < failure.index) failure = { index, error };
            }
        }
    }
    await Promise.all(Array.from({ length: Math.min(entries.length, draftOutlineConcurrency) }, worker));
    if (failure) throw failure.error;
    return { characters, entries };
}

function invalidDraftStrokes(character) {
    return new Error(t(`「${character}」的草稿有重复或越界的笔画分组。`,
        `The draft for ${character} contains duplicate or out-of-range strokes.`));
}

async function parseDraft(text, rows, getGlyph) {
    const { characters, entries } = await validateDraft(text, rows, getGlyph, false);
    const assignments = new Map(entries.map(({ record }) => [
        record.character, record.rootStrokes.map(group => [...group].sort((a, b) => a - b)),
    ]));
    return { characters, assignments };
}

async function recoverDraft(text, rows, getGlyph) {
    const { characters, entries } = await validateDraft(text, rows, getGlyph, true);
    const stale = new Set(entries.filter(entry => entry.stale).map(({ record }) => record.character));
    return {
        draft: {
            format: draftFormat, version: 1, characters,
            entries: entries.filter(entry => !entry.stale).map(({ record }) => record),
        },
        staleCharacters: characters.filter(character => stale.has(character)),
    };
}

function startPreview() {
    const byId = id => document.getElementById(id);
    const importButton = byId("import-draft");
    const draftFile = byId("draft-file");
    const recoverButton = byId("recover-draft");
    const recoveryFile = byId("recovery-file");
    const filter = byId("filter");
    const annotationFilter = byId("annotation-filter");
    filter.placeholder = t("输入或粘贴文字，如：在优器", "Type or paste characters, e.g. 在优器");
    const filterInfo = byId("filter-info");
    const character = byId("character");
    const drawing = byId("drawing");
    const strokes = byId("strokes");
    const strokeButtons = byId("stroke-buttons");
    const roots = byId("roots");
    const clearAnnotation = byId("clear-annotation");
    const play = byId("play");
    const next = byId("next");
    const write = byId("write");
    const penOutline = byId("pen-outline");
    const penTrace = byId("pen-trace");
    const edit = byId("edit");
    const exportButton = byId("export");
    const status = byId("status");
    const rawData = byId("raw-data");
    const rawInfo = byId("raw-info");
    const rawStroke = byId("raw-stroke");
    const rawJson = byId("raw-json");
    const colors = [
        "#438be3", "#cb5c27", "#20896e", "#aa63c3", "#b78514", "#c45478",
        "#087d8b", "#5f5dd4", "#5e7925", "#bd494b", "#956047",
    ];
    const rootColor = index => colors[index % colors.length];
    let table = new Map();
    const glyphs = new Map();
    const groups = new Map();
    const unsavedMarks = new Set();
    const worklist = new Set();
    let importing = false;
    let outlineRequest = null;
    let activeRoot = 0;
    let stepIndex = -1;
    let timer;
    let writing = null;
    let penAnimation = null;
    let paths = [];
    let rootChoices = [];
    let strokeChoices = [];

    function report(message, error = false) {
        status.textContent = message;
        status.classList.toggle("wubi-error", error);
    }

    function button(text, action) {
        const item = document.createElement("button");
        item.type = "button";
        item.textContent = text;
        item.addEventListener("click", action);
        return item;
    }

    function strokePath(data) {
        const path = document.createElementNS(svgNamespace, "path");
        path.setAttribute("d", data);
        return path;
    }

    function clearPenTrace() {
        penTrace.classList.remove("visible");
        penAnimation?.cancel();
        penAnimation = null;
    }

    function stop() {
        clearTimeout(timer);
        stepIndex = -1;
        writing = null;
        clearPenTrace();
    }

    function render() {
        const row = table.get(character.value);
        const assignment = groups.get(character.value);
        const ready = row && assignment;
        const editing = stepIndex < 0 && !writing;
        drawing.classList.toggle("editing", editing && !importing);
        drawing.classList.toggle("writing", Boolean(writing));
        clearAnnotation.disabled = importing || !editing || !hasMarks(assignment);
        play.disabled = next.disabled = write.disabled = importing || !ready;
        edit.disabled = importing || !ready || editing;
        byId("codes").textContent = row ? `${t("全码", "Full code")} ${row.full}` +
            (row.short === "-" ? "" : ` · ${t("简码", "Short code")} ${row.short}`) : "";
        const note = byId("note");
        note.lang = row ? "zh-CN" : document.documentElement.lang;
        note.textContent = row ? `${row.rule} · ${row.note}` :
            t("筛选并选择一个字开始标注。", "Filter and select a character to start annotating.");
        if (!ready) {
            byId("step").textContent = row ? t("字形加载后可标注。", "Load the outline to start annotating.") : "";
            return;
        }
        const steps = previewSteps(row);
        const step = steps[stepIndex];
        const owners = new Map();
        assignment.forEach((group, root) => group.forEach(stroke => owners.set(stroke, root)));
        paths.forEach((path, index) => {
            const owner = owners.get(index + 1);
            const color = writing ? (index < writing.completed ? "var(--ink)" : "") :
                owner !== undefined && (editing || owner === step?.root)
                ? rootColor(owner) : "";
            path.style.setProperty("--stroke", color);
        });
        rootChoices.forEach((choice, index) => {
            choice.textContent = `${row.roots[index]} · ${assignment[index].length} ${t("笔", "strokes")}` +
                (row.taken.includes(index) ? "" : t(" · 不取", " · skipped"));
            choice.disabled = importing;
            choice.setAttribute("aria-pressed", String(index === (editing ? activeRoot : step?.root)));
        });
        strokeChoices.forEach((choice, index) => {
            const owner = owners.get(index + 1);
            choice.disabled = importing || !editing;
            const label = owner === undefined ? t("未分组", "unassigned") : row.roots[owner];
            choice.setAttribute("aria-label", t(`第 ${index + 1} 笔，${label}`, `Stroke ${index + 1}, ${label}`));
            choice.setAttribute("aria-pressed", String(editing && owner === activeRoot));
        });
        if (writing) {
            byId("step").textContent = writing.completed === paths.length
                ? t(`笔顺播放完成（共 ${paths.length} 笔）`, `Stroke order complete (${paths.length} strokes).`) +
                    (writing.hasWholeStrokes ? t(" · 部分或全部笔画按顺序整笔显示", " Some or all strokes were shown whole.") : "")
                : t(`书写第 ${writing.current + 1}/${paths.length} 笔`, `Writing stroke ${writing.current + 1}/${paths.length}`) +
                    writing.detail;
        } else if (editing) {
            const count = row.taken.filter(root => assignment[root].length > 0).length;
            byId("step").textContent = t(`${count}/${row.taken.length} 个取码字根已分组（未复核草稿）`,
                `${count}/${row.taken.length} coded roots marked (unreviewed draft).`);
        } else if (step.identifier) {
            byId("step").textContent = t(`末笔识别键 ${step.identifier}（不对应额外笔画）`,
                `Last-stroke identifier ${step.identifier} (no additional stroke).`);
        } else {
            const detail = assignment[step.root].length ? "" : t("（未标注，保留灰色）", " (unmarked, shown in gray)");
            byId("step").textContent = `${stepIndex + 1}/${steps.length} · ${row.roots[step.root]}${detail}`;
        }
    }

    function playWriting() {
        stop();
        const glyph = glyphs.get(character.value);
        const session = { completed: 0, current: 0, detail: "", hasWholeStrokes: false };
        const reduceMotion = matchMedia("(prefers-reduced-motion: reduce)").matches;
        writing = session;

        function finishStroke(delay) {
            if (writing !== session) return;
            clearPenTrace();
            ++session.completed;
            render();
            if (session.completed < glyph.strokes.length) timer = setTimeout(advance, delay);
        }

        function advance() {
            const index = session.completed;
            session.current = index;
            const median = reduceMotion ? null : medianPath(glyph.source, index);
            let length = 0;
            if (median) {
                penOutline.setAttribute("d", glyph.strokes[index]);
                penTrace.setAttribute("d", median);
                length = penTrace.getTotalLength();
            }
            if (!Number.isFinite(length) || length <= 0) {
                session.detail = reduceMotion
                    ? t("（减少动态效果，整笔显示）", " (reduced motion, shown whole)")
                    : t("（无有效中心线，整笔显示）", " (no usable centerline, shown whole)");
                session.hasWholeStrokes = true;
                finishStroke(420);
                return;
            }
            session.detail = "";
            penTrace.style.strokeDasharray = `${length} ${length}`;
            penTrace.classList.add("visible");
            render();
            penAnimation = penTrace.animate([{ strokeDashoffset: String(length) }, { strokeDashoffset: "0" }], {
                duration: Math.max(250, Math.min(800, length * 0.65)),
                fill: "forwards",
            });
            penAnimation.onfinish = () => finishStroke(100);
        }

        advance();
    }

    function showRawJson(glyph) {
        rawInfo.textContent = glyph
            ? t(`「${character.value}」· ${glyph.strokes.length} 笔`, `${character.value} · ${glyph.strokes.length} strokes`)
            : t("选择并加载一个字后，即可查看笔画数据。", "Load a character to see its stroke data.");
        rawStroke.hidden = true;
        rawStroke.textContent = "";
        const fragment = document.createDocumentFragment();
        if (glyph) {
            for (const part of sourceJsonParts(glyph.source)) {
                if (part.field) {
                    const entry = document.createElement("span");
                    entry.textContent = part.text;
                    entry.dataset.field = part.field;
                    entry.dataset.strokeIndex = part.strokeIndex;
                    fragment.append(entry);
                } else {
                    fragment.append(part.text);
                }
            }
        }
        rawJson.replaceChildren(fragment);
        rawJson.hidden = !glyph;
        rawJson.scrollTop = 0;
    }

    function revealRawStroke() {
        if (!rawData.open) return;
        const outline = rawJson.querySelector('.raw-highlight[data-field="strokes"]');
        if (!outline) return;
        const entry = outline.getBoundingClientRect();
        const view = rawJson.getBoundingClientRect();
        if (entry.top < view.top || entry.bottom > view.bottom) {
            rawJson.scrollTop += entry.top - view.top - 10;
        }
    }

    function highlightRawStroke(stroke) {
        const index = stroke - 1;
        const fields = new Set();
        for (const entry of rawJson.querySelectorAll("[data-stroke-index]")) {
            const selected = entry.dataset.strokeIndex === String(index);
            entry.classList.toggle("raw-highlight", selected);
            if (selected) fields.add(entry.dataset.field);
        }
        const labels = [...fields].map(field => field === "radStrokes"
            ? t(`${field} 中的 ${index}`, `${index} in ${field}`) : `${field}[${index}]`);
        rawStroke.textContent = t(`点选第 ${stroke} 笔：${labels.join("、")}`, `Stroke ${stroke}: ${labels.join(", ")}`);
        rawStroke.hidden = false;
        rawData.open = true;
        revealRawStroke();
    }

    function updateAssignment(value, assignment) {
        const wasMarked = hasMarks(groups.get(value));
        groups.set(value, assignment);
        unsavedMarks.add(value);
        if (wasMarked !== hasMarks(assignment)) refreshCharacters(value, true);
        render();
    }

    function assign(stroke) {
        const value = character.value;
        updateAssignment(value, toggleStroke(groups.get(value), activeRoot, stroke));
        highlightRawStroke(stroke);
    }

    function draw() {
        stop();
        activeRoot = 0;
        const glyph = glyphs.get(character.value);
        const row = table.get(character.value);
        paths = glyph ? glyph.strokes.map((data, index) => {
            const path = strokePath(data);
            path.addEventListener("click", () => assign(index + 1));
            return path;
        }) : [];
        strokeChoices = paths.map((_, index) => button(String(index + 1), () => assign(index + 1)));
        rootChoices = glyph ? row.roots.map((_, index) => {
            const choice = button("", () => {
                stop();
                activeRoot = index;
                render();
            });
            choice.style.setProperty("--root-color", rootColor(index));
            return choice;
        }) : [];
        strokes.replaceChildren(...paths);
        strokeButtons.replaceChildren(...strokeChoices);
        roots.replaceChildren(...rootChoices);
        showRawJson(glyph);
        render();
    }

    function refreshCharacters(selected, keepEditing = false) {
        const query = filter.value.trim();
        const candidates = query ? filterCharacters(query, table) : [...worklist];
        if (query) for (const value of candidates) worklist.add(value);
        const mode = annotationFilter.value;
        const matches = mode === "all" ? candidates :
            candidates.filter(value => hasMarks(groups.get(value)) === (mode === "marked"));
        const options = matches.map(value => new Option(value, value));
        const stillMatches = matches.includes(selected);
        const editingOutsideFilter = keepEditing && !stillMatches && candidates.includes(selected);
        if (editingOutsideFilter) {
            options.unshift(new Option(t(`${selected}（正在编辑）`, `${selected} (editing)`), selected));
        }
        character.replaceChildren(new Option(t("请选择单字", "Select a character"), ""), ...options);
        if (stillMatches || editingOutsideFilter) character.value = selected;
        syncInputs();
        filterInfo.textContent = candidates.length > 0
            ? (matches.length > 0 ? t(`显示 ${matches.length} 个字（共 ${candidates.length} 个匹配字）。`,
                `Showing ${matches.length} of ${candidates.length} matching characters.`)
                : t("没有符合当前标注状态的字。", "No characters match the current annotation status."))
            : (query ? t("没有拆字表收录的字。", "No characters from the decomposition table.")
                : t("输入文字以筛选拆字表。", "Enter text to filter the decomposition table."));
        return matches;
    }

    function syncInputs() {
        filter.disabled = importButton.disabled = draftFile.disabled = recoverButton.disabled =
            recoveryFile.disabled = importing || table.size === 0;
        annotationFilter.disabled = exportButton.disabled = importing || worklist.size === 0;
        character.disabled = importing || character.options.length < 2;
    }

    const readUtf8 = async source => new TextDecoder("utf-8", { fatal: true }).decode(await source.arrayBuffer());

    async function fetchGlyph(value, signal) {
        const response = await fetch(`${outlineSource}${encodeURIComponent(value)}.json`, {
            credentials: "omit", referrerPolicy: "no-referrer", signal,
        });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const glyph = parseGlyph(await readUtf8(response), `${value}.json`);
        if (glyph.character !== value) {
            throw new Error(t("字形与所选单字不符。", "The outline does not match the requested character."));
        }
        for (const [index, stroke] of glyph.strokes.entries()) {
            const length = strokePath(stroke).getTotalLength();
            if (!Number.isFinite(length) || length <= 0) {
                throw new Error(t(`「${value}」第 ${index + 1} 笔没有有效图形。`,
                    `Stroke ${index + 1} for ${value} has no usable outline.`));
            }
        }
        const data = new TextEncoder().encode(JSON.stringify(glyph.strokes));
        const digest = await crypto.subtle.digest("SHA-256", data);
        glyph.sha = Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, "0")).join("");
        return glyph;
    }

    function rememberGlyph(glyph) {
        const value = glyph.character;
        glyphs.set(value, glyph);
        if (!groups.has(value)) groups.set(value, table.get(value).roots.map(() => []));
    }

    function cancelOutline() {
        const previous = outlineRequest;
        outlineRequest = null;
        previous?.abort();
        return previous !== null;
    }

    async function selectCharacter() {
        const cancelled = cancelOutline();
        draw();
        const value = character.value;
        if (!value) {
            report(cancelled ? t("已取消上一字的字形请求。", "Cancelled the previous outline request.")
                : t("未选中单字。", "No character selected."));
            return;
        }
        if (glyphs.has(value)) {
            report(t(`正在显示「${value}」的笔画。`, `Showing strokes for ${value}.`));
            return;
        }
        const request = new AbortController();
        outlineRequest = request;
        report(t(`正在获取「${value}」的笔画。`, `Loading strokes for ${value}…`));
        try {
            const glyph = await fetchGlyph(value, request.signal);
            if (outlineRequest !== request) return;
            if (!glyphs.has(value)) rememberGlyph(glyph);
            draw();
            report(t(`已加载「${value}」的笔画。`, `Loaded strokes for ${value}.`));
        } catch (error) {
            if (outlineRequest !== request) return;
            character.value = "";
            draw();
            report(t(`无法获取「${value}」的笔画：${error.message}。可重选该字重试。`,
                `Could not load strokes for ${value}: ${error.message} Select the character again to retry.`), true);
        } finally {
            if (outlineRequest === request) outlineRequest = null;
        }
    }

    async function loadTable() {
        report(t("正在读取拆字表。", "Loading the decomposition table…"));
        try {
            const response = await fetch(new URL("./wubisplit.tsv", import.meta.url));
            if (!response.ok) throw new Error(`HTTP ${response.status}`);
            table = parseTable(await readUtf8(response));
            refreshCharacters("");
            report(t(`已加载 ${table.size} 条拆字记录。输入文字开始筛选。`,
                `Loaded ${table.size} decomposition entries. Enter text to start filtering.`));
        } catch (error) {
            report(t(`无法读取拆字表：${error.message}。请刷新页面重试。`,
                `Could not load the decomposition table: ${error.message} Reload the page to retry.`), true);
        }
    }

    async function readDraftFile(input, recover) {
        const [file] = input.files;
        if (!file) return;
        importing = true;
        if (cancelOutline()) character.value = "";
        syncInputs();
        draw();
        report(recover ? t("正在检查可恢复的标注。", "Checking which marks can be recovered…")
            : t("正在导入草稿和所需字形。", "Importing the draft and required outlines…"));
        try {
            const loaded = new Map();
            const loadOutline = async value => {
                if (glyphs.has(value)) return glyphs.get(value);
                try {
                    const glyph = await fetchGlyph(value);
                    if (!recover) loaded.set(value, glyph);
                    return glyph;
                } catch (error) {
                    throw new Error(t(`无法获取「${value}」的笔画：${error.message}`,
                        `Could not load strokes for ${value}: ${error.message}`), { cause: error });
                }
            };
            const text = await readUtf8(file);
            if (recover) {
                const { draft, staleCharacters } = await recoverDraft(text, table, loadOutline);
                downloadDraft(draft, "wubi-stroke-draft-recovered.json");
                report(staleCharacters.length ? t(
                    `已导出恢复副本。以下过时字保留在字清单中，未保留标注：${staleCharacters.join("、")}。`,
                    `Exported a recovered copy. Stale characters kept without marks: ${staleCharacters.join(", ")}.`)
                    : t("已导出恢复副本，没有过时标注。", "Exported a recovered copy. No stale entries."));
                return;
            }
            const { characters, assignments } = await parseDraft(text, table, loadOutline);
            const conflict = [...assignments].find(([value, assignment]) =>
                unsavedMarks.has(value) && !sameAssignment(groups.get(value), assignment));
            if (conflict && !window.confirm(t(
                `导入会覆盖「${conflict[0]}」等尚未导出的标注。取消后可以先导出草稿。仍要覆盖吗？`,
                `Importing will overwrite unexported marks for ${conflict[0]}. Cancel to export your current draft first. Overwrite?`))) {
                report(t("已取消导入，当前标注未更改。", "Import cancelled. Current marks were kept."));
                return;
            }
            for (const value of characters) worklist.add(value);
            for (const [value, assignment] of assignments) {
                if (loaded.has(value)) rememberGlyph(loaded.get(value));
                unsavedMarks.delete(value);
                groups.set(value, assignment);
            }
            const selected = characters.find(value => !hasMarks(groups.get(value))) ?? characters[0];
            filter.value = "";
            annotationFilter.value = "all";
            refreshCharacters(selected);
            if (glyphs.has(selected)) {
                draw();
                report(t(`已导入 ${characters.length} 个字的草稿。`, `Imported a draft for ${characters.length} characters.`));
            } else {
                void selectCharacter();
            }
        } catch (error) {
            report(`${file.name}: ${error.message}`, true);
        } finally {
            input.value = "";
            importing = false;
            syncInputs();
            render();
        }
    }
    importButton.addEventListener("click", () => draftFile.click());
    draftFile.addEventListener("change", () => void readDraftFile(draftFile, false));
    recoverButton.addEventListener("click", () => recoveryFile.click());
    recoveryFile.addEventListener("change", () => void readDraftFile(recoveryFile, true));

    function filterChanged() {
        const selected = character.value;
        const [first] = refreshCharacters(selected);
        if (!character.value && first) character.value = first;
        if (character.value !== selected) void selectCharacter();
    }

    filter.addEventListener("input", event => {
        if (!event.isComposing) filterChanged();
    });
    filter.addEventListener("compositionend", filterChanged);
    annotationFilter.addEventListener("change", filterChanged);
    character.addEventListener("change", () => {
        refreshCharacters(character.value);
        void selectCharacter();
    });
    rawData.addEventListener("toggle", revealRawStroke);
    clearAnnotation.addEventListener("click", () => {
        const value = character.value;
        updateAssignment(value, groups.get(value).map(() => []));
        report(t(`已清除「${value}」的标注。`, `Cleared the marks for ${value}.`));
    });
    edit.addEventListener("click", () => { stop(); render(); });
    next.addEventListener("click", () => {
        if (writing) stop();
        else clearTimeout(timer);
        stepIndex = (stepIndex + 1) % previewSteps(table.get(character.value)).length;
        render();
    });
    play.addEventListener("click", () => {
        stop();
        const count = previewSteps(table.get(character.value)).length;
        const advance = () => {
            ++stepIndex;
            render();
            if (stepIndex + 1 < count) timer = setTimeout(advance, 750);
        };
        advance();
    });
    write.addEventListener("click", playWriting);
    function downloadDraft(draft, filename) {
        const json = JSON.stringify(draft, null, 2);
        const url = URL.createObjectURL(new Blob([`${json}\n`], { type: "application/json" }));
        const link = document.createElement("a");
        link.href = url;
        link.download = filename;
        link.click();
        setTimeout(() => URL.revokeObjectURL(url), 0);
    }
    exportButton.addEventListener("click", () => {
        downloadDraft(makeDraft(table, glyphs, groups, worklist), "wubi-stroke-draft.json");
        unsavedMarks.clear();
    });
    refreshCharacters("");
    draw();
    void loadTable();
}

export {
    parseTable, filterCharacters, parseGlyph, medianPath, sourceJsonParts,
    toggleStroke, previewSteps, makeDraft, parseDraft, recoverDraft,
};
if (typeof document !== "undefined") {
    await import("./site.js");
    startPreview();
}
