# NSIS makes the installer. Its code and its bzip2 module are under the zlib and bzip2 licences;
# its LZMA module, under the Common Public License, is left unused.
FROM debian@sha256:faa19aad47c2bab02ff384beff2e98af8a452d6a089015a639b502e123d48979
RUN apt-get update \
  && apt-get install -y --no-install-recommends nsis=3.11-1 imagemagick \
  && rm -rf /var/lib/apt/lists/*
