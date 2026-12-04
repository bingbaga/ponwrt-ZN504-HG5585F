# supervisor-go

OpenWrt package definition for the Go implementation of supervisord used by
the HG5585F CT firmware.

The upstream Go supervisord source is pinned in `Makefile`:

- project: `github.com/ochinchina/supervisord`
- version: `0.7.6`
- commit: `3a1badefce3f6f92a5b6708670eb60814f96c2a2`

This repository contains the OpenWrt package glue:

- `Makefile` — package/build definition
- `files/supervisord.conf` — default configuration installed to `/etc/supervisord.conf`
- `files/supervisord.init` — procd init script installed to `/etc/init.d/supervisord`

The package installs `/usr/bin/supervisord`, the default config, and the init
script. It is enabled by `CONFIG_PACKAGE_supervisord=y` in the firmware config.
