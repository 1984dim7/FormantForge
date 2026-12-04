import { Lang, t } from '../config/i18n';

export interface ExciterDirectionPadOptions {
  azimuthDeg: number;
  tiltDeg: number;
  onChange: (azimuthDeg: number, tiltDeg: number) => void;
  onGestureStart?: () => void;
  onGestureEnd?: () => void;
}

/**
 * Dual-View Synchronized 3D Exciter Angle Controller:
 * - Left pane (Top-Down Polar Compass): true 1:1 circular 360° Azimuth + radial Tilt
 * - Right pane (Side-Elevation Protractor): dedicated 0°..85° Tilt elevation arc
 * Dragging either pane updates both views & 3D stage exciter rig smoothly.
 */
export class ExciterDirectionPad {
  readonly el: HTMLDivElement;

  private titleEl: HTMLSpanElement;
  private readoutEl: HTMLSpanElement;
  private svg: SVGSVGElement;

  // Top-Down Polar Compass elements
  private topCaptionEl: SVGTextElement;
  private polarAzArc: SVGPathElement;
  private polarRay: SVGLineElement;
  private polarOrbGlow: SVGCircleElement;
  private polarOrb: SVGCircleElement;

  // Side-Elevation Protractor elements
  private sideCaptionEl: SVGTextElement;
  private elevSector: SVGPathElement;
  private elevShaft: SVGLineElement;
  private elevTipCone: SVGPolygonElement;
  private elevOrbGlow: SVGCircleElement;
  private elevOrb: SVGCircleElement;

  private quickBtns: Array<{ btn: HTMLButtonElement; az: number; tilt: number; key: 'btnTiltTop' | 'btnTiltAngled' | 'btnTiltGraze' }>;

  private azDeg = 0;
  private tiltDeg = 12;
  private lang: Lang = 'en';
  private dragPointerId: number | null = null;
  private dragPane: 'top' | 'side' | null = null;
  private opts: ExciterDirectionPadOptions;

  // Geometry constants in 240x124 viewBox
  private static readonly COMP_CX = 62;
  private static readonly COMP_CY = 66;
  private static readonly COMP_R = 44;

  private static readonly ELEV_OX = 144;
  private static readonly ELEV_OY = 104;
  private static readonly ELEV_R = 72;
  private static readonly MAX_TILT = 85;

  constructor(opts: ExciterDirectionPadOptions) {
    this.opts = opts;
    this.azDeg = this.normAz(opts.azimuthDeg);
    this.tiltDeg = this.clampTilt(opts.tiltDeg);

    this.el = document.createElement('div');
    this.el.className = 'ff-dir3d-pad';

    const head = document.createElement('div');
    head.className = 'ff-dir3d-head';
    this.titleEl = document.createElement('span');
    this.titleEl.className = 'ff-field-label';
    this.readoutEl = document.createElement('span');
    this.readoutEl.className = 'ff-dir3d-readout';
    head.append(this.titleEl, this.readoutEl);

    const NS = 'http://www.w3.org/2000/svg';
    this.svg = document.createElementNS(NS, 'svg');
    this.svg.setAttribute('viewBox', '0 0 240 124');
    this.svg.setAttribute('class', 'ff-dir3d-svg');
    this.svg.setAttribute('role', 'slider');
    this.svg.setAttribute('tabindex', '0');

    const defs = document.createElementNS(NS, 'defs');
    defs.innerHTML =
      `<radialGradient id="ff-compass-well" cx="50%" cy="50%" r="55%">` +
      `<stop offset="0%" stop-color="#38e8f8" stop-opacity="0.14"/>` +
      `<stop offset="70%" stop-color="#111927" stop-opacity="0.55"/>` +
      `<stop offset="100%" stop-color="#06080c" stop-opacity="0.9"/>` +
      `</radialGradient>`;
    this.svg.appendChild(defs);

    // Subtle vertical divider separating Top Polar vs Side Elevation panes
    const splitLine = document.createElementNS(NS, 'line');
    splitLine.setAttribute('x1', '124');
    splitLine.setAttribute('y1', '10');
    splitLine.setAttribute('x2', '124');
    splitLine.setAttribute('y2', '114');
    splitLine.setAttribute('stroke', 'rgba(255,255,255,0.08)');
    splitLine.setAttribute('stroke-width', '1');
    this.svg.appendChild(splitLine);

    const mkCaption = (x: string, y: string) => {
      const el = document.createElementNS(NS, 'text');
      el.setAttribute('x', x);
      el.setAttribute('y', y);
      el.setAttribute('text-anchor', 'middle');
      el.setAttribute('fill', 'rgba(154, 163, 178, 0.72)');
      el.setAttribute('font-size', '7.6');
      el.setAttribute('font-weight', '600');
      el.setAttribute('letter-spacing', '0.03em');
      return el;
    };
    this.topCaptionEl = mkCaption('62', '13');
    this.sideCaptionEl = mkCaption('182', '13');
    this.svg.append(this.topCaptionEl, this.sideCaptionEl);

    // === LEFT PANE: Top-Down 360° Polar Compass ===
    const { COMP_CX, COMP_CY, COMP_R } = ExciterDirectionPad;
    const compBg = document.createElementNS(NS, 'circle');
    compBg.setAttribute('cx', String(COMP_CX));
    compBg.setAttribute('cy', String(COMP_CY));
    compBg.setAttribute('r', String(COMP_R));
    compBg.setAttribute('fill', 'url(#ff-compass-well)');
    compBg.setAttribute('stroke', 'rgba(148, 174, 208, 0.28)');
    compBg.setAttribute('stroke-width', '1.15');
    this.svg.appendChild(compBg);

    for (const frac of [0.35, 0.7]) {
      const ring = document.createElementNS(NS, 'circle');
      ring.setAttribute('cx', String(COMP_CX));
      ring.setAttribute('cy', String(COMP_CY));
      ring.setAttribute('r', (COMP_R * frac).toFixed(1));
      ring.setAttribute('fill', 'none');
      ring.setAttribute('stroke', 'rgba(148, 174, 208, 0.16)');
      ring.setAttribute('stroke-width', '0.85');
      ring.setAttribute('stroke-dasharray', '2 2.5');
      this.svg.appendChild(ring);
    }

    const cross = document.createElementNS(NS, 'path');
    cross.setAttribute(
      'd',
      `M${COMP_CX - COMP_R},${COMP_CY} H${COMP_CX + COMP_R} M${COMP_CX},${COMP_CY - COMP_R} V${COMP_CY + COMP_R}`
    );
    cross.setAttribute('stroke', 'rgba(148, 174, 208, 0.14)');
    cross.setAttribute('stroke-width', '0.85');
    this.svg.appendChild(cross);

    this.polarAzArc = document.createElementNS(NS, 'path');
    this.polarAzArc.setAttribute('fill', 'none');
    this.polarAzArc.setAttribute('stroke', '#38e8f8');
    this.polarAzArc.setAttribute('stroke-width', '2.2');
    this.polarAzArc.setAttribute('stroke-linecap', 'round');

    const compCenterDot = document.createElementNS(NS, 'circle');
    compCenterDot.setAttribute('cx', String(COMP_CX));
    compCenterDot.setAttribute('cy', String(COMP_CY));
    compCenterDot.setAttribute('r', '3');
    compCenterDot.setAttribute('fill', '#eba84e');

    this.polarRay = document.createElementNS(NS, 'line');
    this.polarRay.setAttribute('stroke', '#38e8f8');
    this.polarRay.setAttribute('stroke-width', '2');
    this.polarRay.setAttribute('stroke-linecap', 'round');

    this.polarOrbGlow = document.createElementNS(NS, 'circle');
    this.polarOrbGlow.setAttribute('r', '8.5');
    this.polarOrbGlow.setAttribute('fill', 'rgba(56, 232, 248, 0.2)');

    this.polarOrb = document.createElementNS(NS, 'circle');
    this.polarOrb.setAttribute('r', '4.6');
    this.polarOrb.setAttribute('fill', '#38e8f8');
    this.polarOrb.setAttribute('stroke', '#f1f5f9');
    this.polarOrb.setAttribute('stroke-width', '1.3');

    this.svg.append(this.polarAzArc, compCenterDot, this.polarRay, this.polarOrbGlow, this.polarOrb);

    // === RIGHT PANE: Side-Elevation Protractor Arc (0..85° Tilt ONLY) ===
    const { ELEV_OX, ELEV_OY, ELEV_R, MAX_TILT } = ExciterDirectionPad;

    // Instrument surface line at bottom of elevation pane
    const surfLine = document.createElementNS(NS, 'line');
    surfLine.setAttribute('x1', '132');
    surfLine.setAttribute('y1', String(ELEV_OY));
    surfLine.setAttribute('x2', '228');
    surfLine.setAttribute('y2', String(ELEV_OY));
    surfLine.setAttribute('stroke', 'rgba(235, 168, 78, 0.55)');
    surfLine.setAttribute('stroke-width', '1.6');
    surfLine.setAttribute('stroke-linecap', 'round');

    // Vertical 0° normal reference guide
    const normLine = document.createElementNS(NS, 'line');
    normLine.setAttribute('x1', String(ELEV_OX));
    normLine.setAttribute('y1', String(ELEV_OY));
    normLine.setAttribute('x2', String(ELEV_OX));
    normLine.setAttribute('y2', String(ELEV_OY - ELEV_R - 4));
    normLine.setAttribute('stroke', 'rgba(148, 174, 208, 0.25)');
    normLine.setAttribute('stroke-width', '0.9');
    normLine.setAttribute('stroke-dasharray', '2.5 2.5');

    // Protractor outer arc from 0° (top) to 85° (right)
    const maxRad = (MAX_TILT * Math.PI) / 180;
    const endAx = ELEV_OX + Math.sin(maxRad) * ELEV_R;
    const endAy = ELEV_OY - Math.cos(maxRad) * ELEV_R;
    const arcTrack = document.createElementNS(NS, 'path');
    arcTrack.setAttribute('d', `M${ELEV_OX},${ELEV_OY - ELEV_R} A${ELEV_R},${ELEV_R} 0 0,1 ${endAx.toFixed(1)},${endAy.toFixed(1)}`);
    arcTrack.setAttribute('fill', 'none');
    arcTrack.setAttribute('stroke', 'rgba(148, 174, 208, 0.28)');
    arcTrack.setAttribute('stroke-width', '1.2');

    // Degree ticks along protractor
    for (const deg of [0, 30, 60, 85]) {
      const r = (deg * Math.PI) / 180;
      const x1 = ELEV_OX + Math.sin(r) * (ELEV_R - 4);
      const y1 = ELEV_OY - Math.cos(r) * (ELEV_R - 4);
      const x2 = ELEV_OX + Math.sin(r) * (ELEV_R + 3);
      const y2 = ELEV_OY - Math.cos(r) * (ELEV_R + 3);
      const tLine = document.createElementNS(NS, 'line');
      tLine.setAttribute('x1', x1.toFixed(1));
      tLine.setAttribute('y1', y1.toFixed(1));
      tLine.setAttribute('x2', x2.toFixed(1));
      tLine.setAttribute('y2', y2.toFixed(1));
      tLine.setAttribute('stroke', 'rgba(154, 163, 178, 0.5)');
      tLine.setAttribute('stroke-width', '1');
      this.svg.appendChild(tLine);
    }

    this.elevSector = document.createElementNS(NS, 'path');
    this.elevSector.setAttribute('fill', 'rgba(56, 232, 248, 0.14)');
    this.elevSector.setAttribute('stroke', 'rgba(56, 232, 248, 0.35)');
    this.elevSector.setAttribute('stroke-width', '0.8');

    const elevHitDisc = document.createElementNS(NS, 'circle');
    elevHitDisc.setAttribute('cx', String(ELEV_OX));
    elevHitDisc.setAttribute('cy', String(ELEV_OY));
    elevHitDisc.setAttribute('r', '3.6');
    elevHitDisc.setAttribute('fill', '#eba84e');

    this.elevShaft = document.createElementNS(NS, 'line');
    this.elevShaft.setAttribute('stroke', '#38e8f8');
    this.elevShaft.setAttribute('stroke-width', '2.2');
    this.elevShaft.setAttribute('stroke-linecap', 'round');

    this.elevTipCone = document.createElementNS(NS, 'polygon');
    this.elevTipCone.setAttribute('fill', '#eba84e');

    this.elevOrbGlow = document.createElementNS(NS, 'circle');
    this.elevOrbGlow.setAttribute('r', '8.5');
    this.elevOrbGlow.setAttribute('fill', 'rgba(56, 232, 248, 0.22)');

    this.elevOrb = document.createElementNS(NS, 'circle');
    this.elevOrb.setAttribute('r', '4.8');
    this.elevOrb.setAttribute('fill', '#38e8f8');
    this.elevOrb.setAttribute('stroke', '#f1f5f9');
    this.elevOrb.setAttribute('stroke-width', '1.3');

    this.svg.append(
      surfLine,
      normLine,
      arcTrack,
      this.elevSector,
      elevHitDisc,
      this.elevShaft,
      this.elevTipCone,
      this.elevOrbGlow,
      this.elevOrb
    );

    const quickRow = document.createElement('div');
    quickRow.className = 'ff-dir3d-presets';
    const presetDefs: Array<{ key: 'btnTiltTop' | 'btnTiltAngled' | 'btnTiltGraze'; az: number; tilt: number }> = [
      { key: 'btnTiltTop', az: 0, tilt: 0 },
      { key: 'btnTiltAngled', az: 35, tilt: 35 },
      { key: 'btnTiltGraze', az: 90, tilt: 75 }
    ];
    this.quickBtns = presetDefs.map((d) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'ff-btn ff-btn-sm ff-dir3d-preset-btn';
      btn.addEventListener('click', () => {
        this.opts.onGestureStart?.();
        this.azDeg = d.az;
        this.tiltDeg = d.tilt;
        this.render();
        this.opts.onChange(this.azDeg, this.tiltDeg);
        this.opts.onGestureEnd?.();
      });
      quickRow.appendChild(btn);
      return { btn, az: d.az, tilt: d.tilt, key: d.key };
    });

    this.el.append(head, this.svg, quickRow);
    this.bindEvents();
    this.setLanguage('en');
    this.render();
  }

  private normAz(v: number): number {
    if (!Number.isFinite(v)) return 0;
    return ((Math.round(v) % 360) + 360) % 360;
  }

  private clampTilt(v: number): number {
    if (!Number.isFinite(v)) return 12;
    return Math.max(0, Math.min(ExciterDirectionPad.MAX_TILT, Math.round(v)));
  }

  private clientToViewBox(clientX: number, clientY: number): { px: number; py: number } {
    const rect = this.svg.getBoundingClientRect();
    return {
      px: ((clientX - rect.left) / Math.max(1, rect.width)) * 240,
      py: ((clientY - rect.top) / Math.max(1, rect.height)) * 124
    };
  }

  private updateFromClient(clientX: number, clientY: number, shiftKey: boolean): void {
    const { px, py } = this.clientToViewBox(clientX, clientY);
    if (this.dragPane === 'side') {
      const dx = Math.max(0, px - ExciterDirectionPad.ELEV_OX);
      const dy = Math.max(1e-3, ExciterDirectionPad.ELEV_OY - py);
      const ang = (Math.atan2(dx, dy) * 180) / Math.PI;
      this.tiltDeg = this.clampTilt(ang);
      this.render();
      this.opts.onChange(this.azDeg, this.tiltDeg);
      return;
    }

    // Left pane: true 1:1 circular polar mapping (angle = Azimuth, radius = Tilt)
    const dx = px - ExciterDirectionPad.COMP_CX;
    const dy = py - ExciterDirectionPad.COMP_CY;
    const distNorm = Math.min(1.0, Math.hypot(dx, dy) / ExciterDirectionPad.COMP_R);
    if (!shiftKey) {
      this.tiltDeg = this.clampTilt(distNorm * ExciterDirectionPad.MAX_TILT);
    }
    if (distNorm > 0.04) {
      this.azDeg = this.normAz((Math.atan2(dy, dx) * 180) / Math.PI);
    }
    this.render();
    this.opts.onChange(this.azDeg, this.tiltDeg);
  }

  private bindEvents(): void {
    this.svg.addEventListener('pointerdown', (ev) => {
      if (ev.button !== 0 && ev.pointerType === 'mouse') return;
      ev.preventDefault();
      const { px } = this.clientToViewBox(ev.clientX, ev.clientY);
      this.dragPane = px >= 124 ? 'side' : 'top';
      this.dragPointerId = ev.pointerId;
      this.svg.setPointerCapture(ev.pointerId);
      this.svg.classList.add('dragging');
      this.opts.onGestureStart?.();
      this.updateFromClient(ev.clientX, ev.clientY, ev.shiftKey);
    });

    this.svg.addEventListener('pointermove', (ev) => {
      if (this.dragPointerId !== ev.pointerId) return;
      this.updateFromClient(ev.clientX, ev.clientY, ev.shiftKey);
    });

    const endDrag = (ev: PointerEvent) => {
      if (this.dragPointerId !== ev.pointerId) return;
      this.dragPointerId = null;
      this.dragPane = null;
      this.svg.classList.remove('dragging');
      if (this.svg.hasPointerCapture(ev.pointerId)) {
        this.svg.releasePointerCapture(ev.pointerId);
      }
      this.opts.onGestureEnd?.();
    };
    this.svg.addEventListener('pointerup', endDrag);
    this.svg.addEventListener('pointercancel', endDrag);

    this.svg.addEventListener('dblclick', () => {
      this.opts.onGestureStart?.();
      this.azDeg = 0;
      this.tiltDeg = 12;
      this.render();
      this.opts.onChange(this.azDeg, this.tiltDeg);
      this.opts.onGestureEnd?.();
    });

    this.svg.addEventListener('wheel', (ev) => {
      ev.preventDefault();
      const step = ev.shiftKey ? 1 : 4;
      this.opts.onGestureStart?.();
      this.tiltDeg = this.clampTilt(this.tiltDeg + (ev.deltaY > 0 ? step : -step));
      this.render();
      this.opts.onChange(this.azDeg, this.tiltDeg);
      this.opts.onGestureEnd?.();
    }, { passive: false });

    this.svg.addEventListener('keydown', (ev) => {
      let handled = true;
      const azStep = ev.shiftKey ? 5 : 15;
      const tiltStep = ev.shiftKey ? 2 : 5;
      if (ev.key === 'ArrowLeft') this.azDeg = this.normAz(this.azDeg - azStep);
      else if (ev.key === 'ArrowRight') this.azDeg = this.normAz(this.azDeg + azStep);
      else if (ev.key === 'ArrowUp') this.tiltDeg = this.clampTilt(this.tiltDeg - tiltStep);
      else if (ev.key === 'ArrowDown') this.tiltDeg = this.clampTilt(this.tiltDeg + tiltStep);
      else handled = false;
      if (!handled) return;
      ev.preventDefault();
      this.opts.onGestureStart?.();
      this.render();
      this.opts.onChange(this.azDeg, this.tiltDeg);
      this.opts.onGestureEnd?.();
    });
  }

  setValue(azimuthDeg: number, tiltDeg: number): void {
    this.azDeg = this.normAz(azimuthDeg);
    this.tiltDeg = this.clampTilt(tiltDeg);
    this.render();
  }

  setLanguage(lang: Lang): void {
    this.lang = lang;
    this.titleEl.textContent = t('lblExciterDir', lang);
    this.topCaptionEl.textContent = t('dirTopView', lang);
    this.sideCaptionEl.textContent = t('dirSideAngle', lang);
    this.svg.setAttribute('aria-label', t('lblExciterDir', lang));
    this.svg.setAttribute('title', t('dir3dPadTip', lang));
    this.quickBtns.forEach((item) => {
      item.btn.textContent = t(item.key, lang);
    });
    this.render();
  }

  private render(): void {
    const { COMP_CX, COMP_CY, COMP_R, ELEV_OX, ELEV_OY, ELEV_R, MAX_TILT } = ExciterDirectionPad;
    const azRad = (this.azDeg * Math.PI) / 180;
    const rNorm = this.tiltDeg / MAX_TILT;

    // Update Left Top-Down Polar Compass
    const pX = COMP_CX + Math.cos(azRad) * COMP_R * rNorm;
    const pY = COMP_CY + Math.sin(azRad) * COMP_R * rNorm;

    const arcPts: string[] = [];
    for (let da = -20; da <= 20; da += 5) {
      const a = ((this.azDeg + da) * Math.PI) / 180;
      const ax = COMP_CX + Math.cos(a) * COMP_R;
      const ay = COMP_CY + Math.sin(a) * COMP_R;
      arcPts.push(`${da === -20 ? 'M' : 'L'}${ax.toFixed(1)},${ay.toFixed(1)}`);
    }
    this.polarAzArc.setAttribute('d', arcPts.join(' '));
    this.polarRay.setAttribute('x1', String(COMP_CX));
    this.polarRay.setAttribute('y1', String(COMP_CY));
    this.polarRay.setAttribute('x2', pX.toFixed(1));
    this.polarRay.setAttribute('y2', pY.toFixed(1));
    this.polarOrbGlow.setAttribute('cx', pX.toFixed(1));
    this.polarOrbGlow.setAttribute('cy', pY.toFixed(1));
    this.polarOrb.setAttribute('cx', pX.toFixed(1));
    this.polarOrb.setAttribute('cy', pY.toFixed(1));

    // Update Right Side-Elevation Protractor
    const tiltRad = (this.tiltDeg * Math.PI) / 180;
    const eX = ELEV_OX + Math.sin(tiltRad) * ELEV_R;
    const eY = ELEV_OY - Math.cos(tiltRad) * ELEV_R;
    const secR = ELEV_R * 0.45;
    const secX = ELEV_OX + Math.sin(tiltRad) * secR;
    const secY = ELEV_OY - Math.cos(tiltRad) * secR;
    this.elevSector.setAttribute(
      'd',
      this.tiltDeg > 1
        ? `M${ELEV_OX},${ELEV_OY} L${ELEV_OX},${ELEV_OY - secR} A${secR},${secR} 0 0,1 ${secX.toFixed(1)},${secY.toFixed(1)} Z`
        : ''
    );
    this.elevShaft.setAttribute('x1', String(ELEV_OX));
    this.elevShaft.setAttribute('y1', String(ELEV_OY));
    this.elevShaft.setAttribute('x2', eX.toFixed(1));
    this.elevShaft.setAttribute('y2', eY.toFixed(1));

    const vx = ELEV_OX - eX;
    const vy = ELEV_OY - eY;
    const len = Math.max(1e-3, Math.hypot(vx, vy));
    const ux = vx / len;
    const uy = vy / len;
    const pxn = -uy;
    const pyn = ux;
    const tipX = ELEV_OX - ux * 4.5;
    const tipY = ELEV_OY - uy * 4.5;
    const b1X = ELEV_OX - ux * 11 + pxn * 3.4;
    const b1Y = ELEV_OY - uy * 11 + pyn * 3.4;
    const b2X = ELEV_OX - ux * 11 - pxn * 3.4;
    const b2Y = ELEV_OY - uy * 11 - pyn * 3.4;
    this.elevTipCone.setAttribute('points', `${tipX.toFixed(1)},${tipY.toFixed(1)} ${b1X.toFixed(1)},${b1Y.toFixed(1)} ${b2X.toFixed(1)},${b2Y.toFixed(1)}`);

    this.elevOrbGlow.setAttribute('cx', eX.toFixed(1));
    this.elevOrbGlow.setAttribute('cy', eY.toFixed(1));
    this.elevOrb.setAttribute('cx', eX.toFixed(1));
    this.elevOrb.setAttribute('cy', eY.toFixed(1));

    const azLbl = t('lblAzimuth', this.lang);
    const tiltLbl = t('lblTilt', this.lang);
    this.readoutEl.textContent = `${azLbl} ${Math.round(this.azDeg)}° · ${tiltLbl} ${Math.round(this.tiltDeg)}°`;
    this.svg.setAttribute('aria-valuetext', this.readoutEl.textContent);

    this.quickBtns.forEach((item) => {
      const match = item.tilt === 0
        ? this.tiltDeg <= 3
        : Math.abs(this.tiltDeg - item.tilt) <= 6;
      item.btn.classList.toggle('active', match);
    });
  }
}
