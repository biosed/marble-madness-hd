# Later-race region and respawn authority

`native_arcade_later_tables` is a dormant ROM-free owner for the immutable
region-boundary and respawn tables of Intermediate, Aerial, Silly and Ultimate.
It is linked only into its focused test and is deliberately absent from
`NATIVE_OBJECTS`.

The authority image is logical `main68k` SHA-256
`847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684`.

| Race | Region source | Records | Bytes | FNV-1a-64 | SHA-256 |
|---|---:|---:|---:|---:|---|
| Intermediate | `0x23A60` | 15 | 96 | `405141b84b83e918` | `2eed6b74db11e101aa5a486df93ffd493ff360b15017d516aab3672655a626ca` |
| Aerial | `0x23AC0` | 22 | 138 | `bbc51a84ac38a652` | `4e2bdfe6584a04454f2aa85d4375e085c70f691a4365a65e6ccc4633567bfe17` |
| Silly | `0x23B4A` | 12 | 78 | `d1af54af9a5394b0` | `836bbbbab3e4a744611a9c5b4f998f4b145cd22327507782202afa197b51a923` |
| Ultimate | `0x23B98` | 17 | 108 | `b8e39c01c2e6b074` | `b160edaf18786ab1e80cf49e38b488edd041319ae12411dcf9acee52b94df6e2` |

| Race | Respawn source | Records | Bytes | FNV-1a-64 | SHA-256 |
|---|---:|---:|---:|---:|---|
| Intermediate | `0x1F408` | 87 | 352 | `e4d7b52a4cd9b092` | `02e732367eea7256aeb71ca3d4dc309eb774cced5f04877a221e07aacc6306c7` |
| Aerial | `0x1F568` | 159 | 640 | `dd3968a8a80682fe` | `4a35287e3499f64fa75a2af739dae2bb95ca889bcc8e21a7a650b4797eb20309` |
| Silly | `0x1F7E8` | 104 | 420 | `ca795c2143393f6a` | `a0af1d3b56c2097ae6eaf93135f3dbdb4db702151990a7ed02e1f3d145566002` |
| Ultimate | `0x1F98C` | 144 | 580 | `f33987df02f5a322` | `34870ad4750571c657da4dba1747ced9d4f649c88edc12cd48d1f9d045b4167b` |

Canonical predicates compare validated bytes, counts and FNV identities, not
addresses. An exact copied table is semantically canonical. A future runtime
binding still has to seal the exact descriptor and backing ranges against its
complete authority graph.

This owner does not construct or widen `NativeArcadeRaceTables`. Accepted
later-race course assets, dynamic sidecars, stream initialization,
dispatcher-v2 records, placement/runtime binding and production hookup remain
separate holds. Aerial layer-effect records and Silly's ten-object creature pool
are not respawn or region data and are not represented here.
