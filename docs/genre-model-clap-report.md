# Genre model report

Trained 2026-12-03 on: CLAP embeddings: own library (2157 tracks, by folder) + Creative Commons clips (2550), 03/12/2026

- Tracks: 4707 (3751 training, 956 validation; artists never on both sides)
- Network: 512 features, 64 hidden units, 13 families
- Validation accuracy: 49.0% (balanced: 41.3%)
- Written to tags from confidence 0.81: 25.5% of the tracks, 85% of them right

| Family | Tracks | Validation | Right |
|---|---|---|---|
| Breakbeats | 98 | 20 | 45% |
| Disco y afines | 144 | 31 | 26% |
| Drum & Bass | 94 | 20 | 25% |
| EDM y Crossover | 95 | 19 | 21% |
| Electro | 663 | 135 | 38% |
| Hard Dance | 123 | 25 | 68% |
| Hip-hop y R&B | 581 | 117 | 50% |
| House | 211 | 45 | 38% |
| Otros | 887 | 180 | 53% |
| Tango Electrónico | 62 | 13 | 46% |
| Techno | 1160 | 233 | 62% |
| Trance | 444 | 89 | 55% |
| UK Bass y Club | 145 | 29 | 10% |

Confusions (validation, rows = truth):

| | Breakbeats | Disco y afines | Drum & Bass | EDM y Crossover | Electro | Hard Dance | Hip-hop y R&B | House | Otros | Tango Electrónico | Techno | Trance | UK Bass y Club |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Breakbeats | 9 | 2 | 5 | 1 | 2 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 |
| Disco y afines | 1 | 8 | 5 | 0 | 2 | 1 | 5 | 2 | 2 | 1 | 2 | 0 | 2 |
| Drum & Bass | 1 | 0 | 5 | 0 | 1 | 3 | 2 | 1 | 0 | 0 | 0 | 6 | 1 |
| EDM y Crossover | 0 | 4 | 3 | 4 | 1 | 0 | 3 | 0 | 0 | 0 | 0 | 3 | 1 |
| Electro | 15 | 17 | 4 | 5 | 51 | 4 | 11 | 11 | 2 | 5 | 7 | 3 | 0 |
| Hard Dance | 0 | 1 | 1 | 1 | 1 | 17 | 1 | 0 | 1 | 0 | 0 | 2 | 0 |
| Hip-hop y R&B | 11 | 2 | 11 | 7 | 6 | 1 | 59 | 4 | 5 | 1 | 1 | 9 | 0 |
| House | 1 | 3 | 1 | 9 | 1 | 1 | 0 | 17 | 1 | 0 | 4 | 4 | 3 |
| Otros | 0 | 21 | 8 | 5 | 1 | 9 | 14 | 3 | 96 | 6 | 0 | 10 | 7 |
| Tango Electrónico | 0 | 3 | 0 | 1 | 0 | 0 | 0 | 0 | 0 | 6 | 3 | 0 | 0 |
| Techno | 2 | 11 | 13 | 4 | 15 | 10 | 2 | 17 | 7 | 5 | 144 | 0 | 3 |
| Trance | 1 | 2 | 5 | 2 | 1 | 4 | 2 | 3 | 14 | 0 | 1 | 49 | 5 |
| UK Bass y Club | 0 | 3 | 2 | 1 | 2 | 5 | 3 | 1 | 4 | 1 | 1 | 3 | 3 |
