# =============================================================================
#  Image Linux pour les sanitizers (T09, audit C1–C8)
#  MinGW (Windows) ne fournit ni ASan, ni UBSan, ni LSan, ni TSan : on compile
#  donc le MÊME code source sous Linux, avec GCC.
# =============================================================================
FROM gcc:15

RUN apt-get update \
 && apt-get install -y --no-install-recommends cmake ninja-build \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
