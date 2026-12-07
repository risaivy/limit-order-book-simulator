#pragma once
#include <iosfwd>
#include <string>
namespace marketsim {
void replayFile(const std::string& input_path, std::ostream& output, std::ostream* trade_output = nullptr);
} // namespace marketsim
