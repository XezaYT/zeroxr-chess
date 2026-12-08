import { NextRequest, NextResponse } from "next/server";
import { clampInt, validatePublicEngineOrigin } from "@/lib/urlSecurity";

export async function POST(req: NextRequest) {
  let body: Record<string, unknown>;
  try {
    body = await req.json();
  } catch {
    return NextResponse.json({ error: "Invalid JSON body" }, { status: 400 });
  }

  const customRaw = typeof body.customUrl === "string" ? body.customUrl.trim() : "";
  if (customRaw) {
    const validCustom = await validatePublicEngineOrigin(customRaw, false);
    if (!validCustom) {
      return NextResponse.json(
        { error: "Custom engine URL must be a public HTTPS host", fallbackToWasm: true },
        { status: 400 }
      );
    }
    return proxyEngineMove(validCustom, body);
  }

  const envOrigin = await validatePublicEngineOrigin(process.env.ZEROXR_ENGINE_URL, true);
  if (!envOrigin) {
    return NextResponse.json(
      { error: "No cloud engine URL configured", fallbackToWasm: true },
      { status: 503 }
    );
  }

  return proxyEngineMove(envOrigin, body);
}

async function proxyEngineMove(baseUrl: string, body: Record<string, unknown>) {
  const safeFen =
    typeof body.fen === "string" && body.fen.length <= 128 ? body.fen.trim() : null;
  const safeMoves = Array.isArray(body.moves)
    ? body.moves
        .filter((m): m is string => typeof m === "string" && /^[a-h][1-8][a-h][1-8][qrbn]?$/.test(m))
        .slice(0, 512)
    : [];

  try {
    const ctrl = new AbortController();
    const timer = setTimeout(() => ctrl.abort(), 9000);
    const headers: Record<string, string> = { "Content-Type": "application/json" };
    if (process.env.CF_ACCESS_CLIENT_ID && process.env.CF_ACCESS_CLIENT_SECRET) {
      headers["CF-Access-Client-Id"] = process.env.CF_ACCESS_CLIENT_ID;
      headers["CF-Access-Client-Secret"] = process.env.CF_ACCESS_CLIENT_SECRET;
    }

    const res = await fetch(`${baseUrl}/move`, {
      method: "POST",
      headers,
      body: JSON.stringify({
        fen: safeFen,
        moves: safeMoves,
        movetime: clampInt(body.movetime, 600, 100, 3000),
        depth: body.depth !== undefined && body.depth !== null ? clampInt(body.depth, 12, 1, 24) : null,
        skill: clampInt(body.skill, 20, 0, 20),
        contempt: clampInt(body.contempt, 25, -200, 300),
      }),
      signal: ctrl.signal,
      cache: "no-store",
      redirect: "error",
    });
    clearTimeout(timer);

    if (!res.ok) {
      return NextResponse.json(
        { error: `Cloud engine HTTP ${res.status}`, fallbackToWasm: true },
        { status: 502 }
      );
    }

    const raw = (await res.json()) as Record<string, unknown>;
    return NextResponse.json({
      bestmove: typeof raw.bestmove === "string" ? raw.bestmove.slice(0, 10) : "0000",
      ponder: typeof raw.ponder === "string" ? raw.ponder.slice(0, 10) : null,
      depth: clampInt(raw.depth, 0, 0, 99),
      seldepth: clampInt(raw.seldepth, 0, 0, 99),
      scoreCp: typeof raw.scoreCp === "number" ? raw.scoreCp : 0,
      mate: typeof raw.mate === "number" ? raw.mate : null,
      nodes: typeof raw.nodes === "number" ? raw.nodes : 0,
      nps: typeof raw.nps === "number" ? raw.nps : 0,
      timeMs: typeof raw.timeMs === "number" ? raw.timeMs : 0,
      pv: Array.isArray(raw.pv) ? raw.pv.filter((x): x is string => typeof x === "string").slice(0, 32) : [],
      engine: typeof raw.engine === "string" ? raw.engine.slice(0, 64) : "ZeroXR Cloud",
      backend: "hf-docker",
      threads: clampInt(raw.threads, 1, 1, 64),
    });
  } catch (err) {
    const msg = err instanceof Error ? err.message : "Cloud engine unreachable";
    return NextResponse.json({ error: msg, fallbackToWasm: true }, { status: 502 });
  }
}
