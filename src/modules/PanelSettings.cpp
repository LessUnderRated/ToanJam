#include "modules/PanelSettings.h"

namespace toanjam
{

std::optional<theory::Scale> PanelSettings::Values::scale() const
{
    const auto& library = theory::scaleLibrary();
    if (scaleType < 0 || scaleType >= static_cast<int>(library.size()))
        return std::nullopt;
    return theory::Scale(scaleRoot, library[static_cast<std::size_t>(scaleType)]);
}

void PanelSettings::set(const Values& values)
{
    if (values == values_)
        return;
    values_ = values;
    sendSynchronousChangeMessage();
}

} // namespace toanjam
