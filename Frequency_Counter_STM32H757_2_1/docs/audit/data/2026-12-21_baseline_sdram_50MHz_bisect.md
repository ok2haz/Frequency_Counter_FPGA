# LTDC bisect 2026-12-21 22:13:21 (faze 40 s, limit 10 na 1000 flipu)

| faze                                   | spust. |  flipu |  podt. |  na 1000 | kresl cek flip COPYFWD     | web / verdikt |
|----------------------------------------|-------|--------|--------|----------|----------------------------|----------------------------------------|
| klid                                   |     0 |    689 |      0 |      0.0 |     0     0    0     0 |   |
| tap 3 (cyklus)                         |    39 |    474 |      0 |      0.0 |     0     0    0     0 |   |
| membench                               |    12 |    459 |     54 |    117.6 |    22     0    0    32 |  <== VADA |
| bgcheck                                |    12 |    480 |      0 |      0.0 |     0     0    0     0 |   |
| scanner (I2C4)                         |    17 |    478 |      0 |      0.0 |     0     0    0     0 |   |
| sd test                                |    10 |    498 |      0 |      0.0 |     0     0    0     0 |   |
| screenshot sd                          |     8 |    581 |     19 |     32.7 |     7     0    0    12 |  <== VADA |
| klid (na konci)                        |     0 |    490 |      0 |      0.0 |     0     0    0     0 |   |

VADY: 2 - membench; screenshot sd
