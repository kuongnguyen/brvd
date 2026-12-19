# Deploy BRVD Web Console on `mayhome` (`192.168.1.11:2205`)

Cổng service đã chốt: **`2205`** (`> 1024`, nên không cần `CAP_NET_BIND_SERVICE`).

## 1. Cài đặt service trên `mayhome`
```bash
sudo useradd -r -m -d /opt/brvd-console -s /usr/sbin/nologin brvd || true
sudo mkdir -p /opt/brvd-console /var/lib/brvd-console
sudo chown -R brvd:brvd /opt/brvd-console /var/lib/brvd-console

# Copy thư mục server/ từ repo vào /opt/brvd-console/server/
sudo -u brvd python3 -m venv /opt/brvd-console/.venv
sudo -u brvd /opt/brvd-console/.venv/bin/pip install -r /opt/brvd-console/server/requirements.txt

# Tạo env & unit systemd
sudo cp /opt/brvd-console/server/deploy/env.example /etc/brvd-console.env
sudo chmod 600 /etc/brvd-console.env
# (Sửa BRVD_ADMIN_PASSWORD và BRVD_DEVICE_TOKEN nếu muốn đặt cố định)

sudo cp /opt/brvd-console/server/deploy/brvd-console.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now brvd-console.service
sudo systemctl status brvd-console.service
```

Kiểm tra LAN: `curl http://192.168.1.11:2205/api/v1/healthz`

## 2. Mở tên miền `brvd.cuong.win` qua Cloudflare Tunnel
Thêm 1 ingress rule vào config `cloudflared` hiện có trên `mayhome` (giống `mayhome.cuong.win`, `omincash.cuong.win`, ...):
```yaml
ingress:
  - hostname: brvd.cuong.win
    service: http://127.0.0.1:2205
```
Rồi thêm DNS CNAME `brvd.cuong.win` → tunnel tương ứng (hoặc `cloudflared tunnel route dns <TEN_TUNNEL> brvd.cuong.win`) và `sudo systemctl restart cloudflared`.

## 3. Cấu hình Token lên ESP32-P4 (NVS)
Mở Web Console (`http://192.168.1.11:2205` hoặc `https://brvd.cuong.win`) → tab **Đồng bộ & Hộp đen** → bấm **Hiện** `X-BRVD-Token` (hoặc đọc `/var/lib/brvd-console/.device_token`).
Nạp token vào namespace NVS `brvd_sync` (key `token`), hoặc cấu hình qua `CONFIG_BRVD_SYNC_DEFAULT_TOKEN` khi build firmware riêng tư (tuyệt đối không commit token vào Git).
