# FitBerry

Native BlackBerry 10 (Cascades) client for a **self-hosted [SparkyFitness](https://github.com/CodeWithCJ/SparkyFitness)** server: food diary on the phone, MyFitnessPal-style.

FitBerry only talks to the SparkyFitness HTTP API (with an API key, header `x-api-key`); it contains no SparkyFitness code.

Status: **0.0.1 alpha** — shows the food diary of a day (previous/next day, kcal total). Next: food search and logging.

Requires a rooted BlackBerry 10 phone with Development Mode to sideload the unsigned `.bar` from the CI artifact `fitberry-dev-bar`.

## Setup on the phone
1. In the SparkyFitness web app create an API key (Settings > API keys).
2. Open FitBerry, enter your server address (e.g. `https://sparky.example.com`) and the key, tap Save.

License: MIT.
