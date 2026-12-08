import { lookup } from "node:dns/promises";
import net from "node:net";

const BLOCKED_HOSTNAMES = new Set([
  "localhost",
  "localhost.localdomain",
  "ip6-localhost",
  "ip6-loopback",
  "metadata.google.internal",
  "metadata",
]);

/**
 * Returns true if an IPv4 or IPv6 address falls within loopback, private,
 * link-local, carrier-grade NAT, unspecified, or multicast ranges.
 */
export function isRestrictedIp(rawIp: string): boolean {
  const ip = rawIp.trim().toLowerCase().replace(/^\[|\]$/g, "");
  if (!ip) return true;

  if (ip.startsWith("::ffff:")) {
    return isRestrictedIp(ip.slice(7));
  }

  const version = net.isIP(ip);
  if (version === 4) {
    const parts = ip.split(".").map(Number);
    if (parts.length !== 4 || parts.some((n) => Number.isNaN(n) || n < 0 || n > 255)) {
      return true;
    }
    const [a, b] = parts;
    if (a === 0) return true; // 0.0.0.0/8 current network
    if (a === 10) return true; // 10.0.0.0/8 private
    if (a === 100 && b >= 64 && b <= 127) return true; // 100.64.0.0/10 CGNAT
    if (a === 127) return true; // 127.0.0.0/8 loopback
    if (a === 169 && b === 254) return true; // 169.254.0.0/16 link-local / cloud metadata
    if (a === 172 && b >= 16 && b <= 31) return true; // 172.16.0.0/12 private
    if (a === 192 && b === 0 && parts[2] === 0) return true; // 192.0.0.0/24 IETF protocol
    if (a === 192 && b === 168) return true; // 192.168.0.0/16 private
    if (a === 198 && (b === 18 || b === 19)) return true; // benchmark
    if (a >= 224) return true; // multicast & reserved
    return false;
  }

  if (version === 6) {
    if (ip === "::" || ip === "::1") return true;
    if (ip.startsWith("fc") || ip.startsWith("fd")) return true; // fc00::/7 ULA
    if (ip.startsWith("fe8") || ip.startsWith("fe9") || ip.startsWith("fea") || ip.startsWith("feb")) {
      return true; // fe80::/10 link-local
    }
    if (ip.startsWith("ff")) return true; // ff00::/8 multicast
    if (ip.startsWith("2001:db8:")) return true; // documentation range
    return false;
  }

  return true;
}

export function sanitizeExternalOrigin(
  raw?: string | null,
  options: { allowHttp?: boolean } = {}
): string | null {
  if (!raw) return null;
  const trimmed = raw.trim().replace(/\/+$/, "");
  if (!trimmed || trimmed.length > 256) return null;

  let parsed: URL;
  try {
    parsed = new URL(trimmed);
  } catch {
    return null;
  }

  if (parsed.username || parsed.password) return null;
  const allowedProtocol =
    parsed.protocol === "https:" || (options.allowHttp === true && parsed.protocol === "http:");
  if (!allowedProtocol) return null;

  const host = parsed.hostname.toLowerCase();
  if (!host || BLOCKED_HOSTNAMES.has(host)) return null;
  if (host.endsWith(".local") || host.endsWith(".internal") || host.endsWith(".localhost") || host.endsWith(".arpa")) {
    return null;
  }

  if (net.isIP(host) && isRestrictedIp(host)) {
    return null;
  }

  return parsed.origin;
}

/**
 * Resolves the hostname before making an outbound server request so DNS records
 * pointing at private, loopback, or metadata IPs cannot bypass literal checks.
 */
export async function validatePublicEngineOrigin(
  raw?: string | null,
  isEnvConfigured = false
): Promise<string | null> {
  const origin = sanitizeExternalOrigin(raw, { allowHttp: isEnvConfigured });
  if (!origin) return null;

  const hostname = new URL(origin).hostname;
  if (net.isIP(hostname)) {
    return isRestrictedIp(hostname) ? null : origin;
  }

  try {
    const records = await lookup(hostname, { all: true, verbatim: true });
    if (!records.length) return null;
    for (const rec of records) {
      if (isRestrictedIp(rec.address)) {
        return null;
      }
    }
    return origin;
  } catch {
    return null;
  }
}

export function clampInt(val: unknown, fallback: number, min: number, max: number): number {
  if (typeof val !== "number" || !Number.isFinite(val)) return fallback;
  return Math.max(min, Math.min(max, Math.round(val)));
}
