#include "../Performance.h"
#include "ProjectFile.h"

#include <iostream>

/** Writes examples/example.flow: a simulated performance to explore the app without a keyboard. */
int main (int argc, char** argv)
{
    if (argc != 2) { std::cerr << "usage: flow_make_example <file.flow>\n"; return 2; }

    const auto tempo = [] (double beat)
    {
        if (beat < 32.0) return 92.0 + 5.0 * std::sin (beat / 5.0);
        if (beat < 64.0) return 96.0 + (beat - 32.0) * 0.9;
        return std::max (74.0, 124.0 - (beat - 64.0) * 1.7);
    };

    perf::Player player (tempo, 1.4, 0.012, 2026);
    perf::playSong (player, 24);
    const auto events = player.events();
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[1]));
    const auto result = flow::storage::save (flow::Project (events, flow::analyse (events, {})), file);
    std::cout << (result.wasOk() ? "ok" : result.getErrorMessage().toStdString()) << '\n';
    return result.wasOk() ? 0 : 1;
}
