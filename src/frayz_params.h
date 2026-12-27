// frayz_params.h - Frayz's parameter list.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN once released (saved projects, the skin and Q-Links depend on it). Only ever append.
// Order: 0 = Level (ours, harmless), the pedal face in panel order, the footswitches and buttons, our deck controls,
// the eight BENT parameters, then the 16 display-only stitches of the strip.

#pragma once

namespace fzp {

enum P
{
    kLevel,                                                                          // 0: output trim, dB
    kRate, kDepth, kChance, kSmear, kShape, kDissolve, kGlitch, kTime, kFilter, kMix,  // the face
    kEngage, kHold, kModType, kFilterType,                                           // footswitches and buttons
    kSync, kDivision, kLfoDiv, kSpread, kSeed, kBars, kDuck, kTrails, kMixMode,      // ours
    kBDrops, kBFinger, kBStuck, kBCross, kBHoles, kBHum, kBAddress, kBend,           // BENT
    kStep1,                                                                          // display only: 16 stitches
    kNumParams = kStep1 + 16
};
constexpr int kNumUser = kStep1;

constexpr int kNumNotes = 10;
constexpr const char* kNoteName[kNumNotes] = { "1/1", "1/2", "1/4D", "1/4", "1/8D", "1/4T", "1/8", "1/8T", "1/16", "1/32" };
constexpr double kNoteQuarters[kNumNotes] = { 4.0, 2.0, 1.5, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 0.125 };
constexpr int kNumShapes = 7;
constexpr const char* kShapeName[kNumShapes] = { "Sine", "Triangle", "Ramp", "Square", "Smooth", "Steps", "Envelope" };
constexpr const char* kBarsName[5] = { "1/2", "1", "2", "4", "8" };

}  // namespace fzp
