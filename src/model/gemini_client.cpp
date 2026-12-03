// src/model/gemini_client.cpp

#include "model/gemini_client.h"
#include "json/json_value.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

struct TempFile {
    std::string path;
    int fd = -1;

    explicit TempFile(const char* pattern) {
        std::vector<char> buf(pattern, pattern + std::strlen(pattern) + 1);
        fd = ::mkstemp(buf.data());
        if (fd < 0) {
            throw std::runtime_error("mkstemp failed");
        }
        path.assign(buf.data());
    }

    void close_fd() noexcept {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }

    ~TempFile() {
        close_fd();
        if (!path.empty()) {
            ::unlink(path.c_str());
        }
    }

    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;
};

void write_all(int fd, std::string_view data) {
    std::size_t written = 0;
    while (written < data.size()) {
        ssize_t n = ::write(fd, data.data() + written, data.size() - written);
        if (n <= 0) {
            throw std::runtime_error("failed writing request data");
        }
        written += static_cast<std::size_t>(n);
    }
}

std::string read_file_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return "";
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string trim_ws(std::string_view s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) {
        ++b;
    }
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) {
        --e;
    }
    return std::string(s.substr(b, e - b));
}

std::string read_dotenv_key(const char* path, std::string_view wanted_key) {
    std::ifstream in(path);
    if (!in) {
        return "";
    }
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim_ws(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        if (t.rfind("export ", 0) == 0) {
            t = trim_ws(std::string_view(t).substr(7));
        }
        std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string k = trim_ws(std::string_view(t).substr(0, eq));
        if (k != wanted_key) {
            continue;
        }
        std::string v = trim_ws(std::string_view(t).substr(eq + 1));
        if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
            v = v.substr(1, v.size() - 2);
        }
        return v;
    }
    return "";
}

std::string escape_curl_config_value(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

// Extracts an API error code (if any) and human-readable message from a raw JSON response.
bool extract_api_error(std::string_view raw, int* code_out, std::string* msg_out) {
    std::string err;
    JsonValue v = JsonValue::parse(raw, &err);
    if (!err.empty() || v.type() != JsonValue::Type::Object) {
        return false;
    }
    // Sometimes stream errors arrive wrapped in a 1-element JSON array: [{"error": ...}]
    const JsonValue* err_obj = v.find("error");
    if (err_obj == nullptr || err_obj->type() != JsonValue::Type::Object) {
        return false;
    }
    if (const JsonValue* c = err_obj->find("code"); c && c->type() == JsonValue::Type::Number) {
        *code_out = static_cast<int>(c->as_number());
    }
    if (const JsonValue* m = err_obj->find("message"); m && m->type() == JsonValue::Type::String) {
        *msg_out = m->as_string();
    } else {
        *msg_out = "unknown Gemini API error";
    }
    return true;
}

bool extract_array_api_error(std::string_view raw, int* code_out, std::string* msg_out) {
    if (extract_api_error(raw, code_out, msg_out)) {
        return true;
    }
    std::string err;
    JsonValue v = JsonValue::parse(raw, &err);
    if (!err.empty() && v.type() != JsonValue::Type::Array) {
        return false;
    }
    if (v.type() == JsonValue::Type::Array && v.size() > 0 && v[0].type() == JsonValue::Type::Object) {
        const JsonValue* err_obj = v[0].find("error");
        if (err_obj && err_obj->type() == JsonValue::Type::Object) {
            if (const JsonValue* c = err_obj->find("code"); c && c->type() == JsonValue::Type::Number) {
                *code_out = static_cast<int>(c->as_number());
            }
            if (const JsonValue* m = err_obj->find("message"); m && m->type() == JsonValue::Type::String) {
                *msg_out = m->as_string();
            } else {
                *msg_out = "unknown Gemini API error";
            }
            return true;
        }
    }
    return false;
}

}  // namespace

GeminiModelClient::GeminiModelClient(std::string api_key, std::string model, std::string api_base)
    : api_key_(std::move(api_key)), model_(std::move(model)), api_base_(std::move(api_base)) {
    if (api_key_.empty()) {
        throw std::invalid_argument(
            "Missing Gemini API key. Set GEMINI_API_KEY in your environment or .env file, or pass --api-key KEY.");
    }
    if (model_.empty()) {
        model_ = kDefaultModel;
    }
}

std::string GeminiModelClient::resolve_api_key(std::string_view explicit_key) {
    if (!explicit_key.empty()) {
        return std::string(explicit_key);
    }
    if (const char* env = std::getenv("GEMINI_API_KEY"); env && env[0] != '\0') {
        return std::string(env);
    }
    if (const char* env = std::getenv("GOOGLE_API_KEY"); env && env[0] != '\0') {
        return std::string(env);
    }
    std::string from_dotenv = read_dotenv_key(".env", "GEMINI_API_KEY");
    if (!from_dotenv.empty()) {
        return from_dotenv;
    }
    return read_dotenv_key(".env", "GOOGLE_API_KEY");
}

std::string GeminiModelClient::build_request_json(const Conversation& conv) {
    std::string system_text;
    struct Turn {
        std::string role;
        std::vector<std::string> parts;
    };
    std::vector<Turn> turns;

    for (const Message& m : conv) {
        if (m.role() == Role::System) {
            if (!system_text.empty()) {
                system_text += "\n\n";
            }
            system_text += m.content();
            continue;
        }
        std::string gemini_role = (m.role() == Role::Assistant) ? "model" : "user";
        std::string content = m.content().empty() ? " " : m.content();
        if (!turns.empty() && turns.back().role == gemini_role) {
            turns.back().parts.push_back(std::move(content));
        } else {
            turns.push_back({std::move(gemini_role), {std::move(content)}});
        }
    }

    if (system_text.empty()) {
        system_text =
            "You are MiniHarness, a helpful terminal assistant. "
            "Only emit <|end_conversation|> if the user explicitly asks to quit, exit, or end the conversation.";
    } else {
        system_text +=
            "\nRules for tool calls and ending the chat:\n"
            "1. When calling a tool, emit raw <|tool_call|>{\"id\":\"c1\",\"name\":\"TOOL_NAME\",\"arguments\":{...}}<|/tool_call|> "
            "directly in your reply (never wrap it inside markdown ``` code fences).\n"
            "2. Stop immediately after emitting tool call(s) so the harness can execute them and reply with <|tool_result|>...<|/tool_result|>. "
            "Never write <|tool_result|> yourself.\n"
            "3. After receiving <|tool_result|>, call more tools if needed or answer the user clearly and concisely.\n"
            "4. Only emit <|end_conversation|> if the user explicitly asks to quit, exit, or end the session.";
    }

    // Gemini requires `contents` to begin with a "user" turn.
    if (turns.empty()) {
        turns.push_back({"user", {"Hello"}});
    } else if (turns.front().role != "user") {
        turns.insert(turns.begin(), Turn{"user", {"[earlier context trimmed]"}});
    }

    JsonValue req = JsonValue::object();

    JsonValue sys_parts = JsonValue::array();
    JsonValue sys_part = JsonValue::object();
    sys_part.set("text", JsonValue::string(system_text));
    sys_parts.push_back(std::move(sys_part));
    JsonValue sys_inst = JsonValue::object();
    sys_inst.set("parts", std::move(sys_parts));
    req.set("systemInstruction", std::move(sys_inst));

    JsonValue contents = JsonValue::array();
    for (const Turn& t : turns) {
        JsonValue parts = JsonValue::array();
        for (const std::string& p : t.parts) {
            JsonValue part_obj = JsonValue::object();
            part_obj.set("text", JsonValue::string(p));
            parts.push_back(std::move(part_obj));
        }
        JsonValue turn_obj = JsonValue::object();
        turn_obj.set("role", JsonValue::string(t.role));
        turn_obj.set("parts", std::move(parts));
        contents.push_back(std::move(turn_obj));
    }
    req.set("contents", std::move(contents));

    JsonValue stop_seqs = JsonValue::array();
    stop_seqs.push_back(JsonValue::string("<|tool_result|>"));
    JsonValue gen_cfg = JsonValue::object();
    gen_cfg.set("stopSequences", std::move(stop_seqs));
    req.set("generationConfig", std::move(gen_cfg));

    return req.dump();
}

void GeminiModelClient::parse_sse_data(std::string_view json_payload, TokenSink& sink) {
    std::string trimmed = trim_ws(json_payload);
    if (trimmed.empty() || trimmed == "[DONE]") {
        return;
    }
    std::string err;
    JsonValue root = JsonValue::parse(trimmed, &err);
    if (!err.empty()) {
        throw std::runtime_error("Malformed JSON from Gemini stream: " + err);
    }
    if (const JsonValue* api_err = root.find("error"); api_err && api_err->type() == JsonValue::Type::Object) {
        std::string msg = "unknown error";
        if (const JsonValue* m = api_err->find("message"); m && m->type() == JsonValue::Type::String) {
            msg = m->as_string();
        }
        throw std::runtime_error("Gemini API error: " + msg);
    }
    const JsonValue* candidates = root.find("candidates");
    if (!candidates || candidates->type() != JsonValue::Type::Array || candidates->size() == 0) {
        return;
    }
    const JsonValue& cand0 = (*candidates)[0];
    const JsonValue* content = cand0.find("content");
    if (!content || content->type() != JsonValue::Type::Object) {
        return;
    }
    const JsonValue* parts = content->find("parts");
    if (!parts || parts->type() != JsonValue::Type::Array) {
        return;
    }
    for (std::size_t i = 0; i < parts->size(); ++i) {
        const JsonValue& part = (*parts)[i];
        if (part.type() != JsonValue::Type::Object) {
            continue;
        }
        if (const JsonValue* thought = part.find("thought");
            thought && thought->type() == JsonValue::Type::Bool && thought->as_bool()) {
            continue;
        }
        if (const JsonValue* text = part.find("text"); text && text->type() == JsonValue::Type::String) {
            if (!text->as_string().empty()) {
                sink.on_chunk(text->as_string());
            }
        }
    }
}

void GeminiModelClient::generate(const Conversation& conv, TokenSink& sink) {
    const std::string body_json = build_request_json(conv);
    TempFile req_file("/tmp/mh_gemini_req_XXXXXX");
    write_all(req_file.fd, body_json);
    req_file.close_fd();

    const std::string data_arg = "@" + req_file.path;
    const std::string curl_cfg = "header = \"x-goog-api-key: " + escape_curl_config_value(api_key_) + "\"\n";

    // Try the configured model first, then fall back to lighter/alternate free-tier
    // models if an endpoint is temporarily overloaded (503), rate-limited (429), or unavailable (404).
    std::vector<std::string> candidate_models = {model_};
    for (const char* fallback : {"gemini-2.5-flash-lite", "gemini-flash-lite-latest", "gemini-2.5-flash", "gemini-flash-latest"}) {
        if (model_ != fallback) {
            candidate_models.emplace_back(fallback);
        }
    }

    int last_code = 0;
    std::string last_api_msg;

    for (std::size_t m_idx = 0; m_idx < candidate_models.size(); ++m_idx) {
        const std::string url = api_base_ + "/models/" + candidate_models[m_idx] + ":streamGenerateContent?alt=sse";
        TempFile err_file("/tmp/mh_gemini_err_XXXXXX");

        int in_pipe[2] = {-1, -1};
        int out_pipe[2] = {-1, -1};
        if (::pipe(in_pipe) != 0) {
            throw std::runtime_error("pipe() failed");
        }
        if (::pipe(out_pipe) != 0) {
            ::close(in_pipe[0]);
            ::close(in_pipe[1]);
            throw std::runtime_error("pipe() failed");
        }

        pid_t pid = ::fork();
        if (pid < 0) {
            ::close(in_pipe[0]);
            ::close(in_pipe[1]);
            ::close(out_pipe[0]);
            ::close(out_pipe[1]);
            throw std::runtime_error("fork() failed");
        }

        if (pid == 0) {
            ::dup2(in_pipe[0], STDIN_FILENO);
            ::dup2(out_pipe[1], STDOUT_FILENO);
            ::dup2(err_file.fd, STDERR_FILENO);
            ::close(in_pipe[0]);
            ::close(in_pipe[1]);
            ::close(out_pipe[0]);
            ::close(out_pipe[1]);
            err_file.close_fd();

            char prog[] = "curl";
            char f1[] = "--silent";
            char f2[] = "--show-error";
            char f3[] = "--no-buffer";
            char f4[] = "-X";
            char f5[] = "POST";
            char f6[] = "-H";
            char f7[] = "Content-Type: application/json";
            char f8[] = "--connect-timeout";
            char f9[] = "15";
            char f10[] = "--max-time";
            char f11[] = "120";
            char f12[] = "-K";
            char f13[] = "-";
            char f14[] = "--data-binary";
            std::vector<char> data_buf(data_arg.begin(), data_arg.end());
            data_buf.push_back('\0');
            std::vector<char> url_buf(url.begin(), url.end());
            url_buf.push_back('\0');

            char* argv[] = {
                prog, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14,
                data_buf.data(), url_buf.data(), nullptr
            };
            ::execvp("curl", argv);
            ::_exit(127);
        }

        ::close(in_pipe[0]);
        ::close(out_pipe[1]);
        err_file.close_fd();

        write_all(in_pipe[1], curl_cfg);
        ::close(in_pipe[1]);

        bool saw_sse = false;
        bool streamed_any = false;
        struct TrackingSink : public TokenSink {
            TokenSink& inner;
            bool* streamed;
            TrackingSink(TokenSink& s, bool* flag) : inner(s), streamed(flag) {}
            void on_chunk(std::string_view chunk) override {
                *streamed = true;
                inner.on_chunk(chunk);
            }
            void on_complete() override {}
        } tracking_sink(sink, &streamed_any);

        std::string raw_body;
        std::string pending_line;
        char buf[4096];
        std::exception_ptr parse_ex;

        while (true) {
            ssize_t n = ::read(out_pipe[0], buf, sizeof(buf));
            if (n <= 0) {
                break;
            }
            if (raw_body.size() < 32768) {
                raw_body.append(buf, static_cast<std::size_t>(n));
            }
            pending_line.append(buf, static_cast<std::size_t>(n));

            std::size_t nl = 0;
            while ((nl = pending_line.find('\n')) != std::string::npos) {
                std::string line = pending_line.substr(0, nl);
                pending_line.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (line.rfind("data:", 0) == 0) {
                    saw_sse = true;
                    try {
                        parse_sse_data(std::string_view(line).substr(5), tracking_sink);
                    } catch (...) {
                        if (!parse_ex) {
                            parse_ex = std::current_exception();
                        }
                    }
                }
            }
        }
        ::close(out_pipe[0]);

        if (!pending_line.empty() && pending_line.rfind("data:", 0) == 0) {
            saw_sse = true;
            try {
                parse_sse_data(std::string_view(pending_line).substr(5), tracking_sink);
            } catch (...) {
                if (!parse_ex) {
                    parse_ex = std::current_exception();
                }
            }
        }

        int status = 0;
        ::waitpid(pid, &status, 0);

        if (parse_ex) {
            std::rethrow_exception(parse_ex);
        }

        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            std::string err_txt = trim_ws(read_file_text(err_file.path));
            if (err_txt.empty()) {
                err_txt = "curl exited with status " + std::to_string(WEXITSTATUS(status));
            }
            throw std::runtime_error("HTTP request to Gemini failed: " + err_txt);
        }

        if (!saw_sse) {
            int code = 0;
            std::string api_msg;
            if (extract_array_api_error(raw_body, &code, &api_msg)) {
                last_code = code;
                last_api_msg = api_msg;
                if ((code == 503 || code == 429 || code == 404) && !streamed_any &&
                    m_idx + 1 < candidate_models.size()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(600));
                    continue;
                }
                throw std::runtime_error("Gemini API error (" + std::to_string(code) + "): " + api_msg);
            }
            throw std::runtime_error("Unexpected response from Gemini API: " + trim_ws(raw_body));
        }

        sink.on_complete();
        return;
    }

    throw std::runtime_error("Gemini API error (" + std::to_string(last_code) + "): " + last_api_msg);
}
