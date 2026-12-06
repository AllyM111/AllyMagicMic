#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

// Runs every registered juce::UnitTest. Exit code 0 only when all assertions pass.
int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runAllTests();

    int failures = 0, passes = 0, tests = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        if (auto* r = runner.getResult (i))
        {
            ++tests;
            failures += r->failures;
            passes += r->passes;
            if (r->failures > 0)
                for (auto& m : r->messages)
                    std::cerr << "  FAILURE in " << r->unitTestName << ": " << m << std::endl;
        }
    }

    std::cout << "\n" << tests << " test groups, " << passes << " checks passed, " << failures << " failed\n";
    return failures == 0 && tests > 0 ? 0 : 1;
}
