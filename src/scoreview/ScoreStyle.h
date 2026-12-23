#pragma once

#include "scoreview/ScoreLayout.h"

// Engraving measures in staff spaces, mostly Bravura's own recommended defaults.
namespace toanjam::style
{

constexpr float kStaffLine = 0.11f;
constexpr float kStem = 0.12f;
constexpr float kLedger = 0.16f;
constexpr float kLedgerExtension = 0.38f;
constexpr float kBeam = 0.5f;
constexpr float kBeamStep = 0.75f; // beam plus the gap to the next
constexpr float kThinBar = 0.16f;
constexpr float kThickBar = 0.5f;
constexpr float kBarGap = 0.4f;
constexpr float kBracketLine = 0.13f;
constexpr float kGraceScale = 0.62f;

constexpr TextStyle kFret { 1.62f };
constexpr TextStyle kGraceFret { 1.15f };
constexpr TextStyle kChord { 1.9f, true };
constexpr TextStyle kBeatText { 1.6f, false, true };
constexpr TextStyle kLabel { 1.7f, true };
constexpr TextStyle kTempo { 1.6f, true };
constexpr TextStyle kTechnique { 1.3f, false, true };
constexpr TextStyle kLetter { 1.3f, true };
constexpr TextStyle kBend { 1.25f };
constexpr TextStyle kMeasureNumber { 1.3f };
constexpr TextStyle kEnding { 1.4f, true };

} // namespace toanjam::style
