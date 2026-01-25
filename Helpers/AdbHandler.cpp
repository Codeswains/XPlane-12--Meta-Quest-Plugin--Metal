#include "AdbHandler.h"

#include "MessageBox.h"
#include "Utils.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

#include <curl/curl.h>

namespace vr_image_client
{
namespace
{
constexpr const char *kAdbExecutable = "adb";
constexpr const char *kQuestModel = "Quest 2";
constexpr long kAdbCommandTimeoutMs = 500;

struct CommandResult
{
    bool success{false};
    int exit_code{-1};
    std::string output;
};

void LogStep(const AdbHandler::LogFn &log_fn, const std::string &message)
{
    if (log_fn)
    {
        log_fn("[VR_for_Mac][ADB] " + message);
    }
}

std::string Trim(const std::string &value)
{
    const auto begin = std::find_if_not(value.begin(), value.end(), [](unsigned char c) {
        return std::isspace(c) != 0;
    });
    const auto end = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char c) {
        return std::isspace(c) != 0;
    }).base();
    if (begin >= end)
    {
        return {};
    }
    return std::string(begin, end);
}

CommandResult RunCommand(const std::string &command)
{
    CommandResult result;
    FILE *pipe = popen(command.c_str(), "r");
    if (!pipe)
    {
        return result;
    }

    std::array<char, 256> buffer{};
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr)
    {
        result.output.append(buffer.data());
    }

    const int status = pclose(pipe);
    if (WIFEXITED(status))
    {
        result.exit_code = WEXITSTATUS(status);
        result.success = (result.exit_code == 0);
    }
    else
    {
        result.exit_code = -1;
        result.success = false;
    }

    return result;
}

std::string ResolveDefaultAdbPath()
{
    const char *home_env = std::getenv("HOME");
    if (home_env == nullptr)
    {
        return {};
    }
    std::string path(home_env);
    path.append("/Library/Android/sdk/platform-tools/adb");
    return path;
}

bool CheckAdbAvailability(const AdbHandler::LogFn &log_fn)
{
    LogStep(log_fn, "Checking for adb executable...");
    CommandResult which_result = RunCommand("which " + std::string(kAdbExecutable));
    if (which_result.success)
    {
        LogStep(log_fn, "adb available at " + Trim(which_result.output) + ".");
        return true;
    }

    const std::string fallback = ResolveDefaultAdbPath();
    if (fallback.empty())
    {
        LogStep(log_fn, "adb executable not found via PATH and HOME is unset for fallback probe.");
        return false;
    }

    LogStep(log_fn, "Checking fallback path: " + fallback + "...");
    CommandResult fallback_result = RunCommand("test -x \"" + fallback + "\" && echo \"found\"");
    if (!fallback_result.success)
    {
        LogStep(log_fn, "adb executable not found in PATH or fallback location.");
        return false;
    }

    const std::size_t last_slash = fallback.find_last_of('/');
    const std::string fallback_dir = (last_slash == std::string::npos) ? fallback : fallback.substr(0, last_slash);
    const char *current_path = std::getenv("PATH");
    std::string new_path = fallback_dir;
    if (current_path != nullptr && current_path[0] != '\0')
    {
        new_path.push_back(':');
        new_path.append(current_path);
    }
    setenv("PATH", new_path.c_str(), 1);
    LogStep(log_fn, "adb fallback path found; continuing with PATH augmented.");
    return true;
}

bool VerifyQuestModel(const AdbHandler::LogFn &log_fn)
{
    LogStep(log_fn, "Querying headset model via adb shell getprop ro.product.model...");
    const CommandResult model_result = RunCommand("adb shell getprop ro.product.model");
    if (!model_result.success)
    {
        LogStep(log_fn, "Failed to query headset model via adb.");
        return false;
    }
    const std::string model = Trim(model_result.output);
    LogStep(log_fn, "adb reported headset model: \"" + model + "\".");
    if (model != kQuestModel)
    {
        const std::string message =
            "Unable to detect Quest 3 via adb. Detected model: \"" + (model.empty() ? "<unknown>" : model) + "\".";
        LogStep(log_fn, message);
        MessageBox::ShowMessageBox("Quest 3 Not Detected", message);
        return false;
    }
    return true;
}

bool ForwardingListed(const std::string &forward_output)
{
    const std::string target = "tcp:" + std::to_string(kServerPort) + " tcp:" + std::to_string(kServerPort);
    return forward_output.find(target) != std::string::npos;
}

bool EnsurePortForwarding(const AdbHandler::LogFn &log_fn)
{
    LogStep(log_fn, "Inspecting existing adb port forwarding entries...");
    CommandResult list_result = RunCommand("adb forward --list");
    if (!list_result.success)
    {
        LogStep(log_fn, "adb forward --list failed.");
        return false;
    }
    if (ForwardingListed(list_result.output))
    {
        LogStep(log_fn, "Existing adb forward entry already routes tcp:" + std::to_string(kServerPort) + ".");
        return true;
    }

    LogStep(
        log_fn,
        "No adb forward entry found for tcp:" + std::to_string(kServerPort) + "; creating forwarding rule...");
    const CommandResult forward_result =
        RunCommand("adb forward tcp:" + std::to_string(kServerPort) + " tcp:" + std::to_string(kServerPort));
    if (!forward_result.success)
    {
        LogStep(log_fn, "Failed to create adb port forwarding rule.");
        return false;
    }

    LogStep(log_fn, "Re-checking adb port forwarding entries...");
    list_result = RunCommand("adb forward --list");
    if (!list_result.success)
    {
        LogStep(log_fn, "adb forward --list failed after attempting to create forwarding rule.");
        return false;
    }
    if (!ForwardingListed(list_result.output))
    {
        LogStep(log_fn, "adb forward list still missing tcp:" + std::to_string(kServerPort) + " mapping.");
        return false;
    }

    LogStep(log_fn, "adb port forwarding for tcp:" + std::to_string(kServerPort) + " verified.");
    return true;
}

bool VerifyTestEndpoint(const AdbHandler::LogFn &log_fn)
{
    const std::string url = "http://127.0.0.1:" + std::to_string(kServerPort) + "/test_get";
    LogStep(log_fn, "Probing VR bridge via " + url + "...");

    CURL *curl = curl_easy_init();
    if (!curl)
    {
        LogStep(log_fn, "curl_easy_init failed during VR bridge probe.");
        return false;
    }

    std::string response;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kAdbCommandTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kAdbCommandTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    const CURLcode code = curl_easy_perform(curl);
    long status_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
    curl_easy_cleanup(curl);

    const std::string trimmed = Trim(response);
    if (code != CURLE_OK || status_code < 200 || status_code >= 300)
    {
        LogStep(
            log_fn,
            "Warning: /test_get probe failed (status " + std::to_string(status_code) + "): " +
                curl_easy_strerror(code));
        return false;
    }

    if (trimmed != "OK!")
    {
        LogStep(
            log_fn,
            "Warning: /test_get probe returned unexpected payload: \"" + trimmed + "\" (expected \"OK!\").");
        return false;
    }

    LogStep(log_fn, "/test_get probe returned OK!");
    return true;
}

} // namespace

void AdbHandler::EnsureAdbReady(const LogFn &log_fn)
{
    if (!kUseAdbToTalkToVr)
    {
        LogStep(log_fn, "ADB bridge disabled via kUseAdbToTalkToVr flag.");
        return;
    }

    LogStep(log_fn, "Initializing ADB bridge to Quest 3.");

    if (!CheckAdbAvailability(log_fn))
    {
        LogStep(log_fn, "ADB prerequisites missing; skipping ADB bridge setup.");
        return;
    }

    if (!VerifyQuestModel(log_fn))
    {
        LogStep(log_fn, "Quest 3 verification failed; aborting ADB bridge setup.");
        return;
    }

    if (!EnsurePortForwarding(log_fn))
    {
        LogStep(log_fn, "Failed to establish adb port forwarding for VR bridge.");
        return;
    }

    if (!VerifyTestEndpoint(log_fn))
    {
        LogStep(log_fn, "Warning: VR bridge test endpoint returned unexpected result.");
        return;
    }

    LogStep(log_fn, "ADB bridge established successfully.");
}

} // namespace vr_image_client
