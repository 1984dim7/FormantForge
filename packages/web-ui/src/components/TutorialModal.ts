import { Lang } from '../config/i18n';
import { prefersReducedMotion } from '../ui/motion';

interface TutorialStepDef {
  titleEn: string;
  titleJa: string;
  descEn: string;
  descJa: string;
  badgesEn: string[];
  badgesJa: string[];
}

const TUTORIAL_STEPS: TutorialStepDef[] = [
  {
    titleEn: '1. Strike Anywhere on the 3D Body',
    titleJa: '1. 3Dモデルの好きな場所をクリックして打撃',
    descEn:
      'Every vertex on the 3D body connects to solved structural eigenmodes. Striking near the center excites warm fundamental tones; striking near the rim brings out crisp upper partials and nodal shimmer.',
    descJa:
      '3Dオブジェクトのあらゆる位置が有限要素法(FEM)の固有モードと連動しています。中央を叩くと太い基音、縁付近を叩くと鋭い倍音と節線(クラドニ模様)の煌めきが立ち上がります。',
    badgesEn: ['Left Click: Strike Point', 'Drag Stage: Orbit 3D', 'Scroll / Pinch: Zoom'],
    badgesJa: ['左クリック: 直接打撃', '余白ドラッグ: 3D回転', 'ホイール: ズーム']
  },
  {
    titleEn: '2. Aim the Exciter in 360° Directly in 3D',
    titleJa: '2. 励振器の根元ボタンから360°の向きと角度を操作',
    descEn:
      'Click the cyan 360° handle floating on the mallet, pick, bow, or air-jet root to open the spherical 3D gizmo. Drag anywhere on the ring to rotate azimuth (0–360°) and elevation (0–85°), or tap the quick-snap pips.',
    descJa:
      'マレットや弓などの根元に表示される360°ボタンをクリックすると立体ギズモが開きます。ドラッグして方位(0〜360°)と打撃角(0〜85°)を直感的に操作でき、垂直/木目方向のクイックスナップも可能です。',
    badgesEn: ['Root Button: Open 3D Gizmo', 'Cyan Sphere: Drag Azimuth & Tilt', 'Pips: Snap 0° / Along / Across'],
    badgesJa: ['根元アイコン: 3Dギズモ開閉', '水色球ドラッグ: 360°向き・角度', '頂点ピップ: 垂直/木目スナップ']
  },
  {
    titleEn: '3. Sculpt Dimensions, Ribs & 22 Materials',
    titleJa: '3. 寸法・ブレーシング・22種類の物理素材を配合',
    descEn:
      'Use the left Studio panel to reshape thickness, arch height, waist curve, internal bracing, and boundary supports, or switch between 22 real materials from Red Cedar and Bamboo to Carbon Fiber, Porcelain, Copper, and 24K Gold.',
    descJa:
      '左パネルで板厚・アーチ高・くびれ・力木(ブレーシング)・支持境界条件を変更できます。スプルースやレッドシダー、竹から真鍮・純銅・陶磁器・カーボンファイバー・24金まで22素材の音響特性を即座に計算します。',
    badgesEn: ['Left Panel: Geometry & Ribs', '22 Physical SI Materials', 'Inspector Icons: PBR / Phase / Chladni / Wire'],
    badgesJa: ['左パネル: 形状・内部構造', '22種類のSI物性素材', '表示アイコン: 質感/位相/節線/FEM網']
  },
  {
    titleEn: '4. Hand Contact Damping & Acoustic Spaces',
    titleJa: '4. 手持ち接触ミュートと8種類の部屋プリセット',
    descEn:
      'Instruments held in the hand—like flutes, bowls, or frames—naturally damp ringing partials at the grip. Dial Hand / Grip Mute to tame sustain cleanly, then place the instrument inside 8 spaces from Anechoic Chamber to Stone Cathedral.',
    descJa:
      'フルートやボウルなど手で支える楽器は接触部のダンピングで過剰な残響が落ち着きます。「手持ち・接触ミュート」で自然な減衰を加え、無響室から石造大聖堂まで8つの空間音響へ配置できます。',
    badgesEn: ['Hand / Grip Mute: Viscoelastic Control', '8 Acoustic Spaces: Anechoic to Cathedral', 'Support Cradle Visualization'],
    badgesJa: ['手持ちミュート: 高域の余韻制御', '8種の空間: 無響室〜大聖堂', 'スタンド・接触表示連動']
  },
  {
    titleEn: '5. MIDI Pitch, Spatial Keys & .OBJ / .STL Drop',
    titleJa: '5. MIDI鍵盤演奏・空間打点・カスタム3Dモデル読込',
    descEn:
      'Switch between Instrument (melodic pitch tracking), Spatial Notes (each MIDI key maps across the 3D surface), and Forge Sampler. Drag any .OBJ or .STL mesh onto the 3D stage to turn custom geometry into a playable acoustic instrument.',
    descJa:
      '通常演奏(音階追従)、空間打点(鍵盤ごとに3Dボディ上の叩く位置が移動)、サンプラーを切り替えられます。手持ちの .OBJ / .STL 3Dデータを画面へドロップすれば、そのまま楽器として演奏できます。',
    badgesEn: ['Instrument / Spatial / Sampler Modes', 'Drag & Drop .OBJ / .STL', 'Drag Side Splitters to Resize Panels'],
    badgesJa: ['楽器 / 空間打点 / サンプラー', '.OBJ / .STL ドラッグ読込', '左右パネル境界ドラッグで幅調整']
  }
];

export class TutorialModalController {
  private rafId: number | null = null;
  private stepIdx = 0;
  private canvas: HTMLCanvasElement | null = null;
  private stepStartMs = 0;

  open(
    lang: Lang,
    modalTitle: HTMLElement,
    modalBody: HTMLElement,
    modalActions: HTMLElement,
    modalBackdrop: HTMLElement,
    onClose: () => void,
    onLangChange?: () => void
  ): void {
    this.stopAnim();
    this.stepIdx = 0;
    this.stepStartMs = performance.now();
    modalTitle.textContent = lang === 'ja' ? 'FormantForge チュートリアル' : 'FormantForge Tutorials';

    const wrap = document.createElement('div');
    wrap.className = 'ff-tut-wrap';

    // Top step tabs
    const nav = document.createElement('div');
    nav.className = 'ff-tut-steps';
    const stepBtns: HTMLButtonElement[] = [];

    // Animated visual stage
    const stageWrap = document.createElement('div');
    stageWrap.className = 'ff-tut-stage';
    const canvas = document.createElement('canvas');
    canvas.className = 'ff-tut-canvas';
    canvas.width = 560;
    canvas.height = 240;
    this.canvas = canvas;
    const stepBadge = document.createElement('div');
    stepBadge.className = 'ff-tut-counter';
    stageWrap.append(canvas, stepBadge);

    // Copy + keycap badges
    const titleEl = document.createElement('h4');
    titleEl.className = 'ff-tut-title';
    const descEl = document.createElement('p');
    descEl.className = 'ff-tut-desc';
    const badgeRow = document.createElement('div');
    badgeRow.className = 'ff-tut-badges';

    wrap.append(nav, stageWrap, titleEl, descEl, badgeRow);
    modalBody.innerHTML = '';
    modalBody.appendChild(wrap);

    // Actions bar
    modalActions.innerHTML = '';
    const prevBtn = document.createElement('button');
    prevBtn.type = 'button';
    prevBtn.className = 'ff-btn';
    prevBtn.textContent = lang === 'ja' ? '前へ' : 'Previous';

    const nextBtn = document.createElement('button');
    nextBtn.type = 'button';
    nextBtn.className = 'ff-btn active';

    const doneBtn = document.createElement('button');
    doneBtn.type = 'button';
    doneBtn.className = 'ff-btn';
    doneBtn.textContent = lang === 'ja' ? '閉じる' : 'Close';

    const renderStep = () => {
      const def = TUTORIAL_STEPS[this.stepIdx];
      stepBtns.forEach((b, idx) => b.classList.toggle('active', idx === this.stepIdx));
      stepBadge.textContent = `STEP ${this.stepIdx + 1} / ${TUTORIAL_STEPS.length}`;
      titleEl.textContent = lang === 'ja' ? def.titleJa : def.titleEn;
      descEl.textContent = lang === 'ja' ? def.descJa : def.descEn;
      badgeRow.innerHTML = '';
      const badges = lang === 'ja' ? def.badgesJa : def.badgesEn;
      for (const b of badges) {
        const pill = document.createElement('span');
        pill.className = 'ff-tut-badge';
        pill.textContent = b;
        badgeRow.appendChild(pill);
      }
      prevBtn.disabled = this.stepIdx === 0;
      const isLast = this.stepIdx === TUTORIAL_STEPS.length - 1;
      nextBtn.textContent = isLast
        ? (lang === 'ja' ? 'はじめる' : 'Get Started')
        : (lang === 'ja' ? '次へ' : 'Next');
      this.stepStartMs = performance.now();
    };

    TUTORIAL_STEPS.forEach((_, idx) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'ff-tut-step-dot';
      b.textContent = String(idx + 1);
      b.addEventListener('click', () => {
        this.stepIdx = idx;
        renderStep();
      });
      stepBtns.push(b);
      nav.appendChild(b);
    });

    prevBtn.addEventListener('click', () => {
      if (this.stepIdx > 0) {
        this.stepIdx--;
        renderStep();
      }
    });
    nextBtn.addEventListener('click', () => {
      if (this.stepIdx < TUTORIAL_STEPS.length - 1) {
        this.stepIdx++;
        renderStep();
      } else {
        this.stopAnim();
        onClose();
      }
    });
    doneBtn.addEventListener('click', () => {
      this.stopAnim();
      onClose();
    });

    modalActions.append(prevBtn, doneBtn, nextBtn);
    modalActions.hidden = false;
    modalBackdrop.hidden = false;
    renderStep();
    this.startAnim();
    void onLangChange;
  }

  stopAnim(): void {
    if (this.rafId !== null) {
      cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
    this.canvas = null;
  }

  private startAnim(): void {
    const drawFrame = (now: number) => {
      if (!this.canvas || !this.canvas.isConnected) {
        this.rafId = null;
        return;
      }
      const ctx = this.canvas.getContext('2d');
      if (ctx) {
        const elapsed = prefersReducedMotion() ? 1.2 : (now - this.stepStartMs) / 1000;
        this.drawStepScene(ctx, this.canvas.width, this.canvas.height, this.stepIdx, elapsed);
      }
      if (!prefersReducedMotion()) {
        this.rafId = requestAnimationFrame(drawFrame);
      }
    };
    if (prefersReducedMotion()) {
      drawFrame(performance.now());
    } else {
      this.rafId = requestAnimationFrame(drawFrame);
    }
  }

  private drawStepScene(
    ctx: CanvasRenderingContext2D,
    w: number,
    h: number,
    step: number,
    t: number
  ): void {
    ctx.clearRect(0, 0, w, h);

    // Subtle deep studio backdrop & grid
    const bg = ctx.createRadialGradient(w * 0.5, h * 0.45, 10, w * 0.5, h * 0.5, w * 0.58);
    bg.addColorStop(0, '#0f1c2e');
    bg.addColorStop(1, '#060a12');
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, w, h);

    ctx.strokeStyle = 'rgba(61, 242, 255, 0.08)';
    ctx.lineWidth = 1;
    for (let gx = -5; gx <= 5; gx++) {
      ctx.beginPath();
      ctx.moveTo(w * 0.5 + gx * 42, h * 0.85);
      ctx.lineTo(w * 0.5 + gx * 18, h * 0.42);
      ctx.stroke();
    }
    for (let gy = 0; gy < 4; gy++) {
      const y = h * 0.48 + gy * 24;
      ctx.beginPath();
      ctx.moveTo(w * 0.14, y);
      ctx.lineTo(w * 0.86, y);
      ctx.stroke();
    }

    const cy = h * 0.52;
    const cx = w * 0.5;

    if (step === 0) {
      // Step 1: 3D Acoustic body + animated cursor striking center vs rim + expanding wavefronts
      const cycle = t % 4.0;
      const strikeSpot = cycle < 2.0 ? { x: cx, y: cy - 4 } : { x: cx + 62, y: cy + 8 };
      const pulse = cycle % 2.0;

      // 3D tilted resonant bowl / plate silhouette
      ctx.save();
      ctx.translate(cx, cy);
      ctx.fillStyle = 'rgba(38, 128, 165, 0.28)';
      ctx.strokeStyle = '#62efff';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.ellipse(0, 12, 118, 42, 0, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();

      // Concentric acoustic ripple from active hit point
      for (let rIdx = 0; rIdx < 3; rIdx++) {
        const rp = (pulse * 0.85 + rIdx * 0.25) % 1.0;
        ctx.strokeStyle = `rgba(61, 242, 255, ${(1 - rp) * 0.8})`;
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.ellipse(
          strikeSpot.x - cx,
          strikeSpot.y - cy + 8,
          12 + rp * 82,
          5 + rp * 30,
          0,
          0,
          Math.PI * 2
        );
        ctx.stroke();
      }
      ctx.restore();

      // Animated pointer cursor clicking surface
      const bob = Math.abs(Math.sin(t * Math.PI)) * 10;
      ctx.fillStyle = '#f4b860';
      ctx.beginPath();
      ctx.arc(strikeSpot.x, strikeSpot.y - bob, 5, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      ctx.moveTo(strikeSpot.x + 4, strikeSpot.y - bob + 4);
      ctx.lineTo(strikeSpot.x + 28, strikeSpot.y - bob - 28);
      ctx.stroke();
    } else if (step === 1) {
      // Step 2: 3D Exciter Root Gizmo rotating 360 azimuth & elevation arc
      ctx.save();
      ctx.translate(cx, cy + 16);
      ctx.fillStyle = 'rgba(40, 110, 145, 0.24)';
      ctx.strokeStyle = 'rgba(130, 225, 255, 0.55)';
      ctx.lineWidth = 1.8;
      ctx.beginPath();
      ctx.ellipse(0, 16, 130, 44, 0, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();

      // Cyan 360 azimuth ring
      const az = t * 1.15;
      const tilt = 0.55 + 0.32 * Math.sin(t * 1.6);
      ctx.strokeStyle = 'rgba(61, 242, 255, 0.82)';
      ctx.lineWidth = 2.4;
      ctx.beginPath();
      ctx.ellipse(0, 4, 72, 25, 0, 0, Math.PI * 2);
      ctx.stroke();

      // Amber elevation arc
      const rx = Math.cos(az) * 72;
      const rz = Math.sin(az) * 25;
      ctx.strokeStyle = 'rgba(244, 184, 96, 0.88)';
      ctx.lineWidth = 2.2;
      ctx.beginPath();
      ctx.moveTo(0, 4);
      ctx.quadraticCurveTo(rx * 0.55, -58, rx, 4 + rz);
      ctx.stroke();

      // Mallet shaft aligned with active (az, tilt)
      const tipX = Math.sin(tilt) * Math.cos(az) * 68;
      const tipY = 4 - Math.cos(tilt) * 58 + Math.sin(tilt) * Math.sin(az) * 18;
      ctx.strokeStyle = '#d9b589';
      ctx.lineWidth = 3.2;
      ctx.beginPath();
      ctx.moveTo(0, 4);
      ctx.lineTo(tipX * 1.35, tipY * 1.28);
      ctx.stroke();

      ctx.fillStyle = '#f4b860';
      ctx.beginPath();
      ctx.arc(0, 4, 7.5, 0, Math.PI * 2);
      ctx.fill();

      // Glowing cyan root handle button & drag ball
      ctx.fillStyle = '#3df2ff';
      ctx.beginPath();
      ctx.arc(tipX, tipY, 7, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#071019';
      ctx.lineWidth = 1.6;
      ctx.stroke();
      ctx.restore();
    } else if (step === 2) {
      // Step 3: Shape & 22 Material palette morph + spectrum bars
      const matIdx = Math.floor(t * 0.7) % 4;
      const colors = ['#c88e56', '#d8a64c', '#5ce2ff', '#455162'];
      const waist = 14 + 14 * Math.sin(t * 1.7);

      ctx.save();
      ctx.translate(cx - 80, cy - 4);
      ctx.fillStyle = colors[matIdx];
      ctx.globalAlpha = 0.28;
      ctx.beginPath();
      ctx.moveTo(-64, -36);
      ctx.bezierCurveTo(-20, -44, 20, -44 + waist, 64, -28);
      ctx.lineTo(64, 28);
      ctx.bezierCurveTo(20, 44 - waist, -20, 44, -64, 36);
      ctx.closePath();
      ctx.fill();
      ctx.globalAlpha = 1;
      ctx.strokeStyle = colors[matIdx];
      ctx.lineWidth = 2.2;
      ctx.stroke();
      ctx.restore();

      // Live shifting eigenfrequency bars on right side
      for (let i = 0; i < 12; i++) {
        const bx = cx + 32 + i * 15;
        const amp = 18 + 56 * Math.abs(Math.sin(t * 1.4 + i * 0.55 + matIdx * 0.9));
        ctx.fillStyle = i < 4 ? '#3df2ff' : '#f4b860';
        ctx.fillRect(bx, h * 0.72 - amp, 8, amp);
      }
    } else if (step === 3) {
      // Step 4: Flute on twin cradle stands + amber hand-damping cuffs + wireframe acoustic room
      ctx.save();
      ctx.translate(cx, cy + 4);
      const roomPulse = 0.88 + 0.08 * Math.sin(t * 1.8);
      ctx.strokeStyle = 'rgba(61, 242, 255, 0.35)';
      ctx.setLineDash([5, 4]);
      ctx.strokeRect(-145 * roomPulse, -68 * roomPulse, 290 * roomPulse, 136 * roomPulse);
      ctx.setLineDash([]);

      // Cradle stands
      ctx.strokeStyle = '#6c8098';
      ctx.lineWidth = 2.6;
      for (const sx of [-65, 65]) {
        ctx.beginPath();
        ctx.moveTo(sx, 8);
        ctx.lineTo(sx, 56);
        ctx.moveTo(sx - 14, 56);
        ctx.lineTo(sx + 14, 56);
        ctx.stroke();
      }

      // Flute tube body
      ctx.fillStyle = 'rgba(130, 210, 245, 0.25)';
      ctx.strokeStyle = '#8cecff';
      ctx.lineWidth = 2;
      ctx.fillRect(-115, -6, 230, 14);
      ctx.strokeRect(-115, -6, 230, 14);

      // Amber hand-contact damping halos pulsing gently
      const grip = 0.55 + 0.4 * Math.sin(t * 2.5);
      ctx.strokeStyle = `rgba(244, 184, 96, ${grip})`;
      ctx.lineWidth = 3;
      for (const gx of [-22, 28]) {
        ctx.beginPath();
        ctx.ellipse(gx, 1, 8, 13, 0, 0, Math.PI * 2);
        ctx.stroke();
      }
      ctx.restore();
    } else {
      // Step 5: MIDI Keys + .OBJ/.STL 3D Mesh Drop into Solved Wireframe
      ctx.save();
      const dropY = h * 0.32 + Math.sin(t * 2.2) * 8;
      ctx.strokeStyle = '#3df2ff';
      ctx.lineWidth = 1.8;
      ctx.setLineDash([6, 4]);
      ctx.strokeRect(cx - 110, h * 0.12, 220, 96);
      ctx.setLineDash([]);

      // Spinning octahedron OBJ wireframe inside drop zone
      const ang = t * 1.2;
      const r = 28;
      const px = Math.cos(ang) * r;
      const pz = Math.sin(ang) * r * 0.45;
      ctx.strokeStyle = '#62efff';
      ctx.lineWidth = 1.8;
      ctx.beginPath();
      ctx.moveTo(cx, dropY - 26);
      ctx.lineTo(cx + px, dropY + pz);
      ctx.lineTo(cx, dropY + 26);
      ctx.lineTo(cx - px, dropY - pz);
      ctx.closePath();
      ctx.moveTo(cx - px, dropY - pz);
      ctx.lineTo(cx + px, dropY + pz);
      ctx.stroke();

      // Mini MIDI keyboard at bottom
      const activeKey = Math.floor(t * 2.4) % 8;
      for (let k = 0; k < 8; k++) {
        const kx = cx - 96 + k * 24;
        ctx.fillStyle = k === activeKey ? 'rgba(61, 242, 255, 0.72)' : 'rgba(200, 220, 245, 0.14)';
        ctx.strokeStyle = 'rgba(130, 175, 220, 0.45)';
        ctx.fillRect(kx, h * 0.64, 21, 52);
        ctx.strokeRect(kx, h * 0.64, 21, 52);
      }
      ctx.restore();
    }
  }
}
