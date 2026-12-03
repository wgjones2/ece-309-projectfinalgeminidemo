// include/model/gemini_client.h
//
// Live Gemini REST API ModelClient using curl + SSE streaming.

#pragma once
#include "model/model_client.h"

#include <string>
#include <string_view>

class GeminiModelClient : public ModelClient {
public:
    static constexpr const char* kDefaultModel = "gemini-2.5-flash-lite";

    explicit GeminiModelClient(std::string api_key,
                               std::string model = kDefaultModel,
                               std::string api_base = "https://generativelanguage.googleapis.com/v1beta");

    void generate(const Conversation& conv, TokenSink& sink) override;

    // Resolves an API key from explicit flag, GEMINI_API_KEY / GOOGLE_API_KEY
    // environment variables, or a local .env file.
    static std::string resolve_api_key(std::string_view explicit_key = "");

    // Exposed for unit testing: builds the generateContent JSON body for `conv`.
    static std::string build_request_json(const Conversation& conv);

    // Exposed for unit testing: parses one SSE `data: ...` payload and forwards
    // non-thought text parts to `sink`.
    static void parse_sse_data(std::string_view json_payload, TokenSink& sink);

private:
    std::string api_key_;
    std::string model_;
    std::string api_base_;
};
