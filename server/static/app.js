(() => {
  'use strict';

  const $ = (s) => document.querySelector(s);
  const $$ = (s) => Array.from(document.querySelectorAll(s));

  let data = null;
  let activeFilter = 'all';
  let selectedTripId = null;
  let tokenRevealed = false;
  let currentLogText = '';

  const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const fmt = (n, d = 0) => Number(n).toLocaleString('en-US', { minimumFractionDigits: d, maximumFractionDigits: d });
  const fmtDur = (sec) => {
    const h = Math.floor(sec / 3600), m = Math.round((sec % 3600) / 60);
    return h > 0 ? `${h}h ${String(m).padStart(2, '0')}m` : `${m} phút`;
  };
  const fmtLocalTime = (iso) => {
    if (!iso) return '--';
    const d = new Date(iso);
    if (Number.isNaN(d.getTime())) return String(iso).slice(0, 16).replace('T', ' ');
    const p = (n) => String(n).padStart(2, '0');
    return `${p(d.getDate())}/${p(d.getMonth() + 1)} ${p(d.getHours())}:${p(d.getMinutes())}`;
  };
  const fmtBytes = (b) => b >= 1048576 ? `${(b / 1048576).toFixed(2)} MB` : `${Math.max(1, Math.round(b / 1024))} KB`;
  const toneVar = (t) => t === 'danger' ? 'var(--gfx-danger)' : t === 'warn' ? 'var(--gfx-warn)' : t === 'accent' ? 'var(--gfx-accent)' : 'var(--gfx-muted)';

  let toastTimer;
  function toast(msg, isErr = false) {
    const el = $('#toast');
    el.style.borderColor = isErr ? 'var(--gfx-danger)' : 'var(--gfx-accent)';
    el.innerHTML = msg;
    el.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { el.hidden = true; }, 4000);
  }

  function withTransition(fn) {
    if (document.startViewTransition && !window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
      document.startViewTransition(fn);
    } else fn();
  }

  async function api(url, opts = {}) {
    const res = await fetch(url, opts);
    if (res.status === 401 && !url.includes('/api/auth/')) {
      showLogin();
      throw new Error('Unauthorized');
    }
    const payload = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(payload.detail || `HTTP ${res.status}`);
    return payload;
  }

  // ---- Theme Switcher ----
  const metaTheme = $('meta[name="color-scheme"]');
  function setTheme(mode) {
    metaTheme.setAttribute('content', mode === 'auto' ? 'light dark' : mode);
    localStorage.setItem('brvd_theme', mode);
    $$('[data-theme-opt]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.themeOpt === mode)));
  }
  $$('[data-theme-opt]').forEach((b) => b.addEventListener('click', () => setTheme(b.dataset.themeOpt)));
  setTheme(localStorage.getItem('brvd_theme') || 'dark');

  // ---- Accessible Tabs ----
  const tabs = $$('[role="tab"]');
  const panels = $$('[role="tabpanel"]');
  function activateTab(tab, focus = false) {
    withTransition(() => {
      tabs.forEach((t) => {
        const on = t === tab;
        t.setAttribute('aria-selected', String(on));
        t.setAttribute('tabindex', on ? '0' : '-1');
        const p = document.getElementById(t.getAttribute('aria-controls'));
        if (p) { if (on) p.removeAttribute('hidden'); else p.setAttribute('hidden', 'until-found'); }
      });
      tab.scrollIntoView({ block: 'nearest', inline: 'nearest' });
      if (focus) tab.focus();
    });
  }
  tabs.forEach((tab, i) => {
    tab.addEventListener('click', () => activateTab(tab));
    tab.addEventListener('keydown', (e) => {
      let n = null;
      if (e.key === 'ArrowRight') n = (i + 1) % tabs.length;
      else if (e.key === 'ArrowLeft') n = (i - 1 + tabs.length) % tabs.length;
      else if (e.key === 'Home') n = 0;
      else if (e.key === 'End') n = tabs.length - 1;
      if (n !== null) { e.preventDefault(); activateTab(tabs[n], true); }
    });
  });
  panels.forEach((p) => p.addEventListener('beforematch', () => {
    const t = document.querySelector(`[aria-controls="${p.id}"]`);
    if (t) activateTab(t);
  }));

  // ---- Dialogs + fallback ----
  $$('dialog.gfx-dialog').forEach((dlg) => {
    if (!('closedBy' in HTMLDialogElement.prototype)) {
      dlg.addEventListener('click', (e) => {
        const r = dlg.getBoundingClientRect();
        if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) dlg.close();
      });
    }
  });
  $$('[data-close]').forEach((b) => b.addEventListener('click', () => document.getElementById(b.dataset.close)?.close()));

  // ---- Trip Metrics ----
  function tripMetrics(t) {
    const k = data.settings.fuel_factor_k || 1.0;
    const price = data.settings.fuel_price_vnd || 21000;
    const km = t.distance_m / 1000;
    const hasFuel = (t.flags & 1) !== 0;
    const fuelL = hasFuel ? (t.fuel_ml / 1000) * k : 0;
    const l100 = hasFuel && t.fuel_distance_m >= 500 ? (fuelL / (t.fuel_distance_m / 1000)) * 100 : null;
    const idleS = Math.max(0, t.engine_s - t.moving_s);
    const idlePct = t.engine_s > 0 ? Math.round((idleS / t.engine_s) * 100) : 0;
    const avgKmh = t.moving_s >= 10 ? km / (t.moving_s / 3600) : null;
    const vmaxKmh = t.max_speed_dkmh / 10;
    const cost = Math.round(fuelL * price);
    let type = 'mixed';
    if (vmaxKmh >= 85 && (avgKmh || 0) >= 42) type = 'highway';
    else if (idlePct >= 30 || (avgKmh !== null && avgKmh < 26)) type = 'city';
    const eco = l100 !== null && l100 <= 6.5 && t.max_rpm <= 3200;
    return { km, hasFuel, fuelL, l100, idleS, idlePct, avgKmh, vmaxKmh, cost, type, eco };
  }

  // ---- Render Functions ----
  function renderOverview() {
    const s = data.settings;
    const hv = data.health_verdict;
    const trips = data.trips;

    $('#hdr-sync-text').textContent = s.last_device_sync_at ? `Sync: ${fmtLocalTime(s.last_device_sync_at)}` : 'Chưa đồng bộ';
    $('#hdr-fw-pill').textContent = s.last_device_version ? `${s.last_device_version}${s.last_device_slot ? ' · ' + s.last_device_slot : ''}` : 'FW --';

    // Dial
    const arcLen = 376.99;
    const score = hv.has_data && hv.score !== null ? hv.score : null;
    $('#overview-dial-arc').setAttribute('stroke-dashoffset', score !== null ? (arcLen * (1 - score / 100)).toFixed(2) : String(arcLen));
    $('#overview-dial-arc').setAttribute('stroke', toneVar(hv.tone));
    $('#overview-dial-num').textContent = score !== null ? String(score) : '--';
    $('#ov-health-title').textContent = hv.title;
    $('#ov-health-desc').textContent = hv.summary;
    const badge = $('#ov-health-badge');
    badge.textContent = hv.badge;
    badge.className = `gfx-pill ${hv.tone === 'danger' ? 'gfx-pill-danger' : hv.tone === 'warn' ? 'gfx-pill-warn' : hv.tone === 'accent' ? 'gfx-pill-accent' : ''}`;
    $('#ov-mil').textContent = hv.mil;
    $('#ov-ltft').textContent = hv.ltft_pct !== null ? `${hv.ltft_pct > 0 ? '+' : ''}${hv.ltft_pct.toFixed(1)}%` : '--';
    $('#ov-stft').textContent = hv.stft_pct !== null ? `${hv.stft_pct > 0 ? '+' : ''}${hv.stft_pct.toFixed(1)}%` : '--';
    $('#ov-ready').textContent = hv.readiness_total ? `${hv.readiness_done}/${hv.readiness_total}` : '--';

    // Totals
    const tot = trips.reduce((a, t) => {
      const m = tripMetrics(t);
      a.km += m.km; a.eng += t.engine_s; a.idle += m.idleS; a.fuel += m.fuelL; a.cost += m.cost;
      if (m.hasFuel) a.fuelKm += t.fuel_distance_m / 1000;
      return a;
    }, { km: 0, eng: 0, idle: 0, fuel: 0, cost: 0, fuelKm: 0 });

    const totalOdo = Math.round((s.base_odo_km || 0) + tot.km);
    $('#ov-odo').textContent = trips.length || s.base_odo_km > 0 ? fmt(totalOdo) : '--';
    $('#ov-base-odo').textContent = `${fmt(s.base_odo_km || 0)} km`;
    $('#ov-brvd-km').textContent = `+${fmt(tot.km, 1)} km`;
    $('#input-base-odo').value = String(Math.round(s.base_odo_km || 0));

    $('#kpi-dist').textContent = trips.length ? fmt(tot.km, 1) : '--';
    $('#kpi-trips').textContent = `${trips.length} chuyến · ${fmtDur(tot.eng)}`;
    const avgL100 = tot.fuelKm >= 0.5 ? (tot.fuel / tot.fuelKm) * 100 : null;
    const mafCovPct = tot.km > 0 ? Math.min(100, Math.round((tot.fuelKm / tot.km) * 100)) : 100;
    $('#kpi-l100').textContent = avgL100 !== null ? fmt(avgL100, 1) : '--';
    $('#kpi-cpk').textContent = avgL100 !== null && tot.km > 0
      ? `≈ ${fmt((avgL100 / 100) * s.fuel_price_vnd)} đ/km · k=${s.fuel_factor_k.toFixed(2)}${mafCovPct < 80 ? ` (mẫu ${mafCovPct}% km)` : ''}`
      : `k = ${s.fuel_factor_k.toFixed(2)}`;
    $('#kpi-cost').textContent = tot.fuel > 0 ? fmt(tot.cost) : '--';
    $('#kpi-liters').textContent = tot.fuel > 0 ? `${fmt(tot.fuel, 2)} L · ${fmt(s.fuel_price_vnd)} đ/L` : '--';
    $('#kpi-idle').textContent = trips.length ? fmtDur(tot.idle) : '--';
    const idlePct = tot.eng > 0 ? Math.round((tot.idle / tot.eng) * 100) : 0;
    $('#kpi-idle-sub').textContent = trips.length ? `${idlePct}% thời gian nổ máy` : '--';

    // Maintenance
    const maint = [
      { name: 'Thay dầu máy (5,000 km)', step: 5000 },
      { name: 'Đảo lốp & phanh (10,000 km)', step: 10000 },
      { name: 'Lọc gió động cơ (15,000 km)', step: 15000 },
      { name: 'Dầu hộp số CVT (40,000 km)', step: 40000 }
    ];
    $('#ov-maint').innerHTML = totalOdo > 0 ? maint.map((m) => {
      const nextDue = (Math.floor(totalOdo / m.step) + 1) * m.step;
      const rem = nextDue - totalOdo;
      const pct = Math.min(100, Math.max(4, Math.round(((m.step - rem) / m.step) * 100)));
      const c = rem <= 500 ? 'var(--gfx-warn)' : 'var(--gfx-accent)';
      return `<div class="stack-sm"><div class="flex-between text-xs"><strong>${esc(m.name)}</strong><strong class="gfx-num" style="color:${c};">Còn ${fmt(rem)} km</strong></div><div class="gfx-track"><div class="gfx-track-fill" style="width:${pct}%;background:${c};"></div></div></div>`;
    }).join('') : '<p class="text-xs gfx-muted">Nhập ODO gốc để kích hoạt nhắc bảo dưỡng tự động.</p>';

    // Chart
    const recent = trips.slice(0, 10).reverse();
    if (!recent.length) {
      $('#ov-chart').innerHTML = '<p class="text-xs gfx-muted">Chưa có chuyến đi nào được đồng bộ từ BRVD.</p>';
      return;
    }
    const maxKm = Math.max(...recent.map((t) => t.distance_m / 1000), 10);
    const w = 620, h = 210, padL = 42, padT = 26, padB = 34, ch = h - padT - padB;
    const slot = (w - padL - 12) / recent.length;
    const bw = Math.min(36, slot * 0.6);
    const bars = recent.map((t, i) => {
      const m = tripMetrics(t);
      const bh = Math.max(5, (m.km / maxKm) * ch);
      const x = padL + i * slot + (slot - bw) / 2;
      const y = padT + ch - bh;
      const fill = m.l100 !== null && m.l100 <= 6.5 ? 'var(--gfx-accent)' : m.l100 !== null && m.l100 > 8.0 ? 'var(--gfx-warn)' : 'var(--gfx-line)';
      return `<g data-chart-trip="${t.id}" style="cursor:pointer;"><rect x="${x}" y="${y}" width="${bw}" height="${bh}" rx="4" fill="${fill}"/><text x="${x + bw / 2}" y="${y - 6}" text-anchor="middle" fill="var(--gfx-text)" font-size="12" font-weight="700">${fmt(m.km, 0)}</text><text x="${x + bw / 2}" y="${h - 10}" text-anchor="middle" fill="var(--gfx-muted)" font-size="12">#${t.id}</text></g>`;
    }).join('');
    $('#ov-chart').innerHTML = `<svg viewBox="0 0 ${w} ${h}" style="width:100%;min-width:460px;height:auto;" role="img" aria-label="Biểu đồ 10 chuyến đi gần nhất"><line x1="${padL}" y1="${padT + ch}" x2="${w - 12}" y2="${padT + ch}" stroke="var(--gfx-line)"/><text x="${padL - 8}" y="${padT + 4}" text-anchor="end" fill="var(--gfx-muted)" font-size="12">${Math.round(maxKm)}</text><text x="${padL - 8}" y="${padT + ch + 4}" text-anchor="end" fill="var(--gfx-muted)" font-size="12">0</text>${bars}</svg>`;
    $$('[data-chart-trip]').forEach((g) => g.addEventListener('click', () => {
      selectedTripId = Number(g.dataset.chartTrip);
      renderJourneys();
      activateTab($('#tab-btn-journeys'));
    }));
  }

  function renderJourneys() {
    $$('[data-filter]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.filter === activeFilter)));
    const list = data.trips.filter((t) => {
      const m = tripMetrics(t);
      if (activeFilter === 'city') return m.type === 'city';
      if (activeFilter === 'highway') return m.type === 'highway';
      if (activeFilter === 'eco') return m.eco;
      return true;
    });
    if (!list.some((t) => t.id === selectedTripId)) selectedTripId = list[0]?.id ?? null;

    $('#trip-list').innerHTML = list.length ? list.map((t) => {
      const m = tripMetrics(t);
      const label = t.name || `Chuyến #${t.id}`;
      return `<button type="button" class="trip-row" data-trip="${t.id}" aria-pressed="${t.id === selectedTripId}">
        <div class="flex-between">
          <div>
            <div class="flex-row"><span class="font-mono text-xs font-bold gfx-accent">#${t.id}</span><strong>${esc(label)}</strong></div>
            <p class="text-xs gfx-muted gfx-num">${esc(fmtLocalTime(t.recorded_at))} · Đỉnh ${fmt(m.vmaxKmh, 0)} km/h</p>
          </div>
          <div class="text-right gfx-num"><strong>${fmt(m.km, 1)} km</strong><br/><span class="text-xs gfx-muted">${m.l100 !== null ? fmt(m.l100, 1) + ' L/100' : '--'}</span></div>
        </div>
      </button>`;
    }).join('') : '<div class="gfx-card text-xs gfx-muted">Chưa có chuyến đi nào khớp bộ lọc.</div>';

    $$('[data-trip]').forEach((btn) => btn.addEventListener('click', () => {
      selectedTripId = Number(btn.dataset.trip);
      renderJourneys();
      if (window.innerWidth < 1024) openTripDialog(selectedTripId);
    }));

    const t = data.trips.find((x) => x.id === selectedTripId);
    if (!t) { $('#trip-detail').innerHTML = '<p class="text-xs gfx-muted">Chọn một chuyến để xem chi tiết.</p>'; return; }
    const m = tripMetrics(t);
    $('#trip-detail').innerHTML = `
      <div class="flex-between divider-bottom">
        <div><p class="gfx-micro-label">Chuyến #${t.id}</p><h3 class="text-base font-extra">${esc(t.name || `Chuyến #${t.id}`)}</h3></div>
        <button type="button" id="btn-edit-trip" class="gfx-btn">Sửa</button>
      </div>
      <div class="grid-2 text-xs gfx-num">
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Quãng đường</span><strong>${fmt(m.km, 1)} km</strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Tiêu hao</span><strong class="gfx-accent">${m.l100 !== null ? fmt(m.l100, 1) + ' L/100' : '--'}</strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Thời gian</span><strong>${fmtDur(t.engine_s)}</strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Đứng chờ</span><strong class="gfx-warn">${m.idlePct}%</strong></div>
      </div>
      <p class="text-xs gfx-muted">RPM đỉnh: <strong class="gfx-num">${fmt(t.max_rpm)}</strong> · Coolant: <strong class="gfx-num">${(t.flags & 4) ? t.peak_coolant_c + '°C' : '--'}</strong></p>
      <p class="text-xs">${esc(t.note || 'Chưa có ghi chú.')}</p>`;
    $('#btn-edit-trip')?.addEventListener('click', () => openTripDialog(t.id));
  }

  function openTripDialog(id) {
    const t = data.trips.find((x) => x.id === id);
    if (!t) return;
    const m = tripMetrics(t);
    $('#trip-dlg-meta').textContent = `Chuyến #${t.id} · ${fmtLocalTime(t.recorded_at)}`;
    $('#trip-dlg-title').textContent = t.name || `Chuyến #${t.id}`;
    $('#trip-name').value = t.name || '';
    $('#trip-note').value = t.note || '';
    $('#trip-dlg-stats').innerHTML = `
      <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Km</span><strong>${fmt(m.km, 1)}</strong></div>
      <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">L/100</span><strong>${m.l100 !== null ? fmt(m.l100, 1) : '--'}</strong></div>
      <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Đứng chờ</span><strong>${m.idlePct}%</strong></div>
      <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Coolant</span><strong>${(t.flags & 4) ? t.peak_coolant_c + '°C' : '--'}</strong></div>`;
    $('#dialog-trip').showModal();
  }

  function renderFuel() {
    $('#fuel-k-cur').textContent = data.settings.fuel_factor_k.toFixed(2);
    $('#fuel-price-cur').textContent = `${fmt(data.settings.fuel_price_vnd)} đ/L`;
    $('#fu-date').value = $('#fu-date').value || new Date().toISOString().slice(0, 10);
    $('#fuel-tbody').innerHTML = data.fillups.length ? data.fillups.map((f) => {
      const k = f.actual_l / f.maf_l;
      const l100 = (f.actual_l / f.distance_km) * 100;
      const bill = Math.round(f.actual_l * f.price_vnd);
      return `<tr><th scope="row">${esc(f.date)}</th><td data-label="ODO" class="text-right">${fmt(f.odo_km)}</td><td data-label="Quãng đường" class="text-right">${fmt(f.distance_km, 1)} km</td><td data-label="Thực / MAF" class="text-right">${fmt(f.actual_l, 2)} / ${fmt(f.maf_l, 2)} L</td><td data-label="Hệ số k" class="text-right gfx-accent font-bold">${k.toFixed(2)}</td><td data-label="Tiêu hao" class="text-right">${fmt(l100, 1)} L/100</td><td data-label="Thành tiền" class="text-right font-bold">${fmt(bill)} đ</td></tr>`;
    }).join('') : '<tr><td colspan="7" class="gfx-muted">Chưa có lần đổ xăng nào được lưu.</td></tr>';
  }

  function renderHealth() {
    const hv = data.health_verdict;
    const c = toneVar(hv.tone);
    $('#health-verdict').style.borderColor = c;
    $('#health-verdict').innerHTML = `
      <div class="flex-between">
        <div>
          <div class="flex-row"><h2 class="text-lg font-extra">${esc(hv.title)}</h2><span class="gfx-pill">${esc(hv.badge)}</span></div>
          <p class="text-sm gfx-muted" style="margin-top:6px;">${esc(hv.summary)}</p>
        </div>
        <div class="text-right gfx-num"><span class="gfx-micro-label" style="display:block;">Điểm</span><strong style="font-size:28px;color:${c};">${hv.score !== null ? hv.score : '--'}</strong></div>
      </div>
      <ul class="stack-sm divider-top text-xs">${(hv.advice || []).map((a) => `<li>› ${esc(a)}</li>`).join('')}</ul>`;
    $('#hl-ready-explain').textContent = hv.readiness_explain;
    $('#hl-dist-clear').textContent = hv.dist_clear_km;
    $('#hl-warmups').textContent = hv.warmups;
    $('#hl-mil').textContent = hv.mil;
    $('#hl-fuelsys').textContent = hv.fuel_system;

    $('#health-tbody').innerHTML = data.health_history.length ? data.health_history.map((h) => `
      <tr>
        <th scope="row">${esc(fmtLocalTime(h.recorded_at))}</th>
        <td data-label="MIL">${esc(h.mil)}</td>
        <td data-label="DTC" class="font-mono">${esc(h.dtc_codes)}</td>
        <td data-label="Readiness" class="font-mono">${esc(h.readiness)}</td>
        <td data-label="LTFT" class="text-right">${esc(h.ltft_pct)}</td>
        <td data-label="STFT" class="text-right">${esc(h.stft_pct)}</td>
      </tr>`).join('') : '<tr><td colspan="6" class="gfx-muted">Chưa có bản chụp H1.</td></tr>';
  }

  function renderSync() {
    const s = data.settings;
    $('#sync-db-size').textContent = `brvd.db · ${fmtBytes(data.db_size_bytes)}`;
    $('#sync-counts').textContent = `${data.counts.trips} trips · ${data.counts.health} H1 · ${data.counts.logs} logs`;
    $('#sync-cursor').textContent = `last_synced_trip_id = #${data.last_synced_trip_id}`;
    $('#sync-last-at').textContent = s.last_device_sync_at ? `${fmtLocalTime(s.last_device_sync_at)} (${s.last_device_ip || 'LAN'} · ${s.last_sync_source || 'wifi'})` : 'Chờ kết nối đầu tiên từ ESP32-P4';
    if (!tokenRevealed) $('#sync-token').textContent = s.masked_token;
    $$('input[name="logpolicy"]').forEach((r) => { r.checked = r.value === s.log_policy; });

    const sel = $('#log-select');
    const prev = sel.value;
    sel.innerHTML = data.logs.length ? data.logs.map((l) => `<option value="${esc(l.filename)}">${esc(l.filename)} (${fmtBytes(l.size_bytes)})${l.has_error ? ' [ERR]' : ''}</option>`).join('') : '<option value="">(Trống)</option>';
    if (prev && data.logs.some((l) => l.filename === prev)) sel.value = prev;
    if (sel.value) loadLog(sel.value);
  }

  async function loadLog(filename) {
    if (!filename) return;
    try {
      const res = await api(`/api/logs/${encodeURIComponent(filename)}`);
      currentLogText = res.content || '';
      renderLogFilter();
    } catch (e) {
      $('#log-viewer').textContent = e.message;
    }
  }

  function renderLogFilter() {
    const q = ($('#log-search').value || '').trim().toLowerCase();
    const lines = currentLogText.split('\n').filter((l) => !q || l.toLowerCase().includes(q));
    $('#log-viewer').innerHTML = lines.length ? lines.map((l) => {
      let c = '#c7d9e3';
      if (l.includes('PASS') || l.includes('SYNC OK')) c = '#19cbe7';
      else if (l.includes('VIN_REDACTED')) c = '#f0b429';
      else if (l.includes('ERR') || l.includes('FAIL')) c = '#ff6b6b';
      return `<div style="color:${c};">${esc(l)}</div>`;
    }).join('') : '<div style="color:#9cb3c0;">(Không có dòng khớp từ khóa)</div>';
  }

  function renderOta() {
    const s = data.settings;
    const slot = s.last_device_slot || 'ota_0';
    $('#ota-running-pill').textContent = s.last_device_version ? `Thiết bị: ${s.last_device_version} (${slot})` : 'Thiết bị: chưa báo cáo';
    const s0 = $('#slot-ota0'), s1 = $('#slot-ota1');
    const active = (el, txt) => { el.style.background = 'var(--gfx-accent)'; el.style.color = 'var(--gfx-accent-ink)'; el.textContent = txt; };
    const idle = (el, txt) => { el.style.background = 'var(--gfx-elevated)'; el.style.color = 'var(--gfx-muted)'; el.textContent = txt; };
    if (slot === 'ota_1') { active(s1, `ota_1 · ${s.last_device_version || 'RUN'}`); idle(s0, 'ota_0 (3M)'); }
    else { active(s0, `ota_0 · ${s.last_device_version || 'RUN'}`); idle(s1, 'ota_1 (3M)'); }

    $$('input[name="otamode"]').forEach((r) => { r.checked = r.value === s.ota_mode; });
    const ev = data.ota_events[0];
    $('#ota-last-event').textContent = ev ? `${fmtLocalTime(ev.created_at)} · ${ev.version} · ${ev.event} ${ev.detail}` : 'Chưa có sự kiện OTA.';

    $('#ota-tbody').innerHTML = data.ota_releases.length ? data.ota_releases.map((r) => {
      const badge = r.status === 'running' ? '<span class="gfx-pill gfx-pill-accent">Đang chạy</span>'
        : r.status === 'pending' ? '<span class="gfx-pill gfx-pill-warn">Chờ xe nhận</span>'
        : '<span class="gfx-pill">Bản cũ</span>';
      const actions = r.status === 'running' ? '<span class="text-xs gfx-muted">Active</span>'
        : `<div class="flex-row" style="justify-content:flex-end;">${r.status !== 'pending' ? `<button type="button" class="gfx-btn" data-activate="${esc(r.version)}">Đẩy lại</button>` : ''}<button type="button" class="gfx-btn gfx-btn-danger" data-del-ota="${esc(r.version)}">Xóa</button></div>`;
      return `<tr><th scope="row"><div><strong class="font-mono">${esc(r.version)}</strong><br/><span class="text-xs gfx-muted">${esc(r.note)}</span></div></th><td data-label="IDF" class="font-mono text-xs">${esc(r.idf_ver)}</td><td data-label="Kích thước" class="text-right">${fmtBytes(r.size_bytes)}</td><td data-label="SHA-256" class="font-mono text-xs">${esc(r.sha256.slice(0, 12))}...</td><td data-label="Trạng thái">${badge}</td><td data-label="Hành động" class="text-right">${actions}</td></tr>`;
    }).join('') : '<tr><td colspan="6" class="gfx-muted">Chưa upload bản firmware nào.</td></tr>';

    $$('[data-activate]').forEach((b) => b.addEventListener('click', async () => {
      await api(`/api/ota/activate/${encodeURIComponent(b.dataset.activate)}`, { method: 'POST' });
      toast(`Đã kích hoạt đẩy <strong>${esc(b.dataset.activate)}</strong>.`);
      refresh();
    }));
    $$('[data-del-ota]').forEach((b) => b.addEventListener('click', async () => {
      await api(`/api/ota/${encodeURIComponent(b.dataset.delOta)}`, { method: 'DELETE' });
      toast(`Đã xóa bản <strong>${esc(b.dataset.delOta)}</strong>.`);
      refresh();
    }));
  }

  async function refresh() {
    try {
      data = await api('/api/dashboard');
      renderOverview();
      renderJourneys();
      renderFuel();
      renderHealth();
      renderSync();
      renderOta();
    } catch (e) {
      if (e.message !== 'Unauthorized') toast(`Lỗi tải dữ liệu: ${esc(e.message)}`, true);
    }
  }

  function showLogin() { $('#app-view').hidden = true; $('#login-view').hidden = false; }
  function showApp() { $('#login-view').hidden = true; $('#app-view').hidden = false; refresh(); }

  // ---- Events ----
  $('#login-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    $('#login-error').hidden = true;
    try {
      await api('/api/auth/login', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ password: $('#login-password').value }) });
      $('#login-password').value = '';
      showApp();
    } catch (err) {
      $('#login-error').textContent = err.message;
      $('#login-error').hidden = false;
    }
  });
  $('#btn-logout').addEventListener('click', async () => { await fetch('/api/auth/logout', { method: 'POST' }); showLogin(); });
  $('#btn-refresh').addEventListener('click', refresh);

  $('#btn-toggle-odo').addEventListener('click', () => { $('#base-odo-form').hidden = !$('#base-odo-form').hidden; });
  $('#base-odo-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const val = parseFloat($('#input-base-odo').value);
    if (Number.isNaN(val) || val < 0) return;
    await api('/api/settings', { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ base_odo_km: val }) });
    $('#base-odo-form').hidden = true;
    toast('Đã lưu ODO gốc.');
    refresh();
  });

  $$('[data-filter]').forEach((b) => b.addEventListener('click', () => { activeFilter = b.dataset.filter; renderJourneys(); }));
  $('#trip-edit-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    await api(`/api/trips/${selectedTripId}`, { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ name: $('#trip-name').value, note: $('#trip-note').value }) });
    $('#dialog-trip').close();
    toast(`Đã lưu chuyến #${selectedTripId}.`);
    refresh();
  });

  $('#fillup-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const res = await api('/api/fuel/fillups', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          date: $('#fu-date').value, odo_km: +$('#fu-odo').value, distance_km: +$('#fu-km').value,
          actual_l: +$('#fu-actual').value, maf_l: +$('#fu-maf').value, price_vnd: +$('#fu-price').value,
          apply_factor: $('#fu-apply').checked
        })
      });
      toast(`Đã lưu đối soát xăng (k = ${res.fuel_factor_k.toFixed(2)}).`);
      refresh();
    } catch (err) { toast(esc(err.message), true); }
  });

  $('#btn-reveal-token').addEventListener('click', async () => {
    if (!tokenRevealed) {
      const res = await api('/api/token');
      $('#sync-token').textContent = res.token;
      $('#btn-reveal-token').textContent = 'Ẩn';
      tokenRevealed = true;
    } else {
      $('#sync-token').textContent = data.settings.masked_token;
      $('#btn-reveal-token').textContent = 'Hiện';
      tokenRevealed = false;
    }
  });

  $$('input[name="logpolicy"]').forEach((r) => r.addEventListener('change', async () => {
    await api('/api/settings', { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ log_policy: r.value }) });
    toast(`Đã đổi chính sách log: <strong>${esc(r.value)}</strong>`);
  }));
  $('#log-select').addEventListener('change', (e) => loadLog(e.target.value));
  $('#log-search').addEventListener('input', renderLogFilter);

  $$('input[name="otamode"]').forEach((r) => r.addEventListener('change', async () => {
    await api('/api/settings', { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ ota_mode: r.value }) });
    toast(`Đã đổi chế độ OTA: <strong>${esc(r.value)}</strong>`);
  }));

  $('#btn-open-ota').addEventListener('click', () => { $('#ota-upload-err').hidden = true; $('#ota-upload-prog').hidden = true; $('#dialog-ota').showModal(); });
  $('#ota-upload-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const file = $('#ota-file').files[0];
    if (!file) return;
    $('#ota-upload-err').hidden = true;
    $('#ota-upload-prog').hidden = false;
    $('#ota-upload-prog').value = 35;
    $('#btn-submit-ota').disabled = true;
    try {
      const fd = new FormData();
      fd.append('file', file);
      fd.append('version_override', $('#ota-ver-override').value);
      fd.append('note', $('#ota-note').value);
      const res = await api('/api/ota/upload', { method: 'POST', body: fd });
      $('#ota-upload-prog').value = 100;
      $('#dialog-ota').close();
      toast(`Đã phát hành OTA <strong>${esc(res.version)}</strong> (${fmtBytes(res.size_bytes)}).`);
      refresh();
    } catch (err) {
      $('#ota-upload-err').textContent = err.message;
      $('#ota-upload-err').hidden = false;
    } finally {
      $('#btn-submit-ota').disabled = false;
    }
  });

  // ---- Boot ----
  (async () => {
    try {
      const me = await fetch('/api/auth/me').then((r) => r.json());
      if (me.authenticated) showApp(); else showLogin();
    } catch { showLogin(); }
  })();
})();
