FROM python:3.11-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ git curl ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

# Fetch ZeroXR C++ source & trained 12 MB NNUE weights from GitHub Release
RUN git clone --depth 1 https://github.com/XezaYT/zeroxr-chess.git /tmp/zeroxr-src \
    && g++ -O3 -std=c++20 -march=x86-64 -pthread -Wall -Wextra -Wno-unused-function \
       /tmp/zeroxr-src/src/main.cpp \
       /tmp/zeroxr-src/src/board.cpp \
       /tmp/zeroxr-src/src/eval.cpp \
       /tmp/zeroxr-src/src/nnue.cpp \
       /tmp/zeroxr-src/src/search.cpp \
       -o /app/zeroxr \
    && rm -rf /tmp/zeroxr-src \
    && curl -fL https://github.com/XezaYT/zeroxr-chess/releases/download/v1.0-weights/zeroxr.nnue -o /app/zeroxr.nnue

COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY app.py .

EXPOSE 7860

CMD ["uvicorn", "app:app", "--host", "0.0.0.0", "--port", "7860"]
