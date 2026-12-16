#include "AuthenticationNegotiator.h"

#include "util/Http.h"
#include "util/standardout.h"

#include <cctype>
#include <cstdio>
#include <exception>

#ifdef _WIN32
#include <windows.h>
#endif

static std::string urlEncodeQueryValue(const char* value)
{
	std::string encoded;
	for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p != '\0'; ++p) {
		unsigned char c = *p;
		if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
			encoded.push_back(static_cast<char>(c));
		}
		else {
			char buf[4];
			std::snprintf(buf, sizeof(buf), "%%%02X", c);
			encoded.append(buf);
		}
	}
	return encoded;
}

AuthenticationNegotiator::AuthenticationNegotiator(const char* host) : m_host(host)
{
}

AuthenticationNegotiator::~AuthenticationNegotiator() = default;

static bool isNegotiationSupported()
{
#ifdef _WIN32
	OSVERSIONINFO info = {0};
	info.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
	GetVersionEx(&info);
	return info.dwMajorVersion >= 6 ? true : false;
#else
	return true;
#endif
}

std::string AuthenticationNegotiator::negotiate(const char* url, const char* ticket)
{
	try {
		static bool enabled = isNegotiationSupported();
		if (!enabled) {
			return "";
		}

		std::string response;
		{
			std::string request(url);
			if (ticket && ticket[0] != '\0') {
				request += (request.find('?') == std::string::npos) ? "?suggest=" : "&suggest=";
				request += urlEncodeQueryValue(ticket);
			}

			RBX::Http http(request.c_str());
			http.additionalHeaders = "RBXAuthenticationNegotiation:";
			http.additionalHeaders += m_host;
			http.additionalHeaders += "\r\n";
			http.get(response);
		}
		return response;
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_WARNING, "AuthenticationNegotiator failed: %s", e.what());
		return "";
	}
}
