#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// App-level commands. The score editor registers its own from kFirstEditorCommand up.
enum CommandId : juce::CommandID
{
    fileNew = 0x1000, fileOpen, fileSave, fileSaveAs, fileExport, fileMixDown, filePrint, fileLibrary,
    editUndo, editRedo,
    view3D, viewReader, viewEditor, viewHighwayOptions, viewToggleDock, viewFullScreen,
    transportPlay, transportStop, transportToStart, transportToEnd, transportBack, transportForward,
    transportLoop, transportLoopStart, transportLoopEnd, transportTrainer, transportMetronome, transportCountIn,
    transportSlower, transportFaster, transportRecord,
    trackNext, trackPrevious, trackGhost,
    toolsTuner, toolsScales, toolsChords,
    optionsPreferences,
    viewSheet, viewMeasure, // new ones go last: saved shortcuts refer to these numbers
    kFirstEditorCommand = 0x2000
};

} // namespace toanjam
