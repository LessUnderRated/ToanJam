#include "tools/Tunings.h"

namespace toanjam
{

const std::vector<NamedTuning>& commonTunings()
{
    static const std::vector<NamedTuning> tunings {
        { "Guitar standard", { 40, 45, 50, 55, 59, 64 } },
        { "Half step down", { 39, 44, 49, 54, 58, 63 } },
        { "Whole step down", { 38, 43, 48, 53, 57, 62 } },
        { "Drop D", { 38, 45, 50, 55, 59, 64 } },
        { "Drop C", { 36, 43, 48, 53, 57, 62 } },
        { "Open G", { 38, 43, 50, 55, 59, 62 } },
        { "Open D", { 38, 45, 50, 54, 57, 62 } },
        { "DADGAD", { 38, 45, 50, 55, 57, 62 } },
        { "7-string standard", { 35, 40, 45, 50, 55, 59, 64 } },
        { "8-string standard", { 30, 35, 40, 45, 50, 55, 59, 64 } },
        { "Bass standard", { 28, 33, 38, 43 } },
        { "Bass drop D", { 26, 33, 38, 43 } },
        { "5-string bass", { 23, 28, 33, 38, 43 } },
        { "6-string bass", { 23, 28, 33, 38, 43, 48 } } };
    return tunings;
}

} // namespace toanjam
