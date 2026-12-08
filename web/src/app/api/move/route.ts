import { NextRequest, NextResponse } from "next/server";

function sanitizeUrl(raw?: string | null): string | null {
  if (!raw) return null;
  const trimmed = raw.trim().replace(/\/+$/, "");
  if (!trimmed) return null;
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol !== "https:" && parsed.protocol !== "http:") return null;
    return parsed.origin;
  } catch {
    return null;
  }
}

export async function POST(req: NextRequest) {
  let body: Record<string, unknown>;
  try {
    body = await req.json();
  } catch {
    return NextResponse.json({ error: "Invalid JSON body" }, { status: 400 });
  }

  const baseUrl =
    sanitizeUrl(typeof body.customUrl === "string" ? body.customUrl : null) ||
    sanitizeUrl(process.env.ZEROXR_ENGINE_URL);

  if (!baseUrl) {
    return NextResponse.json(
      { error: "No cloud engine URL configured", fallbackToWasm: true },
      { status: 503 }
    );
  }

  try {
    const ctrl = new AbortController();
    const timer = setTimeout(() => ctrl.abort(), 9000);
    const res = await fetch(`${baseUrl}/move`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        fen: body.fen ?? null,
        moves: Array.isArray(body.moves) ? body.moves : [],
        movetime: body.movetime ?? 600,
        depth: body.depth ?? null,
        skill: body.skill ?? 20,
        contempt: body.contempt ?? 25,
      }),
      signal: ctrl.signal,
      cache: "no-store",
    });
    clearTimeout(timer);

    if (!res.ok) {
      return NextResponse.json(
        { error: `Cloud engine HTTP ${res.status}`, fallbackToWasm: true },
        { status: 502 }
      );
    }

    const data = await res.json();
    return NextResponse.json(data);
  } catch (err) {
    const msg = err instanceof Error ? err.message : "Cloud engine unreachable";
    return NextResponse.json({ error: msg, fallbackToWasm: true }, { status: 502 });
  }
}
