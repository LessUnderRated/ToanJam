#pragma once

#include <JuceHeader.h>

namespace toanjam::glyphs
{

// SMuFL code points drawn from Bravura.
constexpr char32_t gClef = 0xe050;
constexpr char32_t cClef = 0xe05c;
constexpr char32_t fClef = 0xe062;
constexpr char32_t percussionClef = 0xe069;
constexpr char32_t tabClefSixString = 0xe06d;
constexpr char32_t tabClefFourString = 0xe06e;
constexpr char32_t timeSigZero = 0xe080; // digits 0-9 follow

constexpr char32_t headWhole = 0xe0a2;
constexpr char32_t headHalf = 0xe0a3;
constexpr char32_t headBlack = 0xe0a4;
constexpr char32_t headXWhole = 0xe0a7;
constexpr char32_t headXHalf = 0xe0a8;
constexpr char32_t headXBlack = 0xe0a9;
constexpr char32_t headCircleX = 0xe0b3;
constexpr char32_t headTriangleWhole = 0xe0bb;
constexpr char32_t headTriangleHalf = 0xe0bc;
constexpr char32_t headTriangleBlack = 0xe0be;
constexpr char32_t headDiamondWhole = 0xe0d8;
constexpr char32_t headDiamondHalf = 0xe0d9;
constexpr char32_t headDiamondBlack = 0xe0db;
constexpr char32_t headParenLeft = 0xe0f5;
constexpr char32_t headParenRight = 0xe0f6;

constexpr char32_t augmentationDot = 0xe1e7;
constexpr char32_t tremoloOne = 0xe220; // two and three strokes follow
constexpr char32_t flagEighthUp = 0xe240; // then down, then the shorter values in pairs
constexpr char32_t accidentalFlat = 0xe260;
constexpr char32_t accidentalNatural = 0xe261;
constexpr char32_t accidentalSharp = 0xe262;
constexpr char32_t accidentalDoubleSharp = 0xe263;
constexpr char32_t accidentalDoubleFlat = 0xe264;

constexpr char32_t accentAbove = 0xe4a0;
constexpr char32_t accentBelow = 0xe4a1;
constexpr char32_t staccato = 0xe4a2;
constexpr char32_t marcatoAbove = 0xe4ac;

constexpr char32_t restWhole = 0xe4e3; // half, quarter ... 64th follow

constexpr char32_t dynamicPiano = 0xe520;
constexpr char32_t dynamicForte = 0xe522;
constexpr char32_t dynamicPPP = 0xe52a;
constexpr char32_t dynamicPP = 0xe52b;
constexpr char32_t dynamicMP = 0xe52c;
constexpr char32_t dynamicMF = 0xe52d;
constexpr char32_t dynamicFF = 0xe52f;
constexpr char32_t dynamicFFF = 0xe530;

constexpr char32_t trill = 0xe566;
constexpr char32_t downBow = 0xe610;
constexpr char32_t upBow = 0xe612;
constexpr char32_t fadeIn = 0xe843;
constexpr char32_t fadeOut = 0xe844;
constexpr char32_t openMark = 0xe85a;
constexpr char32_t tupletZero = 0xe880; // digits 0-9 follow
constexpr char32_t tupletColon = 0xe88a;
constexpr char32_t trillWiggle = 0xeaa4;
constexpr char32_t vibratoWiggle = 0xeab0;

constexpr char32_t metronomeWhole = 0xeca2;
constexpr char32_t metronomeHalf = 0xeca3;
constexpr char32_t metronomeQuarter = 0xeca5;
constexpr char32_t metronomeEighth = 0xeca7; // 16th, 32nd, 64th follow in twos
constexpr char32_t metronomeDot = 0xecb7;

} // namespace toanjam::glyphs

namespace toanjam
{

// Outline of one music symbol in staff spaces, y down, origin where SMuFL puts it.
struct MusicGlyph
{
    juce::Path path;
    juce::Rectangle<float> bounds;
};

const MusicGlyph& musicGlyph(char32_t code);

} // namespace toanjam
