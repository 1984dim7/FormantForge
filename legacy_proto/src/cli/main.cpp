#include "../core/FemSolver.hpp"
#include "../core/Material.hpp"
#include "../core/Mesh3D.hpp"
#include "../core/RealTimeSynth.hpp"
#include "../core/WavWriter.hpp"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace ff;

struct NoteEvent {
    double startSec;
    double durSec;
    int midiNote;
    float velocity;
    float strikeU = 0.5f;
    float strikeV = 0.5f;
    bool fixedPitch = false;
};

static void renderSequence(const std::string& outPath,
                           std::shared_ptr<ModalModel> model,
                           SynthParams params,
                           const std::vector<NoteEvent>& events,
                           double totalSec,
                           int sampleRate = 48000) {
    RealTimeSynth synth;
    synth.prepare(sampleRate);
    synth.setModalModel(model);
    synth.setParams(params);

    int totalSamples = static_cast<int>(totalSec * sampleRate);
    std::vector<float> outL(totalSamples, 0.0f);
    std::vector<float> outR(totalSamples, 0.0f);

    std::vector<bool> started(events.size(), false);
    std::vector<bool> stopped(events.size(), false);

    constexpr int kBlock = 128;
    for (int pos = 0; pos < totalSamples; pos += kBlock) {
        int n = std::min(kBlock, totalSamples - pos);
        double t = static_cast<double>(pos) / sampleRate;

        for (size_t i = 0; i < events.size(); ++i) {
            if (!started[i] && t >= events[i].startSec) {
                started[i] = true;
                int vid = model->mesh.findSurfaceVertexByUV(events[i].strikeU, events[i].strikeV);
                if (events[i].fixedPitch) {
                    synth.strikeVertex(vid, events[i].velocity, -1);
                } else {
                    synth.noteOn(events[i].midiNote, events[i].velocity, vid);
                }
            }
            if (!stopped[i] && t >= events[i].startSec + events[i].durSec) {
                stopped[i] = true;
                if (!events[i].fixedPitch) {
                    synth.noteOff(events[i].midiNote);
                }
            }
        }

        synth.process(outL.data() + pos, outR.data() + pos, n);
    }

    if (WavWriter::writeStereo16(outPath, outL, outR, sampleRate)) {
        std::printf("  Rendered: %s (%.1fs, %zu modes, FEM %.0f ms)\n",
                    outPath.c_str(), totalSec, model->modes.size(), model->solveTimeMs);
    } else {
        std::cerr << "  [ERROR] Failed to write " << outPath << "\n";
    }
}

int main(int argc, char** argv) {
    std::string outDir = "/Users/dim7/Desktop/FormantForge/renders";
    std::string samplesDir = "/Users/dim7/Desktop/FormantForge/samples";

    if (argc >= 2 && std::string(argv[1]) == "--help") {
        std::cout << "FormantForge CLI\n"
                  << "Usage:\n"
                  << "  formantforge_cli            Generate all 5 demo WAV renders\n"
                  << "  formantforge_cli <obj_file> <out.wav>  Simulate custom OBJ/STL mesh\n";
        return 0;
    }

    if (argc >= 3) {
        ShapeParams sp;
        sp.type = ShapeType::CustomMesh;
        sp.length = 0.25;
        sp.resolution = 1;
        sp.customMeshPath = argv[1];
        TetMesh mesh = MeshGenerator::generate(sp);
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Bronze), sp);
        SynthParams p;
        p.pitchTracked = false;
        p.hammerHardness = 0.7f;
        std::vector<NoteEvent> seq = {
            {0.1, 1.5, 60, 0.9f, 0.15f, 0.5f, true},
            {1.6, 1.5, 60, 0.9f, 0.50f, 0.5f, true},
            {3.1, 1.5, 60, 0.9f, 0.85f, 0.5f, true},
        };
        renderSequence(argv[2], model, p, seq, 5.5);
        return 0;
    }

    std::cout << "=== FormantForge Physical Audio Demo Renderer ===\n";

    // 1. Bronze Bell Chord & Spatial Strike
    {
        ShapeParams sp;
        sp.type = ShapeType::Bell;
        sp.boundary = BoundaryCondition::Cantilever; // Crown clamped
        sp.length = 0.24;
        sp.width = 0.22;
        sp.thickness = 0.014;
        sp.archDepth = 0.45;
        sp.resolution = 1;
        auto mesh = MeshGenerator::generate(sp);
        MeshGenerator::exportSurfaceOBJ(mesh, samplesDir + "/bronze_bell.obj");
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Bronze), sp);

        SynthParams p;
        p.excitation = ExcitationType::Hammer;
        p.pitchTracked = true;
        p.hammerHardness = 0.72f;
        p.dampingScale = 0.75f;
        p.nonlinearity = 0.22f;
        p.masterGain = 0.8f;

        std::vector<NoteEvent> seq = {
            {0.15, 2.5, 57, 0.85f, 0.12f, 0.5f},
            {0.85, 2.5, 64, 0.80f, 0.30f, 0.4f},
            {1.55, 2.5, 69, 0.82f, 0.65f, 0.6f},
            {2.25, 3.0, 72, 0.90f, 0.88f, 0.5f},
            {2.95, 3.5, 76, 0.88f, 0.50f, 0.2f},
        };
        renderSequence(outDir + "/01_bronze_bell_arpeggio.wav", model, p, seq, 6.8);
    }

    // 2. Honduras Rosewood Marimba Bar (with arch undercut & soft felt mallet)
    {
        ShapeParams sp;
        sp.type = ShapeType::Bar;
        sp.boundary = BoundaryCondition::Free;
        sp.length = 0.34;
        sp.width = 0.055;
        sp.thickness = 0.020;
        sp.archDepth = 0.42;
        sp.resolution = 1;
        auto mesh = MeshGenerator::generate(sp);
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Rosewood), sp);

        SynthParams p;
        p.excitation = ExcitationType::Hammer;
        p.pitchTracked = true;
        p.hammerHardness = 0.28f; // Soft yarn mallet
        p.dampingScale = 0.95f;
        p.brightness = 0.42f;
        p.masterGain = 0.9f;

        int melody[] = {60, 64, 67, 72, 71, 67, 64, 62, 60, 67, 72};
        std::vector<NoteEvent> seq;
        for (int i = 0; i < 11; ++i) {
            seq.push_back({0.15 + i * 0.28, 0.4, melody[i], 0.78f + 0.02f * (i % 3), 0.5f, 0.5f});
        }
        renderSequence(outDir + "/02_rosewood_marimba.wav", model, p, seq, 4.8);
    }

    // 3. Sitka Spruce Soundboard Plate + Coupled Piano Unison Strings
    {
        ShapeParams sp;
        sp.type = ShapeType::Plate;
        sp.boundary = BoundaryCondition::ClampedRim;
        sp.length = 0.65;
        sp.width = 0.48;
        sp.thickness = 0.010;
        sp.resolution = 1;
        auto mesh = MeshGenerator::generate(sp);
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::SitkaSpruce), sp);

        SynthParams p;
        p.excitation = ExcitationType::Hammer;
        p.pitchTracked = true;
        p.hammerHardness = 0.58f;
        p.dampingScale = 0.85f;
        p.stringMix = 0.82f;
        p.stringInharmonicity = 0.32f;
        p.unisonDetune = 0.24f;
        p.masterGain = 0.85f;

        // Cmaj9 -> Fmaj7 arpeggiated piano phrase
        std::vector<NoteEvent> seq = {
            {0.15, 2.6, 48, 0.82f, 0.35f, 0.45f},
            {0.35, 2.4, 55, 0.75f, 0.42f, 0.50f},
            {0.55, 2.2, 64, 0.80f, 0.52f, 0.55f},
            {0.75, 2.0, 71, 0.76f, 0.60f, 0.52f},
            {0.95, 1.8, 74, 0.84f, 0.65f, 0.48f},
            {2.90, 2.8, 53, 0.84f, 0.32f, 0.46f},
            {3.10, 2.6, 60, 0.76f, 0.45f, 0.52f},
            {3.30, 2.4, 64, 0.80f, 0.55f, 0.50f},
            {3.50, 2.2, 69, 0.85f, 0.62f, 0.48f},
        };
        renderSequence(outDir + "/03_spruce_soundboard_piano.wav", model, p, seq, 6.5);
    }

    // 4. Crystal Glass Singing Bowl (Bowed Stick-Slip Friction)
    {
        ShapeParams sp;
        sp.type = ShapeType::Bell;
        sp.boundary = BoundaryCondition::Cantilever;
        sp.length = 0.19;
        sp.width = 0.14;
        sp.thickness = 0.009;
        sp.archDepth = 0.15;
        sp.resolution = 1;
        auto mesh = MeshGenerator::generate(sp);
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Glass), sp);

        SynthParams p;
        p.excitation = ExcitationType::Bow;
        p.pitchTracked = true;
        p.hammerHardness = 0.45f;
        p.dampingScale = 0.55f;
        p.masterGain = 0.85f;

        std::vector<NoteEvent> seq = {
            {0.15, 2.6, 69, 0.75f, 0.15f, 0.5f},
            {1.30, 2.6, 76, 0.70f, 0.85f, 0.5f},
        };
        renderSequence(outDir + "/04_crystal_glass_bowed.wav", model, p, seq, 5.5);
    }

    // 5. Strike Position Sweep on Steel Plate (Fixed Physical Pitch, Edge -> Center -> Corner)
    {
        ShapeParams sp;
        sp.type = ShapeType::Plate;
        sp.boundary = BoundaryCondition::Free;
        sp.length = 0.36;
        sp.width = 0.28;
        sp.thickness = 0.008;
        sp.resolution = 1;
        auto mesh = MeshGenerator::generate(sp);
        auto model = FemSolver::solve(mesh, Material::fromPreset(MaterialPreset::Steel), sp);

        SynthParams p;
        p.excitation = ExcitationType::Hammer;
        p.pitchTracked = false; // Pure physical pitch of the 3D plate
        p.hammerHardness = 0.82f;
        p.dampingScale = 0.80f;
        p.nonlinearity = 0.28f;
        p.masterGain = 0.80f;

        std::vector<NoteEvent> seq = {
            {0.15, 1.0, 60, 0.90f, 0.05f, 0.05f, true}, // Corner
            {1.10, 1.0, 60, 0.90f, 0.05f, 0.50f, true}, // Edge midpoint
            {2.05, 1.0, 60, 0.90f, 0.25f, 0.35f, true}, // Off-center
            {3.00, 1.0, 60, 0.90f, 0.50f, 0.50f, true}, // Dead center
        };
        renderSequence(outDir + "/05_steel_plate_strike_positions.wav", model, p, seq, 5.2);
    }

    std::cout << "Done! All WAV renders saved in " << outDir << "\n";
    return 0;
}
