// Published medians are embedded so the comparison also works from a local file.
(() => {
  const { formats, names, times, groups, pairs, peers = {} } =
    JSON.parse(document.getElementById("measurements").textContent);
  const controls = document.getElementById("controls");
  const table = document.getElementById("matrix");
  const query = new URLSearchParams(location.search);
  for (const key of ["op", "pair", "unit"]) {
    const field = controls.elements.namedItem(key);
    const options = field.options || field;
    if (Array.from(options).some(option => option.value === query.get(key))) {
      field.value = query.get(key);
    }
  }

  function node(tag, text, cls) {
    const el = document.createElement(tag);
    if (text !== undefined) el.textContent = text;
    if (cls) el.className = cls;
    return el;
  }

  function time(us) {
    return us.toLocaleString("en-US", { maximumFractionDigits: us < 1 ? 4 : 2 });
  }

  function render() {
    const { op, pair, unit } = Object.fromEntries(new FormData(controls));
    const subject = pair === "typed" ? "hosq" : "hosq-dom";
    const mapping = pairs[op + "/" + pair];
    const native = pair === "native";
    const ratio = unit === "ratio";
    const reading = op === "read";
    const typedRead = reading && pair === "typed";
    const label = names[subject];
    const columns = Object.keys(formats).map(fmt => {
      const view = native && reading && ["bson", "flexbuffers"].includes(fmt);
      return { fmt, view, ...mapping[fmt] };
    });
    const jsonStudy = native && reading && Boolean(peers.twitter);
    if (jsonStudy) {
      const json = columns.find(col => col.fmt === "json");
      json.paired = true;
      columns.splice(columns.indexOf(json) + 1, 0, { ...json, peer: "simdjson" });
    }
    table.replaceChildren();
    const head = table.createTHead();
    const headings = head.insertRow();
    const workload = node("th", "Workload");
    if (reading) workload.append(node("small", jsonStudy ? "Shuffled / seeded / original" : "Shuffled keys"));
    headings.append(workload);
    for (const { fmt, peer, view, policy } of columns) {
      const th = node("th", formats[fmt]);
      if (native) {
        const name = (names[peer] || peer).replace(" + ", "+");
        th.append(node("small", name + (view ? "\u00a0*" : ""), "peer"));
      }
      if (policy) th.append(node("small", policy, "policy"));
      headings.append(th);
    }
    for (const th of headings.cells) th.scope = "col";

    function values(name, { fmt, peer, source, paired }) {
      const row = paired ? peers[name] : times[name + "/" + op + "/" + fmt];
      if (paired) source = "hosq";
      if (!row || !row[peer] || !row[source]) return null;
      return { us: row[source], ref: row[peer], factor: row[peer] / row[source] };
    }

    function summary(body, title, cases, jsonOnly = false) {
      const tr = body.insertRow();
      tr.className = "aggregate";
      const th = node("th", title);
      th.scope = "row";
      th.append(node("small", "Geo. mean · wins"));
      tr.append(th);
      for (const col of columns) {
        const results = jsonOnly && !col.paired ? [] : cases.map(c => values(c, col)).filter(Boolean);
        const td = tr.insertCell();
        if (!results.length) {
          td.textContent = "—";
          continue;
        }
        const mean = Math.exp(results.reduce((s, x) => s + Math.log(x.factor), 0) / results.length);
        const wins = results.filter(x => x.factor > 1).length;
        td.append(node("strong", mean.toFixed(2) + "×"), node("small", wins + " / " + results.length));
      }
    }

    const [schemas, geographic, profiles] = groups;
    const body = table.createTBody();
    summary(body, "Documents · P0¹", schemas.concat(geographic));
    const sections = [
      ["Document schemas", schemas],
      ["Geographic data", geographic],
      ["Controlled profiles", profiles],
    ];
    if (jsonStudy) sections.push(
      ["Nested structures · seeded JSON", ["irregular-tree"]],
      ["Reference · excluded from averages", ["twitter"]]
    );
    for (const [heading, cases] of sections) {
      const row = body.insertRow();
      const group = node("th", heading);
      group.colSpan = headings.cells.length;
      row.className = "group";
      row.append(group);
      for (const name of cases) {
        const tr = body.insertRow();
        const href = groups.flat().includes(name) ? name + "-" + op + ".html#measurements" : "#dom-" + name;
        const th = node("th");
        th.scope = "row";
        const link = node("a", name);
        link.href = href;
        th.append(link);
        tr.append(th);
        for (const col of columns) {
          const td = tr.insertCell();
          const v = values(name, col);
          if (!v) {
            td.textContent = "—";
            continue;
          }
          const { factor, us, ref } = v;
          const link = node("a", ratio ? factor.toFixed(2) + "×" : time(us));
          if (!ratio) link.append(node("small", time(ref)));
          link.href = col.paired ? "#dom-" + name : href;
          link.title = formats[col.fmt] + " · " + name + " · " + names[col.source] + " " + time(us) +
            " µs vs " + (names[col.peer] || col.peer) + " " + time(ref) + " µs";
          link.setAttribute("aria-label", link.title);
          td.className = factor > 1.01 ? "gain" : factor < 0.99 ? "loss" : "even";
          const difference = Math.max(factor, 1 / factor);
          if (difference >= 2) td.classList.add("strong");
          else if (difference < 1.2 && td.className !== "even") td.classList.add("subtle");
          td.append(link);
        }
      }
      if (cases === profiles) {
        summary(body, "Profiles", profiles);
        summary(body, jsonStudy ? "Standard suite" : "All workloads", groups.flat());
      } else if (cases.includes("irregular-tree")) {
        summary(body, "JSON DOM · incl. tree", groups.flat().concat(cases), true);
      }
    }
    const peerLabel = native ? "the library in each column" : names[columns[0].peer];
    const glaze = pair === "typed" || pair === "generic";
    let policy = "";
    if (reading && (native || glaze)) {
      policy = "Both on = keys and values checked. Trusted UTF-8 = valid text assumed. ";
    } else if (glaze) {
      policy = "Both writers assume valid UTF-8. Escaping still applies. ";
    }
    document.getElementById("interpret").textContent = policy + (ratio
      ? "Comparison time / " + label + " time. Above 1× favors " + label + "."
      : label + " on top, " + peerLabel + " below. Lower is faster.");
    document.getElementById("caveat").textContent =
      (typedRead ? "Both build and release fresh results. HOSQ copies input into a Document and returns string views and spans. Glaze builds records with strings and vectors. The translation-map containers differ. " : "") +
      (jsonStudy ? "JSON DOM cells use a separate paired run with fresh parsers. simdjson uses parse_unpadded. The tree uses a geometric mean across seeds. Open a JSON cell for seed results, copy and reuse controls. " : "") +
      (native && reading ? "* libbson and FlatBuffers validate a borrowed view. HOSQ builds an owned DOM. The libbson time includes an additional traversal to validate string values. See DOM UTF-8 for the standard adapter. " : "") +
      (native && !reading ? "Writers start from prepared models, trees or views. JSON and TOML show default timings with different text checks. See Writer UTF-8 for the probes. " : "") +
      (glaze && !reading ? "HOSQ uses a trusted writer. Workload pages include default times. " : "") +
      "Open a workload for exact times and adapter details. ¹ P0 includes the five schemas and both geographic datasets in every format.";
  }

  controls.addEventListener("change", () => {
    render();
    const url = new URL(location.href);
    url.search = new URLSearchParams(new FormData(controls));
    if (url.protocol !== "file:") history.replaceState(null, "", url);
  });
  render();
  document.getElementById("overview").hidden = false;
})();
