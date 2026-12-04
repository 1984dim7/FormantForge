import { Lang, t } from '../config/i18n';

export interface RoomSpacePadOptions {
  roomType: number;
  roomSize: number;
  roomDecay: number;
  roomMix: number;
  onChange: (roomType: number, roomSize: number, roomDecay: number, turnedOnFromOff: boolean) => void;
  onGestureStart?: () => void;
  onGestureEnd?: () => void;
}

interface WallMaterialDef {
  typeId: number;
  key: 'roomMatFoam' | 'roomMatWood' | 'roomMatStudio' | 'roomMatConcrete' | 'roomMatStone';
  color: string;
  absorb: number;
  rtMult: number;
}

const WALL_MATERIALS: WallMaterialDef[] = [
  { typeId: 5, key: 'roomMatFoam', color: '#5eead4', absorb: 0.74, rtMult: 0.42 },
  { typeId: 1, key: 'roomMatWood', color: '#eba84e', absorb: 0.38, rtMult: 0.92 },
  { typeId: 2, key: 'roomMatStudio', color: '#86a8ff', absorb: 0.32, rtMult: 1.00 },
  { typeId: 7, key: 'roomMatConcrete', color: '#9bb3d4', absorb: 0.14, rtMult: 1.30 },
  { typeId: 4, key: 'roomMatStone', color: '#c4e0ff', absorb: 0.10, rtMult: 1.55 }
];

/**
 * Interactive 2.5D Isometric Acoustic Stage simulator with a real sliding ON/OFF switch,
 * Anechoic OFF chamber, clean Y-axis Decay rail (Left) & X-axis Size rail (Bottom),
 * and 5 acoustic boundary wall materials.
 */
export class RoomSpacePad {
  readonly el: HTMLDivElement;

  private titleEl: HTMLSpanElement;
  private slideInput: HTMLInputElement;
  private telemetryEl: HTMLSpanElement;
  private svg: SVGSVGElement;
  private layerOn: SVGGElement;
  private layerOff: SVGGElement;
  private anechoicText: SVGTextElement;
  private axisYLongEl: SVGTextElement;
  private axisYTightEl: SVGTextElement;
  private axisXMinEl: SVGTextElement;
  private axisXMidEl: SVGTextElement;
  private axisXMaxEl: SVGTextElement;
  private matBtns: Array<{ btn: HTMLButtonElement; def: WallMaterialDef }>;

  private roomType = 2;
  private lastActiveMat = 2;
  private roomSize = 1.0;
  private roomDecay = 0.45;
  private roomMix = 0.28;
  private lang: Lang = 'en';
  private dragPointerId: number | null = null;
  private opts: RoomSpacePadOptions;

  constructor(opts: RoomSpacePadOptions) {
    this.opts = opts;
    this.roomType = Math.max(0, Math.min(7, Math.round(opts.roomType)));
    if (this.roomType > 0) this.lastActiveMat = this.normalizeMatId(this.roomType);
    this.roomSize = this.clampSize(opts.roomSize);
    this.roomDecay = this.clampDecay(opts.roomDecay);
    this.roomMix = Math.max(0, Math.min(1, opts.roomMix));

    this.el = document.createElement('div');
    this.el.className = 'ff-room-sim';

    const head = document.createElement('div');
    head.className = 'ff-room-sim-head';
    this.titleEl = document.createElement('span');
    this.titleEl.className = 'ff-field-label';

    const headRight = document.createElement('div');
    headRight.className = 'ff-room-sim-head-r';
    this.telemetryEl = document.createElement('span');
    this.telemetryEl.className = 'ff-room-sim-meta';

    // Real frameless sliding switch matching .ff-toggle
    const slideWrap = document.createElement('label');
    slideWrap.className = 'ff-toggle ff-room-slide-toggle';
    this.slideInput = document.createElement('input');
    this.slideInput.type = 'checkbox';
    this.slideInput.checked = this.roomType > 0;
    this.slideInput.setAttribute('aria-label', 'Room simulation ON/OFF');
    slideWrap.appendChild(this.slideInput);

    headRight.append(this.telemetryEl, slideWrap);
    head.append(this.titleEl, headRight);

    const NS = 'http://www.w3.org/2000/svg';
    this.svg = document.createElementNS(NS, 'svg');
    this.svg.setAttribute('viewBox', '0 0 240 128');
    this.svg.setAttribute('class', 'ff-room-sim-svg');
    this.svg.setAttribute('tabindex', '0');

    this.layerOn = document.createElementNS(NS, 'g');
    this.layerOff = document.createElementNS(NS, 'g');
    this.svg.append(this.layerOn, this.layerOff);

    // Static Anechoic Chamber view when OFF
    const bgOff = document.createElementNS(NS, 'rect');
    bgOff.setAttribute('x', '0');
    bgOff.setAttribute('y', '0');
    bgOff.setAttribute('width', '240');
    bgOff.setAttribute('height', '128');
    bgOff.setAttribute('fill', '#05070b');
    this.layerOff.appendChild(bgOff);

    let wedgePath = '';
    for (let x = 8; x <= 224; x += 14) {
      wedgePath += `M${x},2 L${x + 7},11 L${x + 14},2 `;
      wedgePath += `M${x},126 L${x + 7},117 L${x + 14},126 `;
    }
    for (let y = 10; y <= 108; y += 14) {
      wedgePath += `M2,${y} L11,${y + 7} L2,${y + 14} `;
      wedgePath += `M238,${y} L229,${y + 7} L238,${y + 14} `;
    }
    const wedges = document.createElementNS(NS, 'path');
    wedges.setAttribute('d', wedgePath);
    wedges.setAttribute('fill', 'rgba(20, 26, 36, 0.78)');
    wedges.setAttribute('stroke', 'rgba(72, 86, 110, 0.26)');
    wedges.setAttribute('stroke-width', '0.8');
    this.layerOff.appendChild(wedges);

    const offDot = document.createElementNS(NS, 'circle');
    offDot.setAttribute('cx', '120');
    offDot.setAttribute('cy', '56');
    offDot.setAttribute('r', '3.5');
    offDot.setAttribute('fill', 'rgba(148, 163, 184, 0.42)');
    this.layerOff.appendChild(offDot);

    this.anechoicText = document.createElementNS(NS, 'text');
    this.anechoicText.setAttribute('x', '120');
    this.anechoicText.setAttribute('y', '82');
    this.anechoicText.setAttribute('text-anchor', 'middle');
    this.anechoicText.setAttribute('fill', '#64748b');
    this.anechoicText.setAttribute('font-size', '9.2');
    this.anechoicText.setAttribute('font-weight', '600');
    this.anechoicText.setAttribute('letter-spacing', '0.06em');
    this.layerOff.appendChild(this.anechoicText);

    const mkAxisLabel = (x: string, y: string, anchor: string, txt = '') => {
      const el = document.createElementNS(NS, 'text');
      el.setAttribute('x', x);
      el.setAttribute('y', y);
      el.setAttribute('text-anchor', anchor);
      el.setAttribute('fill', 'rgba(156, 174, 200, 0.65)');
      el.setAttribute('font-size', '7.6');
      el.setAttribute('pointer-events', 'none');
      el.textContent = txt;
      return el;
    };

    // True Y-axis labels anchored on the Left rail, and true X-axis labels along the Bottom rail
    this.axisYLongEl = mkAxisLabel('8', '14', 'start');
    this.axisYTightEl = mkAxisLabel('8', '103', 'start');
    this.axisXMinEl = mkAxisLabel('34', '121', 'start', '2.6m');
    this.axisXMidEl = mkAxisLabel('131', '121', 'middle');
    this.axisXMaxEl = mkAxisLabel('232', '121', 'end', '34m');

    const matRow = document.createElement('div');
    matRow.className = 'ff-room-mat-row';
    this.matBtns = WALL_MATERIALS.map((def) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'ff-btn ff-room-mat-btn';
      btn.style.setProperty('--mat-color', def.color);
      btn.addEventListener('click', () => {
        const turnedOn = this.roomType <= 0;
        this.lastActiveMat = def.typeId;
        this.roomType = def.typeId;
        this.slideInput.checked = true;
        this.render();
        this.opts.onChange(this.roomType, this.roomSize, this.roomDecay, turnedOn);
      });
      matRow.appendChild(btn);
      return { btn, def };
    });

    this.el.append(head, this.svg, matRow);
    this.bindEvents();
    this.setLanguage('en');
    this.render();
  }

  private normalizeMatId(rt: number): number {
    if (rt === 3) return 1;
    if (rt === 6) return 4;
    if (WALL_MATERIALS.some((m) => m.typeId === rt)) return rt;
    return 2;
  }

  private clampSize(v: number): number {
    return Math.max(0.5, Math.min(2.0, Number.isFinite(v) ? v : 1.0));
  }

  private clampDecay(v: number): number {
    return Math.max(0, Math.min(1.0, Number.isFinite(v) ? v : 0.45));
  }

  private getActiveMatDef(): WallMaterialDef {
    const id = this.normalizeMatId(this.roomType > 0 ? this.roomType : this.lastActiveMat);
    return WALL_MATERIALS.find((m) => m.typeId === id) ?? WALL_MATERIALS[2];
  }

  private updateFromClient(clientX: number, clientY: number): void {
    if (this.roomType <= 0) return;
    const rect = this.svg.getBoundingClientRect();
    const px = ((clientX - rect.left) / Math.max(1, rect.width)) * 240;
    const py = ((clientY - rect.top) / Math.max(1, rect.height)) * 128;
    const nx = Math.max(0, Math.min(1, (px - 36) / 192));
    const ny = Math.max(0, Math.min(1, 1 - (py - 16) / 86));
    this.roomSize = Math.round((0.5 + nx * 1.5) * 20) / 20;
    this.roomDecay = Math.round(ny * 100) / 100;
    this.render();
    this.opts.onChange(this.roomType, this.roomSize, this.roomDecay, false);
  }

  private bindEvents(): void {
    this.slideInput.addEventListener('change', () => {
      const nextOn = this.slideInput.checked;
      const turnedOn = nextOn && this.roomType <= 0;
      this.roomType = nextOn ? this.lastActiveMat : 0;
      this.render();
      this.opts.onChange(this.roomType, this.roomSize, this.roomDecay, turnedOn);
    });

    this.svg.addEventListener('pointerdown', (ev) => {
      if (this.roomType <= 0) return;
      if (ev.button !== 0 && ev.pointerType === 'mouse') return;
      ev.preventDefault();
      this.dragPointerId = ev.pointerId;
      this.svg.setPointerCapture(ev.pointerId);
      this.opts.onGestureStart?.();
      this.updateFromClient(ev.clientX, ev.clientY);
    });

    this.svg.addEventListener('pointermove', (ev) => {
      if (this.dragPointerId !== ev.pointerId) return;
      this.updateFromClient(ev.clientX, ev.clientY);
    });

    const endDrag = (ev: PointerEvent) => {
      if (this.dragPointerId !== ev.pointerId) return;
      this.dragPointerId = null;
      if (this.svg.hasPointerCapture(ev.pointerId)) {
        this.svg.releasePointerCapture(ev.pointerId);
      }
      this.opts.onGestureEnd?.();
    };
    this.svg.addEventListener('pointerup', endDrag);
    this.svg.addEventListener('pointercancel', endDrag);

    this.svg.addEventListener('keydown', (ev) => {
      if (this.roomType <= 0) return;
      let handled = true;
      const step = ev.shiftKey ? 0.05 : 0.1;
      if (ev.key === 'ArrowLeft') this.roomSize = this.clampSize(this.roomSize - step);
      else if (ev.key === 'ArrowRight') this.roomSize = this.clampSize(this.roomSize + step);
      else if (ev.key === 'ArrowUp') this.roomDecay = this.clampDecay(this.roomDecay + step * 0.6);
      else if (ev.key === 'ArrowDown') this.roomDecay = this.clampDecay(this.roomDecay - step * 0.6);
      else handled = false;
      if (!handled) return;
      ev.preventDefault();
      this.opts.onGestureStart?.();
      this.render();
      this.opts.onChange(this.roomType, this.roomSize, this.roomDecay, false);
      this.opts.onGestureEnd?.();
    });
  }

  setState(roomType: number, roomSize: number, roomDecay: number, roomMix: number): void {
    this.roomType = Math.max(0, Math.min(7, Math.round(roomType)));
    if (this.roomType > 0) this.lastActiveMat = this.normalizeMatId(this.roomType);
    this.roomSize = this.clampSize(roomSize);
    this.roomDecay = this.clampDecay(roomDecay);
    this.roomMix = Math.max(0, Math.min(1, roomMix));
    this.slideInput.checked = this.roomType > 0;
    this.render();
  }

  setLanguage(lang: Lang): void {
    this.lang = lang;
    this.titleEl.textContent = t('lblRoomSim', lang);
    this.anechoicText.textContent = t('lblAnechoicDry', lang);
    this.axisYLongEl.textContent = `▲ ${t('roomAxisLongRail', lang)}`;
    this.axisYTightEl.textContent = `▼ ${t('roomAxisTightRail', lang)}`;
    this.axisXMidEl.textContent = `◄─ ${t('roomAxisSize', lang)} ─►`;
    this.svg.setAttribute('aria-label', t('lblRoomSim', lang));
    this.matBtns.forEach(({ btn, def }) => {
      btn.textContent = t(def.key, lang);
    });
    this.render();
  }

  private render(): void {
    const isOn = this.roomType > 0;
    this.el.classList.toggle('is-anechoic', !isOn);
    this.slideInput.checked = isOn;
    this.layerOn.style.display = isOn ? '' : 'none';
    this.layerOff.style.display = isOn ? 'none' : '';

    const activeDef = this.getActiveMatDef();
    this.matBtns.forEach(({ btn, def }) => {
      btn.classList.toggle('active', isOn && def.typeId === activeDef.typeId);
    });

    if (!isOn) {
      this.telemetryEl.textContent = this.lang === 'ja' ? '無響室 (Dry)' : 'Anechoic (Dry)';
      return;
    }

    const sizeNorm = Math.max(0, Math.min(1, (this.roomSize - 0.5) / 1.5));
    const widthM = 2.6 * Math.pow(13.0, sizeNorm);
    const rt60 = Math.max(
      0.1,
      Math.min(4.8, (0.18 + 2.6 * Math.pow(this.roomDecay, 1.4)) * (0.55 + 0.75 * sizeNorm) * activeDef.rtMult)
    );
    this.telemetryEl.textContent = `${widthM.toFixed(1)}m · ${rt60.toFixed(2)}s`;

    const c = activeDef.color;
    const NS = 'http://www.w3.org/2000/svg';
    this.layerOn.innerHTML = '';

    const bg = document.createElementNS(NS, 'rect');
    bg.setAttribute('x', '0');
    bg.setAttribute('y', '0');
    bg.setAttribute('width', '240');
    bg.setAttribute('height', '128');
    bg.setAttribute('fill', '#070a10');
    this.layerOn.appendChild(bg);

    // Axis rail guide lines (Left = Vertical Decay, Bottom = Horizontal Size)
    const rails = document.createElementNS(NS, 'path');
    rails.setAttribute('d', 'M10,18 V94 M62,118 H90 M172,118 H206');
    rails.setAttribute('stroke', 'rgba(148, 174, 208, 0.22)');
    rails.setAttribute('stroke-width', '0.9');
    this.layerOn.appendChild(rails);

    // Centered, enlarged 2.5D Isometric Stage Geometry
    const cx = 132;
    const floorBaseY = 82;
    const rx = 38 + sizeNorm * 52;
    const ry = rx * 0.34;
    const wallH = 16 + this.roomDecay * 28;

    const pN = [cx, floorBaseY - ry];
    const pE = [cx + rx, floorBaseY];
    const pS = [cx, floorBaseY + ry];
    const pW = [cx - rx, floorBaseY];
    const tN = [pN[0], pN[1] - wallH];
    const tE = [pE[0], pE[1] - wallH];
    const tW = [pW[0], pW[1] - wallH];
    const tS = [pS[0], pS[1] - wallH];

    const fillOp = (0.06 + (1 - activeDef.absorb) * 0.08 + this.roomDecay * 0.04).toFixed(3);

    const floor = document.createElementNS(NS, 'polygon');
    floor.setAttribute('points', `${pN.join(',')} ${pE.join(',')} ${pS.join(',')} ${pW.join(',')}`);
    floor.setAttribute('fill', c);
    floor.setAttribute('fill-opacity', (Number(fillOp) * 0.75).toFixed(3));

    const leftWall = document.createElementNS(NS, 'polygon');
    leftWall.setAttribute('points', `${tW.join(',')} ${tN.join(',')} ${pN.join(',')} ${pW.join(',')}`);
    leftWall.setAttribute('fill', c);
    leftWall.setAttribute('fill-opacity', fillOp);

    const rightWall = document.createElementNS(NS, 'polygon');
    rightWall.setAttribute('points', `${tN.join(',')} ${tE.join(',')} ${pE.join(',')} ${pN.join(',')}`);
    rightWall.setAttribute('fill', c);
    rightWall.setAttribute('fill-opacity', (Number(fillOp) * 1.15).toFixed(3));
    this.layerOn.append(floor, leftWall, rightWall);

    let gridD = '';
    const steps = 4;
    for (let i = 1; i < steps; i++) {
      const f = i / steps;
      const ax = pW[0] + (pN[0] - pW[0]) * f;
      const ay = pW[1] + (pN[1] - pW[1]) * f;
      const bx = pS[0] + (pE[0] - pS[0]) * f;
      const by = pS[1] + (pE[1] - pS[1]) * f;
      gridD += `M${ax.toFixed(1)},${ay.toFixed(1)} L${bx.toFixed(1)},${by.toFixed(1)} `;

      const cx1 = pN[0] + (pE[0] - pN[0]) * f;
      const cy1 = pN[1] + (pE[1] - pN[1]) * f;
      const dx1 = pW[0] + (pS[0] - pW[0]) * f;
      const dy1 = pW[1] + (pS[1] - pW[1]) * f;
      gridD += `M${cx1.toFixed(1)},${cy1.toFixed(1)} L${dx1.toFixed(1)},${dy1.toFixed(1)} `;
    }
    const floorGrid = document.createElementNS(NS, 'path');
    floorGrid.setAttribute('d', gridD);
    floorGrid.setAttribute('stroke', c);
    floorGrid.setAttribute('stroke-opacity', '0.18');
    floorGrid.setAttribute('stroke-width', '0.75');
    this.layerOn.appendChild(floorGrid);

    let matD = '';
    if (activeDef.typeId === 5) {
      for (let k = 1; k <= 4; k++) {
        const f = k / 5;
        const lx = pW[0] + (pN[0] - pW[0]) * f;
        const ly = pW[1] + (pN[1] - pW[1]) * f;
        const rxp = pN[0] + (pE[0] - pN[0]) * f;
        const ryp = pN[1] + (pE[1] - pN[1]) * f;
        matD += `M${lx.toFixed(1)},${(ly - 2).toFixed(1)} V${(ly - wallH + 2).toFixed(1)} `;
        matD += `M${rxp.toFixed(1)},${(ryp - 2).toFixed(1)} V${(ryp - wallH + 2).toFixed(1)} `;
      }
    } else if (activeDef.typeId === 1) {
      for (let k = 1; k <= 3; k++) {
        const dy = (wallH * k) / 4;
        matD += `M${pW[0].toFixed(1)},${(pW[1] - dy).toFixed(1)} L${pN[0].toFixed(1)},${(pN[1] - dy).toFixed(1)} L${pE[0].toFixed(1)},${(pE[1] - dy).toFixed(1)} `;
      }
    } else if (activeDef.typeId === 2) {
      for (let k = 1; k <= 6; k++) {
        const f = k / 7;
        const x = pN[0] + (pE[0] - pN[0]) * f;
        const y = pN[1] + (pE[1] - pN[1]) * f;
        matD += `M${x.toFixed(1)},${(y - wallH * 0.25).toFixed(1)} V${(y - wallH * 0.78).toFixed(1)} `;
      }
    } else if (activeDef.typeId === 7) {
      for (const f of [0.33, 0.67]) {
        const lx = pW[0] + (pN[0] - pW[0]) * f;
        const ly = pW[1] + (pN[1] - pW[1]) * f;
        matD += `M${lx.toFixed(1)},${ly.toFixed(1)} V${(ly - wallH).toFixed(1)} `;
      }
    } else {
      for (let k = 1; k <= 2; k++) {
        const dy = (wallH * k) / 3;
        matD += `M${pW[0].toFixed(1)},${(pW[1] - dy).toFixed(1)} L${pN[0].toFixed(1)},${(pN[1] - dy).toFixed(1)} L${pE[0].toFixed(1)},${(pE[1] - dy).toFixed(1)} `;
      }
    }
    const matPath = document.createElementNS(NS, 'path');
    matPath.setAttribute('d', matD);
    matPath.setAttribute('stroke', c);
    matPath.setAttribute('stroke-opacity', '0.26');
    matPath.setAttribute('stroke-width', '0.85');
    matPath.setAttribute('fill', 'none');
    this.layerOn.appendChild(matPath);

    const wire = document.createElementNS(NS, 'path');
    wire.setAttribute(
      'd',
      `M${pW.join(',')} L${pN.join(',')} L${pE.join(',')} L${pS.join(',')} Z ` +
      `M${tW.join(',')} L${tN.join(',')} L${tE.join(',')} ` +
      `M${tW.join(',')} L${tS.join(',')} L${tE.join(',')} ` +
      `M${pW.join(',')} L${tW.join(',')} M${pN.join(',')} L${tN.join(',')} M${pE.join(',')} L${tE.join(',')}`
    );
    wire.setAttribute('fill', 'none');
    wire.setAttribute('stroke', c);
    wire.setAttribute('stroke-opacity', (0.48 + this.roomMix * 0.35).toFixed(2));
    wire.setAttribute('stroke-width', '1.15');
    wire.setAttribute('stroke-linejoin', 'round');
    this.layerOn.appendChild(wire);

    const hx = 36 + sizeNorm * 192;
    const hy = 16 + (1 - this.roomDecay) * 86;

    const crossHair = document.createElementNS(NS, 'path');
    crossHair.setAttribute('d', `M${hx.toFixed(1)},12 V106 M30,${hy.toFixed(1)} H232`);
    crossHair.setAttribute('stroke', c);
    crossHair.setAttribute('stroke-opacity', '0.24');
    crossHair.setAttribute('stroke-width', '0.85');
    crossHair.setAttribute('stroke-dasharray', '2.5 2.5');
    this.layerOn.appendChild(crossHair);

    const puckGlow = document.createElementNS(NS, 'circle');
    puckGlow.setAttribute('cx', hx.toFixed(1));
    puckGlow.setAttribute('cy', hy.toFixed(1));
    puckGlow.setAttribute('r', '9');
    puckGlow.setAttribute('fill', c);
    puckGlow.setAttribute('fill-opacity', '0.24');

    const puck = document.createElementNS(NS, 'circle');
    puck.setAttribute('cx', hx.toFixed(1));
    puck.setAttribute('cy', hy.toFixed(1));
    puck.setAttribute('r', '4.8');
    puck.setAttribute('fill', c);
    puck.setAttribute('stroke', '#f1f5f9');
    puck.setAttribute('stroke-width', '1.4');

    this.layerOn.append(
      puckGlow,
      puck,
      this.axisYLongEl,
      this.axisYTightEl,
      this.axisXMinEl,
      this.axisXMidEl,
      this.axisXMaxEl
    );
  }
}
