#include "zaro/ui/Actions.h"

#include <algorithm>
#include <array>

namespace zaro::ui {
namespace {

/// Marks an action a script may run. See `ActionInfo::scriptable` for what
/// earns it; everything else is left off, and a script cannot reach it.
constexpr bool kScriptable = true;

/// The catalogue.
///
/// Defaults are Premiere's where Premiere has one, because those are what hands
/// already know. Where it has none -- the things this program has that that one
/// does not -- the rule is that single letters stay free: they fire while
/// somebody is typing into a field, so anything bound to one has to be worth
/// that risk. Playback and the mark keys are the exception, and they are the
/// exception in every editor.
constexpr std::array kActions{
    // --- File ---------------------------------------------------------------
    ActionInfo{"new-project", "New", "File", "Ctrl+N"},
    ActionInfo{"open-project", "Open…", "File", "Ctrl+O"},
    ActionInfo{"save-project", "Save", "File", "Ctrl+S"},
    ActionInfo{"save-project-as", "Save As…", "File", "Ctrl+Shift+S"},
    ActionInfo{"save-version", "Save a New Version", "File", "Ctrl+Alt+S"},
    ActionInfo{"open-version", "Open a Version…", "File", ""},
    ActionInfo{"import-media", "Import Media…", "File", "Ctrl+I"},
    ActionInfo{"browse-media", "Browse Media…", "File", "Ctrl+Shift+I"},
    ActionInfo{"relink-media", "Relink Media…", "File", ""},
    ActionInfo{"consolidate-media", "Consolidate Media…", "File", ""},
    ActionInfo{"export-sequence", "Export…", "File", "Ctrl+E"},
    // No ellipsis: it asks nothing. The frame goes straight to the export folder.
    ActionInfo{"export-still", "Export Still Frame", "File", ""},
    ActionInfo{"export-otio", "Export OpenTimelineIO…", "File", ""},
    ActionInfo{"import-otio", "Import OpenTimelineIO…", "File", ""},
    ActionInfo{"export-premiere", "Export Premiere XML…", "File", ""},
    ActionInfo{"import-premiere", "Import Premiere XML…", "File", ""},
    ActionInfo{"export-finalcut", "Export Final Cut Pro XML…", "File", ""},
    ActionInfo{"import-finalcut", "Import Final Cut Pro XML…", "File", ""},
    ActionInfo{"export-edl", "Export EDL…", "File", ""},
    ActionInfo{"import-edl", "Import EDL…", "File", ""},
    ActionInfo{"save-template", "Save Graphic as Template…", "File", ""},
    ActionInfo{"place-template", "Place Graphic Template…", "File", ""},
    ActionInfo{"close-window", "Close Window", "File", "Ctrl+W"},

    // --- Edit ---------------------------------------------------------------
    ActionInfo{"undo", "Undo", "Edit", "Ctrl+Z"},
    ActionInfo{"redo", "Redo", "Edit", "Ctrl+Shift+Z"},
    ActionInfo{"select-all", "Select All", "Edit", "Ctrl+A", kScriptable},
    ActionInfo{"cut-clips", "Cut", "Edit", "Ctrl+X", kScriptable},
    ActionInfo{"copy-clips", "Copy", "Edit", "Ctrl+C", kScriptable},
    ActionInfo{"paste-clips", "Paste", "Edit", "Ctrl+V", kScriptable},
    ActionInfo{"detect-scenes", "Detect Cuts in Selected Clip", "Edit", "Ctrl+D"},

    // --- Clip ---------------------------------------------------------------
    ActionInfo{"match-frame", "Match Frame", "Clip", "F", kScriptable},
    ActionInfo{"make-subclip", "Make Subclip", "Clip", "", kScriptable},
    ActionInfo{"proxies", "Proxies…", "Clip", ""},
    ActionInfo{"multicam", "Multicam…", "Clip", ""},
    ActionInfo{"captions", "Captions…", "Clip", ""},
    // Lift and extract, in the words the timeline already used for them: one
    // leaves the gap, the other closes it.
    ActionInfo{"delete-selected", "Delete", "Clip", "Delete", kScriptable},
    ActionInfo{"ripple-delete", "Ripple Delete", "Clip", "Shift+Delete", kScriptable},

    // --- Tools --------------------------------------------------------------
    //
    // These were keys in TimelineWidget::keyPressEvent and nowhere else, which
    // meant they could not be found in the hotkeys list, could not be rebound,
    // and only worked while the timeline had focus. A key that does something
    // useful and cannot be discovered is a key nobody presses.
    ActionInfo{"tool-select", "Select Tool", "Tools", "V", kScriptable},
    ActionInfo{"tool-blade", "Blade Tool", "Tools", "B", kScriptable},
    ActionInfo{"tool-trim", "Trim Tool", "Tools", "T", kScriptable},
    ActionInfo{"tool-slip", "Slip Tool", "Tools", "Y", kScriptable},
    ActionInfo{"tool-hand", "Hand Tool", "Tools", "H", kScriptable},
    ActionInfo{"toggle-snap", "Snapping", "Tools", "S", kScriptable},
    // Off until somebody turns it on, and no key: a script reaching the open
    // project is a thing to decide, not to do by accident.
    ActionInfo{"allow-scripts", "Allow Scripts to Connect", "Tools", ""},

    // --- Sequence -----------------------------------------------------------
    ActionInfo{"razor", "Razor at Playhead", "Sequence", "Ctrl+K", kScriptable},
    ActionInfo{"add-dissolve", "Add Dissolve or Fade at Playhead", "Sequence", "", kScriptable},
    ActionInfo{"render-range", "Render Range…", "Sequence", ""},
    ActionInfo{"render-visible", "Render the Visible Range", "Sequence", ""},
    ActionInfo{"render-sequence", "Render the Whole Sequence", "Sequence", ""},
    ActionInfo{"frame-size", "Frame Size / Resolution…", "Sequence", ""},
    ActionInfo{"frame-rate", "Frame Rate…", "Sequence", ""},
    ActionInfo{"delivery", "Delivery…", "Sequence", ""},
    ActionInfo{"loudness", "Loudness…", "Sequence", ""},
    ActionInfo{"insert-from-source", "Insert from Source", "Sequence", "Comma", kScriptable},
    ActionInfo{"overwrite-from-source", "Overwrite from Source", "Sequence", "Period", kScriptable},

    // --- Text and audio -----------------------------------------------------
    ActionInfo{"add-title", "Add Title", "Text", "Ctrl+Shift+T", kScriptable},
    ActionInfo{"title-fade-in", "Fade the Title In", "Text", "", kScriptable},
    ActionInfo{"title-fade-out", "Fade the Title Out", "Text", "", kScriptable},
    ActionInfo{"title-slide-on", "Slide the Title On", "Text", "", kScriptable},
    ActionInfo{"title-typewriter", "Type the Title On", "Text", "", kScriptable},
    ActionInfo{"show-transcript", "Transcript…", "Text", "Ctrl+T"},
    ActionInfo{"fit-music", "Fit Music to the Picture", "Audio", "", kScriptable},

    // --- Markers ------------------------------------------------------------
    ActionInfo{"add-marker", "Add Marker", "Marker", "M", kScriptable},
    ActionInfo{"next-marker", "Go to Next Marker", "Marker", "Shift+Right", kScriptable},
    ActionInfo{"previous-marker", "Go to Previous Marker", "Marker", "Shift+Left", kScriptable},
    ActionInfo{"resolve-comment", "Resolve Comment Here", "Marker", "Shift+R", kScriptable},
    ActionInfo{"export-review", "Export Review Notes…", "Marker", ""},

    // --- Effects ------------------------------------------------------------
    ActionInfo{"compare", "Hold This Frame to Compare", "Effects", "", kScriptable},
    ActionInfo{"match-shot", "Match Selected Clip to Held Frame", "Effects", "", kScriptable},

    // --- View ---------------------------------------------------------------
    ActionInfo{"zoom-in", "Zoom In", "View", "Ctrl+=", kScriptable},
    ActionInfo{"zoom-out", "Zoom Out", "View", "Ctrl+-", kScriptable},
    ActionInfo{"zoom-fit", "Zoom to Fit", "View", "Ctrl+Shift+F", kScriptable},
    ActionInfo{"safe-guides", "Safe Area Guides", "View", "Ctrl+'", kScriptable},
    ActionInfo{"reset-panels", "Reset Panels", "Window", "", kScriptable},
    ActionInfo{"hotkeys", "Keyboard Shortcuts…", "Window", ""},
    ActionInfo{"third-party", "Third-Party Licences…", "Window", ""},
    ActionInfo{"about", "About CutReel", "Window", ""},

    // --- Playback and marking ----------------------------------------------
    // The single letters, which are the ones every editor binds and every pair
    // of hands expects.
    ActionInfo{"play-pause", "Play / Pause", "Playback", "Space", kScriptable},
    ActionInfo{"shuttle-back", "Shuttle Backwards", "Playback", "J", kScriptable},
    ActionInfo{"shuttle-stop", "Stop Shuttling", "Playback", "K", kScriptable},
    ActionInfo{"shuttle-forward", "Shuttle Forwards", "Playback", "L", kScriptable},
    ActionInfo{"step-back", "Step Back One Frame", "Playback", "Left", kScriptable},
    ActionInfo{"step-forward", "Step Forward One Frame", "Playback", "Right", kScriptable},
    ActionInfo{"go-to-start", "Go to Start", "Playback", "Home", kScriptable},
    ActionInfo{"go-to-end", "Go to End", "Playback", "End", kScriptable},
    ActionInfo{"mark-in", "Mark In", "Playback", "I", kScriptable},
    ActionInfo{"mark-out", "Mark Out", "Playback", "O", kScriptable},
    ActionInfo{"source-back", "Source Back One Frame", "Playback", "Up", kScriptable},
    ActionInfo{"source-forward", "Source Forward One Frame", "Playback", "Down", kScriptable},
};

}  // namespace

std::span<const ActionInfo> allActions() {
    return kActions;
}

const ActionInfo* findAction(std::string_view id) {
    const auto found = std::find_if(kActions.begin(), kActions.end(),
                                    [id](const ActionInfo& action) { return action.id == id; });
    return found == kActions.end() ? nullptr : &*found;
}

}  // namespace zaro::ui
