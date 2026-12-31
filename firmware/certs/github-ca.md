# GitHub CA Maintenance

`github-ca.pem` holds the pinned root CAs used for the firmware's HTTPS request to:

- `https://api.github.com/repos/<owner>/<repo>/releases/latest`

The firmware loads this PEM with `WiFiClientSecure::setCACert(...)` from the embedded file in `certs/github-ca.pem`.

## When to update it

Update this file when:

- TLS to `api.github.com` starts failing on-device
- GitHub changes the certificate chain used by `api.github.com`
- the current root CA is close to expiry

Do not update this file unless there is a concrete reason. Pinning a root CA is intentionally stable.

## How to inspect the current chain

From the repository root, run:

```sh
openssl s_client -showcerts -servername api.github.com -connect api.github.com:443 </dev/null
```

Look for the certificate chain. On 2026-12-31, `api.github.com` chained to:

- leaf: `*.github.com`
- intermediates: Let's Encrypt `YE2`, `Root YE` (cross-signed by ISRG Root X2), `ISRG Root X2` (cross-signed by ISRG Root X1)

Before, it chained to `Sectigo Public Server Authentication Root E46` (through `Sectigo Public Server Authentication CA DV E36`): the firmware then failed every update check with `X509 - Certificate verification failed` once GitHub switched.

The file therefore holds three roots, so that a change between them does not break the check again:

- `Sectigo Public Server Authentication Root E46` (until 2038-01-18)
- `ISRG Root X1` (until 2035-06-04, SHA-256 `96:BC:EC:06:26:49:76:F3:74:60:77:9A:CF:28:C5:A7:CF:E8:A3:C0:AA:E1:1A:8F:FC:EE:05:C0:BD:DF:08:C6`)
- `ISRG Root X2` (until 2040-09-17, SHA-256 `69:72:9B:8E:15:A8:6E:FC:17:7A:57:AF:B7:17:1D:FC:64:AD:D2:8C:2F:CA:8C:F1:50:7E:34:45:3C:CB:14:70`)

The ISRG roots were taken from the Ubuntu trust store (`/etc/ssl/certs/ISRG_Root_X1.pem`, `ISRG_Root_X2.pem`) and their fingerprints checked.

Prefer pinning the root CA, not the leaf certificate.

## How to update `github-ca.pem`

1. Fetch the current chain:

```sh
openssl s_client -showcerts -servername api.github.com -connect api.github.com:443 </dev/null
```

2. Add the new root CA (self-signed, from a trust store) to `certs/github-ca.pem`; keep the other roots while GitHub may still use them.

3. Make sure the file contains only complete PEM certificates, one after the other:

- starts with `-----BEGIN CERTIFICATE-----`
- ends with `-----END CERTIFICATE-----`
- no truncated lines
- no extra text before or after the certificate

## How to validate the PEM locally

Before building or flashing, verify the file parses cleanly:

```sh
openssl crl2pkcs7 -nocrl -certfile certs/github-ca.pem | openssl pkcs7 -print_certs -noout
openssl s_client -servername api.github.com -connect api.github.com:443 -CAfile certs/github-ca.pem </dev/null | grep "Verify return"
```

The first command lists every certificate of the file; the second must print `Verify return code: 0 (ok)`.
If it fails, the firmware will fail its update check.

## How to validate the target server still chains to this root

You can also confirm the chain from your machine:

```sh
openssl s_client -showcerts -servername api.github.com -connect api.github.com:443 </dev/null
```

The root shown in the chain should match the certificate stored in `certs/github-ca.pem`.

## Build-time check

After updating the PEM, rebuild at least the supported targets:

```sh
rtk pio run -e HeltecLoraV2ESP32 -s
rtk pio run -e LilyGoLoraESP32 -s
```

## Runtime validation on device

After flashing, confirm the update check works in serial logs. A healthy run should show TLS success and then version output similar to:

```text
Version check: current=DEV1 latest=v1.0.1 update=yes
```

If TLS fails, inspect:

- serial logs
- `/api/info`
- MQTT version/update topics

## Known pitfalls

- A malformed PEM file can still build successfully but fail at runtime.
- Pinning a leaf certificate is brittle; use the root CA.
- If GitHub changes to a different trust chain, this file must be refreshed.
