FROM actions-openwrt-an758x-actions-openwrt-an758x:latest
ENV TMPDIR=/data/tmp/ponwrt-zn504-hg5585f/tmp
RUN mkdir -p "$TMPDIR" && apt-get update -o Acquire::Retries=5 && apt-get install -y --no-install-recommends -o Acquire::Retries=5 asciidoc cpio dwarves help2man libelf-dev libpython3-dev pkgconf python3-docutils python3-ply python3-pyelftools squashfs-tools xmlto zstd
