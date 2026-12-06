#pragma once
#include <juce_core/juce_core.h>

namespace amm
{
/** Checks that a folder can really be used for saving: it is a full path, it is (or can be made) a folder, and a file can be
    written into it. Returns a message the person can act on, or an empty string. Leaves nothing behind. */
inline juce::String checkWritableFolder (const juce::File& dir)
{
    const auto path = dir.getFullPathName();
    if (path.isEmpty() || ! juce::File::isAbsolutePath (path))
        return "Choose a full folder path.";
    if (dir.existsAsFile())
        return "That is a file, not a folder: " + path;
    if (! dir.isDirectory() && ! dir.createDirectory().wasOk())
        return "The folder could not be created: " + path;
    const auto probe = dir.getChildFile (".amm-write-test-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
    if (! probe.replaceWithText ("x"))
        return "Nothing can be saved in that folder (is it read-only?): " + path;
    probe.deleteFile();
    return {};
}
}
