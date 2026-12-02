import { Lang } from '../config/i18n';
import { VerificationSummary } from '../config/verificationStatus';

const TOTAL_TRIALS = 20;
const PASS_MAX_CORRECT = 14; // P(X >= 15 | n=20, p=0.5) = 0.02069

function binomialUpperTail(k: number, n: number): number {
  let sum = 0;
  for (let i = k; i <= n; i++) {
    let coeff = 1;
    for (let j = 1; j <= i; j++) {
      coeff = (coeff * (n - j + 1)) / j;
    }
    sum += coeff;
  }
  return sum / Math.pow(2, n);
}

function computeRms(buf: AudioBuffer): number {
  let sumSq = 0;
  let total = 0;
  for (let c = 0; c < buf.numberOfChannels; c++) {
    const ch = buf.getChannelData(c);
    for (let i = 0; i < ch.length; i++) {
      sumSq += ch[i] * ch[i];
    }
    total += ch.length;
  }
  return total > 0 ? Math.sqrt(sumSq / total) : 0;
}

export class AbxTestController {
  private ctx: AudioContext | null = null;
  private activeSource: AudioBufferSourceNode | null = null;
  private bufA: AudioBuffer | null = null;
  private bufB: AudioBuffer | null = null;
  private nameA = '';
  private nameB = '';
  private gainA = 1.0;
  private gainB = 1.0;
  private rmsMatch = true;

  private trials: Array<{ xIsB: boolean; choiceIsB: boolean | null }> = [];
  private currentIdx = 0;

  dispose(): void {
    this.stopAudio();
    if (this.ctx) {
      void this.ctx.close();
      this.ctx = null;
    }
  }

  private ensureContext(): AudioContext {
    if (!this.ctx) {
      const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
      this.ctx = new AudioCtx();
    }
    if (this.ctx.state === 'suspended') {
      void this.ctx.resume();
    }
    return this.ctx;
  }

  stopAudio(): void {
    if (this.activeSource) {
      try {
        this.activeSource.stop();
      } catch {
        /* ignore */
      }
      this.activeSource.disconnect();
      this.activeSource = null;
    }
  }

  private recomputeRmsGains(): void {
    if (!this.bufA || !this.bufB || !this.rmsMatch) {
      this.gainA = 1.0;
      this.gainB = 1.0;
      return;
    }
    const rA = Math.max(computeRms(this.bufA), 1e-6);
    const rB = Math.max(computeRms(this.bufB), 1e-6);
    const target = Math.min(0.16, Math.max(rA, rB));
    this.gainA = Math.min(4.0, target / rA);
    this.gainB = Math.min(4.0, target / rB);
  }

  private playBuffer(buf: AudioBuffer, scalarGain: number): void {
    const ctx = this.ensureContext();
    this.stopAudio();
    const src = ctx.createBufferSource();
    src.buffer = buf;
    const gain = ctx.createGain();
    const now = ctx.currentTime;
    gain.gain.setValueAtTime(0.0, now);
    gain.gain.linearRampToValueAtTime(scalarGain, now + 0.004);
    src.connect(gain).connect(ctx.destination);
    src.onended = () => {
      if (this.activeSource === src) this.activeSource = null;
    };
    src.start(now);
    this.activeSource = src;
  }

  private startNewSession(): void {
    this.trials = [];
    const arr = new Uint8Array(TOTAL_TRIALS);
    crypto.getRandomValues(arr);
    for (let i = 0; i < TOTAL_TRIALS; i++) {
      this.trials.push({ xIsB: (arr[i] & 1) === 1, choiceIsB: null });
    }
    this.currentIdx = 0;
  }

  renderInto(container: HTMLElement, summary: VerificationSummary, lang: Lang): void {
    const isJa = lang === 'ja';
    container.innerHTML = '';

    // 1. Scope note + stage table (plain typographic hierarchy, zero decorative chips)
    const scopeP = document.createElement('p');
    scopeP.className = 'ff-verify-scope';
    scopeP.textContent = summary.scopeNote;
    container.appendChild(scopeP);

    const table = document.createElement('table');
    table.className = 'ff-verify-table';
    table.innerHTML = `
      <thead>
        <tr>
          <th>${isJa ? '段' : 'Stage'}</th>
          <th>${isJa ? '判定項目' : 'Criterion'}</th>
          <th>${isJa ? '許容幅' : 'Tolerance'}</th>
          <th>${isJa ? '状態' : 'Status'}</th>
        </tr>
      </thead>
      <tbody></tbody>
    `;
    const tbody = table.querySelector('tbody')!;
    for (const st of summary.stages) {
      const tr = document.createElement('tr');
      tr.title = st.detail;
      const statusText =
        st.status === 'passed'
          ? isJa ? '通過' : 'Passed'
          : isJa ? '未検証' : 'Unverified';
      tr.innerHTML = `
        <td class="ff-verify-stage-col">${st.stageLabel}</td>
        <td>
          <div class="ff-verify-crit">${st.target}</div>
          <div class="ff-verify-detail">${st.detail}</div>
        </td>
        <td class="ff-verify-tol">${st.tolerance}</td>
        <td class="ff-verify-status ${st.status === 'passed' ? 'is-passed' : 'is-pending'}">${statusText}</td>
      `;
      tbody.appendChild(tr);
    }
    container.appendChild(table);

    // 2. Blind ABX Evaluator section (20 trials, p-value against definition-of-perfect.md)
    const abxSection = document.createElement('div');
    abxSection.className = 'ff-abx-section';

    const h3 = document.createElement('h3');
    h3.className = 'ff-verify-heading';
    h3.textContent = isJa
      ? '目隠し聴き比べ（ABX 20試行）'
      : 'Blind listening comparison (20-trial ABX)';
    abxSection.appendChild(h3);

    const desc = document.createElement('p');
    desc.className = 'ff-verify-sub';
    desc.textContent = isJa
      ? '実物の録音WAV（A）と物理モードの合成WAV（B）を読み込み、未知のXがどちらかを20回判定します。14回以下の正解なら偶然の範囲（合格）です。'
      : 'Load a physical recording WAV (A) and an engine render WAV (B), then identify whether X matches A or B across 20 randomized trials. 14 or fewer correct passes.';
    abxSection.appendChild(desc);

    const fileGrid = document.createElement('div');
    fileGrid.className = 'ff-abx-files';

    const inputA = document.createElement('input');
    inputA.type = 'file';
    inputA.accept = '.wav,audio/*';
    inputA.hidden = true;

    const inputB = document.createElement('input');
    inputB.type = 'file';
    inputB.accept = '.wav,audio/*';
    inputB.hidden = true;

    const btnLoadA = document.createElement('button');
    btnLoadA.type = 'button';
    btnLoadA.className = 'ff-btn';
    const btnLoadB = document.createElement('button');
    btnLoadB.type = 'button';
    btnLoadB.className = 'ff-btn';

    const updateFileLabels = () => {
      btnLoadA.textContent = this.nameA
        ? `A: ${this.nameA}`
        : isJa ? '音声 A を選択 (実物録音 WAV)…' : 'Select audio A (recording WAV)…';
      btnLoadB.textContent = this.nameB
        ? `B: ${this.nameB}`
        : isJa ? '音声 B を選択 (エンジン WAV)…' : 'Select audio B (engine WAV)…';
    };
    updateFileLabels();

    const rmsToggle = document.createElement('label');
    rmsToggle.className = 'ff-toggle';
    rmsToggle.style.marginBottom = '0';
    const rmsSpan = document.createElement('span');
    rmsSpan.className = 'ff-field-label';
    rmsSpan.textContent = isJa ? 'AとBの実効音量（RMS）を揃える' : 'Match RMS loudness between A and B';
    const rmsCb = document.createElement('input');
    rmsCb.type = 'checkbox';
    rmsCb.checked = this.rmsMatch;
    rmsCb.addEventListener('change', () => {
      this.rmsMatch = rmsCb.checked;
      this.recomputeRmsGains();
    });
    rmsToggle.append(rmsSpan, rmsCb);

    const stageBox = document.createElement('div');
    stageBox.className = 'ff-abx-stage';

    const loadAudioFromFile = async (file: File, slot: 'A' | 'B') => {
      try {
        const ctx = this.ensureContext();
        const arr = await file.arrayBuffer();
        const decoded = await ctx.decodeAudioData(arr.slice(0));
        if (slot === 'A') {
          this.bufA = decoded;
          this.nameA = file.name;
        } else {
          this.bufB = decoded;
          this.nameB = file.name;
        }
        this.recomputeRmsGains();
        updateFileLabels();
        if (this.bufA && this.bufB) {
          this.startNewSession();
        }
        renderSessionState();
      } catch (err) {
        stageBox.textContent = isJa
          ? `WAVの読み込みに失敗しました: ${String(err)}`
          : `Failed to decode audio file: ${String(err)}`;
      }
    };

    btnLoadA.addEventListener('click', () => inputA.click());
    btnLoadB.addEventListener('click', () => inputB.click());
    inputA.addEventListener('change', () => {
      const f = inputA.files?.[0];
      if (f) void loadAudioFromFile(f, 'A');
      inputA.value = '';
    });
    inputB.addEventListener('change', () => {
      const f = inputB.files?.[0];
      if (f) void loadAudioFromFile(f, 'B');
      inputB.value = '';
    });

    fileGrid.append(btnLoadA, btnLoadB, inputA, inputB);
    abxSection.append(fileGrid, rmsToggle, stageBox);

    const renderSessionState = () => {
      stageBox.innerHTML = '';
      if (!this.bufA || !this.bufB) {
        stageBox.textContent = isJa
          ? '2つのWAVファイルを選択すると、20試行のブラインドテストが始まります。'
          : 'Load both WAV files above to begin a 20-trial blind test.';
        return;
      }

      if (this.currentIdx >= TOTAL_TRIALS) {
        let correct = 0;
        for (const tr of this.trials) {
          if (tr.choiceIsB === tr.xIsB) correct++;
        }
        const pVal = binomialUpperTail(correct, TOTAL_TRIALS);
        const passed = correct <= PASS_MAX_CORRECT;

        const resLine = document.createElement('div');
        resLine.className = `ff-abx-result ${passed ? 'is-passed' : 'is-distinguished'}`;
        resLine.textContent = isJa
          ? `結果: ${TOTAL_TRIALS}回中 ${correct}回正解 (片側 p = ${(pVal * 100).toFixed(1)}%) — ${passed ? '合格（統計的に区別不能）' : '不合格（聴き分けられました）'}`
          : `Result: ${correct} / ${TOTAL_TRIALS} correct (one-sided p = ${(pVal * 100).toFixed(1)}%) — ${passed ? 'Indistinguishable (Pass)' : 'Distinguishable (Fail)'}`;

        const restartBtn = document.createElement('button');
        restartBtn.type = 'button';
        restartBtn.className = 'ff-btn';
        restartBtn.textContent = isJa ? 'シャッフルしてもう一度試す' : 'Shuffle & run another 20 trials';
        restartBtn.addEventListener('click', () => {
          this.startNewSession();
          renderSessionState();
        });

        stageBox.append(resLine, restartBtn);
        return;
      }

      const trial = this.trials[this.currentIdx];

      const progress = document.createElement('div');
      progress.className = 'ff-abx-progress';
      progress.textContent = isJa
        ? `試行 ${this.currentIdx + 1} / ${TOTAL_TRIALS}`
        : `Trial ${this.currentIdx + 1} of ${TOTAL_TRIALS}`;

      const listenRow = document.createElement('div');
      listenRow.className = 'ff-abx-listen-row';

      const playA = document.createElement('button');
      playA.type = 'button';
      playA.className = 'ff-btn';
      playA.textContent = isJa ? '▶ A を聴く' : '▶ Listen A';
      playA.addEventListener('click', () => this.playBuffer(this.bufA!, this.gainA));

      const playB = document.createElement('button');
      playB.type = 'button';
      playB.className = 'ff-btn';
      playB.textContent = isJa ? '▶ B を聴く' : '▶ Listen B';
      playB.addEventListener('click', () => this.playBuffer(this.bufB!, this.gainB));

      const playX = document.createElement('button');
      playX.type = 'button';
      playX.className = 'ff-btn active';
      playX.textContent = isJa ? '▶ X を聴く' : '▶ Listen X';
      playX.addEventListener('click', () => {
        const targetBuf = trial.xIsB ? this.bufB! : this.bufA!;
        const targetGain = trial.xIsB ? this.gainB : this.gainA;
        this.playBuffer(targetBuf, targetGain);
      });

      listenRow.append(playA, playB, playX);

      const answerRow = document.createElement('div');
      answerRow.className = 'ff-abx-answer-row';

      const ansA = document.createElement('button');
      ansA.type = 'button';
      ansA.className = 'ff-btn';
      ansA.textContent = isJa ? 'X は A と同じ' : 'X is A';
      ansA.addEventListener('click', () => {
        this.stopAudio();
        trial.choiceIsB = false;
        this.currentIdx++;
        renderSessionState();
      });

      const ansB = document.createElement('button');
      ansB.type = 'button';
      ansB.className = 'ff-btn';
      ansB.textContent = isJa ? 'X は B と同じ' : 'X is B';
      ansB.addEventListener('click', () => {
        this.stopAudio();
        trial.choiceIsB = true;
        this.currentIdx++;
        renderSessionState();
      });

      answerRow.append(ansA, ansB);
      stageBox.append(progress, listenRow, answerRow);
    };

    renderSessionState();
    container.appendChild(abxSection);
  }
}
