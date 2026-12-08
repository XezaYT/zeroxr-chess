import type { Metadata } from "next";
import "./globals.css";

export const metadata: Metadata = {
  title: "ZeroXR Chess",
  description:
    "Play chess in your browser against ZeroXR 2.0 NNUE (3000 Elo) and OneXR 9999.",
};

export default function RootLayout({
  children,
}: Readonly<{
  children: React.ReactNode;
}>) {
  return (
    <html lang="en">
      <body className="min-h-screen bg-[#302e2b] text-[#f3f2ef] antialiased">{children}</body>
    </html>
  );
}
