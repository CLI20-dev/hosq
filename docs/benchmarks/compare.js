// Published medians are embedded so the comparison also works from a local file.
(() => {
  const { formats, references, names, times, groups } =
    JSON.parse(document.getElementById("measurements").textContent);
  const controls = document.getElementById("controls");
  const table = document.getElementById("matrix");
  const pairs = {
    native: ["hosq-dom", "reference"],
    typed: ["hosq", "glaze"],
    generic: ["hosq-dom", "glaze-generic"],
    internal: ["hosq-dom", "hosq"],
  };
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
    const [subject, other] = pairs[pair];
    const native = pair === "native";
    const ratio = unit === "ratio";
    const reading = op === "read";
    const label = names[subject];
    const columns = Object.keys(formats).map(fmt => {
      const peer = native ? (fmt === "json" ? "yyjson" : references[fmt]) : other;
      const view = native && reading && ["bson", "flexbuffers"].includes(fmt);
      return { fmt, peer, view };
    });
    table.replaceChildren();
    const head = table.createTHead();
    const headings = head.insertRow();
    const workload = node("th", "Workload");
    if (reading) workload.append(node("small", "Shuffled keys"));
    headings.append(workload);
    for (const { fmt, peer, view } of columns) {
      const th = node("th", formats[fmt]);
      if (native) th.append(node("small", peer + (view ? " *" : "")));
      headings.append(th);
    }
    for (const th of headings.cells) th.scope = "col";

    function values(name, { fmt, peer }) {
      const row = times[name + "/" + op + "/" + fmt];
      if (!row || !row[peer]) return null;
      return { us: row[subject], ref: row[peer], factor: row[peer] / row[subject] };
    }

    function summary(body, title, cases) {
      const tr = body.insertRow();
      tr.className = "aggregate";
      const th = node("th", title);
      th.scope = "row";
      th.append(node("small", "Geo. mean · wins"));
      tr.append(th);
      for (const col of columns) {
        const results = cases.map(c => values(c, col)).filter(Boolean);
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
    summary(body, "All workloads", groups.flat());
    for (const [i, cases] of groups.entries()) {
      const row = body.insertRow();
      const group = node("th", ["Document schemas", "Geographic data · JSON only", "Controlled profiles"][i]);
      group.colSpan = headings.cells.length;
      row.className = "group";
      row.append(group);
      for (const name of cases) {
        const tr = body.insertRow();
        const href = name + "-" + op + ".html#measurements";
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
          link.href = href;
          link.title = formats[col.fmt] + " · " + name + " · " + label + " " + time(us) +
            " µs vs " + (names[col.peer] || col.peer) + " " + time(ref) + " µs";
          link.setAttribute("aria-label", link.title);
          td.className = factor > 1.01 ? "gain" : factor < 0.99 ? "loss" : "even";
          td.append(link);
        }
      }
      if (i === 1) summary(body, "Documents · P0¹", schemas.concat(geographic));
    }
    summary(body, "Profiles", profiles);
    const peerLabel = native ? "the library in each column" : names[other];
    document.getElementById("interpret").textContent = ratio
      ? "Above 1× favors " + label + ". Each cell divides the comparison time by " + label + " time."
      : label + " on top, " + peerLabel + " below. Lower is faster.";
    document.getElementById("caveat").textContent =
      (native && reading ? "* libbson and FlatBuffers validate a borrowed view. HOSQ builds an owned DOM. " : "") +
      (native && !reading ? "Writers start from prepared models, trees or views. " : "") +
      "Open a workload for exact times and adapter details. ¹ P0 includes the geographic inputs in the JSON column only.";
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
