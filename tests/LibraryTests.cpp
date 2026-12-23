#include <atomic>

#include <JuceHeader.h>

#include "library/SongLibrary.h"

namespace toanjam
{

class LibraryTests final : public juce::UnitTest
{
public:
    LibraryTests() : juce::UnitTest("SongLibrary", "library") {}

    void runTest() override
    {
        const juce::TemporaryFile temp;
        const auto folder = temp.getFile();
        folder.createDirectory();
        folder.getChildFile("a.song").replaceWithText("one");
        folder.getChildFile("sub").createDirectory();
        folder.getChildFile("sub/b_two.song").replaceWithText("");
        folder.getChildFile("ignored.txt").replaceWithText("x");

        std::atomic<int> reads { 0 };
        const auto reader = [&reads](const juce::File& file, LibraryEntry& entry)
        {
            ++reads;
            entry.title = file.loadFileAsString();
        };
        const auto scan = [&]
        {
            SongLibrary library(folder.getChildFile("cache.xml"), "*.song", reader);
            library.scan({ folder.getFullPathName(), folder.getChildFile("sub").getFullPathName() });
            for (int i = 0; i < 500 && library.isScanning(); ++i)
                juce::Thread::sleep(10);
            auto entries = library.entries();
            std::sort(entries.begin(), entries.end(),
                      [](const auto& a, const auto& b) { return a.title > b.title; });
            return entries;
        };

        beginTest("finds matching files once, even in overlapping folders");
        const auto first = scan();
        expectEquals(static_cast<int>(first.size()), 2);
        if (first.size() == 2)
        {
            expectEquals(first[0].title, juce::String("one"));
            expectEquals(first[1].title, juce::String("b two"));
        }
        expectEquals(reads.load(), 2);

        beginTest("unchanged files come from the cache, changed ones are read again");
        expectEquals(static_cast<int>(scan().size()), 2);
        expectEquals(reads.load(), 2);
        folder.getChildFile("a.song").setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::minutes(5));
        scan();
        expectEquals(reads.load(), 3);

        folder.deleteRecursively();
    }
};

static LibraryTests libraryTests;

} // namespace toanjam
