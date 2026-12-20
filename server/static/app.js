(() => {
  'use strict';

  const $ = (s) => document.querySelector(s);
  const $$ = (s) => Array.from(document.querySelectorAll(s));

  let data = null;
  let activeFilter = 'all';
  let activeCostTab = 'all';
  let costFilter = { range: 'all', from: '', to: '', q: '' };
  let tollPreviewRows = [];
  let selectedTripId = null;
  let selectedTripDate = '';
  let selectedTripMonth = '';
  let tripCalMode = 'day'; // 'day' | 'month'
  let tripCalYear = new Date().getFullYear();
  let tripCalMonth = new Date().getMonth();
  let tripCalInitialized = false;
  let activeAttExpenseId = null;
  let tokenRevealed = false;
  let gpsTokenRevealed = false;
  const leafletMaps = {};
  let currentLogText = '';
  const MAX_ATT_FILES = 5;
  const MAX_ATT_BYTES = 10 * 1024 * 1024;
  const DUE_WARN_DAYS = 30;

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

  // ---- Theme Switcher (+ mobile status bar theme-color sync) ----
  const metaTheme = $('meta[name="color-scheme"]');
  const metaThemeColor = $('meta[name="theme-color"]');
  const darkQuery = window.matchMedia('(prefers-color-scheme: dark)');
  function syncThemeColor(mode) {
    const isDark = mode === 'dark' || (mode === 'auto' && darkQuery.matches);
    if (metaThemeColor) metaThemeColor.setAttribute('content', isDark ? '#060f17' : '#e7eef2');
    $$('.trip-map-box').forEach((el) => el.classList.toggle('is-dark', isDark));
  }
  function setTheme(mode) {
    metaTheme.setAttribute('content', mode === 'auto' ? 'light dark' : mode);
    syncThemeColor(mode);
    localStorage.setItem('brvd_theme', mode);
    $$('[data-theme-opt]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.themeOpt === mode)));
  }
  darkQuery.addEventListener('change', () => {
    if ((localStorage.getItem('brvd_theme') || 'dark') === 'auto') syncThemeColor('auto');
  });
  $$('[data-theme-opt]').forEach((b) => b.addEventListener('click', () => setTheme(b.dataset.themeOpt)));
  setTheme(localStorage.getItem('brvd_theme') || 'dark');

  // ---- Unified Navigation (Desktop Sidebar + Mobile Pill Bar) ----
  const pageMeta = {
    overview: { title: 'Tổng quan', sub: 'Hồ sơ xe Honda BR-V, chỉ số sức khỏe & hiệu suất vận hành', icon: '<path d="M12 14l4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/>' },
    journeys: { title: 'Nhật ký hành trình', sub: 'Chuyến đi J1 đồng bộ từ /logs/journeys.csv', icon: '<circle cx="6" cy="19" r="3"/><path d="M9 19h8.5a3.5 3.5 0 0 0 0-7h-11a3.5 3.5 0 0 1 0-7H15"/><circle cx="18" cy="5" r="3"/>' },
    fuel: { title: 'Cost Management', sub: 'Quản lý chi phí: nhiên liệu, phí ĐB, bảo dưỡng, thay thế & đăng kiểm', icon: '<rect x="2" y="6" width="20" height="12" rx="2"/><circle cx="12" cy="12" r="2"/><path d="M6 12h.01M18 12h.01"/>' },
    health: { title: 'Sức khỏe xe', sub: 'Chẩn đoán H1 & trạng thái Readiness đăng kiểm', icon: '<path d="M3 12h4l2-6 4 12 2-6h6"/>' },
    sync: { title: 'Đồng bộ & Hộp đen', sub: 'Kết nối mayhome:2205 / brvd.cuong.win & log kỹ thuật', icon: '<ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M3 5v14a9 3 0 0 0 18 0V5"/><path d="M3 12a9 3 0 0 0 18 0"/>' },
    ota: { title: 'Firmware OTA', sub: 'Cập nhật không dây Dual-Bank 16 MB (ota_0 ↔ ota_1)', icon: '<path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"/><polyline points="7 10 12 15 17 10"/><line x1="12" y1="15" x2="12" y2="3"/>' }
  };

  const panels = $$('[role="tabpanel"]');
  const mobileMoreMenu = $('#mobile-more-menu');
  const btnMobileMore = $('#btn-mobile-more');
  function closeMobileMore() {
    if (mobileMoreMenu && typeof mobileMoreMenu.hidePopover === 'function') {
      try { if (mobileMoreMenu.matches(':popover-open')) mobileMoreMenu.hidePopover(); } catch { /* ignore */ }
    }
  }
  function selectPanel(key, focusDesktop = false) {
    closeMobileMore();
    withTransition(() => {
      $$('[data-panel]').forEach((b) => {
        const on = b.dataset.panel === key;
        if (b.getAttribute('role') === 'tab') {
          b.setAttribute('aria-selected', String(on));
          b.setAttribute('tabindex', on ? '0' : '-1');
        }
        if (on) b.setAttribute('aria-current', 'page');
        else b.removeAttribute('aria-current');
        if (on && focusDesktop && b.closest('#desktop-tablist')) b.focus();
      });
      if (btnMobileMore) btnMobileMore.classList.toggle('is-active', key === 'sync' || key === 'ota');
      panels.forEach((p) => {
        if (p.id === `panel-${key}`) p.removeAttribute('hidden');
        else p.setAttribute('hidden', 'until-found');
      });
      const m = pageMeta[key];
      if (m) {
        $('#page-hdr-title').textContent = m.title;
        $('#page-hdr-sub').textContent = m.sub;
        $('#page-hdr-icon').innerHTML = `<svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round">${m.icon}</svg>`;
      }
      // On mobile tab switch, scroll cleanly back to top so new screen starts cleanly
      if (window.innerWidth < 1024 && window.scrollY > 40) {
        window.scrollTo({ top: 0, behavior: 'auto' });
      }
    });
  }
  $$('[data-panel]').forEach((b) => b.addEventListener('click', () => selectPanel(b.dataset.panel)));

  const dTabs = $$('#desktop-tablist [role="tab"]');
  dTabs.forEach((t, idx) => {
    t.addEventListener('keydown', (e) => {
      let n = null;
      if (e.key === 'ArrowDown' || e.key === 'ArrowRight') n = (idx + 1) % dTabs.length;
      else if (e.key === 'ArrowUp' || e.key === 'ArrowLeft') n = (idx - 1 + dTabs.length) % dTabs.length;
      else if (e.key === 'Home') n = 0;
      else if (e.key === 'End') n = dTabs.length - 1;
      if (n !== null) { e.preventDefault(); selectPanel(dTabs[n].dataset.panel, true); }
    });
  });
  panels.forEach((p) => p.addEventListener('beforematch', () => selectPanel(p.id.replace('panel-', ''))));

  // ---- Dialogs + pointer-safe light-dismiss fallback (Modern Web Guidance) ----
  if (!('closedBy' in HTMLDialogElement.prototype)) {
    const outsideDlg = (e, dlg) => {
      const r = dlg.getBoundingClientRect();
      return e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom;
    };
    $$('dialog.gfx-dialog[closedby="any"]').forEach((dlg) => {
      let pressedOutside = false;
      dlg.addEventListener('pointerdown', (e) => { pressedOutside = outsideDlg(e, dlg); });
      dlg.addEventListener('pointerup', (e) => { if (pressedOutside && outsideDlg(e, dlg)) dlg.close(); });
    });
  }
  $$('[data-close]').forEach((b) => b.addEventListener('click', () => document.getElementById(b.dataset.close)?.close()));

  // ---- Mobile scroll auto-hide fallback for browsers without CSS scroll-state queries ----
  if (!CSS.supports('container-type', 'scroll-state')) {
    const topBar = $('.topbar');
    const pillDock = $('.mobile-pill-dock');
    let lastY = window.scrollY;
    window.addEventListener('scroll', () => {
      if (window.innerWidth >= 1024) {
        topBar?.classList.remove('is-hidden');
        pillDock?.classList.remove('is-hidden');
        return;
      }
      const maxY = Math.max(0, document.documentElement.scrollHeight - window.innerHeight);
      const y = Math.max(0, Math.min(window.scrollY, maxY));
      if (Math.abs(y - lastY) < 6) return;
      const hide = y > lastY && y > (topBar?.offsetHeight || 56);
      topBar?.classList.toggle('is-hidden', hide);
      pillDock?.classList.toggle('is-hidden', hide && y < maxY - 24);
      lastY = y;
    }, { passive: true });
  }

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

  // ---- Render My Vehicle 8-Item Grid (matches ui/graphite/model.cpp kVehicleRowNames) ----
  function renderVehicle(totalOdo, hasOdo) {
    const v = data.vehicle || {};
    const hv = data.health_verdict;
    const milPill = $('#veh-mil-pill');
    milPill.textContent = hv.has_data ? `MIL ${hv.mil}${hv.dtc_codes.length ? ' · ' + hv.dtc_codes.length + ' DTC' : ' · 0 DTC'}` : 'MIL --';
    milPill.className = `gfx-pill ${hv.tone === 'danger' ? 'gfx-pill-danger' : hv.tone === 'warn' ? 'gfx-pill-warn' : hv.tone === 'accent' ? 'gfx-pill-accent' : ''}`;
    $('#veh-time-pill').textContent = v.updated_at ? fmtLocalTime(v.updated_at) : (data.settings.last_device_sync_at ? fmtLocalTime(data.settings.last_device_sync_at) : '--');

    const num = (x, d = 0) => (typeof x === 'number' && Number.isFinite(x)) ? fmt(x, d) : '--';
    const specs = [
      { name: 'Odometer (BRVD)', val: hasOdo ? fmt(totalOdo) : '--', unit: 'km', tag: hasOdo ? 'VIRTUAL' : '', accent: true, icon: '<circle cx="12" cy="12" r="10"/><path d="M12 6v6l4 2"/>' },
      { name: 'Coolant', val: num(v.coolant_c, 0), unit: '°C', tag: '', icon: '<path d="M14 14.76V3.5a2.5 2.5 0 0 0-5 0v11.26a4.5 4.5 0 1 0 5 0z"/>' },
      { name: 'ECU Voltage', val: num(v.voltage_v, 1), unit: 'V', tag: '', accent: true, icon: '<polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2"/>' },
      { name: 'Engine Load', val: num(v.load_pct, 0), unit: '%', tag: '', icon: '<path d="M12 20V10M18 20V4M6 20v-4"/>' },
      { name: 'Intake Air', val: num(v.iat_c, 0), unit: '°C', tag: '', icon: '<path d="M9.59 4.59A2 2 0 1 1 11 8H2m10.59 11.41A2 2 0 1 0 14 16H2"/>' },
      { name: 'Intake Pressure', val: num(v.map_kpa, 0), unit: 'kPa', tag: '', icon: '<circle cx="12" cy="12" r="9"/><path d="m12 12 3-3"/>' },
      { name: 'Barometric', val: num(v.baro_kpa, 0), unit: 'kPa', tag: '', icon: '<path d="M17.5 19H9a7 7 0 1 1 6.71-9h1.79a4.5 4.5 0 1 1 0 9Z"/>' },
      { name: 'Throttle', val: num(v.throttle_pct, 0), unit: '%', tag: '', icon: '<path d="M5 12h14"/><path d="m12 5 7 7-7 7"/>' }
    ];

    $('#vehicle-spec-grid').innerHTML = specs.map((sp) => `
      <div class="spec-tile">
        <span class="spec-name">
          <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" style="color:var(--gfx-accent);flex-shrink:0;">${sp.icon}</svg>
          <span>${sp.name}</span>
        </span>
        <div class="spec-val-row">
          <span class="spec-val" style="color:${sp.accent && sp.val !== '--' ? 'var(--gfx-accent)' : 'var(--gfx-text)'};">${sp.val} <span class="gfx-unit">${sp.unit}</span></span>
          <span class="text-xs font-mono gfx-muted">${sp.tag}</span>
        </div>
      </div>`).join('');
  }

  // ---- Render Overview & Sidebar Badges ----
  function renderOverview() {
    const s = data.settings;
    const hv = data.health_verdict;
    const trips = data.trips;

    const syncText = s.last_device_sync_at ? fmtLocalTime(s.last_device_sync_at) : '--';
    const fwText = s.last_device_version ? `${s.last_device_version}${s.last_device_slot ? ' · ' + s.last_device_slot : ''}` : 'FW --';

    $('#hdr-sync-text').textContent = s.last_device_sync_at ? `Sync: ${syncText}` : 'Chưa đồng bộ';
    $('#hdr-fw-pill').textContent = fwText;
    $('#sb-fw-pill').textContent = fwText;
    $('#sb-sync-time').textContent = syncText;
    if ($('#m-more-fw')) $('#m-more-fw').textContent = fwText;
    if ($('#m-more-sync')) $('#m-more-sync').textContent = syncText;

    // Sidebar dynamic badges
    $('#nav-badge-trips').textContent = String(trips.length);
    const totalCostItems = (data.fillups || []).length + (data.expenses || []).length;
    $('#nav-badge-k').textContent = totalCostItems > 0 ? `${totalCostItems} mục` : `k=${s.fuel_factor_k.toFixed(1)}`;
    const hb = $('#nav-badge-health');
    hb.textContent = hv.has_data && hv.score !== null ? String(hv.score) : '--';
    hb.className = `nav-badge ${hv.tone === 'danger' ? 'nav-badge-warn' : hv.tone === 'accent' ? 'nav-badge-accent' : ''}`;
    $('#nav-badge-sync').textContent = (s.last_sync_source || '').toLowerCase() === 'tunnel' ? 'WAN' : (s.last_device_sync_at ? 'LAN' : '--');
    const pendingOta = data.ota_releases.find((r) => r.status === 'pending');
    const fb = $('#nav-badge-fw');
    fb.textContent = pendingOta ? `OTA` : (s.last_device_version || '--');
    fb.className = `nav-badge ${pendingOta ? 'nav-badge-warn' : ''}`;

    // Health Dial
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

    const hasOdo = trips.length > 0 || s.base_odo_km > 0;
    const totalOdo = Math.round((s.base_odo_km || 0) + tot.km);
    renderVehicle(totalOdo, hasOdo);

    $('#ov-odo').textContent = hasOdo ? fmt(totalOdo) : '--';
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

    // Registration & Insurance expiry cards + near-due warning banner
    renderOverviewDocs();

    // Chart
    const recent = trips.slice(0, 10).reverse();
    if (!recent.length) { $('#ov-chart').innerHTML = '<p class="text-xs gfx-muted">Chưa có chuyến đi nào được đồng bộ từ BRVD.</p>'; return; }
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
      return `<g data-chart-trip="${t.id}" style="cursor:pointer;"><rect x="${x}" y="${y}" width="${bw}" height="${bh}" rx="4" fill="${fill}"/><text x="${x + bw / 2}" y="${y - 6}" text-anchor="middle" fill="var(--gfx-text)" font-size="12" font-weight="700">${fmt(m.km, 1)}</text><text x="${x + bw / 2}" y="${h - 10}" text-anchor="middle" fill="var(--gfx-muted)" font-size="12">#${t.id}</text></g>`;
    }).join('');
    $('#ov-chart').innerHTML = `<svg viewBox="0 0 ${w} ${h}" style="width:100%;min-width:460px;height:auto;" role="img" aria-label="Biểu đồ 10 chuyến đi gần nhất"><line x1="${padL}" y1="${padT + ch}" x2="${w - 12}" y2="${padT + ch}" stroke="var(--gfx-line)"/><text x="${padL - 8}" y="${padT + 4}" text-anchor="end" fill="var(--gfx-muted)" font-size="12">${Math.round(maxKm)}</text><text x="${padL - 8}" y="${padT + ch + 4}" text-anchor="end" fill="var(--gfx-muted)" font-size="12">0</text>${bars}</svg>`;
    $$('[data-chart-trip]').forEach((g) => g.addEventListener('click', () => {
      selectedTripId = Number(g.dataset.chartTrip);
      renderJourneys();
      selectPanel('journeys');
    }));
  }

  function tripLocalDateKey(iso) {
    if (!iso) return '';
    const d = new Date(iso);
    if (!Number.isNaN(d.getTime())) return isoDate(d);
    const m = /^(\d{4}-\d{2}-\d{2})/.exec(String(iso));
    return m ? m[1] : '';
  }

  function renderTripCalendar(filteredByType) {
    const gridEl = $('#trip-cal-grid');
    if (!gridEl) return;

    if (!tripCalInitialized && data.trips.length) {
      const latestKey = tripLocalDateKey(data.trips[0].recorded_at);
      if (latestKey) {
        const parts = latestKey.split('-').map(Number);
        tripCalYear = parts[0];
        tripCalMonth = parts[1] - 1;
        tripCalInitialized = true;
      }
    }

    $$('[data-cal-mode]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.calMode === tripCalMode)));

    const p = (n) => String(n).padStart(2, '0');
    const heatLevel = (km, maxKm) => {
      if (!(km > 0) || !(maxKm > 0)) return 0;
      const r = km / maxKm;
      if (r <= 0.25) return 1;
      if (r <= 0.5) return 2;
      if (r <= 0.75) return 3;
      return 4;
    };

    const weekdaysEl = $('#trip-cal-weekdays');
    const infoEl = $('#trip-cal-filter-info');
    const minLegendEl = $('#trip-heat-min');
    const maxLegendEl = $('#trip-heat-max');
    const now = new Date();

    if (tripCalMode === 'month') {
      if (weekdaysEl) weekdaysEl.hidden = true;
      gridEl.classList.add('is-month');
      const yearPrefix = `${tripCalYear}-`;
      $('#trip-cal-month').textContent = `${tripCalYear}`;

      const monthly = new Map();
      let yearTrips = 0;
      let yearKm = 0;
      let maxKm = 0;
      filteredByType.forEach((t) => {
        const key = tripLocalDateKey(t.recorded_at);
        if (!key || !key.startsWith(yearPrefix)) return;
        const mKey = key.slice(0, 7);
        const km = t.distance_m / 1000;
        const cur = monthly.get(mKey) || { count: 0, km: 0 };
        cur.count += 1;
        cur.km += km;
        monthly.set(mKey, cur);
        yearTrips += 1;
        yearKm += km;
        if (cur.km > maxKm) maxKm = cur.km;
      });

      const activeMonths = monthly.size;
      $('#trip-cal-summary').textContent = activeMonths
        ? `${activeMonths} tháng có chuyến · ${yearTrips} chuyến · ${fmt(yearKm, 1)} km`
        : `Không có chuyến đi trong năm ${tripCalYear}`;
      if (minLegendEl) minLegendEl.textContent = '0 km';
      if (maxLegendEl) maxLegendEl.textContent = maxKm > 0 ? `${fmt(maxKm, maxKm >= 100 ? 0 : 1)} km/tháng` : 'km/tháng';

      const curMonthKey = `${now.getFullYear()}-${p(now.getMonth() + 1)}`;
      const cells = [];
      for (let m = 1; m <= 12; m += 1) {
        const mKey = `${tripCalYear}-${p(m)}`;
        const stat = monthly.get(mKey);
        const lvl = stat ? heatLevel(stat.km, maxKm) : 0;
        const isSelected = selectedTripMonth === mKey;
        const isCurrent = mKey === curMonthKey;
        const label = stat
          ? `Tháng ${m}/${tripCalYear}: ${stat.count} chuyến, ${fmt(stat.km, 1)} km`
          : `Tháng ${m}/${tripCalYear}: không có chuyến đi`;
        const valHtml = stat
          ? `<span class="trip-cal-val">${fmt(stat.km, stat.km >= 100 ? 0 : 1)} km</span><span class="trip-cal-sub">${stat.count} chuyến</span>`
          : `<span class="trip-cal-sub">--</span>`;
        cells.push(`<button type="button" role="gridcell" class="trip-cal-cell is-month-cell trip-heat-${lvl}${isCurrent ? ' is-today' : ''}" data-cal-month="${mKey}" aria-pressed="${isSelected}" aria-label="${esc(label)}" title="${esc(label)}"><span class="trip-cal-day">T${m}</span>${valHtml}</button>`);
      }
      gridEl.innerHTML = cells.join('');

      $$('[data-cal-month]').forEach((btn) => btn.addEventListener('click', () => {
        const clicked = btn.dataset.calMonth;
        selectedTripDate = '';
        selectedTripMonth = selectedTripMonth === clicked ? '' : clicked;
        renderJourneys();
      }));

      if (selectedTripMonth) {
        const [sy, sm] = selectedTripMonth.split('-');
        const selStat = monthly.get(selectedTripMonth);
        const countTxt = selStat ? ` (${selStat.count} chuyến · ${fmt(selStat.km, 1)} km)` : ' (0 chuyến)';
        infoEl.innerHTML = `<span>Lọc: <strong>T${Number(sm)}/${sy}</strong>${esc(countTxt)}</span><button type="button" id="btn-cal-clear" class="gfx-btn" style="padding:2px 8px;">Bỏ lọc</button>`;
        $('#btn-cal-clear')?.addEventListener('click', () => {
          selectedTripMonth = '';
          renderJourneys();
        });
      } else {
        infoEl.textContent = 'Màu theo quãng đường tháng · Chạm để lọc';
      }
      return;
    }

    // Day mode (default)
    if (weekdaysEl) weekdaysEl.hidden = false;
    gridEl.classList.remove('is-month');
    const monthPrefix = `${tripCalYear}-${p(tripCalMonth + 1)}-`;
    $('#trip-cal-month').textContent = `T${p(tripCalMonth + 1)}/${tripCalYear}`;

    const daily = new Map();
    let monthTrips = 0;
    let monthKm = 0;
    let maxKm = 0;
    filteredByType.forEach((t) => {
      const key = tripLocalDateKey(t.recorded_at);
      if (!key || !key.startsWith(monthPrefix)) return;
      const km = t.distance_m / 1000;
      const cur = daily.get(key) || { count: 0, km: 0 };
      cur.count += 1;
      cur.km += km;
      daily.set(key, cur);
      monthTrips += 1;
      monthKm += km;
      if (cur.km > maxKm) maxKm = cur.km;
    });

    const activeDays = daily.size;
    $('#trip-cal-summary').textContent = activeDays
      ? `${activeDays} ngày chạy · ${monthTrips} chuyến · ${fmt(monthKm, 1)} km`
      : 'Không có chuyến đi trong tháng này';
    if (minLegendEl) minLegendEl.textContent = '0 km';
    if (maxLegendEl) maxLegendEl.textContent = maxKm > 0 ? `${fmt(maxKm, maxKm >= 100 ? 0 : 1)} km/ngày` : 'km/ngày';

    const firstDay = new Date(tripCalYear, tripCalMonth, 1);
    const daysInMonth = new Date(tripCalYear, tripCalMonth + 1, 0).getDate();
    const startOffset = (firstDay.getDay() + 6) % 7; // Monday = 0
    const todayKey = isoDate(now);

    const cells = [];
    for (let i = 0; i < startOffset; i += 1) {
      cells.push('<span class="trip-cal-empty" aria-hidden="true"></span>');
    }
    for (let day = 1; day <= daysInMonth; day += 1) {
      const key = `${monthPrefix}${p(day)}`;
      const stat = daily.get(key);
      const lvl = stat ? heatLevel(stat.km, maxKm) : 0;
      const isSelected = selectedTripDate === key;
      const isToday = todayKey === key;
      const label = stat
        ? `${fmtDateVN(key)}: ${stat.count} chuyến, ${fmt(stat.km, 1)} km`
        : `${fmtDateVN(key)}: không có chuyến đi`;
      const valHtml = stat
        ? `<span class="trip-cal-val">${fmt(stat.km, stat.km >= 10 ? 0 : 1)}</span><span class="trip-cal-dot" aria-hidden="true"></span>`
        : '';
      cells.push(`<button type="button" role="gridcell" class="trip-cal-cell trip-heat-${lvl}${isToday ? ' is-today' : ''}" data-cal-date="${key}" aria-pressed="${isSelected}" aria-label="${esc(label)}" title="${esc(label)}"><span class="trip-cal-day">${day}</span>${valHtml}</button>`);
    }
    gridEl.innerHTML = cells.join('');

    $$('[data-cal-date]').forEach((btn) => btn.addEventListener('click', () => {
      const clicked = btn.dataset.calDate;
      selectedTripMonth = '';
      selectedTripDate = selectedTripDate === clicked ? '' : clicked;
      renderJourneys();
    }));

    if (selectedTripDate) {
      const selStat = daily.get(selectedTripDate);
      const countTxt = selStat ? ` (${selStat.count} chuyến · ${fmt(selStat.km, 1)} km)` : ' (0 chuyến)';
      infoEl.innerHTML = `<span>Lọc: <strong>${esc(fmtDateVN(selectedTripDate))}</strong>${esc(countTxt)}</span><button type="button" id="btn-cal-clear" class="gfx-btn" style="padding:2px 8px;">Bỏ lọc</button>`;
      $('#btn-cal-clear')?.addEventListener('click', () => {
        selectedTripDate = '';
        renderJourneys();
      });
    } else {
      infoEl.textContent = 'Màu theo quãng đường ngày · Chạm để lọc';
    }
  }

  function renderJourneys() {
    $$('[data-filter]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.filter === activeFilter)));
    const filteredByType = data.trips.filter((t) => {
      const m = tripMetrics(t);
      if (activeFilter === 'city') return m.type === 'city';
      if (activeFilter === 'highway') return m.type === 'highway';
      if (activeFilter === 'eco') return m.eco;
      return true;
    });

    renderTripCalendar(filteredByType);

    const list = selectedTripDate
      ? filteredByType.filter((t) => tripLocalDateKey(t.recorded_at) === selectedTripDate)
      : selectedTripMonth
        ? filteredByType.filter((t) => tripLocalDateKey(t.recorded_at).startsWith(`${selectedTripMonth}-`))
        : filteredByType;
    if (!list.some((t) => t.id === selectedTripId)) selectedTripId = list[0]?.id ?? null;

    const metaEl = $('#trip-list-meta');
    if (metaEl) {
      if (selectedTripDate) metaEl.textContent = `${fmtDateVN(selectedTripDate)} · ${list.length} chuyến`;
      else if (selectedTripMonth) {
        const [sy, sm] = selectedTripMonth.split('-');
        metaEl.textContent = `T${Number(sm)}/${sy} · ${list.length} chuyến`;
      } else metaEl.textContent = `${list.length} chuyến`;
    }

    const emptyMsg = selectedTripDate
      ? `Không có chuyến đi vào ngày ${esc(fmtDateVN(selectedTripDate))}.`
      : selectedTripMonth
        ? `Không có chuyến đi trong tháng ${Number(selectedTripMonth.split('-')[1])}/${selectedTripMonth.split('-')[0]}.`
        : 'Chưa có chuyến đi nào khớp bộ lọc.';

    const trackCounts = data.track_counts || {};
    $('#trip-list').innerHTML = list.length ? list.map((t) => {
      const m = tripMetrics(t);
      const label = t.name || `Chuyến #${t.id}`;
      const hasTrack = (trackCounts[t.id] || 0) >= 2;
      const gpsBadge = hasTrack ? '<span class="trip-track-badge" title="Đã có bản đồ lộ trình GPS">GPS</span>' : '';
      return `<button type="button" class="trip-row" data-trip="${t.id}" aria-pressed="${t.id === selectedTripId}">
        <div class="flex-between">
          <div>
            <div class="flex-row"><span class="font-mono text-xs font-bold gfx-accent">#${t.id}</span><strong>${esc(label)}</strong>${gpsBadge}</div>
            <p class="text-xs gfx-muted gfx-num">${esc(fmtLocalTime(t.recorded_at))} · Đỉnh ${fmt(m.vmaxKmh, 0)} km/h</p>
          </div>
          <div class="text-right gfx-num"><strong>${fmt(m.km, 1)} km</strong><br/><span class="text-xs gfx-muted">${m.l100 !== null ? fmt(m.l100, 1) + ' L/100' : '--'}</span></div>
        </div>
      </button>`;
    }).join('') : `<div class="gfx-card text-xs gfx-muted">${emptyMsg}</div>`;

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
        <div>
          <p class="gfx-micro-label">Chuyến #${t.id} · ${esc(fmtLocalTime(t.recorded_at))}</p>
          <h3 class="text-lg font-extra">${esc(t.name || `Chuyến #${t.id}`)}</h3>
        </div>
        <button type="button" id="btn-edit-trip" class="gfx-btn">Sửa</button>
      </div>
      <div class="grid-2 grid-sm-4 text-xs gfx-num">
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Quãng đường</span><strong class="text-lg">${fmt(m.km, 1)} <span class="gfx-unit">km</span></strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Tiêu hao</span><strong class="text-lg gfx-accent">${m.l100 !== null ? fmt(m.l100, 1) + ' <span class="gfx-unit">L/100</span>' : '--'}</strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Thời gian</span><strong class="text-lg">${fmtDur(t.engine_s)}</strong></div>
        <div class="gfx-surface"><span class="gfx-micro-label" style="display:block;">Đứng chờ</span><strong class="text-lg gfx-warn">${m.idlePct}%</strong></div>
      </div>
      <div id="trip-detail-map-wrap" class="stack-sm"></div>
      <div class="flex-between divider-top text-xs gfx-muted">
        <span>Tốc độ đỉnh: <strong class="gfx-num" style="color:var(--gfx-text);">${fmt(m.vmaxKmh, 0)} km/h</strong> · RPM đỉnh: <strong class="gfx-num" style="color:var(--gfx-text);">${fmt(t.max_rpm)}</strong> · Coolant: <strong class="gfx-num" style="color:var(--gfx-text);">${(t.flags & 4) ? t.peak_coolant_c + '°C' : '--'}</strong></span>
        ${m.hasFuel ? `<span class="gfx-num">Ước tính: <strong style="color:var(--gfx-text);">${fmt(m.cost)} đ</strong> (${fmt(m.fuelL, 2)} L)</span>` : ''}
      </div>
      <p class="text-xs">${esc(t.note || 'Chưa có ghi chú.')}</p>`;
    $('#btn-edit-trip')?.addEventListener('click', () => openTripDialog(t.id));
    renderTripTrackBox($('#trip-detail-map-wrap'), t.id, 'detail');
  }

  function fmtEpochLocal(epochSec) {
    if (!epochSec) return '--';
    const d = new Date(Number(epochSec) * 1000);
    if (Number.isNaN(d.getTime())) return '--';
    const p = (n) => String(n).padStart(2, '0');
    return `${p(d.getDate())}/${p(d.getMonth() + 1)} ${p(d.getHours())}:${p(d.getMinutes())}`;
  }

  function destroyTripMap(mapKey) {
    if (leafletMaps[mapKey]) {
      try { leafletMaps[mapKey].remove(); } catch {}
      delete leafletMaps[mapKey];
    }
  }

  async function renderTripTrackBox(container, tripId, mapKey) {
    if (!container) return;
    destroyTripMap(mapKey);
    container.innerHTML = '<div class="gfx-surface text-xs gfx-muted">Đang kiểm tra dữ liệu lộ trình GPS...</div>';
    let track;
    try {
      track = await api(`/api/trips/${tripId}/track`);
    } catch {
      container.innerHTML = '';
      return;
    }
    const pts = Array.isArray(track.points) ? track.points : [];
    const hasTrack = pts.length >= 2;
    const isDark = (localStorage.getItem('brvd_theme') || 'dark') === 'dark' || ((localStorage.getItem('brvd_theme') || 'dark') === 'auto' && darkQuery.matches);
    const mapDomId = `trip-map-${mapKey}-${tripId}`;

    const headerHtml = `
      <div class="flex-between">
        <span class="gfx-micro-label">Bản đồ lộ trình</span>
        <div class="flex-row" style="gap:4px;">
          ${hasTrack ? `<span class="text-xs gfx-muted gfx-num">${fmt(track.distance_km, 2)} km · ${track.point_count} điểm</span>` : ''}
          <button type="button" class="gfx-btn" style="padding:3px 8px;" data-open-seg="${mapKey}">${hasTrack ? 'Gán lại' : 'Gán đoạn GPS'}</button>
          ${hasTrack ? `<button type="button" class="gfx-btn gfx-btn-danger" style="padding:3px 8px;" data-del-track="${mapKey}">Xóa</button>` : ''}
        </div>
      </div>`;
    const bodyHtml = hasTrack
      ? `<div id="${mapDomId}" class="trip-map-box${isDark ? ' is-dark' : ''}" aria-label="Bản đồ lộ trình chuyến #${tripId}"></div>`
      : `<div class="gfx-surface text-xs gfx-muted">Chưa có lộ trình GPS cho chuyến này. Cấu hình <strong>OwnTracks</strong> trong tab <em>Đồng bộ &amp; Log</em> rồi bấm <strong>Gán đoạn GPS</strong>.</div>`;
    container.innerHTML = `${headerHtml}${bodyHtml}<div id="trip-seg-wrap-${mapKey}" class="stack-sm" hidden></div>`;

    if (hasTrack) {
      const mapEl = document.getElementById(mapDomId);
      if (mapEl && window.L) {
        const latlngs = pts.map((p) => [p.lat, p.lon]);
        const map = window.L.map(mapEl, { scrollWheelZoom: false });
        leafletMaps[mapKey] = map;
        window.L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
          maxZoom: 19,
          attribution: '&copy; OpenStreetMap'
        }).addTo(map);
        const line = window.L.polyline(latlngs, { color: isDark ? '#19cbe7' : '#007c95', weight: 4, opacity: 0.94 }).addTo(map);
        window.L.circleMarker(latlngs[0], { radius: 6, color: '#22c55e', fillColor: '#22c55e', fillOpacity: 1 }).bindTooltip('Bắt đầu').addTo(map);
        window.L.circleMarker(latlngs[latlngs.length - 1], { radius: 6, color: '#ff6b6b', fillColor: '#ff6b6b', fillOpacity: 1 }).bindTooltip('Kết thúc').addTo(map);
        map.fitBounds(line.getBounds(), { padding: [20, 20] });
        setTimeout(() => map.invalidateSize(), 80);
      } else if (mapEl) {
        mapEl.innerHTML = '<div class="gfx-surface text-xs gfx-muted" style="height:100%;display:flex;align-items:center;justify-content:center;">Không tải được thư viện Leaflet (kiểm tra kết nối Internet).</div>';
      }
    }

    container.querySelector(`[data-del-track="${mapKey}"]`)?.addEventListener('click', async () => {
      await api(`/api/trips/${tripId}/track`, { method: 'DELETE' });
      toast(`Đã xóa lộ trình GPS của chuyến #${tripId}.`);
      refresh();
    });

    container.querySelector(`[data-open-seg="${mapKey}"]`)?.addEventListener('click', async () => {
      const segWrap = document.getElementById(`trip-seg-wrap-${mapKey}`);
      if (!segWrap) return;
      if (!segWrap.hidden) { segWrap.hidden = true; return; }
      segWrap.hidden = false;
      segWrap.innerHTML = '<p class="text-xs gfx-muted">Đang tìm các đoạn di chuyển từ OwnTracks...</p>';
      try {
        const res = await api('/api/gps/segments');
        const segs = res.segments || [];
        if (!segs.length) {
          segWrap.innerHTML = '<div class="gfx-surface text-xs gfx-muted">Chưa có đoạn di chuyển nào (cần tối thiểu 2 điểm GPS từ OwnTracks).</div>';
          return;
        }
        segWrap.innerHTML = `<div class="trip-seg-list">${segs.map((sg) => `
          <div class="trip-seg-row text-xs gfx-num">
            <div>
              <strong>${esc(fmtEpochLocal(sg.start_tst))} → ${esc(fmtEpochLocal(sg.end_tst).slice(6))}</strong><br/>
              <span class="gfx-muted">${fmt(sg.distance_km, 2)} km · ${fmtDur(sg.duration_s)} · ${sg.point_count} điểm</span>
            </div>
            <button type="button" class="gfx-btn gfx-btn-primary" style="padding:4px 10px;" data-assign-start="${sg.start_tst}" data-assign-end="${sg.end_tst}">Gán</button>
          </div>`).join('')}</div>`;
        segWrap.querySelectorAll('[data-assign-start]').forEach((b) => b.addEventListener('click', async () => {
          try {
            const out = await api(`/api/trips/${tripId}/track/assign`, {
              method: 'POST', headers: { 'Content-Type': 'application/json' },
              body: JSON.stringify({ start_tst: Number(b.dataset.assignStart), end_tst: Number(b.dataset.assignEnd) })
            });
            toast(`Đã gán <strong>${out.point_count}</strong> điểm GPS (${fmt(out.distance_km, 2)} km) vào chuyến #${tripId}.`);
            if (!data.track_counts) data.track_counts = {};
            data.track_counts[tripId] = out.point_count;
            renderTripTrackBox(container, tripId, mapKey);
            renderJourneys();
          } catch (err) { toast(esc(err.message), true); }
        }));
      } catch (err) {
        segWrap.innerHTML = `<p class="text-xs gfx-danger">${esc(err.message)}</p>`;
      }
    });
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
    renderTripTrackBox($('#trip-dlg-map-wrap'), t.id, 'dialog');
  }

  const COST_META = {
    fuel: { label: 'Nhiên liệu', color: 'var(--gfx-accent)', pill: 'gfx-pill-accent' },
    toll: { label: 'Phí đường bộ', color: '#4d9de0', pill: '' },
    maintenance: { label: 'Bảo dưỡng', color: '#38bdf8', pill: '' },
    replacement: { label: 'Thay thế', color: 'var(--gfx-danger)', pill: 'gfx-pill-danger' },
    inspection: { label: 'Đăng kiểm + Phí ĐB', color: 'var(--gfx-warn)', pill: 'gfx-pill-warn' },
    insurance: { label: 'Bảo hiểm', color: '#a78bfa', pill: '' }
  };
  const DUE_CATS = ['inspection', 'insurance'];
  const ATTACH_CATS = ['maintenance', 'replacement', 'inspection', 'insurance'];

  function latestFuelPrice() {
    const last = (data?.fillups || []).find((f) => Number(f.price_vnd) > 0);
    if (last) {
      return {
        price: Math.round(Number(last.price_vnd)),
        hint: `Gợi ý từ đợt nhập ngày ${fmtDateVN(last.date)} (${fmt(last.price_vnd)} đ/L)`
      };
    }
    const defPrice = Math.round(Number(data?.settings?.fuel_price_vnd || 21000));
    return { price: defPrice, hint: `Gợi ý theo đơn giá mặc định (${fmt(defPrice)} đ/L)` };
  }

  function computeBrvdFuelSinceLast() {
    const lastDate = data?.fillups?.[0]?.date || '';
    return (data?.trips || []).reduce((acc, t) => {
      const tDate = (t.recorded_at || '').slice(0, 10);
      if (!lastDate || tDate > lastDate) return acc + ((t.flags & 1) ? t.fuel_ml / 1000 : 0);
      return acc;
    }, 0);
  }

  function renderFuelPreview(amountSel, priceSel, mafSel, litersSel, diffSel) {
    const amount = parseFloat($(amountSel).value);
    const price = parseFloat($(priceSel).value);
    const brvdL = parseFloat($(mafSel).value);
    if (amount > 0 && price > 0) {
      const liters = amount / price;
      $(litersSel).textContent = `${liters.toFixed(2)} L`;
      if (brvdL > 0) {
        const diffPct = ((brvdL - liters) / liters) * 100;
        const k = liters / brvdL;
        $(diffSel).textContent = Math.abs(diffPct) < 2
          ? `Rất chuẩn! (hệ số k = ${k.toFixed(2)})`
          : diffPct > 0
            ? `BRVD ước tính cao hơn hóa đơn +${diffPct.toFixed(1)}% (k = ${k.toFixed(2)})`
            : `BRVD ước tính thấp hơn hóa đơn ${diffPct.toFixed(1)}% (k = ${k.toFixed(2)})`;
      } else {
        $(diffSel).textContent = 'Để trống xăng BRVD nếu chỉ muốn nhập nhanh';
      }
    } else {
      $(litersSel).textContent = '-- L';
      $(diffSel).textContent = 'Nhập số tiền & đơn giá để xem trước';
    }
  }

  function updateQuickFuelPreview() {
    renderFuelPreview('#qf-amount', '#qf-price', '#qf-maf', '#qf-calc-liters', '#qf-calc-diff');
  }

  function openQuickFuelDialog() {
    const { price, hint } = latestFuelPrice();
    $('#qf-date').value = isoDate(new Date());
    $('#qf-amount').value = '';
    $('#qf-price').value = String(price);
    $('#qf-price-hint').textContent = hint;
    $('#qf-odo').value = '';
    $('#qf-km').value = '';
    $('#qf-maf').value = '';
    $('#qf-note').value = '';
    $('#qf-apply').checked = true;
    $('#qf-err').hidden = true;
    updateQuickFuelPreview();
    $('#dialog-quick-fuel').showModal();
    setTimeout(() => $('#qf-amount').focus(), 30);
  }

  function updateFuelCalcPreview() {
    renderFuelPreview('#fu-amount', '#fu-price', '#fu-maf', '#fu-calc-liters', '#fu-calc-diff');
  }

  function daysUntil(dateStr) {
    if (!dateStr) return null;
    const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(String(dateStr));
    if (!m) return null;
    const target = new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3]));
    const now = new Date();
    const today = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    return Math.round((target - today) / 86400000);
  }

  function fmtDateVN(dateStr) {
    if (!dateStr) return '--';
    const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(String(dateStr));
    return m ? `${m[3]}/${m[2]}/${m[1]}` : String(dateStr);
  }

  function dueStatus(dateStr) {
    const days = daysUntil(dateStr);
    if (days === null) return { days: null, tone: 'muted', cls: '', label: 'Chưa cập nhật', alert: false };
    if (days < 0) return { days, tone: 'danger', cls: 'gfx-pill-danger', label: `Quá hạn ${-days} ngày`, alert: true };
    if (days === 0) return { days, tone: 'danger', cls: 'gfx-pill-danger', label: 'Hết hạn hôm nay', alert: true };
    if (days <= DUE_WARN_DAYS) return { days, tone: 'warn', cls: 'gfx-pill-warn', label: `Còn ${days} ngày · Gần hạn`, alert: true };
    return { days, tone: 'accent', cls: 'gfx-pill-accent', label: `Còn ${days} ngày`, alert: false };
  }

  function formatDueCountdown(dateStr, emptyText) {
    if (!dateStr) return emptyText;
    const daysLeft = daysUntil(dateStr);
    if (daysLeft === null) return `Hạn: ${dateStr}`;
    const txt = daysLeft < 0 ? `quá hạn ${-daysLeft} ngày` : daysLeft === 0 ? 'hết hạn hôm nay' : `còn ${daysLeft} ngày`;
    return `Hạn: ${fmtDateVN(dateStr)} (${txt})`;
  }

  function latestDocRecord(category) {
    const list = (data.expenses || []).filter((ex) => ex.category === category);
    if (!list.length) return null;
    const withDue = list.filter((ex) => ex.next_due_date);
    if (withDue.length) {
      return withDue.reduce((best, cur) => (cur.next_due_date > best.next_due_date ? cur : best));
    }
    return list[0];
  }

  function renderOverviewDocs() {
    const defs = [
      {
        cat: 'inspection',
        title: 'Đăng kiểm + Phí đường bộ',
        icon: '<path d="M9 11l3 3L22 4"/><path d="M21 12v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11"/>',
        emptyHint: 'Thêm kỳ đăng kiểm mới trong Cost Management để tự động nhắc hạn.'
      },
      {
        cat: 'insurance',
        title: 'Hợp đồng Bảo hiểm',
        icon: '<path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/>',
        emptyHint: 'Lưu ngày hết hạn & đính kèm hợp đồng BH (PDF/ảnh) để tra cứu nhanh.'
      }
    ];

    const alerts = [];
    let hasDanger = false;

    $('#ov-docs-grid').innerHTML = defs.map((d) => {
      const rec = latestDocRecord(d.cat);
      const dueDate = rec?.next_due_date || '';
      const st = dueStatus(dueDate);
      if (st.alert) {
        if (st.tone === 'danger') hasDanger = true;
        alerts.push(`<strong>${esc(d.title)}</strong>: ${esc(st.label)} (hạn ${esc(fmtDateVN(dueDate))})`);
      }
      const wellCls = st.tone === 'danger' ? 'icon-well icon-well-danger' : st.tone === 'warn' ? 'icon-well icon-well-warn' : 'icon-well';
      const atts = rec?.attachments || [];
      const metaLine = rec
        ? `${esc(rec.title)} · ${fmt(rec.amount_vnd || 0)} đ${rec.date ? ` (${fmtDateVN(rec.date)})` : ''}`
        : d.emptyHint;
      const attLinks = atts.length
        ? `<div class="att-pills">${atts.slice(0, 3).map((a, i) => `<a href="/api/attachments/${a.id}" target="_blank" rel="noopener" class="att-pill" title="${esc(a.filename)}">File ${i + 1}</a>`).join('')}${atts.length > 3 ? `<span class="text-xs gfx-muted">+${atts.length - 3}</span>` : ''}</div>`
        : '';
      return `<div class="gfx-surface stack-sm" style="border-color:${st.tone === 'danger' ? 'var(--gfx-danger)' : st.tone === 'warn' ? 'var(--gfx-warn)' : 'var(--gfx-line)'};">
        <div class="flex-between">
          <span class="flex-row" style="min-width:0;">
            <span class="${wellCls}" aria-hidden="true"><svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">${d.icon}</svg></span>
            <strong class="text-sm">${esc(d.title)}</strong>
          </span>
          <span class="gfx-pill ${st.cls} gfx-num">${esc(st.label)}</span>
        </div>
        <div class="flex-between text-xs">
          <span class="gfx-muted">Hạn kế tiếp: <strong class="gfx-num" style="color:${st.tone === 'danger' ? 'var(--gfx-danger)' : st.tone === 'warn' ? 'var(--gfx-warn)' : 'var(--gfx-text)'};">${dueDate ? esc(fmtDateVN(dueDate)) : '--'}</strong></span>
          <button type="button" class="gfx-btn" style="padding:3px 9px;" data-jump-cost="${d.cat}">${rec ? 'Xem / Cập nhật' : 'Thêm ngay'}</button>
        </div>
        <p class="text-xs gfx-muted">${metaLine}</p>
        ${attLinks}
      </div>`;
    }).join('');

    $$('[data-jump-cost]').forEach((b) => b.addEventListener('click', () => {
      activeCostTab = b.dataset.jumpCost;
      renderFuel();
      selectPanel('fuel');
    }));

    const banner = $('#ov-expiry-alert');
    if (alerts.length) {
      banner.className = `gfx-alert-banner ${hasDanger ? 'gfx-alert-danger' : 'gfx-alert-warn'}`;
      banner.innerHTML = `
        <div class="flex-row" style="min-width:0; flex:1;">
          <span class="icon-well ${hasDanger ? 'icon-well-danger' : 'icon-well-warn'}" aria-hidden="true">
            <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M10.29 3.86 1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z"/><line x1="12" y1="9" x2="12" y2="13"/><line x1="12" y1="17" x2="12.01" y2="17"/></svg>
          </span>
          <div class="text-xs" style="line-height:1.45;">
            <strong style="color:${hasDanger ? 'var(--gfx-danger)' : 'var(--gfx-warn)'};display:block;font-size:13px;">${hasDanger ? 'Cảnh báo giấy tờ xe đã/sắp hết hạn' : 'Nhắc lịch gia hạn giấy tờ xe'}</strong>
            <span>${alerts.join(' · ')}</span>
          </div>
        </div>
        <button type="button" class="gfx-btn" id="btn-alert-goto-cost">Mở Cost Management</button>`;
      banner.hidden = false;
      $('#btn-alert-goto-cost')?.addEventListener('click', () => {
        activeCostTab = latestDocRecord('inspection') && dueStatus(latestDocRecord('inspection').next_due_date).alert ? 'inspection' : 'insurance';
        renderFuel();
        selectPanel('fuel');
      });
    } else {
      banner.hidden = true;
      banner.innerHTML = '';
    }
  }

  function isoDate(d) {
    const p = (n) => String(n).padStart(2, '0');
    return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}`;
  }

  function applyCostPreset(range) {
    const now = new Date();
    const y = now.getFullYear(), m = now.getMonth();
    costFilter.range = range;
    if (range === 'all') { costFilter.from = ''; costFilter.to = ''; }
    else if (range === 'this_month') {
      costFilter.from = isoDate(new Date(y, m, 1));
      costFilter.to = isoDate(new Date(y, m + 1, 0));
    } else if (range === 'last_month') {
      costFilter.from = isoDate(new Date(y, m - 1, 1));
      costFilter.to = isoDate(new Date(y, m, 0));
    } else if (range === 'this_quarter') {
      const q = Math.floor(m / 3) * 3;
      costFilter.from = isoDate(new Date(y, q, 1));
      costFilter.to = isoDate(new Date(y, q + 3, 0));
    } else if (range === 'this_year') {
      costFilter.from = `${y}-01-01`;
      costFilter.to = `${y}-12-31`;
    }
    $('#cm-filter-from').value = costFilter.from;
    $('#cm-filter-to').value = costFilter.to;
  }

  function matchesCostFilter(dateStr, text) {
    if (costFilter.from && (!dateStr || dateStr < costFilter.from)) return false;
    if (costFilter.to && (!dateStr || dateStr > costFilter.to)) return false;
    if (costFilter.q && !(text || '').toLowerCase().includes(costFilter.q)) return false;
    return true;
  }

  function renderFuel() {
    const allFillups = data.fillups || [];
    const allExpenses = data.expenses || [];
    const fillups = allFillups.filter((f) =>
      matchesCostFilter(f.date, `đổ xăng nhiên liệu ${f.note || ''} ${f.date}`));
    const expenses = allExpenses.filter((ex) => {
      const attNames = (ex.attachments || []).map((a) => a.filename).join(' ');
      return matchesCostFilter(ex.date, `${ex.title || ''} ${ex.note || ''} ${attNames} ${ex.attachment_name || ''} ${COST_META[ex.category]?.label || ''}`);
    });

    const sum = { fuel: 0, toll: 0, maintenance: 0, replacement: 0, inspection: 0, insurance: 0 };
    fillups.forEach((f) => { sum.fuel += Math.round(f.actual_l * f.price_vnd); });
    // Expiry countdown always reflects latest record overall (even when filtering past months)
    let nextInspectDue = '';
    let nextInsureDue = '';
    allExpenses.forEach((ex) => {
      if (ex.category === 'inspection' && ex.next_due_date && (!nextInspectDue || ex.next_due_date > nextInspectDue)) nextInspectDue = ex.next_due_date;
      if (ex.category === 'insurance' && ex.next_due_date && (!nextInsureDue || ex.next_due_date > nextInsureDue)) nextInsureDue = ex.next_due_date;
    });
    expenses.forEach((ex) => {
      if (sum[ex.category] !== undefined) sum[ex.category] += Number(ex.amount_vnd || 0);
    });
    const grand = Object.values(sum).reduce((a, b) => a + b, 0);
    const totalItems = fillups.length + expenses.length;

    $$('[data-cost-range]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.costRange === costFilter.range)));
    $('#cm-filter-cat').value = activeCostTab;
    const rangeLabel = (costFilter.from || costFilter.to) ? `${costFilter.from || '...'} → ${costFilter.to || '...'}` : 'Toàn bộ thời gian';
    const catLabel = activeCostTab === 'all' ? 'Tất cả hạng mục' : (COST_META[activeCostTab]?.label || activeCostTab);
    $('#cm-filter-meta').textContent = `${rangeLabel} · ${catLabel} · ${totalItems} mục`;

    $('#cm-total').textContent = fmt(grand);
    $('#cm-total-sub').textContent = `${totalItems} khoản chi đã ghi`;
    $('#cm-fuel').textContent = fmt(sum.fuel);
    $('#cm-fuel-sub').textContent = `${fillups.length} lần đổ · k = ${data.settings.fuel_factor_k.toFixed(2)}`;
    $('#cm-toll').textContent = fmt(sum.toll);
    $('#cm-maint').textContent = fmt(sum.maintenance);
    $('#cm-replace').textContent = fmt(sum.replacement);
    $('#cm-inspect').textContent = fmt(sum.inspection);
    $('#cm-inspect-due').textContent = formatDueCountdown(nextInspectDue, 'Chưa lưu hạn đăng kiểm');
    $('#cm-insurance').textContent = fmt(sum.insurance);
    $('#cm-insurance-due').textContent = formatDueCountdown(nextInsureDue, 'Chưa lưu hạn bảo hiểm');

    // Active sub-tab visibility
    $$('[data-cost-tab]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.costTab === activeCostTab)));
    const isAll = activeCostTab === 'all';
    const isFuel = activeCostTab === 'fuel';
    const isToll = activeCostTab === 'toll';
    $('#cm-breakdown-card').hidden = !isAll;
    $('#cm-fuel-section').hidden = !isFuel;
    $('#cm-fuel-table-card').hidden = !isFuel;
    $('#cm-toll-import-card').hidden = !isToll;
    $('#cm-expense-section').hidden = isAll || isFuel;
    $('#cm-ledger-card').hidden = isFuel;

    if (!isAll && !isFuel) {
      $('#exp-cat').value = activeCostTab;
      $('#exp-due-wrap').hidden = !DUE_CATS.includes(activeCostTab);
      $('#exp-file-wrap').hidden = !ATTACH_CATS.includes(activeCostTab);
      $('#exp-form-title').textContent = `Thêm khoản ${COST_META[activeCostTab]?.label || 'chi phí'}`;
    }

    // Breakdown stacked bar
    const cats = ['fuel', 'toll', 'maintenance', 'replacement', 'inspection', 'insurance'];
    if (grand > 0) {
      $('#cm-breakdown-bar').innerHTML = cats.filter((c) => sum[c] > 0).map((c) => {
        const pct = (sum[c] / grand) * 100;
        return `<div class="flash-seg" style="width:${pct.toFixed(2)}%;background:${COST_META[c].color};color:#04151e;" title="${COST_META[c].label}: ${fmt(sum[c])} đ (${pct.toFixed(1)}%)">${pct >= 10 ? Math.round(pct) + '%' : ''}</div>`;
      }).join('');
      $('#cm-breakdown-legend').innerHTML = cats.map((c) => {
        const pct = Math.round((sum[c] / grand) * 100);
        return `<span class="flex-row" style="gap:5px;"><span style="width:10px;height:10px;border-radius:3px;background:${COST_META[c].color};display:inline-block;"></span>${COST_META[c].label}: <strong class="gfx-num" style="color:var(--gfx-text);">${pct}%</strong></span>`;
      }).join('');
      $('#cm-breakdown-meta').textContent = `Tổng ${fmt(grand)} đ`;
    } else {
      $('#cm-breakdown-bar').innerHTML = '<div class="flash-seg" style="width:100%;background:var(--gfx-elevated);color:var(--gfx-muted);">Chưa có dữ liệu chi phí</div>';
      $('#cm-breakdown-legend').innerHTML = '';
      $('#cm-breakdown-meta').textContent = '0 đ';
    }

    // Fuel card & table
    const lp = latestFuelPrice();
    $('#fuel-k-cur').textContent = data.settings.fuel_factor_k.toFixed(2);
    $('#fuel-price-cur').textContent = `${fmt(lp.price)} đ/L`;
    const today = isoDate(new Date());
    $('#fu-date').value = $('#fu-date').value || today;
    $('#exp-date').value = $('#exp-date').value || today;
    if (!$('#fu-price').dataset.touched) $('#fu-price').value = String(lp.price);
    updateFuelCalcPreview();

    $('#fuel-tbody').innerHTML = fillups.length ? fillups.map((f) => {
      const hasMaf = Number(f.maf_l) > 0;
      const hasDist = Number(f.distance_km) > 0;
      const kTxt = hasMaf ? (f.actual_l / f.maf_l).toFixed(2) : '--';
      const l100Txt = hasDist ? `${fmt((f.actual_l / f.distance_km) * 100, 1)} L/100` : '--';
      const volTxt = hasMaf ? `${fmt(f.actual_l, 2)} / ${fmt(f.maf_l, 2)} L` : `${fmt(f.actual_l, 2)} L <span class="text-xs gfx-muted">(nhanh)</span>`;
      const bill = Math.round(f.actual_l * f.price_vnd);
      return `<tr><th scope="row">${esc(f.date)}</th><td data-label="ODO" class="text-right">${f.odo_km > 0 ? fmt(f.odo_km) : '--'}</td><td data-label="Quãng đường" class="text-right">${hasDist ? fmt(f.distance_km, 1) + ' km' : '--'}</td><td data-label="Thực / BRVD" class="text-right">${volTxt}</td><td data-label="Hệ số k" class="text-right gfx-accent font-bold">${kTxt}</td><td data-label="Tiêu hao" class="text-right">${l100Txt}</td><td data-label="Thành tiền" class="text-right font-bold">${fmt(bill)} đ</td><td data-label="Xóa" class="text-right"><button type="button" class="gfx-btn gfx-btn-danger" data-del-fillup="${f.id}">Xóa</button></td></tr>`;
    }).join('') : '<tr><td colspan="8" class="gfx-muted">Chưa có lần đổ xăng nào được lưu.</td></tr>';

    // Unified ledger table
    const ledger = [];
    if (isAll) {
      fillups.forEach((f) => ledger.push({
        kind: 'fillup', id: f.id, cat: 'fuel', date: f.date,
        title: `Đổ xăng ${fmt(f.actual_l, 2)} L (${fmt(f.price_vnd)} đ/L)` + (f.note ? ` — ${f.note}` : ''),
        odo: f.odo_km, amount: Math.round(f.actual_l * f.price_vnd), due: '', attachments: []
      }));
    }
    expenses.forEach((ex) => {
      if (isAll || ex.category === activeCostTab) {
        ledger.push({
          kind: 'expense', id: ex.id, cat: ex.category, date: ex.date,
          title: ex.title + (ex.note ? ` — ${ex.note}` : ''), odo: ex.odo_km,
          amount: Number(ex.amount_vnd || 0), due: ex.next_due_date || '',
          attachments: Array.isArray(ex.attachments) ? ex.attachments : []
        });
      }
    });
    ledger.sort((a, b) => (b.date || '').localeCompare(a.date || '') || b.id - a.id);

    $('#ledger-cap').textContent = isAll ? 'Sổ chi phí Honda BR-V (tất cả khoản chi)' : `Lịch sử ${COST_META[activeCostTab]?.label || ''}`;
    $('#ledger-tbody').innerHTML = ledger.length ? ledger.map((r) => {
      const meta = COST_META[r.cat] || { label: r.cat, pill: '' };
      const delAttr = r.kind === 'fillup' ? `data-del-fillup="${r.id}"` : `data-del-exp="${r.id}"`;
      const dueHtml = r.due ? `<br/><span class="text-xs gfx-warn">Hạn kế: ${esc(fmtDateVN(r.due))}</span>` : '';
      let fileHtml = '<span class="gfx-muted text-xs">--</span>';
      if (r.kind === 'expense' && ATTACH_CATS.includes(r.cat)) {
        const atts = r.attachments || [];
        const pills = atts.slice(0, 2).map((a, i) => `<a href="/api/attachments/${a.id}" target="_blank" rel="noopener" class="att-pill" title="${esc(a.filename)}">${esc(a.filename.length > 14 ? 'File ' + (i + 1) : a.filename)}</a>`).join('');
        const more = atts.length > 2 ? `<span class="text-xs gfx-muted">+${atts.length - 2}</span>` : '';
        const btnLabel = atts.length ? `Quản lý (${atts.length}/${MAX_ATT_FILES})` : `+ File (0/${MAX_ATT_FILES})`;
        fileHtml = `<div class="att-pills">${pills}${more}<button type="button" class="gfx-btn" style="padding:2px 8px;" data-manage-att="${r.id}">${btnLabel}</button></div>`;
      }
      return `<tr><th scope="row">${esc(r.date)}</th><td data-label="Nhóm"><span class="gfx-pill ${meta.pill}">${esc(meta.label)}</span></td><td data-label="Nội dung">${esc(r.title)}${dueHtml}</td><td data-label="File">${fileHtml}</td><td data-label="ODO" class="text-right">${r.odo ? fmt(r.odo) + ' km' : '--'}</td><td data-label="Số tiền" class="text-right font-bold">${fmt(r.amount)} đ</td><td data-label="Xóa" class="text-right"><button type="button" class="gfx-btn gfx-btn-danger" ${delAttr}>Xóa</button></td></tr>`;
    }).join('') : '<tr><td colspan="7" class="gfx-muted">Chưa có khoản chi nào trong mục này.</td></tr>';

    $$('[data-manage-att]').forEach((b) => b.addEventListener('click', () => openAttDialog(Number(b.dataset.manageAtt))));

    $$('[data-del-fillup]').forEach((b) => b.addEventListener('click', async () => {
      await api(`/api/fuel/fillups/${b.dataset.delFillup}`, { method: 'DELETE' });
      toast('Đã xóa hóa đơn đổ xăng.');
      refresh();
    }));
    $$('[data-del-exp]').forEach((b) => b.addEventListener('click', async () => {
      await api(`/api/expenses/${b.dataset.delExp}`, { method: 'DELETE' });
      toast('Đã xóa khoản chi phí.');
      refresh();
    }));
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
    const g = data.gps || {};
    if ($('#gps-status-pill')) $('#gps-status-pill').textContent = `${fmt(g.point_count || 0)} điểm`;
    if ($('#gps-webhook-url')) $('#gps-webhook-url').textContent = `${window.location.origin}${g.webhook_path || '/api/v1/gps/owntracks'}`;
    if ($('#gps-token') && !gpsTokenRevealed) $('#gps-token').textContent = g.masked_token || '--';
    if ($('#gps-last-at')) $('#gps-last-at').textContent = g.latest_tst ? `Điểm gần nhất: ${fmtEpochLocal(g.latest_tst)}` : 'Chưa nhận điểm GPS nào từ OwnTracks';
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
    } catch (e) { $('#log-viewer').textContent = e.message; }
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
      if ($('#dialog-att').open && activeAttExpenseId !== null) renderAttDialog();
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
    } catch (err) { $('#login-error').textContent = err.message; $('#login-error').hidden = false; }
  });
  $$('[data-action="logout"]').forEach((b) => b.addEventListener('click', async () => {
    closeMobileMore();
    await fetch('/api/auth/logout', { method: 'POST' });
    showLogin();
  }));
  $$('[data-action="refresh"]').forEach((b) => b.addEventListener('click', () => {
    closeMobileMore();
    refresh();
  }));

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
  $$('[data-cal-mode]').forEach((b) => b.addEventListener('click', () => {
    const next = b.dataset.calMode;
    if (next === tripCalMode) return;
    tripCalMode = next;
    renderJourneys();
  }));
  $('#btn-cal-prev')?.addEventListener('click', () => {
    tripCalInitialized = true;
    if (tripCalMode === 'month') {
      tripCalYear -= 1;
    } else {
      tripCalMonth -= 1;
      if (tripCalMonth < 0) { tripCalMonth = 11; tripCalYear -= 1; }
    }
    renderJourneys();
  });
  $('#btn-cal-next')?.addEventListener('click', () => {
    tripCalInitialized = true;
    if (tripCalMode === 'month') {
      tripCalYear += 1;
    } else {
      tripCalMonth += 1;
      if (tripCalMonth > 11) { tripCalMonth = 0; tripCalYear += 1; }
    }
    renderJourneys();
  });
  $('#btn-cal-today')?.addEventListener('click', () => {
    const now = new Date();
    tripCalInitialized = true;
    tripCalYear = now.getFullYear();
    tripCalMonth = now.getMonth();
    renderJourneys();
  });
  $('#trip-edit-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    await api(`/api/trips/${selectedTripId}`, { method: 'PATCH', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ name: $('#trip-name').value, note: $('#trip-note').value }) });
    $('#dialog-trip').close();
    toast(`Đã lưu chuyến #${selectedTripId}.`);
    refresh();
  });

  $$('[data-cost-tab]').forEach((b) => b.addEventListener('click', () => {
    activeCostTab = b.dataset.costTab;
    renderFuel();
  }));
  $$('[data-cost-range]').forEach((b) => b.addEventListener('click', () => {
    applyCostPreset(b.dataset.costRange);
    renderFuel();
  }));
  $('#cm-filter-from').addEventListener('change', (e) => {
    costFilter.from = e.target.value;
    costFilter.range = 'custom';
    renderFuel();
  });
  $('#cm-filter-to').addEventListener('change', (e) => {
    costFilter.to = e.target.value;
    costFilter.range = 'custom';
    renderFuel();
  });
  $('#cm-filter-cat').addEventListener('change', (e) => {
    activeCostTab = e.target.value;
    renderFuel();
  });
  $('#cm-filter-q').addEventListener('input', (e) => {
    costFilter.q = (e.target.value || '').trim().toLowerCase();
    renderFuel();
  });
  $('#btn-cost-reset-filter').addEventListener('click', () => {
    activeCostTab = 'all';
    costFilter = { range: 'all', from: '', to: '', q: '' };
    $('#cm-filter-from').value = '';
    $('#cm-filter-to').value = '';
    $('#cm-filter-q').value = '';
    renderFuel();
  });
  $('#exp-cat').addEventListener('change', (e) => {
    const val = e.target.value;
    $('#exp-due-wrap').hidden = !DUE_CATS.includes(val);
    $('#exp-file-wrap').hidden = !ATTACH_CATS.includes(val);
  });

  $('#btn-ov-goto-cost').addEventListener('click', () => {
    activeCostTab = 'all';
    renderFuel();
    selectPanel('fuel');
  });

  $('#exp-file').addEventListener('change', (e) => {
    const files = Array.from(e.target.files || []);
    const hint = $('#exp-file-hint');
    if (!files.length) {
      hint.className = 'text-xs gfx-muted';
      hint.textContent = 'Chọn nhiều file PDF, JPG, PNG cùng lúc hoặc bổ sung sau ở bảng.';
      return;
    }
    const tooBig = files.find((f) => f.size > MAX_ATT_BYTES);
    if (files.length > MAX_ATT_FILES) {
      hint.className = 'text-xs gfx-danger';
      hint.textContent = `Đã chọn ${files.length} file — vượt quá tối đa ${MAX_ATT_FILES} file/mục.`;
    } else if (tooBig) {
      hint.className = 'text-xs gfx-danger';
      hint.textContent = `File "${tooBig.name}" vượt quá giới hạn 10 MB.`;
    } else {
      hint.className = 'text-xs gfx-accent';
      hint.textContent = `Đã chọn ${files.length}/${MAX_ATT_FILES} file sẵn sàng tải lên.`;
    }
  });

  function renderAttDialog() {
    const ex = (data?.expenses || []).find((x) => x.id === activeAttExpenseId);
    if (!ex) { $('#dialog-att').close(); activeAttExpenseId = null; return; }
    const atts = Array.isArray(ex.attachments) ? ex.attachments : [];
    const remain = Math.max(0, MAX_ATT_FILES - atts.length);
    $('#att-dlg-meta').textContent = `${COST_META[ex.category]?.label || ex.category} · ${fmtDateVN(ex.date)}`;
    $('#att-dlg-title').textContent = ex.title;
    $('#att-dlg-slots').textContent = `Đang có ${atts.length}/${MAX_ATT_FILES} file · còn thêm được ${remain}`;
    $('#att-dlg-err').hidden = true;
    $('#att-dlg-list').innerHTML = atts.length ? atts.map((a) => `
      <div class="att-item">
        <div style="min-width:0; flex:1;">
          <div class="att-item-name" title="${esc(a.filename)}">${esc(a.filename)}</div>
          <div class="text-xs gfx-muted gfx-num">${fmtBytes(a.size_bytes || 0)}</div>
        </div>
        <div class="flex-row" style="flex-shrink:0;">
          <a href="/api/attachments/${a.id}" target="_blank" rel="noopener" class="gfx-btn" style="text-decoration:none;padding:4px 10px;">Xem</a>
          <button type="button" class="gfx-btn gfx-btn-danger" style="padding:4px 10px;" data-del-att="${a.id}">Xóa</button>
        </div>
      </div>`).join('') : '<p class="text-xs gfx-muted">Chưa có file đính kèm nào cho khoản chi này.</p>';

    $$('[data-del-att]').forEach((b) => b.addEventListener('click', async () => {
      try {
        await api(`/api/attachments/${b.dataset.delAtt}`, { method: 'DELETE' });
        toast('Đã xóa file đính kèm.');
        refresh();
      } catch (err) {
        $('#att-dlg-err').textContent = err.message;
        $('#att-dlg-err').hidden = false;
      }
    }));

    $('#att-upload-input').disabled = remain === 0;
    $('#btn-att-upload').disabled = remain === 0;
  }

  function openAttDialog(expenseId) {
    activeAttExpenseId = expenseId;
    $('#att-upload-input').value = '';
    renderAttDialog();
    $('#dialog-att').showModal();
  }

  $('#dialog-att').addEventListener('close', () => { activeAttExpenseId = null; });
  $('#att-upload-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    if (activeAttExpenseId === null) return;
    const files = Array.from($('#att-upload-input').files || []);
    if (!files.length) {
      $('#att-dlg-err').textContent = 'Hãy chọn ít nhất 1 file (PDF, JPG, PNG).';
      $('#att-dlg-err').hidden = false;
      return;
    }
    const ex = (data?.expenses || []).find((x) => x.id === activeAttExpenseId);
    const curCount = (ex?.attachments || []).length;
    if (curCount + files.length > MAX_ATT_FILES) {
      $('#att-dlg-err').textContent = `Tối đa ${MAX_ATT_FILES} file/mục (đang có ${curCount}, còn thêm được ${Math.max(0, MAX_ATT_FILES - curCount)}).`;
      $('#att-dlg-err').hidden = false;
      return;
    }
    const tooBig = files.find((f) => f.size > MAX_ATT_BYTES);
    if (tooBig) {
      $('#att-dlg-err').textContent = `File "${tooBig.name}" vượt quá 10 MB.`;
      $('#att-dlg-err').hidden = false;
      return;
    }
    $('#att-dlg-err').hidden = true;
    $('#btn-att-upload').disabled = true;
    try {
      const fd = new FormData();
      files.forEach((f) => fd.append('files', f));
      const res = await api(`/api/expenses/${activeAttExpenseId}/attachments`, { method: 'POST', body: fd });
      $('#att-upload-input').value = '';
      toast(`Đã tải lên <strong>${res.added}</strong> file (${res.total}/${MAX_ATT_FILES}).`);
      await refresh();
    } catch (err) {
      $('#att-dlg-err').textContent = err.message;
      $('#att-dlg-err').hidden = false;
    } finally {
      renderAttDialog();
    }
  });

  $('#expense-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const cat = $('#exp-cat').value;
      const files = Array.from($('#exp-file').files || []);
      if (ATTACH_CATS.includes(cat)) {
        if (files.length > MAX_ATT_FILES) {
          toast(`Tối đa ${MAX_ATT_FILES} file cho mỗi mục chi phí.`, true);
          return;
        }
        const tooBig = files.find((f) => f.size > MAX_ATT_BYTES);
        if (tooBig) {
          toast(`File "${esc(tooBig.name)}" vượt quá giới hạn 10 MB.`, true);
          return;
        }
      }
      const fd = new FormData();
      fd.append('category', cat);
      fd.append('date', $('#exp-date').value);
      fd.append('title', $('#exp-title').value);
      fd.append('amount_vnd', $('#exp-amount').value);
      fd.append('odo_km', $('#exp-odo').value.trim());
      fd.append('next_due_date', DUE_CATS.includes(cat) ? $('#exp-due').value : '');
      fd.append('note', $('#exp-note').value);
      if (ATTACH_CATS.includes(cat)) files.forEach((f) => fd.append('files', f));
      const res = await api('/api/expenses', { method: 'POST', body: fd });
      $('#exp-title').value = '';
      $('#exp-amount').value = '';
      $('#exp-note').value = '';
      $('#exp-file').value = '';
      $('#exp-file-hint').className = 'text-xs gfx-muted';
      $('#exp-file-hint').textContent = 'Chọn nhiều file PDF, JPG, PNG cùng lúc hoặc bổ sung sau ở bảng.';
      toast(`Đã lưu khoản chi vào SQLite${res.attachment_count ? ` (${res.attachment_count} file)` : ''}.`);
      refresh();
    } catch (err) { toast(esc(err.message), true); }
  });

  // Fuel live auto-calc & 1-click autofill from synced trips
  $('#fu-amount').addEventListener('input', updateFuelCalcPreview);
  $('#fu-price').addEventListener('input', () => { $('#fu-price').dataset.touched = '1'; updateFuelCalcPreview(); });
  $('#fu-maf').addEventListener('input', updateFuelCalcPreview);
  $('#btn-autofill-maf').addEventListener('click', () => {
    const lastDate = data.fillups?.[0]?.date || '';
    const sumL = (data.trips || []).reduce((acc, t) => {
      const tDate = (t.recorded_at || '').slice(0, 10);
      if (!lastDate || tDate > lastDate) return acc + ((t.flags & 1) ? t.fuel_ml / 1000 : 0);
      return acc;
    }, 0);
    if (sumL <= 0) { toast('Chưa có chuyến đi mới có dữ liệu xăng BRVD.', true); return; }
    $('#fu-maf').value = sumL.toFixed(2);
    updateFuelCalcPreview();
    toast(`Đã điền tổng <strong>${sumL.toFixed(2)} L</strong> từ các chuyến đi BRVD.`);
  });

  $('#fillup-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const res = await api('/api/fuel/fillups', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          date: $('#fu-date').value, odo_km: +$('#fu-odo').value, distance_km: +$('#fu-km').value,
          amount_vnd: +$('#fu-amount').value, maf_l: +$('#fu-maf').value, price_vnd: +$('#fu-price').value,
          apply_factor: $('#fu-apply').checked
        })
      });
      $('#fu-amount').value = '';
      toast(`Đã lưu hóa đơn (${res.actual_l.toFixed(2)} L · k = ${res.fuel_factor_k.toFixed(2)}).`);
      refresh();
    } catch (err) { toast(esc(err.message), true); }
  });

  // Toll CSV / Excel preview & import
  $('#btn-toll-preview').addEventListener('click', async () => {
    const file = $('#toll-import-file').files[0];
    if (!file) { toast('Hãy chọn file .csv hoặc .xlsx trước.', true); return; }
    try {
      const fd = new FormData();
      fd.append('file', file);
      const res = await api('/api/expenses/toll/preview', { method: 'POST', body: fd });
      tollPreviewRows = (res.rows || []).filter((r) => r.status === 'new');
      $('#toll-import-summary').hidden = false;
      $('#toll-import-summary').textContent = `Tìm thấy ${res.new_count} dòng mới · ${res.duplicate_count} trùng (bỏ qua) · ${res.error_count} lỗi.`;
      $('#toll-preview-wrap').hidden = false;
      $('#toll-preview-tbody').innerHTML = (res.rows || []).map((r) => {
        const pill = r.status === 'new' ? '<span class="gfx-pill gfx-pill-accent">Mới</span>'
          : r.status === 'duplicate' ? '<span class="gfx-pill">Trùng</span>'
          : `<span class="gfx-pill gfx-pill-danger">${esc(r.error)}</span>`;
        return `<tr><th scope="row">${r.row}</th><td data-label="Ngày giờ">${esc(r.date_display)}</td><td data-label="Trạm">${esc(r.title)}</td><td data-label="Số tiền" class="text-right">${fmt(r.amount_vnd)} đ</td><td data-label="Trạng thái">${pill}</td></tr>`;
      }).join('');
      $('#btn-toll-commit').hidden = tollPreviewRows.length === 0;
      $('#btn-toll-commit').textContent = `Nhập ${tollPreviewRows.length} dòng hợp lệ`;
    } catch (err) { toast(esc(err.message), true); }
  });
  $('#btn-toll-commit').addEventListener('click', async () => {
    if (!tollPreviewRows.length) return;
    try {
      const res = await api('/api/expenses/toll/import', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ rows: tollPreviewRows })
      });
      tollPreviewRows = [];
      $('#btn-toll-commit').hidden = true;
      $('#toll-preview-wrap').hidden = true;
      $('#toll-import-file').value = '';
      $('#toll-import-summary').hidden = true;
      toast(`Đã nhập <strong>${res.inserted}</strong> khoản phí đường bộ (bỏ qua ${res.skipped} trùng).`);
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

  $('#btn-reveal-gps-token')?.addEventListener('click', async () => {
    if (!gpsTokenRevealed) {
      const res = await api('/api/gps/token');
      $('#gps-token').textContent = res.token;
      $('#btn-reveal-gps-token').textContent = 'Ẩn';
      gpsTokenRevealed = true;
    } else {
      $('#gps-token').textContent = data.gps?.masked_token || '--';
      $('#btn-reveal-gps-token').textContent = 'Hiện';
      gpsTokenRevealed = false;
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
    } finally { $('#btn-submit-ota').disabled = false; }
  });

  // Quick Add Fuel (from left sidebar or mobile topbar)
  $('#btn-quick-fuel').addEventListener('click', openQuickFuelDialog);
  $('#btn-quick-fuel-mobile').addEventListener('click', openQuickFuelDialog);
  $$('[data-qf-preset]').forEach((b) => b.addEventListener('click', () => {
    $('#qf-amount').value = b.dataset.qfPreset;
    updateQuickFuelPreview();
  }));
  $('#qf-amount').addEventListener('input', updateQuickFuelPreview);
  $('#qf-price').addEventListener('input', updateQuickFuelPreview);
  $('#qf-maf').addEventListener('input', updateQuickFuelPreview);
  $('#btn-qf-autofill-maf').addEventListener('click', () => {
    const sumL = computeBrvdFuelSinceLast();
    if (sumL <= 0) { toast('Chưa có chuyến đi mới có dữ liệu xăng BRVD.', true); return; }
    $('#qf-maf').value = sumL.toFixed(2);
    updateQuickFuelPreview();
    toast(`Đã điền tổng <strong>${sumL.toFixed(2)} L</strong> từ các chuyến đi BRVD.`);
  });
  $('#quick-fuel-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const amount = parseFloat($('#qf-amount').value);
    const price = parseInt($('#qf-price').value, 10);
    const odoKm = Math.max(0, parseFloat($('#qf-odo').value) || 0);
    const distKm = Math.max(0, parseFloat($('#qf-km').value) || 0);
    const mafL = Math.max(0, parseFloat($('#qf-maf').value) || 0);
    if (!(amount > 0) || !(price > 0)) {
      $('#qf-err').textContent = 'Vui lòng nhập số tiền và đơn giá hợp lệ.';
      $('#qf-err').hidden = false;
      return;
    }
    $('#qf-err').hidden = true;
    $('#btn-qf-submit').disabled = true;
    try {
      const applyK = $('#qf-apply').checked && mafL > 0;
      const res = await api('/api/fuel/fillups', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          date: $('#qf-date').value || isoDate(new Date()),
          odo_km: odoKm, distance_km: distKm, maf_l: mafL,
          amount_vnd: amount, price_vnd: price,
          note: $('#qf-note').value.trim(),
          apply_factor: applyK
        })
      });
      $('#dialog-quick-fuel').close();
      const kMsg = applyK ? ` · k = ${res.fuel_factor_k.toFixed(2)}` : '';
      toast(`Đã lưu hóa đơn xăng <strong>${fmt(amount)} đ</strong> (${res.actual_l.toFixed(2)} L${kMsg}).`);
      refresh();
    } catch (err) {
      $('#qf-err').textContent = err.message;
      $('#qf-err').hidden = false;
    } finally {
      $('#btn-qf-submit').disabled = false;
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
