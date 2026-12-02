// Structure browser: asks the local server for a resolved structure and
// shows it as a collapsible indented table.

interface Row {
  level: number;
  path: string;
  line: number;
  child: string;
  part: string;
  partId: number;
  qty: number;
  ext: number;
  flag: "R" | "P" | "A";
  from?: string;
  to?: string;
  serials?: string;
}

interface ResolveResponse {
  query: string;
  total: number;
  rows: Row[];
}

interface ErrorResponse {
  error: { code: string; message: string };
}

const $ = <T extends HTMLElement>(id: string): T => {
  const el = document.getElementById(id);
  if (!el) throw new Error(`missing element #${id}`);
  return el as T;
};

const statusEl = $<HTMLDivElement>("status");
const grid = $<HTMLDivElement>("grid");

async function resolve(root: string, date: string, serial: string): Promise<ResolveResponse> {
  const params = new URLSearchParams({ root, date });
  if (serial.trim() !== "") params.set("serial", serial.trim());
  const res = await fetch(`/api/resolve?${params}`);
  const body = (await res.json()) as ResolveResponse | ErrorResponse;
  if ("error" in body) throw new Error(`${body.error.code}: ${body.error.message}`);
  return body;
}

// Collapsing hides every following row that is deeper than the clicked one.
function render(rows: Row[]): void {
  const table = document.createElement("table");
  table.innerHTML =
    "<thead><tr><th>Find</th><th>Part</th><th>Line</th><th>Qty</th><th>Ext. qty</th><th>Effective</th><th>Serials</th></tr></thead>";
  const body = document.createElement("tbody");
  const collapsed = new Set<number>();
  const trs: HTMLTableRowElement[] = [];

  const refresh = () => {
    let hideBelow = Infinity;
    rows.forEach((row, i) => {
      if (row.level <= hideBelow) hideBelow = Infinity;
      trs[i].style.display = row.level > hideBelow ? "none" : "";
      if (hideBelow === Infinity && collapsed.has(i)) hideBelow = row.level;
    });
  };

  rows.forEach((row, i) => {
    const tr = document.createElement("tr");
    if (row.flag === "A") tr.classList.add("alt");
    if (row.child !== row.part) tr.classList.add("superseded");
    const hasChildren = i + 1 < rows.length && rows[i + 1].level > row.level;
    const indent = "  ".repeat(row.level);
    const cells = [
      row.path || "—",
      "",
      row.line ? String(row.line) : "",
      String(row.qty),
      String(row.ext),
      row.from ? `${row.from} → ${row.to}` : "",
      row.serials ?? "",
    ];
    cells.forEach((text, c) => {
      const td = document.createElement("td");
      if (c === 1) {
        td.className = "part";
        const toggle = document.createElement("span");
        toggle.className = "toggle";
        toggle.textContent = hasChildren ? "▾" : "";
        toggle.addEventListener("click", () => {
          if (collapsed.has(i)) collapsed.delete(i);
          else collapsed.add(i);
          toggle.textContent = collapsed.has(i) ? "▸" : "▾";
          refresh();
        });
        td.append(indent, toggle, row.child === row.part ? row.part : `${row.child} → ${row.part}`);
        if (row.flag === "A") td.title = "alternate, not chosen";
      } else {
        td.textContent = text;
      }
      tr.appendChild(td);
    });
    trs.push(tr);
    body.appendChild(tr);
  });
  table.appendChild(body);
  grid.replaceChildren(table);
}

async function run(): Promise<void> {
  const root = $<HTMLInputElement>("root").value;
  const date = $<HTMLInputElement>("date").value;
  const serial = $<HTMLInputElement>("serial").value;
  statusEl.textContent = "Resolving…";
  const t0 = performance.now();
  try {
    const res = await resolve(root, date, serial);
    render(res.rows);
    const shown = res.rows.length < res.total ? ` (showing first ${res.rows.length})` : "";
    statusEl.textContent = `${res.query}: ${res.total} rows${shown} in ${Math.round(performance.now() - t0)} ms`;
  } catch (err) {
    grid.replaceChildren();
    statusEl.textContent = err instanceof Error ? err.message : String(err);
  }
}

$<HTMLButtonElement>("go").addEventListener("click", () => void run());
document.addEventListener("keydown", (e) => {
  if (e.key === "Enter") void run();
});
