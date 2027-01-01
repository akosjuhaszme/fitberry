# FitBerry

Native BlackBerry 10 (Cascades) client for a **self-hosted [SparkyFitness](https://github.com/CodeWithCJ/SparkyFitness)** server: food diary on the phone, MyFitnessPal-style.

FitBerry only talks to the SparkyFitness HTTP API (with an API key, header `x-api-key`); it contains no SparkyFitness code.

Status: **0.0.25 alpha** — food diary grouped by meal with kcal and macros against your goals, water intake, food search (your library + Open Food Facts), barcode scan, recent/top foods, adding your own food, copying an earlier meal, your own recipes (SparkyFitness "meals"), logging, editing and deleting entries. Server settings and About are in the swipe-down menu. HTTPS goes through a bundled Mbed TLS (TLS 1.2/1.3), optionally with a client certificate.

<p>
  <img src="docs/screenshots/diary.png" width="360" alt="Food diary of the day with calories, macros and water">
  <img src="docs/screenshots/food-search.png" width="360" alt="Food search with Open Food Facts results">
</p>

Keys: S search food, N next day, P previous day, G today, W one drink of water, C copy a meal, M recipes, R refresh, T top, B bottom. The Active Frame shows the calories, macros and water of the day that is open, and *Share the day* sends them to Remember, BBM or e-mail.

Requires a rooted BlackBerry 10 phone with Development Mode to sideload the unsigned `.bar` from the CI artifact `fitberry-dev-bar`.

## Setup on the phone
1. In the SparkyFitness web app create an API key (Settings > API keys).
2. Open FitBerry, enter your server address (e.g. `https://sparky.example.com`) and the key, tap Save.

## Reaching your server
FitBerry needs an `https://` address it can reach from the phone.

- **Public HTTPS** (e.g. a reverse proxy with Let's Encrypt, Cloudflare Tunnel or Tailscale Funnel): enter the URL. Only SparkyFitness's own login/API key protects it.
- **Only your own devices (client certificate, mTLS):** put a reverse proxy in front of SparkyFitness that requires a client certificate signed by your own CA, and give FitBerry that certificate.

Make a CA and a client certificate (ECDSA P-256; keep `ca.key` off the phone):
```bash
mkdir -p ~/fitberry-ca && cd ~/fitberry-ca && umask 077
openssl ecparam -name prime256v1 -genkey -noout -out ca.key
openssl req -x509 -new -key ca.key -sha256 -days 3650 -subj "/CN=FitBerry Client CA" -out ca.pem
openssl ecparam -name prime256v1 -genkey -noout -out client.key
openssl req -new -key client.key -subj "/CN=my-passport" -out client.csr
printf "extendedKeyUsage=clientAuth\nkeyUsage=digitalSignature\n" > client.ext
openssl x509 -req -in client.csr -CA ca.pem -CAkey ca.key -CAcreateserial -sha256 -days 730 -extfile client.ext -out client.pem
```
nginx (inside your `server { listen 443 ssl; ... }` for the API host):
```nginx
ssl_client_certificate /etc/fitberry/ca.pem;
ssl_verify_client on;
location /api/ { proxy_pass http://127.0.0.1:3004; }
location / { return 404; }
```
If your proxy lets only some paths through, recipes need these too:
`GET, POST /api/meals`, `POST /api/meals/create-meal-from-diary`, `GET, PUT, DELETE /api/meals/{id}`, `POST /api/food-entry-meals`, `GET /api/food-entry-meals/by-date/{date}`, `DELETE /api/food-entry-meals/{id}`. `POST /api/food-entries/copy` is optional: without it FitBerry copies a meal food by food.

Caddy: `tls { client_auth { mode require_and_verify  trusted_ca_cert_file /etc/fitberry/ca.pem } }`.

On the phone, copy `client.pem` and `client.key` (PEM, key **unencrypted**; not .p12) into `Documents/FitBerry/` (`/accounts/1000/shared/documents/FitBerry/`), then open FitBerry's settings and tap Save: the settings box shows whether the certificate is in use. FitBerry never copies or logs the key. Without the files it connects without a client certificate.

If your server's HTTPS certificate comes from your **own CA** (not a public one), also copy that CA certificate as `Documents/FitBerry/ca.pem`; it is trusted in addition to the built-in roots, and the chain and hostname/IP checks stay on. A port in the address (e.g. `https://vpn.example.com:9443`) and a bare IPv4 address work. With an IP, either the server certificate lists that IP as a subjectAltName, or you fill in **Server name** in the settings (e.g. `fitberry.internal`): FitBerry then connects to the IP but uses that name for SNI, the certificate check and the Host header.

License: MIT.

## Feedback

Swipe down from the top > *About* > *Bug report / feedback* is a short form that opens the phone's mail composer with your text and the app and phone version filled in. The app's log goes in only if you tick it, with names and links hidden, and nothing is sent until you press Send. You can also use the [form on GitHub](https://github.com/akosjuhaszme/fitberry/issues/new/choose).
