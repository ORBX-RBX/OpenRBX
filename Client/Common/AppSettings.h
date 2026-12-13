#ifndef APPSETTINGS_H
#define APPSETTINGS_H

#include <string>

void loadAppSettings(const std::string& directory, std::string& baseUrl);
void postMachineConfiguration(const std::string& baseUrl);

#endif // APPSETTINGS_H
