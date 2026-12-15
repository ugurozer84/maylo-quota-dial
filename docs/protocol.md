# Maylo quota feed v1

A consumer makes a read-only `GET /v1/quota` request to the configured relay and provides `Authorization: Bearer <locally-generated-token>`. The included relay binds only a specific RFC1918 IPv4 and checks a device allowlist. Do not forward the port to the internet. No provider tokens, hostnames, Wi-Fi credentials, agent names or private data belong in a response. Third-party adapters can consume this format; this repository does not implement a third party's firmware protocol.

- `version`: integer `1`.
- `demo`: boolean. If true, consumers should clearly distinguish synthetic values.
- `gemini`, `claude`, `openai`: objects with `first` and `second` windows, each `{}` if unknown. A known window contains `remaining`: integer 0–100; `label`: ASCII 1–11 characters e.g. `MONTH`, `5H` or `WEEK`; and `resetIn`: whole seconds, 0 if unknown. The native DFR1221 Gemini view shows the first window only. No provider's distinct product quotas should be mixed.
- Optional `server`: `status` (`ok`, `degraded`, `offline`, `unknown`), `updatedAt` (UTC epoch seconds). Optional `cpuPct`, `ramPct`, `diskPct` are integers 0–100; `siteUp` is boolean; `uptimeSec` is a nonnegative integer. Omitted metrics are not 0. No write actions are exposed.
- Use a valid Content-Length and a payload no larger than 2400 bytes. Rate-limit polling. The firmware uses 30 seconds as its normal interval.

The relay accepts a mode-0600 JSON file. Set `readings_file` in the private config to its path. Write complete snapshots atomically with a temporary file of the same permissions. Files older than 10 minutes do not provide provider metrics. Health is independently aged by `updatedAt`. Files may use absolute UTC `resetAt` seconds instead of `resetIn`; the relay converts it before serving. Neither queries nor provisioned credentials are logged.

See [readings.example.json](../relay/readings.example.json). Its health timestamp is an intentionally stale placeholder; only `--demo` sets it to the current time. The relay neither downloads programs nor invokes provider CLIs. Independently configure an authorized exporter for your own quotas if available.
