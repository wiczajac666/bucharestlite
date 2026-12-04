# LADSPA SDK header

`ladspa.h` is the official Linux Audio Developer's Simple Plugin API header,
version 1.1, from the LADSPA SDK:

- Upstream: https://github.com/swh/ladspa
- Copyright (C) 2000-2002 Richard W.E. Furse, Paul Barton-Davis,
  Stefan Westerfeld
- License: GNU Lesser General Public License, version 2.1 or later (the full
  notice is in the header itself).

It is vendored verbatim so Bucharest Lite can build the optional LADSPA host
(`BL_BUILD_LADSPA`) without a system LADSPA development package. The header is
only an interface definition; no SDK code is compiled into the application.

Plugins loaded at runtime are separate works, licensed by their own authors.
