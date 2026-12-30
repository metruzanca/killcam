# share-proxy

Small Railway service that sits in front of a private S3-compatible bucket and streams shared Killcam objects through fresh presigned requests. It replaces the old Rust `outtakes-share-proxy` service.

Requests to `GET /{key}` and `HEAD /{key}` validate the key, sign a bucket request, forward `Range`, and stream the upstream response with `Content-Type`, `Content-Length`, `Content-Range`, `Accept-Ranges`, `ETag`, `Last-Modified`, inline `Content-Disposition`, and `Cache-Control`. Direct links play in browsers and embed as playable videos in Discord. `GET /healthz` returns `ok`.

The response is streamed from the upstream S3 body to the client socket, so large share copies do not need to fit in memory.

## Environment

- `BUCKET`: S3 bucket name.
- `ENDPOINT`: S3 endpoint, for example `https://t3.storageapi.dev`.
- `REGION`: S3 region, default `auto` (also reads `AWS_REGION`).
- `ACCESS_KEY_ID` / `SECRET_ACCESS_KEY`: bucket credentials. `READ_ONLY_ACCESS_KEY_ID` / `READ_ONLY_SECRET_ACCESS_KEY` and `AWS_ACCESS_KEY_ID` / `AWS_SECRET_ACCESS_KEY` are also accepted.
- `S3_PATH_STYLE`: `false` by default for virtual-hosted-style URLs. Set `true` for path-style buckets.
- `ALLOWED_PREFIX`: optional key prefix restriction.
- `PRESIGN_EXPIRY_SECS`: signed URL lifetime, default `3600`, clamped to `60..604800`.
- `PORT`: listen port, default `8080`. The service binds `0.0.0.0`.

## Building

Build from the repository root:

```sh
docker build -f packages/share-proxy/Dockerfile -t killcam-share-proxy .
```

The Dockerfile builds the Blood service with the pinned Blood toolchain and produces a small runtime image with CA certificates and a non-root user.

## Railway deployment

Keep the existing service's bucket, credentials, and custom domain so previously shared links keep working.

1. Point the Railway service at the `metruzanca/killcam` repository and set the Dockerfile path to `packages/share-proxy/Dockerfile`.
2. Keep the existing variables: `BUCKET`, `ENDPOINT`, `REGION`, `ACCESS_KEY_ID`, `SECRET_ACCESS_KEY`, `S3_PATH_STYLE`, `ALLOWED_PREFIX`, and `PRESIGN_EXPIRY_SECS`. Railway supplies `PORT`.
3. Keep the custom domain `outtakes.zanca.dev` mapped to port `8080` while existing links still use it.
4. Verify `/healthz`, then verify `HEAD` and `Range` responses on an existing share URL.
