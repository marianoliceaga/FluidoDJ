# Genre model report

Trained 2026-12-01 on: TekTek's labeled library (2168 tracks) + Creative Commons clips (FMA, Internet Archive; 2548), run 4

- Tracks: 4716 (3737 training, 979 validation; artists never on both sides)
- Network: 114 features, 96 hidden units, 14 families
- Validation accuracy: 37.6% (balanced: 30.8%)
- Written to tags from confidence 0.86: 6.2% of the tracks, 85% of them right

| Family | Tracks | Validation | Right |
|---|---|---|---|
| Breakbeats | 98 | 20 | 25% |
| Dark Techno | 513 | 103 | 40% |
| Disco y afines | 142 | 29 | 14% |
| Drum & Bass | 94 | 19 | 53% |
| EDM y Crossover | 95 | 20 | 10% |
| Electro | 672 | 142 | 13% |
| Hard Dance | 118 | 25 | 36% |
| Hip-hop y R&B | 579 | 119 | 34% |
| House | 212 | 43 | 23% |
| Otros | 896 | 183 | 44% |
| Tango Electrónico | 63 | 20 | 15% |
| Techno | 648 | 138 | 80% |
| Trance | 442 | 89 | 34% |
| UK Bass y Club | 144 | 29 | 10% |

Confusions (validation, rows = truth):

| | Breakbeats | Dark Techno | Disco y afines | Drum & Bass | EDM y Crossover | Electro | Hard Dance | Hip-hop y R&B | House | Otros | Tango Electrónico | Techno | Trance | UK Bass y Club |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Breakbeats | 5 | 0 | 0 | 3 | 0 | 6 | 1 | 2 | 0 | 0 | 1 | 2 | 0 | 0 |
| Dark Techno | 3 | 41 | 3 | 0 | 6 | 7 | 1 | 2 | 4 | 9 | 8 | 16 | 1 | 2 |
| Disco y afines | 0 | 0 | 4 | 4 | 0 | 2 | 7 | 4 | 0 | 2 | 0 | 1 | 2 | 3 |
| Drum & Bass | 2 | 1 | 0 | 10 | 0 | 0 | 2 | 0 | 0 | 1 | 0 | 0 | 0 | 3 |
| EDM y Crossover | 1 | 1 | 1 | 3 | 2 | 0 | 0 | 0 | 4 | 2 | 3 | 0 | 1 | 2 |
| Electro | 7 | 12 | 5 | 3 | 8 | 19 | 28 | 16 | 8 | 9 | 4 | 17 | 3 | 3 |
| Hard Dance | 0 | 0 | 1 | 6 | 1 | 0 | 9 | 0 | 0 | 0 | 1 | 1 | 3 | 3 |
| Hip-hop y R&B | 15 | 5 | 5 | 7 | 5 | 9 | 0 | 40 | 6 | 10 | 3 | 1 | 7 | 6 |
| House | 3 | 3 | 4 | 5 | 1 | 6 | 2 | 4 | 10 | 2 | 1 | 1 | 1 | 0 |
| Otros | 2 | 2 | 12 | 8 | 6 | 6 | 19 | 14 | 6 | 81 | 4 | 0 | 12 | 11 |
| Tango Electrónico | 0 | 4 | 1 | 1 | 0 | 3 | 0 | 3 | 1 | 4 | 3 | 0 | 0 | 0 |
| Techno | 1 | 16 | 0 | 0 | 1 | 4 | 0 | 0 | 3 | 0 | 1 | 111 | 1 | 0 |
| Trance | 5 | 3 | 3 | 12 | 1 | 0 | 8 | 5 | 5 | 10 | 5 | 0 | 30 | 2 |
| UK Bass y Club | 1 | 0 | 0 | 5 | 1 | 3 | 1 | 4 | 2 | 7 | 0 | 1 | 1 | 3 |
