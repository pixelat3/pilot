#pragma once

#include <string>

namespace pilot {

void logger_init();
void logger_reopen();
void logger_shutdown();
void log_line(const std::string& message);

} // namespace pilot
