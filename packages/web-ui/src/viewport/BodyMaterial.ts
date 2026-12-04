import * as THREE from 'three';

export type BodyVisMode = 'material' | 'heatmap' | 'chladni' | 'xray';

export interface BodyMaterialUniforms {
  uTime: { value: number };
  uDispScale: { value: number };
  uModeWeights: { value: number[] };
  uBaseColor: { value: THREE.Color };
  uMetallic: { value: number };
  uRoughness: { value: number };
  uMaterialClass: { value: number };
  uStrikeWorldPos: { value: THREE.Vector3 };
  uMeshSpan: { value: number };
  uStrikeFlash: { value: number };
  uActiveGlow: { value: number };
  uInspectOn: { value: number };
  uInspectPhase: { value: number };
  uScanProgress: { value: number };
  uWorkshopHeat: { value: number };
  uVisMode: { value: number };
}

export interface BodyMaterialSet {
  material: THREE.MeshPhysicalMaterial;
  depthMaterial: THREE.MeshDepthMaterial;
  uniforms: BodyMaterialUniforms;
}

const MODAL_VERTEX_PARS = /* glsl */ `
  uniform float uDispScale;
  uniform float uModeWeights[8];
  uniform float uInspectOn;
  uniform float uInspectPhase;
  attribute float aMode0;
  attribute float aMode1;
  attribute float aMode2;
  attribute float aMode3;
  attribute float aMode4;
  attribute float aMode5;
  attribute float aMode6;
  attribute float aMode7;
  attribute float aInspect;
  varying float vModalDisp;
  varying float vInspect;
  varying vec3 vWorldPos3D;
  varying vec3 vObjNormal;
`;

const MODAL_VERTEX_BODY = /* glsl */ `
  #include <begin_vertex>
  float ffModalDisp =
    aMode0 * uModeWeights[0] +
    aMode1 * uModeWeights[1] +
    aMode2 * uModeWeights[2] +
    aMode3 * uModeWeights[3] +
    aMode4 * uModeWeights[4] +
    aMode5 * uModeWeights[5] +
    aMode6 * uModeWeights[6] +
    aMode7 * uModeWeights[7];
  float ffInspectDisp = aInspect * uInspectPhase;
  ffModalDisp = mix(ffModalDisp, ffInspectDisp, uInspectOn);
  vModalDisp = ffModalDisp;
  vInspect = aInspect;
  float ffDispK = mix(uDispScale, uDispScale * 1.55, uInspectOn);
  transformed += objectNormal * (ffModalDisp * ffDispK);
  vObjNormal = normalize(objectNormal);
  vWorldPos3D = (modelMatrix * vec4(transformed, 1.0)).xyz;
`;

const DEPTH_VERTEX_PARS = /* glsl */ `
  uniform float uDispScale;
  uniform float uModeWeights[8];
  uniform float uInspectOn;
  uniform float uInspectPhase;
  attribute float aMode0;
  attribute float aMode1;
  attribute float aMode2;
  attribute float aMode3;
  attribute float aMode4;
  attribute float aMode5;
  attribute float aMode6;
  attribute float aMode7;
  attribute float aInspect;
`;

const DEPTH_VERTEX_BODY = /* glsl */ `
  #include <begin_vertex>
  float ffModalDisp =
    aMode0 * uModeWeights[0] +
    aMode1 * uModeWeights[1] +
    aMode2 * uModeWeights[2] +
    aMode3 * uModeWeights[3] +
    aMode4 * uModeWeights[4] +
    aMode5 * uModeWeights[5] +
    aMode6 * uModeWeights[6] +
    aMode7 * uModeWeights[7];
  ffModalDisp = mix(ffModalDisp, aInspect * uInspectPhase, uInspectOn);
  float ffDispK = mix(uDispScale, uDispScale * 1.55, uInspectOn);
  transformed += normal * (ffModalDisp * ffDispK);
`;

const FRAGMENT_PARS = /* glsl */ `
  uniform float uTime;
  uniform vec3 uBaseColor;
  uniform float uMetallic;
  uniform float uRoughness;
  uniform int uMaterialClass;
  uniform vec3 uStrikeWorldPos;
  uniform float uMeshSpan;
  uniform float uStrikeFlash;
  uniform float uActiveGlow;
  uniform float uInspectOn;
  uniform float uScanProgress;
  uniform float uWorkshopHeat;
  uniform float uVisMode;

  varying float vModalDisp;
  varying float vInspect;
  varying vec3 vWorldPos3D;
  varying vec3 vObjNormal;

  float ffHash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  float ffVnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = ffHash21(i);
    float b = ffHash21(i + vec2(1.0, 0.0));
    float c = ffHash21(i + vec2(0.0, 1.0));
    float d = ffHash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

  float ffFbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; i++) {
      v += a * ffVnoise(p);
      p = p * 2.03 + vec2(17.1, 31.7);
      a *= 0.5;
    }
    return v;
  }

  vec3 ffTriplanarWeights(vec3 n) {
    vec3 w = pow(abs(n), vec3(4.0));
    return w / max(w.x + w.y + w.z, 1e-5);
  }

  float ffTriplanarNoise(vec3 p, vec3 w, vec2 freq) {
    float nX = ffVnoise(vec2(p.z * freq.x, p.y * freq.y));
    float nY = ffVnoise(vec2(p.x * freq.x, p.z * freq.y));
    float nZ = ffVnoise(vec2(p.x * freq.x, p.y * freq.y));
    return nX * w.x + nY * w.y + nZ * w.z;
  }

  float ffTriplanarFbm(vec3 p, vec3 w, float scale) {
    float fX = ffFbm(p.zy * scale);
    float fY = ffFbm(p.xz * scale);
    float fZ = ffFbm(p.xy * scale);
    return fX * w.x + fY * w.y + fZ * w.z;
  }
`;

/**
 * Creates the physical body material (MeshPhysicalMaterial + custom PBR triplanar grain,
 * dynamic modal displacement & normals, world-space strike ripple, and visualization modes)
 * plus a synchronized MeshDepthMaterial so real-time shadows track modal vibration.
 */
export function createBodyPbrMaterials(): BodyMaterialSet {
  const uniforms: BodyMaterialUniforms = {
    uTime: { value: 0 },
    uDispScale: { value: 0.018 },
    uModeWeights: { value: new Array(8).fill(0) },
    uBaseColor: { value: new THREE.Color(0.58, 0.41, 0.24) },
    uMetallic: { value: 0.1 },
    uRoughness: { value: 0.48 },
    uMaterialClass: { value: 0 },
    uStrikeWorldPos: { value: new THREE.Vector3(0, 0, 0) },
    uMeshSpan: { value: 0.6 },
    uStrikeFlash: { value: 0 },
    uActiveGlow: { value: 0 },
    uInspectOn: { value: 0 },
    uInspectPhase: { value: 0 },
    uScanProgress: { value: 1.5 },
    uWorkshopHeat: { value: 0 },
    uVisMode: { value: 0 }
  };

  const material = new THREE.MeshPhysicalMaterial({
    color: 0xffffff,
    roughness: 0.48,
    metalness: 0.1,
    clearcoat: 0.35,
    clearcoatRoughness: 0.22,
    envMapIntensity: 1.05,
    side: THREE.DoubleSide
  });

  material.customProgramCacheKey = () => 'ff-body-pbr-v1';
  material.onBeforeCompile = (shader) => {
    Object.assign(shader.uniforms, uniforms);

    shader.vertexShader = shader.vertexShader
      .replace('#include <common>', `#include <common>\n${MODAL_VERTEX_PARS}`)
      .replace('#include <begin_vertex>', MODAL_VERTEX_BODY);

    shader.fragmentShader = shader.fragmentShader
      .replace('#include <common>', `#include <common>\n${FRAGMENT_PARS}`)
      .replace(
        '#include <color_fragment>',
        /* glsl */ `
        #include <color_fragment>
        vec3 ffSurfCol = uBaseColor;
        float ffRoughBias = 0.0;
        float ffMicroBump = 0.0;
        vec3 ffW = ffTriplanarWeights(vObjNormal);
        vec3 ffP = vWorldPos3D * 2.4;

        if (uMaterialClass == 0) {
          // Tonewood: triplanar longitudinal fibers & growth rings
          float warp = ffTriplanarFbm(ffP, ffW, 2.2);
          float coordAlongGrain = ffP.z * ffW.y + ffP.y * ffW.x + ffP.y * ffW.z;
          float rings = 0.5 + 0.5 * sin(abs(coordAlongGrain) * 92.0 + warp * 2.6);
          float earlyLate = smoothstep(0.25, 0.88, pow(rings, 2.2));
          float pores = ffTriplanarNoise(ffP, ffW, vec2(18.0, 185.0));
          vec3 lateWood = ffSurfCol * vec3(0.82, 0.75, 0.67);
          vec3 earlyWood = ffSurfCol * vec3(1.08, 1.04, 0.98);
          ffSurfCol = mix(earlyWood, lateWood, earlyLate * 0.68) * mix(0.92, 1.05, pores);
          ffRoughBias = -0.07 * (1.0 - earlyLate);
          ffMicroBump = (rings - 0.5) * 0.03 + (pores - 0.5) * 0.02;
        } else if (uMaterialClass == 1) {
          // Machined / Cast Metal: anisotropic triplanar brushed micro-grooves
          float brushed = ffTriplanarNoise(ffP, ffW, vec2(14.0, 210.0));
          float patina = ffTriplanarFbm(ffP, ffW, 4.2);
          ffSurfCol *= mix(0.88, 1.10, 0.65 * brushed + 0.35 * patina);
          ffRoughBias = mix(-0.06, 0.08, patina);
          ffMicroBump = (brushed - 0.5) * 0.04;
        } else if (uMaterialClass == 2) {
          // Quartz Crystal / Optical Ice
          float frost = ffTriplanarFbm(ffP, ffW, 8.5);
          ffSurfCol = mix(ffSurfCol, vec3(0.76, 0.94, 1.0), 0.16 * frost);
          ffMicroBump = (frost - 0.5) * 0.045;
        } else if (uMaterialClass == 3) {
          // Volcanic Obsidian
          float conch = sin(length(ffP) * 28.0 + ffTriplanarFbm(ffP, ffW, 4.0) * 4.5);
          ffSurfCol = mix(ffSurfCol, vec3(0.11, 0.15, 0.23), 0.24);
          ffMicroBump = conch * 0.025;
        } else if (uMaterialClass == 4) {
          // Single-Crystal Diamond
          float facet = floor(ffTriplanarFbm(ffP, ffW, 7.5) * 6.0) / 6.0;
          ffMicroBump = (facet - 0.5) * 0.055;
        } else if (uMaterialClass == 5) {
          // Carbon Fiber 2x2 Twill Composite
          vec2 uvCF = (ffP.xz * ffW.y + ffP.zy * ffW.x + ffP.xy * ffW.z) * 48.0;
          float diag = sin(uvCF.x + uvCF.y * 0.5) * sin(uvCF.y - uvCF.x * 0.5);
          float cell = step(0.0, fract(uvCF.x * 0.25 + floor(uvCF.y * 0.5) * 0.25) - 0.5);
          float sheen = mix(0.78, 1.24, cell * 0.65 + (diag * 0.5 + 0.5) * 0.35);
          ffSurfCol *= sheen;
          ffRoughBias = mix(-0.08, 0.09, cell);
          ffMicroBump = diag * 0.045;
        } else if (uMaterialClass == 6) {
          // Fine Kiln Porcelain / Ceramic Glaze
          float glaze = ffTriplanarFbm(ffP, ffW, 5.5);
          float speck = smoothstep(0.76, 0.92, ffTriplanarNoise(ffP, ffW, vec2(44.0, 44.0)));
          ffSurfCol = mix(ffSurfCol, ffSurfCol * vec3(1.04, 1.02, 0.98), glaze * 0.25) * (1.0 - speck * 0.08);
          ffRoughBias = -0.04;
          ffMicroBump = (glaze - 0.5) * 0.015;
        } else if (uMaterialClass == 7) {
          // Muonionalusta Meteorite: 3-angle Widmanstatten etching bands
          vec2 mp = (ffP.xz * ffW.y + ffP.zy * ffW.x + ffP.xy * ffW.z) * 14.0;
          float b0 = sin(mp.x * 2.2);
          float b1 = sin((mp.x * 0.5 + mp.y * 0.866) * 2.4);
          float b2 = sin((mp.x * 0.5 - mp.y * 0.866) * 2.1);
          float widman = smoothstep(-0.2, 0.55, b0 * 0.5 + b1 * 0.35 + b2 * 0.25);
          ffSurfCol *= mix(0.74, 1.24, widman);
          ffRoughBias = mix(0.08, -0.09, widman);
          ffMicroBump = (widman - 0.5) * 0.045;
        } else if (uMaterialClass == 8) {
          // Single-Crystal MEMS Silicon wafer
          float gridSi = ffTriplanarNoise(ffP, ffW, vec2(32.0, 32.0));
          ffSurfCol = mix(ffSurfCol, vec3(0.24, 0.29, 0.38), 0.25 + 0.1 * gridSi);
          ffRoughBias = -0.03;
        } else if (uMaterialClass == 9) {
          // Stretched Rawhide / Parchment organic collagen grain
          float fiber = ffTriplanarFbm(ffP, ffW, 9.5);
          float poresR = ffTriplanarNoise(ffP, ffW, vec2(26.0, 26.0));
          ffSurfCol *= mix(0.86, 1.12, fiber * 0.7 + poresR * 0.3);
          ffRoughBias = mix(-0.04, 0.08, poresR);
          ffMicroBump = (fiber - 0.5) * 0.035;
        } else if (uMaterialClass == 10) {
          // Iridescent Hopper Bismuth Crystal stepped terraces
          vec2 bp = (ffP.xz * ffW.y + ffP.zy * ffW.x + ffP.xy * ffW.z) * 5.0;
          float stepH = floor((abs(sin(bp.x * 3.1)) * 0.5 + abs(cos(bp.y * 3.1)) * 0.5) * 6.0) / 6.0;
          vec3 biox = 0.5 + 0.5 * cos(vec3(0.0, 2.09, 4.18) + stepH * 5.4);
          ffSurfCol = mix(ffSurfCol, biox * 0.92, 0.58);
          ffRoughBias = -0.05;
          ffMicroBump = (stepH - 0.5) * 0.07;
        } else if (uMaterialClass == 11) {
          // Auxetic Re-Entrant Honeycomb Metamaterial
          vec2 ap = (ffP.xz * ffW.y + ffP.zy * ffW.x + ffP.xy * ffW.z) * 18.0;
          float bow = abs(sin(ap.x) + sin(ap.y * 1.15 + cos(ap.x * 2.0) * 0.45));
          float ribLine = 1.0 - smoothstep(0.18, 0.34, bow);
          ffSurfCol = mix(ffSurfCol * 0.78, vec3(0.32, 0.92, 0.96), ribLine * 0.55);
          ffMicroBump = ribLine * 0.05;
        } else if (uMaterialClass == 12) {
          // Silica Aerogel porous Rayleigh scatter
          float mist = ffTriplanarFbm(ffP, ffW, 6.0);
          ffSurfCol = mix(ffSurfCol, vec3(0.68, 0.90, 1.0), 0.25 * mist);
          ffMicroBump = (mist - 0.5) * 0.025;
        } else if (uMaterialClass == 13) {
          // Fluorescent Uranium Glass (olive tint under ambient, 520nm glow in emissive)
          float swirl = ffTriplanarFbm(ffP, ffW, 3.8);
          ffSurfCol = mix(ffSurfCol, vec3(0.72, 0.94, 0.32), 0.25 * swirl);
          ffMicroBump = (swirl - 0.5) * 0.015;
        }

        if (uVisMode > 0.5 && uVisMode < 2.5) {
          // Neutral analytical acoustic substrate in Phase / Chladni inspection modes
          ffSurfCol = vec3(0.08, 0.12, 0.18);
        }
        diffuseColor.rgb *= ffSurfCol;
      `
      )
      .replace(
        '#include <roughnessmap_fragment>',
        /* glsl */ `
        #include <roughnessmap_fragment>
        roughnessFactor = clamp(roughnessFactor + ffRoughBias, 0.06, 0.95);
        if (uVisMode > 0.5 && uVisMode < 2.5) {
          roughnessFactor = 0.62;
        }
      `
      )
      .replace(
        '#include <normal_fragment_maps>',
        /* glsl */ `
        #include <normal_fragment_maps>
        // Subtle micro-grain normal perturbation + dynamic modal slope perturbation
        vec3 ffDx = dFdx(vWorldPos3D);
        vec3 ffDy = dFdy(vWorldPos3D);
        vec3 ffDynWorldN = cross(ffDx, ffDy);
        float ffDynLen = length(ffDynWorldN);
        if (ffDynLen > 1e-7) {
          vec3 ffDynViewN = normalize((viewMatrix * vec4(ffDynWorldN / ffDynLen, 0.0)).xyz);
          if (dot(ffDynViewN, normal) < 0.0) ffDynViewN = -ffDynViewN;
          float ffDispBlend = clamp(abs(vModalDisp) * 2.2, 0.0, 0.55);
          normal = normalize(mix(normal, ffDynViewN, ffDispBlend));
        }
        normal = normalize(normal + vec3(ffMicroBump, -ffMicroBump * 0.6, 0.0));
      `
      )
      .replace(
        '#include <emissivemap_fragment>',
        /* glsl */ `
        #include <emissivemap_fragment>
        vec3 ffCyan = vec3(0.24, 0.95, 1.0);
        vec3 ffAmber = vec3(0.96, 0.72, 0.38);

        // 3D World-space strike wavefront ripple (seamless across any 3D/OBJ geometry)
        float ffDistW = length(vWorldPos3D - uStrikeWorldPos) / max(uMeshSpan, 0.15);
        float ffWavePhase = ffDistW * 26.0 - (1.0 - uStrikeFlash) * 15.0;
        float ffRipple = exp(-ffDistW * 5.2) * (0.5 + 0.5 * cos(ffWavePhase)) * uStrikeFlash;

        if (uVisMode < 0.5 || uVisMode >= 2.5) {
          // Material PBR mode or X-Ray wire mode: subtle bioluminescent acoustic overlay
          float ffAbsM = abs(vModalDisp);
          float ffAntiNode = clamp(ffAbsM * mix(2.2, 3.6, uWorkshopHeat), 0.0, 1.0);
          float ffNodeLine = smoothstep(0.08, 0.0, ffAbsM) * uActiveGlow * 0.24;
          totalEmissiveRadiance += ffCyan * (ffAntiNode * mix(0.65, 0.98, uWorkshopHeat) + ffRipple * 1.15 + ffNodeLine);
          totalEmissiveRadiance += ffAmber * (pow(ffRipple, 3.0) * 0.5);

          // Dark-material Fresnel silhouette lift so obsidian / grenadilla never disappear into #070b11
          float ffBaseLum = dot(uBaseColor, vec3(0.299, 0.587, 0.114));
          float ffDarkLift = smoothstep(0.24, 0.06, ffBaseLum);
          float ffNoV = clamp(dot(normalize(normal), normalize(vViewPosition)), 0.0, 1.0);
          totalEmissiveRadiance += vec3(0.16, 0.36, 0.50) * pow(1.0 - ffNoV, 3.0) * ffDarkLift * 0.42;

          // Diamond grazing prismatic shimmer / Silicon iridescence / Uranium fluorescence / Aerogel rim
          if (uMaterialClass == 4) {
            vec3 ffPrism = 0.5 + 0.5 * cos(vec3(0.0, 2.09, 4.18) + (vWorldPos3D.x * 12.0 + vWorldPos3D.z * 9.0 + uTime * 0.4));
            totalEmissiveRadiance += ffPrism * pow(1.0 - ffNoV, 2.8) * 0.26;
          } else if (uMaterialClass == 8 || uMaterialClass == 10) {
            vec3 ffFilm = 0.5 + 0.5 * cos(vec3(0.0, 2.09, 4.18) + (1.0 - ffNoV) * 5.2 + vWorldPos3D.x * 6.0);
            totalEmissiveRadiance += ffFilm * pow(1.0 - ffNoV, 1.9) * 0.22;
          } else if (uMaterialClass == 9) {
            totalEmissiveRadiance += vec3(0.88, 0.62, 0.34) * pow(1.0 - ffNoV, 2.6) * 0.24;
          } else if (uMaterialClass == 12) {
            totalEmissiveRadiance += vec3(0.36, 0.80, 0.98) * pow(1.0 - ffNoV, 2.2) * 0.36;
          } else if (uMaterialClass == 13) {
            float uGlow = pow(1.0 - ffNoV, 2.1) * 0.58 + clamp(ffAbsM * 2.8, 0.0, 0.55);
            totalEmissiveRadiance += vec3(0.45, 0.98, 0.16) * uGlow;
          }
        } else if (uVisMode < 1.5) {
          // Signed Phase Heatmap mode (+ Cyan / - Amber) with anti-aliased iso-contours
          float ffNormDisp = clamp(vModalDisp * 4.2, -1.0, 1.0);
          vec3 ffSignCol = ffNormDisp >= 0.0 ? ffCyan : ffAmber;
          float ffContourFreq = abs(ffNormDisp) * 4.0;
          float ffFrac = abs(fract(ffContourFreq - 0.5) - 0.5);
          float ffFw = max(fwidth(ffContourFreq), 1e-4);
          float ffIso = (1.0 - smoothstep(0.8 * ffFw, 2.0 * ffFw, ffFrac)) * smoothstep(0.05, 0.2, abs(ffNormDisp));
          totalEmissiveRadiance += ffSignCol * (abs(ffNormDisp) * 0.85 + ffIso * 0.32) + ffCyan * (ffRipple * 0.85);
        } else {
          // Chladni Nodal Contour mode (live or steady inspect)
          float ffField = uInspectOn > 0.5 ? vInspect : vModalDisp * 3.0;
          float ffWLine = max(fwidth(ffField), 1e-5);
          float ffGrad = length(vec2(dFdx(ffField), dFdy(ffField)));
          float ffActiveMask = uInspectOn > 0.5 ? 1.0 : smoothstep(0.0004, 0.01, ffGrad) * smoothstep(0.01, 0.06, uActiveGlow);
          float ffZeroLine = (1.0 - smoothstep(0.9 * ffWLine, 2.3 * ffWLine, abs(ffField))) * ffActiveMask;
          float ffIso = (1.0 - smoothstep(0.6 * ffWLine, 1.7 * ffWLine, abs(abs(ffField) - 0.25))) * 0.5 * ffActiveMask;
          float ffGain = uInspectOn > 0.5 ? 1.0 : clamp(0.45 + uActiveGlow * 1.35, 0.45, 1.0);
          totalEmissiveRadiance += (ffCyan * ffZeroLine * 1.15 + ffAmber * ffIso) * ffGain + ffCyan * (ffRipple * 0.75);
        }

        if (uWorkshopHeat > 0.5 && uInspectOn < 0.5 && uVisMode < 0.5) {
          float ffWf = abs(vModalDisp);
          float ffWfw = max(fwidth(ffWf), 1e-4);
          float ffChladni = (1.0 - smoothstep(0.8 * ffWfw, 2.2 * ffWfw, ffWf)) * clamp(uActiveGlow * 1.8, 0.12, 0.65);
          totalEmissiveRadiance *= (1.0 - ffChladni * 0.55);
        }

        // FEM hot-swap 3D X-sweep scanline
        if (uScanProgress < 1.2) {
          float ffNormX = (vWorldPos3D.x / max(uMeshSpan, 0.2)) + 0.5;
          float ffScanBand = exp(-pow((ffNormX - uScanProgress) * 12.0, 2.0)) * smoothstep(1.2, 0.95, uScanProgress);
          totalEmissiveRadiance += ffCyan * ffScanBand * 0.72;
        }

        // Inspect lock overlay works on top of any mode
        if (uInspectOn > 0.5 && (uVisMode < 1.5 || uVisMode >= 2.5)) {
          float ffF = vInspect;
          float ffW2 = max(fwidth(ffF), 1e-6);
          float ffLine = 1.0 - smoothstep(0.9 * ffW2, 2.2 * ffW2, abs(ffF));
          float ffIso2 = (1.0 - smoothstep(0.6 * ffW2, 1.6 * ffW2, abs(abs(ffF) - 0.25))) * 0.55;
          totalEmissiveRadiance += ffAmber * ffIso2 + ffCyan * (ffLine * 1.25);
        }
      `
      );
  };

  const depthMaterial = new THREE.MeshDepthMaterial({
    depthPacking: THREE.RGBADepthPacking,
    side: THREE.DoubleSide
  });
  depthMaterial.customProgramCacheKey = () => 'ff-body-depth-v1';
  depthMaterial.onBeforeCompile = (shader) => {
    shader.uniforms.uDispScale = uniforms.uDispScale;
    shader.uniforms.uModeWeights = uniforms.uModeWeights;
    shader.uniforms.uInspectOn = uniforms.uInspectOn;
    shader.uniforms.uInspectPhase = uniforms.uInspectPhase;

    shader.vertexShader = shader.vertexShader
      .replace('#include <common>', `#include <common>\n${DEPTH_VERTEX_PARS}`)
      .replace('#include <begin_vertex>', DEPTH_VERTEX_BODY);
  };

  return { material, depthMaterial, uniforms };
}
