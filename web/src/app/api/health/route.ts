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

export async function GET(req: NextRequest) {
  const custom = req.nextUrl.searchParams.get("url");
  const baseUrl = sanitizeUrl(custom) || sanitizeUrl(process.env.ZEROXR_ENGINE_URL);

  if (!baseUrl) {
    return NextResponse.json({
      configured: false,
      ok: false,
      hasEnvUrl: Boolean(process.env.ZEROXR_ENGINE_URL),
    });
  }

  try {
    const ctrl = new AbortController();
    const timer = setTimeout(() => ctrl.abort(), 4500);
    const res = await fetch(`${baseUrl}/health`, {
      signal: ctrl.signal,
      cache: "no-store",
    });
    clearTimeout(timer);
    if (!res.ok) {
      return NextResponse.json({
        configured: true,
        ok: false,
        status: res.status,
        hasEnvUrl: Boolean(process.env.ZEROXR_ENGINE_URL),
      });
    }
    const data = await res.json();
    return NextResponse.json({
      configured: true,
      hasEnvUrl: Boolean(process.env.ZEROXR_ENGINE_URL),
      ...data,
    });
  } catch {
    return NextResponse.json({
      configured: true,
      ok: false,
      hasEnvUrl: Boolean(process.env.ZEROXR_ENGINE_URL),
    });
  }
}
