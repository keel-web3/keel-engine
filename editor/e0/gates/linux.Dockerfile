FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends cmake g++ make qt6-base-dev libgl1-mesa-dev xvfb xauth curl ca-certificates xz-utils \
    libnss3 libatk1.0-0t64 libatk-bridge2.0-0t64 libcups2t64 libdrm2 libgtk-3-0t64 libgbm1 libasound2t64 libxkbcommon0 libxss1 libxshmfence1 fonts-dejavu-core
RUN curl -fsSL https://nodejs.org/dist/v22.22.1/node-v22.22.1-linux-arm64.tar.xz | tar -xJ -C /usr/local --strip-components=1
