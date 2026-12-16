#include "util/ContentProvider.h"

#include "util/FileSystem.h"
#include "util/Http.h"
#include "util/Utilities.h"
#include "util/standardout.h"
#include "v8xml/SerializerV2.h"
#include "v8xml/XmlElement.h"
#include "v8xml/XmlSerializer.h"

#include <G3D/format.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <istream>
#include <mbedtls/threading.h>
#include <mutex>
#include <new>
#include <psa/crypto.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace RBX {

class MD5HasherImpl : public MD5Hasher
{
	psa_hash_operation_t operation;
	std::string result;

public:
	MD5HasherImpl();
	~MD5HasherImpl();

	void addData(std::istream& data) override;
	void addData(const std::string& data) override;
	void addData(const char* data, unsigned int nBytes) override;
	std::string toString() override;
	const char* c_str() override;
};

bool ContentProvider::isHttpUrl(const std::string& s)
{
	if (s.starts_with("http://")) {
		return true;
	}
	if (s.starts_with("https://")) {
		return true;
	}
	return false;
}

std::string ContentProvider::assetFolder() const
{
	return assetFolderPath;
}

bool operator<(const ContentId& a, const ContentId& b)
{
	return a.toString() < b.toString();
}

bool operator!=(const ContentId& a, const ContentId& b)
{
	return a.toString() != b.toString();
}

bool operator==(const ContentId& a, const ContentId& b)
{
	return a.toString() == b.toString();
}

ContentId ContentId::fromFile(const std::string& filePath)
{
	if (filePath.starts_with("file://")) {
		return ContentId(filePath);
	}

	std::string header("file://");
	return ContentId(header + filePath);
}

ContentId ContentId::fromAssets(const std::string& filePath)
{
	std::string header("rbxasset://");
	return ContentId(header + filePath);
}

std::string MD5Hasher::convertToLegacyHash(std::string hash)
{
	std::string result;
	for (int i = 0; i < 32; i += 2) {
		if (hash[i] != '0') {
			result += hash[i];
		}
		result += hash[i + 1];
	}
	return result;
}

static const struct ThreadingRegistrator
{
	ThreadingRegistrator()
	{
		mbedtls_threading_set_alt(
			[](mbedtls_platform_mutex_t* mutex) {
				*mutex = new (std::nothrow) std::mutex;
				return *mutex ? 0 : MBEDTLS_ERR_THREADING_USAGE_ERROR;
			},
			[](mbedtls_platform_mutex_t* mutex) { delete static_cast<std::mutex*>(*mutex); },
			[](mbedtls_platform_mutex_t* mutex) {
				static_cast<std::mutex*>(*mutex)->lock();
				return 0;
			},
			[](mbedtls_platform_mutex_t* mutex) {
				static_cast<std::mutex*>(*mutex)->unlock();
				return 0;
			},
			[](mbedtls_platform_condition_variable_t* condition) {
				*condition = new (std::nothrow) std::condition_variable_any;
				return *condition ? 0 : MBEDTLS_ERR_THREADING_USAGE_ERROR;
			},
			[](mbedtls_platform_condition_variable_t* condition) {
				delete static_cast<std::condition_variable_any*>(*condition);
			},
			[](mbedtls_platform_condition_variable_t* condition) {
				static_cast<std::condition_variable_any*>(*condition)->notify_one();
				return 0;
			},
			[](mbedtls_platform_condition_variable_t* condition) {
				static_cast<std::condition_variable_any*>(*condition)->notify_all();
				return 0;
			},
			[](mbedtls_platform_condition_variable_t* condition, mbedtls_platform_mutex_t* mutex) {
				static_cast<std::condition_variable_any*>(*condition)->wait(*static_cast<std::mutex*>(*mutex));
				return 0;
			}
		);
	}
} registerThreading;

MD5HasherImpl::MD5HasherImpl() : operation(psa_hash_operation_init())
{
	psa_status_t status = psa_crypto_init();
	if (status != PSA_SUCCESS) {
		StandardOut::singleton()->print(MESSAGE_ERROR, "Error during psa_crypto_init. psa_status_t = %d", status);
	}

	status = psa_hash_setup(&operation, PSA_ALG_MD5);
	if (status != PSA_SUCCESS) {
		StandardOut::singleton()->print(MESSAGE_ERROR, "Error during psa_hash_setup. psa_status_t = %d", status);
	}
}

MD5HasherImpl::~MD5HasherImpl()
{
	psa_hash_abort(&operation);
}

void MD5HasherImpl::addData(const std::string& data)
{
	const psa_status_t status =
		psa_hash_update(&operation, reinterpret_cast<const uint8_t*>(data.c_str()), data.size());
	if (status != PSA_SUCCESS) {
		StandardOut::singleton()->print(MESSAGE_ERROR, "Error during psa_hash_update. psa_status_t = %d", status);
	}
}

void MD5HasherImpl::addData(const char* data, unsigned int nBytes)
{
	const psa_status_t status = psa_hash_update(&operation, reinterpret_cast<const uint8_t*>(data), nBytes);
	if (status != PSA_SUCCESS) {
		StandardOut::singleton()->print(MESSAGE_ERROR, "Error during psa_hash_update. psa_status_t = %d", status);
	}
}

const char* MD5HasherImpl::c_str()
{
	if (result.size() == 0) {
		uint8_t hash[PSA_HASH_LENGTH(PSA_ALG_MD5)];
		size_t hashLength = 0;
		const psa_status_t status = psa_hash_finish(&operation, hash, sizeof(hash), &hashLength);
		if (status != PSA_SUCCESS) {
			StandardOut::singleton()->print(MESSAGE_ERROR, "Error during psa_hash_finish. psa_status_t = %d", status);
		}

		for (size_t i = 0; i < hashLength; i++) {
			char s[3];
			std::snprintf(s, sizeof(s), "%02x", hash[i]);
			result += s;
		}
	}

	return result.c_str();
}

void MD5HasherImpl::addData(std::istream& data)
{
	char buffer[1024];
	data.clear();
	data.seekg(0, std::ios_base::beg);

	do {
		data.read(buffer, 1024);
		addData(buffer, data.gcount());
	} while (data.gcount() > 0);
}

std::string MD5HasherImpl::toString()
{
	c_str();
	return result;
}

MD5Hasher* MD5Hasher::create()
{
	return new MD5HasherImpl();
}

bool ContentProvider::isRequestQueueEmpty()
{
	std::scoped_lock lock(requestSync);
	return requestQueue.empty();
}

ContentProvider::FailedUrl::FailedUrl(const char* url)
	: url(url),
	  expiration(std::chrono::floor<std::chrono::seconds>(std::chrono::steady_clock::now()) + std::chrono::minutes(5))
{
}

bool ContentProvider::FailedUrl::expired() const
{
	return std::chrono::floor<std::chrono::seconds>(std::chrono::steady_clock::now()) >= expiration;
}

bool ContentProvider::isUrlBad(const char* url)
{
	std::scoped_lock lock(requestSync);
	std::list<FailedUrl>::iterator end = failedUrls.end();
	for (std::list<FailedUrl>::iterator iter = failedUrls.begin(); iter != end; ++iter) {
		if (iter->expired()) {
			failedUrls.erase(iter, end);
			break;
		}
		if (iter->url == url) {
			return true;
		}
	}
	return false;
}

static std::filesystem::path getLocalCachePath(bool createPath)
{
	if (createPath) {
		static std::string s = FileSystem::getCacheDirectory(true);
		return s;
	}
	else {
		static std::string s = FileSystem::getCacheDirectory(false);
		return s;
	}
}

static bool fileExists(const std::filesystem::path& path)
{
	std::error_code error;
	return std::filesystem::exists(path, error);
}

static bool isNetworkPath(const std::filesystem::path& path)
{
	std::string root = path.root_name().string();
	return root.size() >= 2 && (root[0] == '\\' || root[0] == '/') && (root[1] == '\\' || root[1] == '/');
}

static bool isInsideFolder(const std::filesystem::path& relativePath)
{
	std::filesystem::path path = relativePath.lexically_normal();
	return !path.has_root_path() && (path.empty() || *path.begin() != "..");
}

static bool equalsIgnoreCase(std::string a, std::string b)
{
	toLower(a);
	toLower(b);
	return a == b;
}

static std::string findIgnoringCase(const std::string& folder, const std::string& relativePath)
{
	std::filesystem::path result(folder);

	for (const std::filesystem::path& component : std::filesystem::path(relativePath)) {
		std::filesystem::path match = component;

		std::error_code error;
		for (std::filesystem::directory_iterator iter(result, error), end; !error && iter != end;
			 iter.increment(error)) {
			if (equalsIgnoreCase(iter->path().filename().string(), component.string())) {
				match = iter->path().filename();
				break;
			}
		}

		result /= match;
	}

	return result.string();
}

void ContentProvider::clearFileCache()
{
	std::filesystem::path path = getLocalCachePath(false);

	if (!path.empty()) {
		std::error_code error;
		for (std::filesystem::directory_iterator iter(path, error), end; !error && iter != end; iter.increment(error)) {
			std::error_code fileError;
			if (!iter->is_directory(fileError)) {
				std::filesystem::remove(iter->path(), fileError);
			}
		}
	}
}

ContentId ContentProvider::registerContent(std::istream& content, const Name& mimeType)
{
	ContentId id;
	{
		std::unique_ptr<MD5Hasher> hasher(MD5Hasher::create());
		hasher->addData(content);
		id = ContentId(hasher->toString(), mimeType);
	}
	std::filesystem::path filePath = getLocalCachePath(true) / id.c_str();

	if (!fileExists(filePath)) {
		std::ofstream outStream(filePath, std::ios_base::out | std::ios_base::binary);

		content.clear();
		content.seekg(0, std::ios_base::beg);

		char buffer[1024];
		do {
			content.read(buffer, 1024);
			outStream.write(buffer, content.gcount());
		} while (content.gcount() > 0);
	}

	return id;
}

static bool isHash(const std::string& hash)
{
	return !hash.empty() &&
		   std::all_of(hash.begin(), hash.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
}

std::string ContentProvider::findHashFile(ContentId contentId)
{
	if (!isHash(contentId.toString())) {
		return "";
	}

	std::filesystem::path filePath = getLocalCachePath(true) / contentId.c_str();

	if (!fileExists(filePath)) {
		return "";
	}
	return filePath.string();
}

bool ContentProvider::registerFile(CachedContent* item)
{
	CachedContent temp;
	{
		std::scoped_lock lock(contentCacheMutex);
		temp = *item;
	}

	if (!temp.filename) {
		std::istringstream ss(*temp.data);
		ContentId hash = registerContent(ss, Name::getNullName());
		std::string filename = findHashFile(hash);
		if (filename.empty()) {
			return false;
		}

		temp.filename.reset(new std::string(filename));

		std::scoped_lock lock(contentCacheMutex);
		*item = temp;
	}

	return true;
}

void ContentProvider::clearContentCache()
{
	std::scoped_lock lock(contentCacheMutex);
	contentCache.clear();
}

std::string ContentProvider::findFile(ContentId contentId)
{
	std::string filePath(contentId.c_str() + 7);

	if (isNetworkPath(filePath) || !fileExists(filePath)) {
		return "";
	}
	return filePath;
}

std::string ContentProvider::findAsset(ContentId contentId)
{
	std::string filePath = assetFolderPath + (contentId.c_str() + 11);

	if constexpr (std::filesystem::path::preferred_separator == '/') {
		std::replace(filePath.begin(), filePath.end(), '\\', '/');
	}

	if (!isInsideFolder(filePath.substr(assetFolderPath.size()))) {
		return "";
	}

	if constexpr (std::filesystem::path::preferred_separator == '/') {
		if (!fileExists(filePath)) {
			filePath = findIgnoringCase(assetFolderPath, filePath.substr(assetFolderPath.size()));
		}
	}

	if (!fileExists(filePath)) {
		return "";
	}
	return filePath;
}

void ContentProvider::setAssetFolder(const char* sPath)
{
	StandardOut::singleton()->print(MESSAGE_INFO, "setAssetFolder %s", sPath);

	std::filesystem::path path(sPath);
	if (path.is_relative()) {
		throw std::runtime_error(G3D::format("The path '%s' is a relative path", sPath));
	}

	std::error_code error;
	if (!std::filesystem::is_directory(path, error)) {
		throw std::runtime_error(G3D::format("The path '%s' does not exist", sPath));
	}

	assetFolderPath = sPath;
	if (assetFolderPath.back() != std::filesystem::path::preferred_separator) {
		assetFolderPath += (char) std::filesystem::path::preferred_separator;
	}
}

worker_thread::work_result ContentProvider::processRequests()
{
	ContentId id;
	{
		std::scoped_lock lock(requestSync);
		if (requestQueue.empty()) {
			return worker_thread::done;
		}
		id = requestQueue.front();
	}

	try {
		std::shared_ptr<std::string> response(new std::string());
		try {
			Http(id.toString()).get(*response);
		}
		catch (...) {
			std::scoped_lock lock(requestSync);
			failedUrls.push_front(id.c_str());
			throw;
		}

		std::scoped_lock lock(contentCacheMutex);
		contentCache[id].data = response;
	}
	catch (std::exception& e) {
		StandardOut::singleton()->print(MESSAGE_ERROR, "Content failed for %s because %s", id.c_str(), e.what());
	}

	{
		std::scoped_lock lock(requestSync);
		requestQueue.pop_front();
	}

	return worker_thread::more;
}

static ContentId resolveVenAssetId(const ContentId& id)
{
	const std::string& raw = id.toString();
	std::string rest;
	if (raw.size() > 13 &&
		(raw.starts_with("venassetid://") || raw.starts_with("VENASSETID://") ||
		 raw.starts_with("rbxassetid://") || raw.starts_with("RBXASSETID://"))) {
		rest = raw.substr(13);
	}
	else if (!raw.empty() && raw.size() <= 12 &&
		std::all_of(raw.begin(), raw.end(), [](unsigned char ch) { return ch >= '0' && ch <= '9'; })) {
		rest = raw;
	}
	else {
		return id;
	}
	while (!rest.empty() && (rest.front() == '/' || rest.front() == ' ')) {
		rest.erase(rest.begin());
	}
	while (!rest.empty() && rest.back() == ' ') {
		rest.pop_back();
	}
	if (rest.empty()) {
		return id;
	}
	std::string base = Http::getTrustedBaseUrl();
	while (!base.empty() && base.back() == '/') {
		base.pop_back();
	}
	return ContentId(base + "/Asset/?id=" + rest, id.mimeType());
}

ContentProvider::CachedContent* ContentProvider::loadContent(ContentId id, HttpRequestType httpRequestType)
{
	id = resolveVenAssetId(id);
	if (id.isNull()) {
		return nullptr;
	}

	{
		std::scoped_lock lock(contentCacheMutex);
		ContentCache::iterator iter = contentCache.find(id);
		if (iter != contentCache.end()) {
			return &iter->second;
		}
	}

	if (id.isFile()) {
		std::shared_ptr<const std::string> filename(new std::string(findFile(id)));
		if (filename->empty()) {
			return nullptr;
		}

		std::scoped_lock lock(contentCacheMutex);
		CachedContent& content = contentCache[id];
		content.filename = filename;
		return &content;
	}

	if (id.isAsset()) {
		std::shared_ptr<const std::string> filename(new std::string(findAsset(id)));
		if (filename->empty()) {
			return nullptr;
		}

		std::scoped_lock lock(contentCacheMutex);
		CachedContent& content = contentCache[id];
		content.filename = filename;
		return &content;
	}

	{
		std::shared_ptr<const std::string> filename(new std::string(findHashFile(id)));
		if (!filename->empty()) {
			std::scoped_lock lock(contentCacheMutex);
			CachedContent& content = contentCache[id];
			content.filename = filename;
			return &content;
		}
	}

	if (id.isHttp()) {
		switch (httpRequestType) {
		case AsyncHttpRequest: {
			std::scoped_lock lock(requestSync);
			if (!isUrlBad(id.c_str())) {
				if (std::find(requestQueue.begin(), requestQueue.end(), id) == requestQueue.end()) {
					requestQueue.push_back(id);
				}
			}
			requestProcessor->wake();
		} break;

		case SyncHttpRequest: {
			std::shared_ptr<std::string> response(new std::string());
			try {
				Http(id.toString()).get(*response);
			}
			catch (...) {
				std::scoped_lock lock(requestSync);
				failedUrls.push_front(id.c_str());
				throw;
			}

			std::scoped_lock lock(contentCacheMutex);
			CachedContent& content = contentCache[id];
			content.data = response;
			return &content;
		}
		}
	}

	return nullptr;
}

std::string ContentProvider::getFile(ContentId ticket)
{
	CachedContent* content = loadContent(ticket, SyncHttpRequest);
	if (!content || !registerFile(content)) {
		throw std::runtime_error(G3D::format("Unable to load %s", ticket.c_str()));
	}

	return *content->filename;
}

std::unique_ptr<std::istream> ContentProvider::getContent(ContentId ticket)
{
	CachedContent* content = loadContent(ticket, SyncHttpRequest);
	if (!content) {
		throw std::runtime_error(G3D::format("Unable to load %s", ticket.c_str()));
	}

	if (content->data) {
		return std::unique_ptr<std::istream>(new std::istringstream(*content->data));
	}
	else {
		std::istream* stream = new std::ifstream(content->filename->c_str(), std::ios_base::in | std::ios_base::binary);
		return std::unique_ptr<std::istream>(stream);
	}
}

ContentProvider::~ContentProvider()
{
	requestProcessor->join();
}

std::string ContentProvider::getAssetFile(const std::string& filePath)
{
	return getFile(ContentId::fromAssets(filePath));
}

bool ContentProvider::hasContent(ContentId id)
{
	return loadContent(id, NoHttpRequest) != nullptr;
}

bool ContentProvider::requestContentFile(ContentId id, std::string& filename)
{
	CachedContent* content = loadContent(id, AsyncHttpRequest);
	if (!content) {
		return false;
	}

	if (!registerFile(content)) {
		return false;
	}

	filename = *content->filename;
	return true;
}

std::shared_ptr<const std::string> ContentProvider::requestContentString(ContentId id)
{
	CachedContent* content = loadContent(id, AsyncHttpRequest);
	if (!content) {
		return std::shared_ptr<const std::string>();
	}

	std::scoped_lock lock(contentCacheMutex);
	if (!content->data) {
		std::ifstream stream(content->filename->c_str(), std::ios_base::in | std::ios_base::binary);

		content->data.reset(new std::string(readStream(stream)));
	}
	return content->data;
}

ContentId ContentProvider::readContent(const char* id, std::istream& stream, unsigned long dataLength)
{
	ContentId result(id);

	if (!isHash(result.toString())) {
		throw std::runtime_error("ContentProvider::readContent bad content id");
	}

	if (hasContent(result)) {
		stream.clear();
		stream.seekg(dataLength, std::ios_base::cur);
	}
	else {
		std::filesystem::path filePath = getLocalCachePath(true) / result.c_str();

		std::ofstream content;
		content.open(filePath, std::ios_base::out | std::ios_base::binary);

		for (; dataLength > 0; --dataLength) {
			char data;
			if (!stream.get(data)) {
				throw std::runtime_error("ContentProvider::readContent unexpected end of stream");
			}
			content << data;
		}
	}

	return result;
}

void ContentProvider::load(ContentId id, std::vector<std::shared_ptr<Instance>>& instances)
{
	std::unique_ptr<std::istream> stream(getContent(id));

	TextXmlParser machine(stream->rdbuf());
	std::unique_ptr<XmlElement> root(machine.parse());

	SerializerV2().loadInstances(root.get(), instances);
}

ContentProvider::ContentProvider()
{
	std::string path = FileSystem::getContentDirectory();
	if (!path.empty()) {
		setAssetFolder(path.c_str());
	}
	else {
		StandardOut::singleton()->print(MESSAGE_WARNING, "Failed to get asset folder");
	}

	requestProcessor.reset(new worker_thread([this] { return processRequests(); }, "rbx_content"));
}

} // namespace RBX
