FROM ubuntu:24.04

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential \
      cmake \
      libboost-dev \
      libboost-json-dev \
      libpoco-dev \
      qt6-base-dev \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
# Compose initializes the build volume from this directory. Allow the host UID
# to write to it without creating root-owned files in the source checkout.
RUN mkdir build && chmod 1777 build

CMD ["./scripts/test-container.sh"]
