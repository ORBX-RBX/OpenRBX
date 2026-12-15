#ifndef URLPROTOCOL_H
#define URLPROTOCOL_H

#include <string>

namespace UrlProtocol {

bool matches(const char* argument);
std::string scriptUrl(const char* argument);
void install();
void remove();

} // namespace UrlProtocol

#endif // URLPROTOCOL_H
