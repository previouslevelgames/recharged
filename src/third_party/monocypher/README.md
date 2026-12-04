# Monocypher

[Monocypher](https://monocypher.org) 4.0.2 (tag `4.0.2`, commit
`0d85f98c9d9b0227e42cf795cb527dff372b40a4`): `src/monocypher.c`,
`src/monocypher.h` and, from `src/optional/`, `monocypher-ed25519.c` and
`monocypher-ed25519.h`, unchanged. Recharged uses its Ed25519 check
(`crypto_ed25519_check`) for the server's RANKED tickets
(`src/platform/ranked_ticket.cpp`).

Monocypher is dual-licensed, BSD-2-Clause or CC0-1.0 ([LICENCE.md](LICENCE.md));
Recharged takes it under CC0-1.0, as its own code.
