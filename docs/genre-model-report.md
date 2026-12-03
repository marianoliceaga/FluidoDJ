# Genre model report

Trained 2026-12-03 on: TekTek's labeled library (2168 tracks) + Creative Commons clips (FMA, Internet Archive; 2548), Techno and Dark Techno as one family, run 5

- Tracks: 4716 (3633 training, 1083 validation; artists never on both sides)
- Network: 114 features, 96 hidden units, 13 families
- Validation accuracy: 43.7% (balanced: 32.3%)
- Written to tags from confidence 0.65: 17.9% of the tracks, 85% of them right

| Family | Tracks | Validation | Right |
|---|---|---|---|
| Breakbeats | 98 | 20 | 30% |
| Disco y afines | 142 | 31 | 19% |
| Drum & Bass | 94 | 20 | 15% |
| EDM y Crossover | 95 | 19 | 16% |
| Electro | 672 | 144 | 20% |
| Hard Dance | 118 | 24 | 42% |
| Hip-hop y R&B | 579 | 116 | 43% |
| House | 212 | 43 | 33% |
| Otros | 896 | 183 | 36% |
| Tango Electrónico | 63 | 17 | 41% |
| Techno | 1161 | 348 | 66% |
| Trance | 442 | 89 | 52% |
| UK Bass y Club | 144 | 29 | 7% |

Confusions (validation, rows = truth):

| | Breakbeats | Disco y afines | Drum & Bass | EDM y Crossover | Electro | Hard Dance | Hip-hop y R&B | House | Otros | Tango Electrónico | Techno | Trance | UK Bass y Club |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Breakbeats | 6 | 3 | 4 | 0 | 5 | 0 | 1 | 0 | 0 | 0 | 1 | 0 | 0 |
| Disco y afines | 0 | 6 | 2 | 1 | 4 | 1 | 3 | 1 | 0 | 2 | 4 | 5 | 2 |
| Drum & Bass | 0 | 2 | 3 | 1 | 0 | 3 | 0 | 1 | 0 | 0 | 0 | 7 | 3 |
| EDM y Crossover | 0 | 1 | 2 | 3 | 2 | 0 | 0 | 2 | 2 | 2 | 2 | 3 | 0 |
| Electro | 10 | 15 | 3 | 5 | 29 | 5 | 14 | 13 | 17 | 9 | 12 | 5 | 7 |
| Hard Dance | 1 | 1 | 1 | 0 | 1 | 10 | 1 | 0 | 0 | 0 | 2 | 7 | 0 |
| Hip-hop y R&B | 11 | 8 | 6 | 3 | 7 | 1 | 50 | 4 | 8 | 4 | 3 | 7 | 4 |
| House | 1 | 3 | 2 | 1 | 5 | 0 | 3 | 14 | 0 | 1 | 2 | 6 | 5 |
| Otros | 2 | 22 | 7 | 8 | 3 | 10 | 11 | 5 | 66 | 6 | 1 | 26 | 16 |
| Tango Electrónico | 0 | 0 | 2 | 0 | 0 | 0 | 2 | 4 | 1 | 7 | 0 | 0 | 1 |
| Techno | 10 | 11 | 7 | 4 | 24 | 6 | 5 | 12 | 3 | 22 | 231 | 5 | 8 |
| Trance | 1 | 8 | 4 | 4 | 3 | 3 | 3 | 4 | 5 | 4 | 2 | 46 | 2 |
| UK Bass y Club | 1 | 2 | 0 | 3 | 4 | 1 | 3 | 2 | 2 | 1 | 2 | 6 | 2 |
