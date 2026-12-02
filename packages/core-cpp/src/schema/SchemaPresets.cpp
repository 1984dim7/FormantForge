#include "formant/schema/ParamRegistry.hpp"

namespace ff {

MaterialParams getMaterialPreset(MaterialId id) {
    MaterialParams m;
    m.id = id;
    switch (id) {
        case MaterialId::SitkaSpruce:
            m.name = "Sitka Spruce";
            m.youngsModulusPa = 1.38e10;
            m.transverseRatio = 0.075;
            m.poissonRatio = 0.37;
            m.densityKgM3 = 430.0;
            m.rayleighAlpha = 1.6;
            m.rayleighBeta = 1.8e-7;
            m.grainAngleDeg = 16.0;
            m.baseColorRgb = {0.62f, 0.44f, 0.25f};
            m.metallic = 0.06f;
            m.roughness = 0.48f;
            break;
        case MaterialId::CastBronze:
            m.name = "Cast Bell Bronze";
            m.youngsModulusPa = 1.05e11;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.34;
            m.densityKgM3 = 8600.0;
            m.rayleighAlpha = 0.42;
            m.rayleighBeta = 4.5e-8;
            m.thermalExpansionPerK = 18.0e-6;
            m.thermalConductivityWmK = 50.0;
            m.specificHeatJKgK = 380.0;
            m.intrinsicLossFactor = 2.0e-4;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.72f, 0.56f, 0.30f};
            m.metallic = 0.88f;
            m.roughness = 0.24f;
            break;
        case MaterialId::Rosewood:
            m.name = "Honduran Rosewood";
            m.youngsModulusPa = 1.65e10;
            m.transverseRatio = 0.11;
            m.poissonRatio = 0.35;
            m.densityKgM3 = 840.0;
            m.rayleighAlpha = 1.4;
            m.rayleighBeta = 1.4e-7;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.38f, 0.17f, 0.12f};
            m.metallic = 0.05f;
            m.roughness = 0.42f;
            break;
        case MaterialId::OpticalCrystal:
            m.name = "Optical Quartz Crystal";
            m.youngsModulusPa = 7.2e10;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.17;
            m.densityKgM3 = 2200.0;
            m.rayleighAlpha = 0.28;
            m.rayleighBeta = 2.8e-8;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.64f, 0.86f, 0.94f};
            m.metallic = 0.35f;
            m.roughness = 0.10f;
            break;
        case MaterialId::SpringSteel:
            m.name = "Tempered Spring Steel";
            m.youngsModulusPa = 2.05e11;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.29;
            m.densityKgM3 = 7850.0;
            m.rayleighAlpha = 0.38;
            m.rayleighBeta = 3.2e-8;
            m.thermalExpansionPerK = 11.5e-6;
            m.thermalConductivityWmK = 46.0;
            m.specificHeatJKgK = 470.0;
            m.intrinsicLossFactor = 1.0e-4;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.46f, 0.52f, 0.58f};
            m.metallic = 0.92f;
            m.roughness = 0.22f;
            break;
        case MaterialId::Aluminum6061:
            m.name = "Aerospace Aluminum 6061";
            m.youngsModulusPa = 6.9e10;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.33;
            m.densityKgM3 = 2700.0;
            m.rayleighAlpha = 0.55;
            m.rayleighBeta = 5.5e-8;
            m.thermalExpansionPerK = 23.6e-6;
            m.thermalConductivityWmK = 167.0;
            m.specificHeatJKgK = 896.0;
            m.intrinsicLossFactor = 3.6e-6;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.58f, 0.63f, 0.68f};
            m.metallic = 0.86f;
            m.roughness = 0.26f;
            break;
        case MaterialId::PureGold24K:
            m.name = "24K Pure Gold";
            m.youngsModulusPa = 7.9e10;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.42;
            m.densityKgM3 = 19300.0;
            m.rayleighAlpha = 0.65;
            m.rayleighBeta = 6.0e-8;
            m.thermalExpansionPerK = 14.2e-6;
            m.thermalConductivityWmK = 317.0;
            m.specificHeatJKgK = 129.0;
            m.intrinsicLossFactor = 3.0e-4;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.98f, 0.78f, 0.22f};
            m.metallic = 0.96f;
            m.roughness = 0.16f;
            break;
        case MaterialId::VolcanicObsidian:
            m.name = "Volcanic Obsidian";
            m.youngsModulusPa = 7.0e10;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.20;
            m.densityKgM3 = 2400.0;
            m.rayleighAlpha = 0.22;
            m.rayleighBeta = 1.8e-8;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.10f, 0.13f, 0.18f};
            m.metallic = 0.55f;
            m.roughness = 0.07f;
            break;
        case MaterialId::SingleCrystalDiamond:
            m.name = "Single-Crystal Diamond";
            m.youngsModulusPa = 1.05e12;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.10;
            m.densityKgM3 = 3515.0;
            m.rayleighAlpha = 0.12;
            m.rayleighBeta = 1.0e-8;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.82f, 0.95f, 1.00f};
            m.metallic = 0.42f;
            m.roughness = 0.04f;
            break;
        case MaterialId::GlacialIce:
            m.name = "Glacial Ice";
            m.youngsModulusPa = 9.3e9;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.33;
            m.densityKgM3 = 917.0;
            m.rayleighAlpha = 2.4;
            m.rayleighBeta = 2.6e-7;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.68f, 0.89f, 0.98f};
            m.metallic = 0.18f;
            m.roughness = 0.14f;
            break;
        case MaterialId::TitaniumGrade5:
            m.name = "Titanium Grade 5";
            m.youngsModulusPa = 1.14e11;
            m.transverseRatio = 1.0;
            m.poissonRatio = 0.34;
            m.densityKgM3 = 4430.0;
            m.rayleighAlpha = 0.34;
            m.rayleighBeta = 3.0e-8;
            m.thermalExpansionPerK = 8.6e-6;
            m.thermalConductivityWmK = 6.7;
            m.specificHeatJKgK = 526.0;
            m.intrinsicLossFactor = 5.0e-5;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.54f, 0.57f, 0.62f};
            m.metallic = 0.92f;
            m.roughness = 0.24f;
            break;
        case MaterialId::GrenadillaWood:
            m.name = "Grenadilla Blackwood";
            m.youngsModulusPa = 1.76e10;
            m.transverseRatio = 0.14;
            m.poissonRatio = 0.36;
            m.densityKgM3 = 1270.0;
            m.rayleighAlpha = 1.9;
            m.rayleighBeta = 2.1e-7;
            m.grainAngleDeg = 0.0;
            m.baseColorRgb = {0.18f, 0.12f, 0.10f};
            m.metallic = 0.06f;
            m.roughness = 0.38f;
            break;
        default:
            m.name = "Custom Material";
            break;
    }
    return m;
}

std::vector<FactoryPreset> getFactoryPresets() {
    std::vector<FactoryPreset> presets;

    // 0. Grand Spruce Piano Soundboard (Signature hybrid: thin shell + ribs + coupled strings)
    {
        FactoryPreset p;
        p.id = 0;
        p.slug = "grand-spruce-piano";
        p.name = "Grand Spruce Piano Soundboard";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::GrandSoundboard;
        p.spec.boundary = BoundaryCondition::ClampedRim;
        p.spec.lengthM = 1.24;
        p.spec.widthM = 0.96;
        p.spec.thicknessM = 0.0085;
        p.spec.archHeightM = 0.016;
        p.spec.ribCount = 6;
        p.spec.ribStiffnessScale = 1.15;
        p.spec.ribHeightM = 0.020;
        p.spec.material = getMaterialPreset(MaterialId::SitkaSpruce);
        p.spec.cavity.enabled = false;
        p.spec.stringNetwork.enabled = true;
        p.spec.stringNetwork.numDisplayStrings = 24;
        p.spec.stringNetwork.bridgeU = 0.58;
        p.spec.stringNetwork.bridgeV = 0.46;
        p.spec.stringNetwork.anchorU = 0.14;
        p.spec.stringNetwork.anchorV = 0.22;
        p.spec.stringNetwork.bridgeCouplingGain = 0.26;
        p.spec.maxFemModes = 96;
        p.spec.statisticalTailModes = 48;
        p.spec.meshDensity = 15;

        p.synth.excitation = ExcitationType::Hammer;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.52f;
        p.synth.strikeV = 0.46f;
        p.synth.hammerHardness = 0.58f;
        p.synth.dampingScale = 0.78f;
        p.synth.brightness = 0.62f;
        p.synth.stringMix = 0.88f;
        p.synth.stringInharmonicity = 0.36f;
        p.synth.unisonDetune = 0.24f;
        p.synth.nonlinearity = 0.14f;
        p.synth.stereoWidth = 1.08f;
        p.synth.masterGain = 0.84f;
        p.synth.roomType = 2;
        p.synth.roomMix = 0.32f;
        p.synth.roomSize = 1.05f;
        presets.push_back(p);
    }

    // 1. Bronze Cathedral Bell (3D solid revolved mesh)
    {
        FactoryPreset p;
        p.id = 1;
        p.slug = "bronze-cathedral-bell";
        p.name = "Bronze Cathedral Bell";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::RevolvedBell;
        p.spec.boundary = BoundaryCondition::BottomMount; // Crown fixed
        p.spec.lengthM = 0.46;
        p.spec.widthM = 0.44;
        p.spec.thicknessM = 0.024;
        p.spec.undercutDepth = 0.32;
        p.spec.ribCount = 0;
        p.spec.material = getMaterialPreset(MaterialId::CastBronze);
        p.spec.cavity.enabled = true;
        p.spec.cavity.cavityVolumeM3 = 0.022;
        p.spec.cavity.soundholeRadiusM = 0.16;
        p.spec.cavity.neckLengthM = 0.05;
        p.spec.stringNetwork.enabled = false;
        p.spec.maxFemModes = 96;
        p.spec.statisticalTailModes = 48;
        p.spec.meshDensity = 14;

        p.synth.excitation = ExcitationType::Hammer;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.22f;
        p.synth.strikeV = 0.25f;
        p.synth.hammerHardness = 0.74f;
        p.synth.dampingScale = 0.72f;
        p.synth.brightness = 0.60f;
        p.synth.stringMix = 0.0f;
        p.synth.nonlinearity = 0.22f;
        p.synth.stereoWidth = 1.15f;
        p.synth.masterGain = 0.82f;
        presets.push_back(p);
    }

    // 2. Rosewood Arch Marimba (3D solid undercut bar with nodal supports)
    {
        FactoryPreset p;
        p.id = 2;
        p.slug = "rosewood-arch-marimba";
        p.name = "Rosewood Arch Marimba";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::ArchMarimbaBar;
        p.spec.boundary = BoundaryCondition::MarimbaNodes;
        p.spec.lengthM = 0.38;
        p.spec.widthM = 0.068;
        p.spec.thicknessM = 0.024;
        p.spec.undercutDepth = 0.55;
        p.spec.ribCount = 0;
        p.spec.material = getMaterialPreset(MaterialId::Rosewood);
        p.spec.cavity.enabled = true;
        p.spec.cavity.cavityVolumeM3 = 0.0024;
        p.spec.cavity.soundholeRadiusM = 0.028;
        p.spec.cavity.neckLengthM = 0.02;
        p.spec.stringNetwork.enabled = false;
        p.spec.maxFemModes = 80;
        p.spec.statisticalTailModes = 32;
        p.spec.meshDensity = 14;

        p.synth.excitation = ExcitationType::Hammer;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.50f;
        p.synth.strikeV = 0.50f;
        p.synth.hammerHardness = 0.30f;
        p.synth.dampingScale = 0.95f;
        p.synth.brightness = 0.46f;
        p.synth.stringMix = 0.0f;
        p.synth.nonlinearity = 0.06f;
        p.synth.stereoWidth = 0.95f;
        p.synth.masterGain = 0.88f;
        presets.push_back(p);
    }

    // 3. Crystal Singing Bowl (Bowed stick-slip excitation)
    {
        FactoryPreset p;
        p.id = 3;
        p.slug = "crystal-singing-bowl";
        p.name = "Crystal Singing Bowl";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::RevolvedBell;
        p.spec.boundary = BoundaryCondition::BottomMount;
        p.spec.lengthM = 0.28;
        p.spec.widthM = 0.32;
        p.spec.thicknessM = 0.014;
        p.spec.undercutDepth = 0.58;
        p.spec.ribCount = 0;
        p.spec.material = getMaterialPreset(MaterialId::OpticalCrystal);
        p.spec.cavity.enabled = true;
        p.spec.cavity.cavityVolumeM3 = 0.011;
        p.spec.cavity.soundholeRadiusM = 0.13;
        p.spec.cavity.neckLengthM = 0.04;
        p.spec.stringNetwork.enabled = false;
        p.spec.maxFemModes = 88;
        p.spec.statisticalTailModes = 40;
        p.spec.meshDensity = 14;

        p.synth.excitation = ExcitationType::Bow;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.18f;
        p.synth.strikeV = 0.30f;
        p.synth.hammerHardness = 0.45f;
        p.synth.dampingScale = 0.55f;
        p.synth.brightness = 0.52f;
        p.synth.stringMix = 0.0f;
        p.synth.nonlinearity = 0.10f;
        p.synth.stereoWidth = 1.15f;
        p.synth.masterGain = 0.84f;
        presets.push_back(p);
    }

    // 4. Braced Acoustic Harp Chamber (Hollow/soundboard + Helmholtz soundhole + Pluck strings)
    {
        FactoryPreset p;
        p.id = 4;
        p.slug = "braced-acoustic-harp";
        p.name = "Braced Acoustic Harp";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::GrandSoundboard;
        p.spec.boundary = BoundaryCondition::PinnedEdges;
        p.spec.lengthM = 0.92;
        p.spec.widthM = 0.62;
        p.spec.thicknessM = 0.0065;
        p.spec.archHeightM = 0.010;
        p.spec.ribCount = 4;
        p.spec.ribStiffnessScale = 0.90;
        p.spec.ribHeightM = 0.014;
        p.spec.material = getMaterialPreset(MaterialId::SitkaSpruce);
        p.spec.cavity.enabled = true;
        p.spec.cavity.cavityVolumeM3 = 0.016;
        p.spec.cavity.soundholeRadiusM = 0.052;
        p.spec.cavity.neckLengthM = 0.012;
        p.spec.cavity.soundholeU = 0.38;
        p.spec.cavity.soundholeV = 0.50;
        p.spec.stringNetwork.enabled = true;
        p.spec.stringNetwork.numDisplayStrings = 20;
        p.spec.stringNetwork.bridgeU = 0.62;
        p.spec.stringNetwork.bridgeV = 0.50;
        p.spec.stringNetwork.anchorU = 0.15;
        p.spec.stringNetwork.anchorV = 0.25;
        p.spec.stringNetwork.bridgeCouplingGain = 0.30;
        p.spec.maxFemModes = 96;
        p.spec.statisticalTailModes = 48;
        p.spec.meshDensity = 15;

        p.synth.excitation = ExcitationType::Pluck;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.60f;
        p.synth.strikeV = 0.50f;
        p.synth.hammerHardness = 0.55f;
        p.synth.dampingScale = 0.78f;
        p.synth.brightness = 0.62f;
        p.synth.stringMix = 0.88f;
        p.synth.stringInharmonicity = 0.14f;
        p.synth.unisonDetune = 0.10f;
        p.synth.nonlinearity = 0.08f;
        p.synth.stereoWidth = 1.10f;
        p.synth.masterGain = 0.84f;
        presets.push_back(p);
    }

    // 5. 24K Pure Gold Glockenspiel (Exotic ultra-dense noble metal bar)
    {
        FactoryPreset p;
        p.id = 5;
        p.slug = "24k-gold-glockenspiel";
        p.name = "24K Pure Gold Glockenspiel";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::ArchMarimbaBar;
        p.spec.boundary = BoundaryCondition::MarimbaNodes;
        p.spec.lengthM = 0.26;
        p.spec.widthM = 0.042;
        p.spec.thicknessM = 0.012;
        p.spec.undercutDepth = 0.12;
        p.spec.ribCount = 0;
        p.spec.material = getMaterialPreset(MaterialId::PureGold24K);
        p.spec.cavity.enabled = false;
        p.spec.stringNetwork.enabled = false;
        p.spec.maxFemModes = 84;
        p.spec.statisticalTailModes = 40;
        p.spec.meshDensity = 14;

        p.synth.excitation = ExcitationType::Hammer;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.48f;
        p.synth.strikeV = 0.50f;
        p.synth.hammerHardness = 0.88f;
        p.synth.dampingScale = 0.72f;
        p.synth.brightness = 0.62f;
        p.synth.stringMix = 0.0f;
        p.synth.nonlinearity = 0.14f;
        p.synth.stereoWidth = 1.05f;
        p.synth.masterGain = 0.84f;
        presets.push_back(p);
    }

    // 6. Volcanic Obsidian Flute (Tubular Bore + AirJet + Wall Resonance Coupling)
    {
        FactoryPreset p;
        p.id = 6;
        p.slug = "volcanic-obsidian-flute";
        p.name = "Volcanic Obsidian Flute";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::TubularBore;
        p.spec.boundary = BoundaryCondition::PinnedEdges;
        p.spec.lengthM = 0.62;
        p.spec.widthM = 0.026;
        p.spec.thicknessM = 0.0038;
        p.spec.undercutDepth = 0.05;
        p.spec.ribCount = 0;
        p.spec.material = getMaterialPreset(MaterialId::VolcanicObsidian);
        p.spec.cavity.enabled = false;
        p.spec.stringNetwork.enabled = false;
        p.spec.maxFemModes = 88;
        p.spec.statisticalTailModes = 40;
        p.spec.meshDensity = 14;

        p.synth.excitation = ExcitationType::AirJet;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.14f;
        p.synth.strikeV = 0.50f;
        p.synth.hammerHardness = 0.58f;
        p.synth.dampingScale = 0.85f;
        p.synth.brightness = 0.54f;
        p.synth.stringMix = 0.65f;
        p.synth.stringInharmonicity = 0.18f;
        p.synth.unisonDetune = 0.08f;
        p.synth.nonlinearity = 0.12f;
        p.synth.stereoWidth = 1.05f;
        p.synth.masterGain = 0.82f;
        presets.push_back(p);
    }

    // 7. Dreadnought Spruce Guitar (AcousticGuitarBody + X-Bracing + 6-String Pluck)
    {
        FactoryPreset p;
        p.id = 7;
        p.slug = "dreadnought-acoustic-guitar";
        p.name = "Dreadnought Spruce Guitar";
        p.spec.presetName = p.name;
        p.spec.bodyType = BodyGeneratorType::AcousticGuitarBody;
        p.spec.boundary = BoundaryCondition::ClampedRim;
        p.spec.lengthM = 0.50;
        p.spec.widthM = 0.40;
        p.spec.thicknessM = 0.0030;
        p.spec.archHeightM = 0.004;
        p.spec.waistCurve = 0.68;
        p.spec.edgeTaperRatio = 0.78;
        p.spec.ribCount = 5;
        p.spec.ribStiffnessScale = 1.05;
        p.spec.ribHeightM = 0.012;
        p.spec.material = getMaterialPreset(MaterialId::SitkaSpruce);
        p.spec.cavity.enabled = true;
        p.spec.cavity.cavityVolumeM3 = 0.016;
        p.spec.cavity.soundholeRadiusM = 0.050;
        p.spec.cavity.neckLengthM = 0.010;
        p.spec.cavity.soundholeU = 0.63;
        p.spec.cavity.soundholeV = 0.50;
        p.spec.stringNetwork.enabled = true;
        p.spec.stringNetwork.numDisplayStrings = 6;
        p.spec.stringNetwork.bridgeU = 0.30;
        p.spec.stringNetwork.bridgeV = 0.50;
        p.spec.stringNetwork.anchorU = 0.95;
        p.spec.stringNetwork.anchorV = 0.50;
        p.spec.stringNetwork.bridgeCouplingGain = 0.32;
        p.spec.maxFemModes = 96;
        p.spec.statisticalTailModes = 48;
        p.spec.meshDensity = 16;

        p.synth.excitation = ExcitationType::Pluck;
        p.synth.pitchTracked = true;
        p.synth.strikeU = 0.50f;
        p.synth.strikeV = 0.50f;
        p.synth.hammerHardness = 0.62f;
        p.synth.dampingScale = 0.65f;
        p.synth.brightness = 0.68f;
        p.synth.stringMix = 0.90f;
        p.synth.stringInharmonicity = 0.16f;
        p.synth.unisonDetune = 0.09f;
        p.synth.nonlinearity = 0.10f;
        p.synth.stereoWidth = 1.12f;
        p.synth.masterGain = 0.84f;
        p.synth.roomType = 2;
        p.synth.roomMix = 0.34f;
        p.synth.roomSize = 1.0f;
        presets.push_back(p);
    }

    return presets;
}

FactoryPreset getFactoryPresetByIndex(int index) {
    auto all = getFactoryPresets();
    if (all.empty()) return {};
    int idx = index < 0 ? 0 : (index >= static_cast<int>(all.size()) ? static_cast<int>(all.size()) - 1 : index);
    return all[static_cast<size_t>(idx)];
}

} // namespace ff
