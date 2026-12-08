import { NextRequest, NextResponse } from "next/server";
import { validatePublicEngineOrigin } from "@/lib/urlSecurity";

export async function GET(req: NextRequest) {
  const custom = req.nextUrl.searchParams.get("url");
  const hasEnvUrl = Boolean(process.env.ZEROXR_ENGINE_URL);

  if (custom && custom.trim()) {
    const validatedCustom = await validatePublicEngineOrigin(custom, false);
    if (!validatedCustom) {
      return NextResponse.json(
        {
          configured: false,
          ok: false,
          hasEnvUrl,
          error: "Custom engine URL must be a public HTTPS host",
        },
        { status: 400 }
      );
    }
    return checkUpstreamHealth(validatedCustom, hasEnvUrl);
  }

  const envOrigin = await validatePublicEngineOrigin(process.env.ZEROXR_ENGINE_URL, true);
  if (!envOrigin) {
    return NextResponse.json({
      configured: false,
      ok: false,
      hasEnvUrl,
    });
  }

  return checkUpstreamHealth(envOrigin, hasEnvUrl);
}

async function checkUpstreamHealth(baseUrl: string, hasEnvUrl: boolean) {
  try {
    const ctrl = new AbortController();
    const timer = setTimeout(() => ctrl.abort(), 4500);
    const headers: Record<string, string> = {};
    if (process.env.CF_ACCESS_CLIENT_ID && process.env.CF_ACCESS_CLIENT_SECRET) {
      headers["CF-Access-Client-Id"] = process.env.CF_ACCESS_CLIENT_ID;
      headers["CF-Access-Client-Secret"] = process.env.CF_ACCESS_CLIENT_SECRET;
    }

    const res = await fetch(`${baseUrl}/health`, {
      headers,
      signal: ctrl.signal,
      cache: "no-store",
      redirect: "error",
    });
    clearTimeout(timer);

    if (!res.ok) {
      return NextResponse.json({
        configured: true,
        ok: false,
        status: res.status,
        hasEnvUrl,
      });
    }

    const data = (await res.json()) as Record<string, unknown>;
    return NextResponse.json({
      configured: true,
      hasEnvUrl,
      ok: Boolean(data.ok),
      engine: typeof data.engine === "string" ? data.engine.slice(0, 64) : undefined,
      threads: typeof data.threads === "number" ? data.threads : undefined,
    });
  } catch {
    return NextResponse.json({
      configured: true,
      ok: false,
      hasEnvUrl,
    });
  }
}
