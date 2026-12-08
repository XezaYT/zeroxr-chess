import type { Metadata } from "next";
import "./globals.css";

export const metadata: Metadata = {
  title: "ZeroXR Chess — Play vs ZeroXR 1.0 NNUE",
  description:
    "Play online against ZeroXR 1.0 NNUE (~2800 Elo custom C++20 chess engine trained on Kaggle GPU) with WebAssembly + Cloud Docker support.",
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
