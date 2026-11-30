export interface ExciterCompatibility {
  allowed: Set<number>;
  fallback: number;
  reasonEn: Record<number, string>;
  reasonJa: Record<number, string>;
}

/**
 * Enforces physical plausibility between 3D body geometry, attached string network,
 * and excitation mechanism so impossible pairings are clearly blocked.
 *
 * bodyType:
 *  0 GrandSoundboard, 1 RevolvedBell, 2 ArchMarimbaBar, 3 RectangularPlate,
 *  4 HollowBox, 5 CustomMesh, 6 TubularBore, 7 AcousticGuitarBody, 8 ArchedViolinBody
 * excitation:
 *  0 Hammer, 1 Pluck, 2 Bow, 3 AirJet, 4 SingleReed
 */
export function getAllowedExciters(bodyType: number, stringsEnabled: boolean): ExciterCompatibility {
  const allowed = new Set<number>([0]); // Striking with a hammer/mallet is always physically possible.
  const reasonEn: Record<number, string> = {};
  const reasonJa: Record<number, string> = {};

  const isStringCapableBody = bodyType === 0 || bodyType === 7 || bodyType === 8 || bodyType === 4 || bodyType === 9;
  const isWindBody = bodyType === 6 || bodyType === 4;

  // Pluck (1): requires attached strings or stringed body
  if (stringsEnabled || (isStringCapableBody && bodyType !== 9)) {
    allowed.add(1);
  } else {
    reasonEn[1] = 'Plucking requires strings — enable "3D Coupled String Bridge" first.';
    reasonJa[1] = '撥弦には弦が必要です。「3D 連成弦ブリッジ」をONにすると選択できます。';
  }

  // Bow (2): valid on strings, singing bowls/bells (1), Chladni plates (3), or OutlineShell (9)
  if (stringsEnabled || bodyType === 1 || bodyType === 3 || bodyType === 9) {
    allowed.add(2);
  } else {
    reasonEn[2] = 'Bowing is only valid with strings attached, singing bowls/bells, or Chladni plates.';
    reasonJa[2] = '擦弦（弓弾き）は弦を張るか、ベル/ボウル・クラドニ板の形状でのみ有効です。';
  }

  // AirJet (3) & SingleReed (4): only physically valid on hollow air columns or chambers
  if (isWindBody) {
    allowed.add(3);
    allowed.add(4);
  } else {
    reasonEn[3] = 'Air Jet requires a hollow wind bore or acoustic air chamber.';
    reasonEn[4] = 'Single Reed requires a hollow wind bore or acoustic air chamber.';
    reasonJa[3] = 'エアジェットは管楽器ボアまたは中空アコースティック箱胴でのみ吹鳴できます。';
    reasonJa[4] = 'リード励振は管楽器ボアまたは中空アコースティック箱胴でのみ吹鳴できます。';
  }

  let fallback = 0;
  if (bodyType === 6 && allowed.has(3)) fallback = 3;
  else if ((bodyType === 7 || bodyType === 8) && allowed.has(1)) fallback = 1;

  return { allowed, fallback, reasonEn, reasonJa };
}

export interface StringMaterialDef {
  id: number;
  labelEn: string;
  labelJa: string;
  modulusGPa: number;
  densityKgM3: number;
  dampingHint: number;
  brightnessHint: number;
  colorHex: number;
}

export const STRING_MATERIALS: StringMaterialDef[] = [
  { id: 0, labelEn: 'High-Carbon Steel', labelJa: '高炭素スチール弦', modulusGPa: 205, densityKgM3: 7850, dampingHint: 0.72, brightnessHint: 0.72, colorHex: 0x92ecff },
  { id: 1, labelEn: 'Monofilament Nylon', labelJa: 'ナイロン弦', modulusGPa: 3.4, densityKgM3: 1140, dampingHint: 1.05, brightnessHint: 0.44, colorHex: 0xdbe9f6 },
  { id: 2, labelEn: 'Phosphor Bronze Wound', labelJa: 'フォスファー・ブロンズ巻弦', modulusGPa: 115, densityKgM3: 8800, dampingHint: 0.80, brightnessHint: 0.64, colorHex: 0xf4b860 },
  { id: 3, labelEn: 'Natural Gut (Baroque)', labelJa: 'ガット弦 (羊腸)', modulusGPa: 4.8, densityKgM3: 1320, dampingHint: 1.15, brightnessHint: 0.48, colorHex: 0xe6d4aa },
  { id: 4, labelEn: 'Aerospace Titanium', labelJa: 'チタン弦', modulusGPa: 114, densityKgM3: 4430, dampingHint: 0.65, brightnessHint: 0.78, colorHex: 0xb7d0e8 }
];

/**
 * Computes physical string bending inharmonicity B ~ (E * d^4) / (T * L^2)
 * scaled into normalized DSP [0..1] range along with material visual color.
 */
export function computeStringPhysics(
  materialId: number,
  gaugeMm: number,
  tensionN: number,
  bodyLengthM: number
): { inharmonicity: number; dampingHint: number; brightnessHint: number; colorHex: number } {
  const mat = STRING_MATERIALS.find((m) => m.id === materialId) ?? STRING_MATERIALS[0];
  const d = Math.max(0.2, Math.min(2.5, gaugeMm)) * 1e-3; // meters
  const T = Math.max(15.0, Math.min(220.0, tensionN));
  const L = Math.max(0.22, Math.min(1.6, bodyLengthM * 0.78));
  const E = mat.modulusGPa * 1e9;
  // Euler-Bernoulli stiffness parameter B = (pi^3 * E * d^4) / (64 * T * L^2)
  const B = (Math.PI * Math.PI * Math.PI * E * Math.pow(d, 4)) / (64 * T * L * L);
  // Map typical musical B (~1e-5 .. 5e-3) perceptually onto DSP [0.02 .. 0.96]
  const inharmonicity = Math.max(0.02, Math.min(0.96, Math.pow(B / 0.0028, 0.36)));
  return {
    inharmonicity,
    dampingHint: mat.dampingHint,
    brightnessHint: mat.brightnessHint,
    colorHex: mat.colorHex
  };
}
