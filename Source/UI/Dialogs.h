#pragma once
#include "Theme.h"
#include <functional>

namespace amm::dialogs
{
/** Asks for one line of text. `onResult` is called with the trimmed text only when the person pressed OK. */
inline void askText (juce::Component* parent, const juce::String& title, const juce::String& message, const juce::String& initial,
                     std::function<void (juce::String)> onResult, bool multiLine = false)
{
    auto* w = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, parent);
    w->addTextEditor ("text", initial, {}, false);
    if (auto* e = w->getTextEditor ("text"))
    {
        e->setMultiLine (multiLine, true);
        e->setReturnKeyStartsNewLine (multiLine);
        if (multiLine)
            e->setSize (e->getWidth(), 110);
        e->setSelectAllWhenFocused (true);
    }
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, cb = std::move (onResult)] (int r)
    {
        if (r == 1 && cb)
            cb (w->getTextEditorContents ("text").trim());
    }), true);
}

inline void confirm (juce::Component* parent, const juce::String& title, const juce::String& message, const juce::String& yes,
                     std::function<void()> onYes)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, title, message, yes, "Cancel", parent),
                                  [cb = std::move (onYes)] (int r) { if (r == 1 && cb) cb(); });
}
}
