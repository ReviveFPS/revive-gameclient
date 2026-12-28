#include "r2revive/gatewaypost.h"

#include "client/r2client.h"
#include "masterserver/masterserver.h"
#include "tier1/convar.h"

#include <rapidjson/document.h>

#include <string>

// masterserver/masterserver.cpp
void SetCommonHttpClientOptions(CURL* curl);
size_t CurlWriteToStringBufferCallback(char* contents, size_t size, size_t nmemb, void* userp);

namespace
{
	bool ValidUid(const std::string& uid)
	{
		if (uid.empty() || uid.size() > 20)
			return false;
		for (char ch : uid)
			if (ch < '0' || ch > '9')
				return false;
		return true;
	}

	bool TokenSafe(const char* token)
	{
		if (!token || !*token)
			return false;
		for (const char* ch = token; *ch; ch++)
			if (!isalnum(static_cast<unsigned char>(*ch)) && *ch != '-' && *ch != '_')
				return false;
		return true;
	}
} // namespace

std::string R2R_GatewayBody(const std::string& members)
{
	const std::string uid = g_pLocalPlayerUserID ? std::string(g_pLocalPlayerUserID, strnlen(g_pLocalPlayerUserID, 32)) : "";
	const char* token = g_pMasterServerManager ? g_pMasterServerManager->m_sOwnClientAuthToken : nullptr;
	if (!ValidUid(uid) || !TokenSafe(token))
		return {};
	return fmt::format("{{\"uid\":\"{}\",\"playerToken\":\"{}\",{}}}", uid, token, members);
}

R2RGatewayAnswer R2R_GatewayPost(const char* path, const std::string& body)
{
	R2RGatewayAnswer answer;
	CURL* curl = curl_easy_init();
	if (!curl)
	{
		answer.reason = "curl did not start";
		return answer;
	}
	SetCommonHttpClientOptions(curl);

	std::string reply;
	curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
	const std::string url = fmt::format("{}{}", Cvar_ns_masterserver_hostname->GetString(), path);
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
	curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteToStringBufferCallback);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply);

	const CURLcode result = curl_easy_perform(curl);
	if (result == CURLE_OK)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &answer.status);
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);

	if (result != CURLE_OK)
	{
		answer.reason = curl_easy_strerror(result);
		return answer;
	}

	rapidjson::Document doc;
	doc.Parse(reply.c_str());
	if (!doc.HasParseError() && doc.IsObject() && doc.HasMember("reason") && doc["reason"].IsString())
		answer.reason = doc["reason"].GetString();
	return answer;
}
