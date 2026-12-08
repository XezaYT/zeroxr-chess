import fs from "node:fs";
import path from "node:path";

const OUT_DIR = path.join(process.cwd(), "public", "engine");
const RELEASE_BASE =
  process.env.ZEROXR_RELEASE_BASE ||
  "https://github.com/XezaYT/zeroxr-chess/releases/download/v1.0-weights";

const FILES = ["zeroxr.nnue", "zeroxr.js", "zeroxr.wasm"];

async function downloadFile(name) {
  const dest = path.join(OUT_DIR, name);
  if (fs.existsSync(dest) && fs.statSync(dest).size > 1024) {
    console.log(`[fetch-engine] cached ${name} (${fs.statSync(dest).size} bytes)`);
    return true;
  }

  // Also check parent ../zeroxr.nnue if running locally in chess-engine repo
  const localWeight = path.join(process.cwd(), "..", name);
  if (name === "zeroxr.nnue" && fs.existsSync(localWeight) && fs.statSync(localWeight).size > 1024) {
    fs.copyFileSync(localWeight, dest);
    console.log(`[fetch-engine] copied local ${name} (${fs.statSync(dest).size} bytes)`);
    return true;
  }

  const url = `${RELEASE_BASE}/${name}`;
  console.log(`[fetch-engine] downloading ${url}...`);
  const res = await fetch(url, { redirect: "follow" });
  if (!res.ok) {
    console.warn(`[fetch-engine] warning: failed to fetch ${name} (${res.status} ${res.statusText})`);
    return false;
  }
  const buf = Buffer.from(await res.arrayBuffer());
  fs.writeFileSync(dest, buf);
  console.log(`[fetch-engine] saved ${name} (${buf.length} bytes)`);
  return true;
}

async function main() {
  fs.mkdirSync(OUT_DIR, { recursive: true });
  for (const f of FILES) {
    try {
      await downloadFile(f);
    } catch (err) {
      console.warn(`[fetch-engine] error fetching ${f}:`, err?.message || err);
    }
  }
}

main();
