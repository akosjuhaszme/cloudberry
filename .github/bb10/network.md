# Network

## HTTPS
- Qt's own network stack fails against many current servers ("SSL handshake failed", no certificate error). Shipping newer root
  certificates alone did not help. [phone]
- Our apps bundle Mbed TLS 3.6.8 and Mozilla's `cacert.pem`, with a small blocking client: TLS 1.3 works. [phone]
  The exact cause inside Qt is not settled: see `bb10-knowledge: upstream/bb10-skills/skills/bb10-pitfalls/SKILL.md`, "Networking".
- Use the client the repository already has. Two lines exist:
  - `Http.*` (PodBerry): http and https, redirects, streaming to a sink, runs in several threads. Best start for downloads.
  - `TlsHttp.*` (the other apps): JSON APIs, any method, headers, body. The variants differ per app; read the header first.
- Never switch certificate checks off.
- Do not add a library for HTTP or TLS.

## Rules that came from failures
- The answer ends at `Content-Length` or at the last chunk. Do not wait for the server to close. [phone]
- A download that ends early is an error, not a short file. Write to `name.part` and rename when complete. [build]
- Set a connect limit (15 to 20 s) apart from the read limit. On bad mobile coverage the TCP connection succeeds and nothing follows. [phone]
- After a timeout, wait longer before each new try. One drive gave 288 failed handshakes in a row without it. [phone]
- Retry a `GET` once after a 5xx or a dead connection. Never repeat a `POST` that may have reached the server.
- A kept-alive connection is dead after the phone slept. Open a new one.
- Mbed TLS in two threads needs `MBEDTLS_THREADING_C` and `MBEDTLS_THREADING_PTHREAD`; otherwise one request at a time.
- No requests while the screen is off, unless the user started a download.

## Free services
- Send a descriptive `User-Agent` with the app's name, no personal data. Keep to the service's rate limit and show its attribution.
- Only services that cost nothing. A key for a free service is built in from a CI secret, never committed.

## Mobile data
- `bps/netstatus.h` tells Wi-Fi from mobile data, see `bb10-knowledge: snippets/Network.cpp`. Large downloads wait for Wi-Fi unless the user
  allows mobile data. [build]
