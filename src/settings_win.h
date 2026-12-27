#pragma once

#include "settings.h"

namespace pilot {

AppSettings load_settings_from_disk();
bool save_settings_to_disk(const AppSettings& s);

} // namespace pilot
