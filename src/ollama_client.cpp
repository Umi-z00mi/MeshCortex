#include "meshcortex/ollama_client.hpp"

#include <curl/curl.h>

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "meshcortex/log.hpp"
#include "meshcortex/text_utils.hpp"

namespace meshcortex
{
namespace
{

constexpr std::size_t maxResponseBodySize = 1024 * 1024;

struct CurlRuntime
{
    CurlRuntime()
    {
        const auto result = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (result != CURLE_OK)
        {
            throw std::runtime_error("failed to initialize libcurl");
        }
    }

    ~CurlRuntime()
    {
        curl_global_cleanup();
    }
};

std::size_t appendResponse(char *data, std::size_t size, std::size_t count,
                           void *context)
{
    auto &body = *static_cast<std::string *>(context);
    if (size != 0 && count > (maxResponseBodySize - body.size()) / size)
    {
        return 0;
    }

    const auto length = size * count;
    body.append(data, length);
    return length;
}

}

OllamaClient::OllamaClient(std::string url,
                           std::string model,
                           std::string systemPrompt,
                           std::size_t maxResponseLength,
                           long timeoutSeconds)
    : url_(std::move(url)),
      model_(std::move(model)),
      systemPrompt_(std::move(systemPrompt)),
      maxResponseLength_(maxResponseLength),
      timeoutSeconds_(timeoutSeconds)
{
}

std::string OllamaClient::generate(const std::string &prompt) const
{
    const auto requestStarted = std::chrono::steady_clock::now();
    logDebug("Starting Ollama request for model '" + model_ + "' (" +
             std::to_string(prompt.size()) + " prompt bytes)");
    logDebug("Ollama user prompt: " + nlohmann::json(prompt).dump());

    static CurlRuntime runtime;
    (void)runtime;

    using CurlHandle = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
    CurlHandle handle(curl_easy_init(), &curl_easy_cleanup);
    if (!handle)
    {
        throw std::runtime_error("failed to create an Ollama HTTP request");
    }

    const nlohmann::json request{
        {"model", model_},
        {"prompt", systemPrompt_ + "\n\nВъпрос: " + prompt + "\nОтговор:"},
        {"stream", false},
        {"options", {{"num_predict", 120}, {"num_ctx", 2048}, {"temperature", 0.4}}}};
    const std::string requestBody = request.dump();
    std::string responseBody;
    char errorBuffer[CURL_ERROR_SIZE]{};

    using CurlHeaders =
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)>;
    CurlHeaders headers(curl_slist_append(nullptr,
                                          "Content-Type: application/json"),
                        &curl_slist_free_all);
    if (!headers)
    {
        throw std::runtime_error("failed to allocate Ollama request headers");
    }

    const auto setOption = [&handle](CURLoption option, auto value)
    {
        const auto optionResult = curl_easy_setopt(handle.get(), option, value);
        if (optionResult != CURLE_OK)
        {
            throw std::runtime_error("failed to configure Ollama HTTP request: " +
                                     std::string(curl_easy_strerror(optionResult)));
        }
    };

    setOption(CURLOPT_URL, url_.c_str());
    setOption(CURLOPT_HTTPHEADER, headers.get());
    setOption(CURLOPT_POST, 1L);
    setOption(CURLOPT_POSTFIELDS, requestBody.c_str());
    setOption(CURLOPT_POSTFIELDSIZE_LARGE,
              static_cast<curl_off_t>(requestBody.size()));
    setOption(CURLOPT_WRITEFUNCTION, appendResponse);
    setOption(CURLOPT_WRITEDATA, &responseBody);
    setOption(CURLOPT_ERRORBUFFER, errorBuffer);
    setOption(CURLOPT_CONNECTTIMEOUT, 5L);
    setOption(CURLOPT_TIMEOUT, timeoutSeconds_);
    setOption(CURLOPT_NOSIGNAL, 1L);

    const auto result = curl_easy_perform(handle.get());
    if (result != CURLE_OK)
    {
        const std::string detail = errorBuffer[0] != '\0'
                                       ? errorBuffer
                                       : curl_easy_strerror(result);
        throw std::runtime_error("Ollama request failed: " + detail);
    }

    long statusCode = 0;
    const auto infoResult =
        curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &statusCode);
    if (infoResult != CURLE_OK)
    {
        throw std::runtime_error("failed to read Ollama HTTP status: " +
                                 std::string(curl_easy_strerror(infoResult)));
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        throw std::runtime_error("Ollama returned HTTP status " +
                                 std::to_string(statusCode));
    }
    const auto elapsedMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - requestStarted)
            .count();
    logDebug("Ollama returned HTTP " + std::to_string(statusCode) + " in " +
             std::to_string(elapsedMilliseconds) + " ms");

    nlohmann::json response;
    try
    {
        response = nlohmann::json::parse(responseBody);
    }
    catch (const nlohmann::json::exception &error)
    {
        throw std::runtime_error("invalid Ollama JSON response: " +
                                 std::string(error.what()));
    }

    if (!response.contains("response") || !response["response"].is_string())
    {
        throw std::runtime_error("Ollama response is missing its text field");
    }

    auto answer = response["response"].get<std::string>();
    const auto first = answer.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        throw std::runtime_error("Ollama returned an empty response");
    }
    answer = answer.substr(first, answer.find_last_not_of(" \t\r\n") - first + 1);
    answer = truncateUtf8(answer, maxResponseLength_);
    if (answer.empty())
    {
        throw std::runtime_error("Ollama response limit is too small for its text");
    }
    logDebug("Ollama response parsed (" + std::to_string(answer.size()) +
             " text bytes)");
    logDebug("Ollama response: " + nlohmann::json(answer).dump());
    return answer;
}

}
