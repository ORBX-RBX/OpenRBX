#ifndef PROFILE_H
#define PROFILE_H

#include <cstdint>
#include <string>
#include <vector>

namespace Profile {

int GetProfileInt(const std::string& section, const std::string& entry, int defaultValue);
void WriteProfileInt(const std::string& section, const std::string& entry, int value);
bool GetProfileBinary(const std::string& section, const std::string& entry, std::vector<uint8_t>& data);
void WriteProfileBinary(const std::string& section, const std::string& entry, const std::vector<uint8_t>& data);

} // namespace Profile

#endif // PROFILE_H
