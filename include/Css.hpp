#pragma once

namespace vidpump {

// The app's own stylesheet, beside the look's (resources/look.css). Only what
// the look doesn't carry: the progress bar on the dark ground. Under
// window.look like the look's rules, so the plain shell keeps the theme's.
inline const char* VIDPUMP_CSS = R"CSS(
    window.look progressbar.pump-bar trough {
        min-height: 12px; border-radius: 9999px;
        background-color: rgba(255,255,255,0.12); border: none;
    }
    window.look progressbar.pump-bar progress {
        min-height: 12px; min-width: 12px; border-radius: 9999px; border: none;
        background-image: linear-gradient(90deg, #7dd3fc 0%, #38bdf8 55%, #0284c7 100%);
    }
    window.look .queue-list row { border-radius: 10px; margin: 2px 4px; padding: 2px 0; }
    window.look .queue-list row:selected { background-color: rgba(255,255,255,0.16); }
    window.look .status-chip.dim { color: rgba(244,241,251,0.60); }
)CSS";

}  // namespace vidpump
