#pragma once

#include "Macro.hpp"
#include <string>

namespace echo {

    enum class ExportFormat { MhrJson, Text, Csv };

    char const* formatName(ExportFormat format);

    // <save dir>/exports
    std::string exportDir();

    // Writes the macro in the chosen format into exportDir() and returns the full path.
    geode::Result<std::string> exportMacro(Macro const& macro, ExportFormat format);

}
