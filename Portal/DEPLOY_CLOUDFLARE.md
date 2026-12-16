# OpenRBX 2007 Revival Portal — Vultr + Cloudflare Deployment

## Architecture

- **Web Portal (HTTP/HTTPS)**: Proxied through Cloudflare Tunnel (`openrbx-cloudflared.service`) -> `127.0.0.1:8080` (`openrbx-portal.service`, Flask + Werkzeug `ProxyFix`).
- **Game Server Engine (`WebService`)**: Runs on `127.0.0.1:64989` (`openrbx-server.service`), loading local `.rbxl`/`.rbxm` files via `file:///opt/openrbx/portal/places/...` (bypassing upstream `Http::trustCheck()`).
- **Multiplayer UDP Traffic**: Direct to Vultr IP `66.42.35.203` on UDP/TCP ports `53640–53660` (Cloudflare Tunnel proxies HTTP/HTTPS only; ENet game traffic goes direct).

## Vultr Systemd Services

| Service | Purpose |
| --- | --- |
| `openrbx-server.service` | `WebService` (0.3.676.0) on `127.0.0.1:64989` |
| `openrbx-portal.service` | Flask Portal on `127.0.0.1:8080` (`--game-host 66.42.35.203 --game-port-min 53640 --game-port-max 53660`) |
| `openrbx-cloudflared.service` | Cloudflare Tunnel exposing `http://127.0.0.1:8080` over HTTPS |

To check the current Quick Tunnel URL on Vultr:

```bash
journalctl -u openrbx-cloudflared.service -n 50 --no-pager | grep -oE 'https://[a-zA-Z0-9-]+\.trycloudflare\.com' | tail -n 1
```

## Attaching a Permanent Cloudflare Custom Domain (3 Steps)

Because the Portal uses `ProxyFix` without hardcoding `BASE_URL`, attaching your own Cloudflare domain requires **zero changes** to the Portal:

1. In the **Cloudflare Zero Trust Dashboard** -> **Networks** -> **Tunnels** -> **Create a tunnel** (Cloudflared), name it (e.g. `openrbx-portal`) and copy the tunnel token (`eyJ...`).
2. Under the tunnel's **Public Hostname** tab, add your domain (e.g. `openrbx.yourdomain.com`) pointing to Service `HTTP` -> `127.0.0.1:8080`.
3. On Vultr, replace `ExecStart` in `/etc/systemd/system/openrbx-cloudflared.service` with:
   ```ini
   ExecStart=/usr/bin/cloudflared tunnel --no-autoupdate run --token <YOUR_TUNNEL_TOKEN>
   ```
   Then run:
   ```bash
   systemctl daemon-reload && systemctl restart openrbx-cloudflared.service
   ```
   Visit `https://openrbx.yourdomain.com` — all `Join.ashx`, `Asset/`, `.reg`, and `AppSettings.xml` URLs will automatically reflect your custom domain.

## Client Setup (Windows)

1. Open the live portal URL in your browser and go to `/install`.
2. Download and double-click **`openrbx-player.reg`** to register the `openrbx-player:` URI handler under `HKCU` pointing to `OpenRBXPlayer.exe` (zero conflict with official Roblox, no admin UAC required) and enable `HKCU\Software\OpenRBX\SkipTrustCheck = 1`.
3. Download **`AppSettings.xml`** and place it next to `OpenRBXPlayer.exe` (e.g. `c:\OpenRBX\build\AppSettings.xml`).
4. Sign up, create or upload a `.rbxl` place at `/create`, and click **Play Online**!
