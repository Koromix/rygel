// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "server.hh"
#include "misc.hh"
#include "ws.hh"

#if defined(_WIN32)
    #if !defined(NOMINMAX)
        #define NOMINMAX
    #endif
    #if !defined(WIN32_LEAN_AND_MEAN)
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <ws2tcpip.h>

    #if !defined(UNIX_PATH_MAX)
        #define UNIX_PATH_MAX 108
    #endif
    typedef struct sockaddr_un {
        ADDRESS_FAMILY sun_family;
        char sun_path[UNIX_PATH_MAX];
    } SOCKADDR_UN, *PSOCKADDR_UN;
#else
    #include <sys/socket.h>
    #include <sys/un.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <arpa/inet.h>
#endif

namespace K {

const HashMap<int, const char *> http_ErrorMessages = {
    { 100, "Continue" },
    { 101, "Switching Protocols" },
    { 102, "Processing" },
    { 103, "Early Hints" },
    { 200, "OK" },
    { 201, "Created" },
    { 202, "Accepted" },
    { 203, "Non-Authoritative Information" },
    { 204, "No Content" },
    { 205, "Reset Content" },
    { 206, "Partial Content" },
    { 207, "Multi-Status" },
    { 208, "Already Reported" },
    { 226, "IM Used" },
    { 300, "Multiple Choices" },
    { 301, "Moved Permanently" },
    { 302, "Found" },
    { 303, "See Other" },
    { 304, "Not Modified" },
    { 305, "Use Proxy" },
    { 306, "Switch Proxy" },
    { 307, "Temporary Redirect" },
    { 308, "Permanent Redirect" },
    { 400, "Bad Request" },
    { 401, "Unauthorized" },
    { 402, "Payment Required" },
    { 403, "Forbidden" },
    { 404, "Not Found" },
    { 405, "Method Not Allowed" },
    { 406, "Not Acceptable" },
    { 407, "Proxy Authentication Required" },
    { 408, "Request Timeout" },
    { 409, "Conflict" },
    { 410, "Gone" },
    { 411, "Length Required" },
    { 412, "Precondition Failed" },
    { 413, "Content Too Large" },
    { 414, "URI Too Long" },
    { 415, "Unsupported Media Type" },
    { 416, "Range Not Satisfiable" },
    { 417, "Expectation Failed" },
    { 421, "Misdirected Request" },
    { 422, "Unprocessable Content" },
    { 423, "Locked" },
    { 424, "Failed Dependency" },
    { 425, "Too Early" },
    { 426, "Upgrade Required" },
    { 428, "Precondition Required" },
    { 429, "Too Many Requests" },
    { 431, "Request Header Fields Too Large" },
    { 449, "Reply With" },
    { 450, "Blocked by Windows Parental Controls" },
    { 451, "Unavailable For Legal Reasons" },
    { 500, "Internal Server Error" },
    { 501, "Not Implemented" },
    { 502, "Bad Gateway" },
    { 503, "Service Unavailable" },
    { 504, "Gateway Timeout" },
    { 505, "HTTP Version Not Supported" },
    { 506, "Variant Also Negotiates" },
    { 507, "Insufficient Storage" },
    { 508, "Loop Detected" },
    { 509, "Bandwidth Limit Exceeded" },
    { 510, "Not Extended" },
    { 511, "Network Authentication Required" }
};

static int DecodeAddress(const char *str, uint8_t out_bytes[16])
{
    if (inet_pton(AF_INET, str, out_bytes) > 0)
        return AF_INET;

    if (inet_pton(AF_INET6, str, out_bytes) > 0) {
        const in6_addr *addr6 = (const in6_addr *)out_bytes;

        if (IN6_IS_ADDR_V4MAPPED(addr6)) {
            MemMove(out_bytes, out_bytes + 12, 4);
            return AF_INET;
        } else {
            return AF_INET6;
        }
    }

    LogError("Invalid IP address '%1'", str);
    return -1;
}

static void FormatAddress(int family, const uint8_t *bytes, Span<char> out_addr)
{
    switch (family) {
        case AF_INET: { Fmt(out_addr, "%1.%2.%3.%4", bytes[0], bytes[1], bytes[2], bytes[3]);  } break;

        case AF_INET6: {
            const char *ret = inet_ntop(AF_INET6, bytes, out_addr.ptr, out_addr.len);
            K_ASSERT(ret);
        } break;

        case AF_UNIX: { CopyString("unix", out_addr); } break;

        default: { K_UNREACHABLE(); } break;
    }
}

static bool ParseTrustedProxies(Span<const char> str, LocalArray<http_TrustedProxy, 16> *out_trusted_proxies)
{
    while (str.len) {
        Span<const char> part = TrimStr(SplitStrAny(str, " ,", &str));

        if (part.len) {
            http_TrustedProxy trusted = {};

            if (TestStrI(part, "unix")) {
                trusted.family = AF_UNIX;
            } else {
                Span<const char> mask;
                Span<const char> addr = SplitStr(part, '/', &mask);

                char addr0[128];
                CopyString(addr, addr0);

                trusted.family = DecodeAddress(addr0, trusted.addr);

                switch (trusted.family) {
                    case AF_INET: { trusted.bits = 32; } break;
                    case AF_INET6: { trusted.bits = 128; } break;

                    default: {
                        K_ASSERT(trusted.family < 0);
                        return false;
                    } break;
                }

                if (mask.ptr > addr.end()) {
                    int bits;

                    if (!ParseInt(mask, &bits))
                        return false;
                    if (bits < 0 || bits > trusted.bits) {
                        LogError("Invalid address mask in '%1'", part);
                        return false;
                    }

                    trusted.bits = bits;
                }
            }

            if (!out_trusted_proxies->Available()) [[unlikely]] {
                LogError("Too many trusted proxies (max = %1)", K_LEN(out_trusted_proxies->data));
                return false;
            }

            out_trusted_proxies->Append(trusted);
        }
    }

    return true;
}

bool http_Config::SetProperty(Span<const char> key, Span<const char> value, Span<const char> root_directory)
{
    if (key == "SocketType" || key == "IPStack") {
        if (!OptionToEnumI(SocketTypeNames, value, &sock_type)) {
            LogError("Unknown socket type '%1'", value);
            return false;
        }

        return true;
    } else if (key == "BindIP") {
        if (value == "*") {
            bind_addr = nullptr;
        } else {
            bind_addr = DuplicateString(value, &str_alloc).ptr;
        }

        return true;
    } else if (key == "Port") {
        if (ParseInt(value, &port)) {
            explicit_port = true;
            return true;
        } else {
            return false;
        }
    } else if (key == "UnixPath") {
        unix_path = NormalizePath(value, root_directory, &str_alloc).ptr;
        return true;
    } else if (key == "ClientAddress") {
        LogWarning("HTTP ClientAddress is not supported anymore, configure TrustedProxies instead");
        return true;
    } else if (key == "TrustedProxies") {
        trusted_proxies.len = 0;
        explicit_trusted = true;

        return ParseTrustedProxies(value, &trusted_proxies);
    } else if (key == "IdleTimeout") {
        return ParseDuration(value, &idle_timeout);
    } else if (key == "KeepAliveTime") {
        if (value == "Disabled") {
            keepalive_time = 0;
            return true;
        } else {
            return ParseDuration(value, &keepalive_time);
        }
    } else if (key == "HandleTimeout") {
        return ParseDuration(value, &handle_timeout);
    } else if (key == "MaxTimeout") {
        return ParseDuration(value, &max_timeout);
    } else if (key == "LingerTimeout") {
        return ParseDuration(value, &linger_timeout);
    } else if (key == "StopTimeout") {
        return ParseDuration(value, &stop_timeout);
    } else if (key == "MaxRequestSize") {
        return ParseSize(value, &max_request_size);
    } else if (key == "MaxUrlLength") {
        return ParseSize(value, &max_url_len);
    } else if (key == "MaxQueryValues") {
        return ParseInt(value, &max_query_values);
    } else if (key == "MaxRequestHeaders") {
        return ParseInt(value, &max_request_headers);
    } else if (key == "MaxRequestCookies") {
        return ParseInt(value, &max_request_cookies);
    }

    LogError("Unknown HTTP property '%1'", key);
    return false;
}

bool http_Config::SetPortOrPath(Span<const char> str)
{
    if (std::all_of(str.begin(), str.end(), IsAsciiDigit)) {
        int new_port;
        if (!ParseInt(str, &new_port))
            return false;

        if (new_port <= 0 || new_port > UINT16_MAX) {
            LogError("HTTP port %1 is invalid (range: 1 - %2)", new_port, UINT16_MAX);
            return false;
        }

        if (sock_type != SocketType::IPv4 && sock_type != SocketType::IPv6 && sock_type != SocketType::Dual) {
            sock_type = SocketType::Dual;
        }

        port = new_port;
        explicit_port = true;
    } else {
        sock_type = SocketType::Unix;

        unix_path = NormalizePath(str, &str_alloc).ptr;
        explicit_port = true;
    }

    return true;
}

bool http_Config::Complete()
{
    if (!explicit_port) {
        const char *str = GetEnv("HTTP_PORT");

        if (str) {
            if (!ParseInt(str, &port))
                return false;
            explicit_trusted = true;
        }
    }

    if (!explicit_trusted) {
        const char *str = GetEnv("HTTP_TRUSTED_PROXIES");

        if (str) {
            trusted_proxies.len = 0;
            if (!ParseTrustedProxies(str, &trusted_proxies))
                return false;
            explicit_trusted = true;
        }
    }

    return true;
}

bool http_Config::Validate() const
{
    bool valid = true;

    if (sock_type == SocketType::Unix) {
        struct sockaddr_un addr;

        if (!unix_path) {
            LogError("Unix socket path must be set");
            valid = false;
        } else if (strlen(unix_path) >= sizeof(addr.sun_path)) {
            LogError("Socket path '%1' is too long (max length = %2)", unix_path, sizeof(addr.sun_path) - 1);
            valid = false;
        }
    } else if (port < 1 || port > UINT16_MAX) {
        LogError("HTTP port %1 is invalid (range: 1 - %2)", port, UINT16_MAX);
        valid = false;
    }

    if (idle_timeout < 1000) {
        LogError("HTTP IdleTimeout must be >= 1 sec");
        valid = false;
    }
    if (keepalive_time && keepalive_time < 5000) {
        LogError("HTTP KeepAliveTime must be >= 5 sec (or Disabled)");
        valid = false;
    }
    if (handle_timeout < 20000) {
        LogError("HTTP HandleTimeout must be >= 20 sec");
        valid = false;
    }
    if (max_timeout < 20000) {
        LogError("HTTP MaxTimeout must be >= 20 sec");
        valid = false;
    }
    if (stop_timeout < 1000) {
        LogError("HTTP StopTimeout must be >= 1 sec");
        valid = false;
    }

    if (max_request_size < 1024) {
        LogError("MaxRequestSize must be >= 1 kB");
        valid = false;
    }
    if (max_url_len < 512) {
        LogError("MaxUrlLength must be >= 512 B");
        valid = false;
    }
    if (max_query_values < 16) {
        LogError("MaxQueryValues must be >= 16");
        valid = false;
    }
    if (max_request_headers < 16) {
        LogError("MaxRequestHeaders must be >= 16");
        valid = false;
    }
    if (max_request_cookies < 0) {
        LogError("MaxRequestCookies must be >= 0");
        valid = false;
    }

    return valid;
}

static void SetPortReuse(int sock, bool enable)
{
#if defined(SO_REUSEPORT_LB)
    int reuse = enable;
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT_LB, &reuse, sizeof(reuse));
#elif defined(SO_REUSEPORT)
    int reuse = enable;
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#else
    (void)sock;
    (void)enable;
#endif
}

static int CreateListenSocket(const http_Config &config, bool first)
{
    int sock = CreateSocket(config.sock_type, SOCK_STREAM);
    if (sock < 0)
        return -1;
    K_DEFER_N(err_guard) { CloseSocket(sock); };

    // Set SO_REUSEPORT after first connection, so that two HTTP serving processes
    // don't end up overlapping each other.
    SetPortReuse(sock, !first);

    switch (config.sock_type) {
        case SocketType::Dual:
        case SocketType::IPv4:
        case SocketType::IPv6: {
            if (!BindIPSocket(sock, config.sock_type, config.bind_addr, config.port))
                return -1;
        } break;
        case SocketType::Unix: {
            if (!BindUnixSocket(sock, config.unix_path))
                return -1;
        } break;
    }

    if (first) {
        // The bind succeeded, we know that no other process is using this port.
        // Let the next sockets reuse this port.
        SetPortReuse(sock, true);
    }

    if (listen(sock, 200) < 0) {
#if defined(_WIN32)
        LogError("Failed to listen on socket: %1", GetWin32ErrorString());
        return -1;
#else
        LogError("Failed to listen on socket: %1", strerror(errno));
        return -1;
#endif
    }

    SetSocketNonBlock(sock, true);

    err_guard.Disable();
    return sock;
}

bool http_Daemon::Bind(const http_Config &config, bool log_addr)
{
    K_ASSERT(!listeners.len);
    K_ASSERT(!dispatchers.len);

    if (!config.Validate())
        return false;

    sock_type = config.sock_type;

    if (config.explicit_trusted) {
        trusted_proxies = config.trusted_proxies;
    } else {
        trusted_proxies = {
            { AF_INET, { 0x7F, 0, 0, 1 }, 32 },
            { AF_INET6, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, 128 },
            { AF_UNIX, {}, 0 }
        };
    }

    idle_timeout = config.idle_timeout;
    keepalive_time = config.keepalive_time;
    handle_timeout = config.handle_timeout;
    max_timeout = config.max_timeout;
    linger_timeout = config.linger_timeout;
    stop_timeout = config.stop_timeout;
    max_request_size = config.max_request_size;
    max_url_len = config.max_url_len;
    max_query_values = config.max_query_values;
    max_request_headers = config.max_request_headers;
    max_request_cookies = config.max_request_cookies;

#if defined(_WIN32)
    if (!InitWinsock())
        return false;
#endif

    K_DEFER_N(err_guard) {
        for (int listener: listeners) {
            CloseSocket(listener);
        }
        listeners.Clear();
    };

#if defined(SO_REUSEPORT_LB) || defined(__linux__)
    // One cannot bind to the same UNIX socket multiple times
    int threads = GetCoreCount();
    int sockets = (config.sock_type != SocketType::Unix) ? threads : 1;
#elif defined(_WIN32)
    // It is not possible to bind multiple sockets to a single TCP port on Windows
    // safely, because SO_EXCLUSIVEADDR must be set before bind(), so it cannot be used
    // and other processes can hijack us at any time (instead of during a small window).
    // In addition, running accept() from multiple threads on the same listening socket
    // will return the same socket to multiple threads which breaks everything.
    // Yes, this happens. In 2026.
    int threads = 1;
    int sockets = 1;
#else
    // On macOS (and probably OpenBSD, maybe others) only the first listening socket
    // gets clients, SO_REUSEPORT is useless for load-balancing.
    int threads = GetCoreCount();
    int sockets = 1;
#endif

    dispatchers.AppendDefault(threads);

    for (Size i = 0; i < sockets; i++) {
        int listener = CreateListenSocket(config, !i);
        if (listener < 0)
            return false;
        listeners.Append(listener);
    }

    if (log_addr) {
        if (config.sock_type == SocketType::Unix) {
            LogInfo("Listening on socket '%!..+%1%!0' (Unix stack)", config.unix_path);
        } else {
            LogInfo("Listening on %!..+http://localhost:%1/%!0 (%2 stack)",
                    config.port, SocketTypeNames[(int)config.sock_type]);
        }
    }

    err_guard.Disable();
    return true;
}

bool http_Daemon::Start(std::function<void(http_IO *io)> func)
{
    K_ASSERT(listeners.len);
    K_ASSERT(dispatchers.len);
    K_ASSERT(!handle_func);
    K_ASSERT(func);

    handle_func = func;

    int handlers = std::max(16, 4 * GetCoreCount());
    async = new Async(handlers, (int)AsyncFlag::Background, "HTTP handler");

    for (int i = 0; i < (int)dispatchers.len; i++) {
        K_ASSERT(!dispatchers[i].dispatcher);

        int listener = listeners[i % listeners.len];
        http_Dispatcher *dispatcher = CreateDispatcher(i, listener);

        if (!dispatcher)
            return false;

        dispatchers[i].dispatcher = dispatcher;
    }

    // All engines are running
    for (DispatcherThread &it: dispatchers) {
        it.thread = std::thread(&http_Daemon::RunDispatcher, it.dispatcher);
    }

    return true;
}

void http_Daemon::Stop()
{
    for (int listener: listeners) {
#if defined(_WIN32)
        shutdown((SOCKET)listener, SD_BOTH);
#else
        shutdown(listener, SHUT_RDWR);
#endif
    }

    for (DispatcherThread &it: dispatchers) {
        if (it.dispatcher) {
            StopDispatcher(it.dispatcher);
        }
    }
    for (DispatcherThread &it: dispatchers) {
        if (it.thread.joinable()) {
            it.thread.join();
        }
        DestroyDispatcher(it.dispatcher);
    }
    dispatchers.Clear();

    if (async) {
        async->Sync();

        delete async;
        async = nullptr;
    }

    for (int listener: listeners) {
        CloseSocket(listener);
    }
    listeners.Clear();

    handle_func = {};
}

void http_Daemon::RunHandler(http_IO *client)
{
    if (client->linger.load(std::memory_order_relaxed)) {
        client->keepalive = false;
        return;
    }

    // This log filter does two things: it keeps a copy of the last log error message,
    // and it sets the log context to the client address (for log file).
    PushLogFilter([&](LogLevel level, const char *ctx, const char *msg, FunctionRef<LogFunc> func) {
        if (level == LogLevel::Error) {
            client->last_err = DuplicateString(msg, &client->allocator).ptr;
        }

        char ctx_buf[512];
        Fmt(ctx_buf, "%1%2: ", ctx ? ctx : "", client->request.client_addr);

        func(level, ctx_buf, msg);
    });
    K_DEFER { PopLogFilter(); };

    int64_t now = GetMonotonicClock();
    client->keepalive &= (now < client->socket_start + keepalive_time);

    handle_func(client);

    if (!client->response.started) [[unlikely]] {
        K_ASSERT(!client->HasLeaked());
        client->SendError(500);
    }
}

static bool MatchAddressPrefix(const uint8_t *a, const uint8_t *b, int bits)
{
    int bytes = bits / 8;
    int remain = bits % 8;

    if (MemCmp(a, b, bytes))
        return false;

    if (remain) {
        uint8_t mask = (uint8_t)(0xFFu << (8 - remain));

        if ((a[bytes] & mask) != (b[bytes] & mask))
            return false;
    }

    return true;
}

bool http_Daemon::IsTrustedProxy(int family, const uint8_t *bytes) const
{
    static_assert(AF_INET >= 0 && AF_INET6 >= 0 && AF_UNIX >= 0);

    for (const http_TrustedProxy &trusted: trusted_proxies) {
        if (trusted.family != family)
            continue;
        if (!MatchAddressPrefix(bytes, trusted.addr, trusted.bits))
            continue;

        return true;
    }

    return false;
}

static inline bool IsFieldKeyValid(Span<const char> key)
{
    static K_CONSTINIT Bitset<256> ValidCharacters = {
        '!', '#', '$', '%', '&', '\'', '*', '+', '-', '.', '0', '1', '2', '3', '4', '5',
        '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L',
        'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '^', '_',
        '`', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o',
        'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '|', '~'
    };

    if (!key.len)
        return false;

    bool valid = std::all_of(key.begin(), key.end(), [](char c) { return ValidCharacters.Test((uint8_t)c); });
    return valid;
}

static inline bool IsFieldValueValid(Span<const char> key)
{
    static K_CONSTINIT Bitset<256> ValidCharacters = {
        '\t', ' ', '!', '"', '#', '$', '%', '&', '\'', '(', ')', '*', '+', ',', '-', '.',
        '/', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', ':', ';', '<', '=', '>',
        '?', '@', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N',
        'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '[', '\\', ']', '^',
        '_', '`', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
        'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '{', '|', '}', '~'
    };

    bool valid = std::all_of(key.begin(), key.end(), [](char c) { return ValidCharacters.Test((uint8_t)c); });
    return valid;
}

[[maybe_unused]] static bool IsHeaderKeyValid(Span<const char> key)
{
    bool upper = true;

    for (int c: key) {
        bool valid = upper ? (c == UpperAscii(c)) : (c == LowerAscii(c));
        if (!valid)
            return false;
        upper = (c == '-');
    }

    return key.len;
}

const http_KeyHead *http_RequestInfo::FindQuery(const char *key) const
{
    const http_KeyHead *head = values_map.Find(key);
    return head;
}

const http_KeyHead *http_RequestInfo::FindHeader(const char *key) const
{
    K_ASSERT(IsHeaderKeyValid(key));

    const http_KeyHead *head = headers_map.Find(key);
    return head;
}

const http_KeyHead *http_RequestInfo::FindCookie(const char *key) const
{
    const http_KeyHead *head = cookies_map.Find(key);
    return head;
}

const char *http_RequestInfo::GetQueryValue(const char *key) const
{
    const http_KeyHead *head = values_map.Find(key);
    return head ? head->last->value : nullptr;
}

const char *http_RequestInfo::GetHeaderValue(const char *key) const
{
    K_ASSERT(IsHeaderKeyValid(key));

    const http_KeyHead *head = headers_map.Find(key);
    return head ? head->last->value : nullptr;
}

const char *http_RequestInfo::GetCookieValue(const char *key) const
{
    const http_KeyHead *head = cookies_map.Find(key);
    return head ? head->last->value : nullptr;
}

class FmtCookieValue {
    const char *str;

public:
    FmtCookieValue(const char *str) : str(str) {}

    void Format(FunctionRef<void(Span<const char>)> append) const;
    operator FmtArg() const { return FmtCustom(*this); }
};

void FmtCookieValue::Format(FunctionRef<void(Span<const char>)> append) const
{
    const char *quotes = strpbrk(str, " ,") ? "\"" : "";

    append(quotes);

    for (Size i = 0; str[i]; i++) {
        int c = str[i];

        if (IsAsciiControl(c) || strchr("\";\\", c)) {
            append(' ');
        } else {
            append((char)c);
        }
    }

    append(quotes);
}

bool http_IO::OpenForRead(int64_t max_len, StreamReader *out_st)
{
    K_ASSERT(socket);
    K_ASSERT(!incoming.reading);

    if (max_len >= 0 && request.body_len > max_len) {
        LogError("HTTP body is too big (max = %1)", FmtDiskSize(max_len));
        SendError(413);
        return false;
    }

    daemon->StartRead(socket);

    incoming.reading = true;
    SetTimeout(GetMonotonicClock() + daemon->idle_timeout);

    bool success = out_st->Open([this](Span<uint8_t> out_buf) { return ReadDirect(out_buf); }, "<http>");
    K_ASSERT(success);

    // Additional precaution
    out_st->SetReadLimit(max_len);

    return true;
}

void http_IO::AddHeader(Span<const char> key, Span<const char> value, bool force)
{
    K_ASSERT(!response.started);
    K_ASSERT(IsHeaderKeyValid(key) || force);

    http_KeyValue header = {};

    header.key = DuplicateString(key, &allocator).ptr;
    header.value = DuplicateString(value, &allocator).ptr;

    response.headers.Append(header);
}

void http_IO::AddEncodingHeader(CompressionType encoding)
{
    switch (encoding) {
        case CompressionType::None: {} break;
        case CompressionType::Zlib: { AddHeader("Content-Encoding", "deflate"); } break;
        case CompressionType::Gzip: { AddHeader("Content-Encoding", "gzip"); } break;
        case CompressionType::Brotli: { AddHeader("Content-Encoding", "br"); } break;
        case CompressionType::Zstd: { AddHeader("Content-Encoding", "zstd"); } break;
    }
}

void http_IO::AddCookieHeader(const char *path, const char *name, const char *value, unsigned int flags, int max_age)
{
    K_ASSERT(!response.started);

    // Delete if value is NULL
    max_age = value ? max_age : 0;
    value = value ? value : "";

    HeapArray<char> buf(&allocator);

    Fmt(&buf, "%1=%2; Path=%3;", name, FmtCookieValue(value), path);
    if (max_age >= 0) {
        Fmt(&buf, " Max-Age=%1;", max_age / 1000);
    }
    if (flags & (int)http_CookieFlag::SameSiteStrict) {
        Fmt(&buf, " SameSite=Strict;");
    } else {
        Fmt(&buf, " SameSite=Lax;");
    }
    if (flags & (int)http_CookieFlag::HttpOnly) {
        Fmt(&buf, " HttpOnly;");
    }
    if (flags & (int)http_CookieFlag::Secure) {
        Fmt(&buf, " Secure;");
    }

    const char *header = buf.TrimAndLeak(1).ptr;
    response.headers.Append({ "Set-Cookie", header, nullptr });
}

void http_IO::AddCachingHeaders(int64_t max_age, const char *etag)
{
    K_ASSERT(max_age >= 0);

#if defined(K_DEBUG)
    max_age = 0;
    etag = nullptr;
#endif

    if (max_age) {
        char buf[128];
        AddHeader("Cache-Control", max_age ? Fmt(buf, "max-age=%1", max_age / 1000).ptr : "no-store");

        if (etag) {
            AddHeader("Etag", etag);
        }
    } else {
        AddHeader("Cache-Control", "no-store");
    }
}

bool http_IO::NegociateEncoding(CompressionType *out_encoding)
{
    const char *accept_str = request.GetHeaderValue("Accept-Encoding");
    uint32_t acceptable_encodings = http_ParseAcceptableEncodings(accept_str);

    static_assert((int)CompressionType::Zstd > (int)CompressionType::Brotli);
    static_assert((int)CompressionType::Brotli > (int)CompressionType::Gzip);
    static_assert((int)CompressionType::Gzip > (int)CompressionType::Zlib);
    static_assert((int)CompressionType::Zlib > (int)CompressionType::None);

    if (acceptable_encodings) {
        int clz = 31 - CountLeadingZeros(acceptable_encodings);
        *out_encoding = (CompressionType)clz;

        return true;
    }

    SendError(406);
    return false;
}

bool http_IO::NegociateEncoding(CompressionType preferred, CompressionType *out_encoding)
{
    const char *accept_str = request.GetHeaderValue("Accept-Encoding");
    uint32_t acceptable_encodings = http_ParseAcceptableEncodings(accept_str);

    if (acceptable_encodings & (1 << (int)preferred)) {
        *out_encoding = preferred;
        return true;
    } else if (acceptable_encodings) {
        int clz = 31 - CountLeadingZeros(acceptable_encodings);
        *out_encoding = (CompressionType)clz;

        return true;
    }

    SendError(406);
    return false;
}

static bool NeedsContentLength(int status)
{
    if (status >= 100 && status < 200)
        return false;
    if (status == 204)
        return false;
    if (status == 304)
        return false;

    return true;
}

bool http_IO::OpenForWrite(int status, CompressionType encoding, int64_t len, StreamWriter *out_st)
{
    K_ASSERT(NeedsContentLength(status));

    if (!StartResponse())
        return false;

    bool chunked = len < 0;

    if (chunked && request.version < 11) {
        keepalive = false;
        chunked = false;
    }

    // Send response headers
    {
        Span<const char> intro = PrepareResponse(status, encoding, len, chunked);

        if (!WriteDirect(intro.As<const uint8_t>()))
            return false;
    }

    if (request.head) {
        const auto skip = [this](Span<const uint8_t> buf) {
            if (!buf.len) {
                daemon->EndWrite(socket);
            }
            return true;
        };
        return out_st->Open(skip, "<http>");
    } else if (chunked) {
        const auto write = [this](Span<const uint8_t> buf) { return WriteChunked(buf); };
        return out_st->Open(write, "<http>", encoding, CompressionSpeed::Fast);
    } else {
        const auto write = [this](Span<const uint8_t> buf) { return WriteDirect(buf); };
        return out_st->Open(write, "<http>", encoding, CompressionSpeed::Fast);
    }
}

void http_IO::Send(int status, CompressionType encoding, int64_t len, FunctionRef<bool(StreamWriter *)> func)
{
    StreamWriter writer;
    if (!OpenForWrite(status, encoding, len, &writer)) [[unlikely]]
        return;

    keepalive &= request.head || func(&writer);
    keepalive &= writer.Close();
}

bool http_IO::SendEmpty(int status)
{
    if (!StartResponse())
        return false;

    K_DEFER { daemon->EndWrite(socket); };

    int64_t len = NeedsContentLength(status) ? 0 : -1;
    Span<const char> intro = PrepareResponse(status, CompressionType::None, len, false);

    return WriteDirect(intro.As<const uint8_t>());
}

void http_IO::SendText(int status, Span<const char> text, const char *mimetype)
{
    K_ASSERT(mimetype);
    AddHeader("Content-Type", mimetype);

    Send(status, text.len, [&](StreamWriter *writer) { return writer->Write(text); });
}

void http_IO::SendBinary(int status, Span<const uint8_t> data, const char *mimetype)
{
    if (mimetype) {
        AddHeader("Content-Type", mimetype);
    }

    Send(status, data.len, [&](StreamWriter *writer) { return writer->Write(data); });
}

void http_IO::SendAsset(int status, Span<const uint8_t> data, const char *mimetype,
                        CompressionType src_encoding)
{
    CompressionType dest_encoding;
    if (!NegociateEncoding(src_encoding, &dest_encoding))
        return;

    if (dest_encoding != src_encoding) {
        if (data.len > Mebibytes(16)) {
            LogError("Refusing excessive Content-Encoding conversion size");
            SendError(415);
            return;
        }

        if (mimetype) {
            AddHeader("Content-Type", mimetype);
        }

        StreamReader reader(data, "<asset>", src_encoding);
        Send(status, dest_encoding, -1, [&](StreamWriter *writer) { return SpliceStream(&reader, -1, writer); });
    } else {
        AddEncodingHeader(dest_encoding);
        SendBinary(status, data, mimetype);
    }
}

void http_IO::SendError(int status, const char *msg)
{
    if (!msg) {
        msg = (status < 500 && last_err) ? last_err : "";
    }

    const char *error = http_ErrorMessages.FindValue(status, "Unknown");
    Span<char> text = Fmt(&allocator, "Error %1: %2\n%3", status, error, msg);

    return SendText(status, text);
}

void http_IO::SendFile(int status, const char *filename, const char *mimetype)
{
    int fd = OpenFile(filename, (int)OpenFlag::Read);
    if (fd < 0)
        return;
    K_DEFER { CloseDescriptor(fd); };

    FileInfo file_info;
    if (StatFile(fd, filename, &file_info) != StatResult::Success)
        return;
    if (file_info.type != FileType::File) {
        LogError("Cannot serve non-regular file '%1'", filename);
        return;
    }

    if (mimetype) {
        AddHeader("Content-Type", mimetype);
    }

    SendFile(status, fd, file_info.size);
}

void http_IO::SetTimeout(int64_t timeout)
{
    timeout_at.store(timeout, std::memory_order_relaxed);
}

void http_IO::ExtendTimeout(int64_t extend)
{
    int64_t current = timeout_at.load(std::memory_order_relaxed);
    int64_t next = 0;

    do {
        next = GetMonotonicClock() + extend;
    } while (next > current && !timeout_at.compare_exchange_weak(current, next, std::memory_order_relaxed));
}

bool http_IO::Init(http_Socket *socket, int64_t start, struct sockaddr *sa)
{
#if !defined(_WIN32)
    static_assert(K_SIZE(peer) >= INET6_ADDRSTRLEN);
#endif

    this->socket = socket;

    linger.store(0, std::memory_order_relaxed);

    switch (sa->sa_family) {
        case AF_INET: {
            uint8_t *bytes = (uint8_t *)&((sockaddr_in *)sa)->sin_addr;

            FormatAddress(AF_INET, bytes, peer);
            trust_addr = daemon->IsTrustedProxy(AF_INET, bytes);
        } break;

        case AF_INET6: {
            auto *ptr = &((sockaddr_in6 *)sa)->sin6_addr;

            if (IN6_IS_ADDR_V4MAPPED(ptr)) {
                uint8_t *bytes = (uint8_t *)ptr + 12;

                FormatAddress(AF_INET, bytes, peer);
                trust_addr = daemon->IsTrustedProxy(AF_INET, bytes);
            } else {
                uint8_t *bytes = (uint8_t *)ptr;

                FormatAddress(AF_INET6, bytes, peer);
                trust_addr = daemon->IsTrustedProxy(AF_INET6, (uint8_t *)ptr);
            }
        } break;

        case AF_UNIX: {
            FormatAddress(AF_UNIX, nullptr, peer);
            trust_addr = daemon->IsTrustedProxy(AF_UNIX, nullptr);
        } break;

        default: { K_UNREACHABLE(); } break;
    }

    socket_start = start;
    SetTimeout(GetMonotonicClock() + daemon->idle_timeout);

    return true;
}

static inline int ParseHexadecimalChar(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    } else if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    } else if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    } else {
        return -1;
    }
}

static Size ParsePath(Span<char> str)
{
    bool slashed = false;

    Size j = 0;
    for (Size i = 0; i < str.len; i++, j++) {
        str[j] = str[i];

        if (str[i] == '%') {
            if (i > str.len - 3) [[unlikely]] {
                LogError("Truncated %%-encoded value in URL path");
                return -1;
            }

            int high = ParseHexadecimalChar(str.ptr[++i]);
            int low = ParseHexadecimalChar(str.ptr[++i]);

            if (high < 0 || low < 0) [[unlikely]] {
                LogError("Malformed %%-encoded value in URL path");
                return -1;
            }

            str[j] = (char)((high << 4) | low);
        }

        if (IsAsciiControl(str[j]) || str[j] == '\\') [[unlikely]] {
            LogError("Unexpected control character in request path");
            return -1;
        }

        if (slashed && str[j] == '/') [[unlikely]] {
            // Technically valid in HTTP path but ugly and leads to easy-to-avoid security flaws
            LogError("Unexpected '//' sequence in request path");
            return -1;
        }
        slashed = (str[j] == '/');
    }
    str.len = j;

    if (!IsValidUtf8(str)) {
        LogError("Invalid UTF-8 in URL path");
        return -1;
    }

    // Trim decoded spaces
    str.len = TrimStrRight(str, ' ').len;

    return str.len;
}

static Size ParseQueryComponent(Span<char> str)
{
    Size j = 0;
    for (Size i = 0; i < str.len; i++, j++) {
        str[j] = str[i];

        if (str[i] == '+') {
            str[j] = ' ';
        } else if (str[i] == '%') {
            if (i > str.len - 3) [[unlikely]] {
                LogError("Truncated %%-encoded value in query string");
                return -1;
            }

            int high = ParseHexadecimalChar(str.ptr[++i]);
            int low = ParseHexadecimalChar(str.ptr[++i]);

            if (high < 0 || low < 0) [[unlikely]] {
                LogError("Malformed %%-encoded value in query string");
                return -1;
            }

            str[j] = (char)((high << 4) | low);
        }

        if (IsAsciiControl(str[j])) [[unlikely]] {
            LogError("Unexpected control character in query string");
            return -1;
        }
    }
    str.len = j;

    if (!IsValidUtf8(str)) {
        LogError("Invalid UTF-8 in query string");
        return -1;
    }

    return str.len;
}

static bool ParseQueryString(Span<char> str, int max_values, FunctionRef<bool(Span<const char>, Span<const char>)> func)
{
    str = SplitStr(str, '#');

    while (str.len) {
        Span<char> frag = SplitStr(str, '&', &str);

        if (frag.len) {
            if (max_values-- <= 0) {
                LogError("Too many query string values");
                return false;
            }

            Span<char> value;
            Span<char> key = SplitStr(frag, '=', &value);

            key.len = ParseQueryComponent(key);
            value.len = ParseQueryComponent(value);
            if (key.len < 0 || value.len < 0)
                return false;

            key.ptr[key.len] = 0;
            value.ptr[value.len] = 0;

            if (!func(key, value))
                break;
        }
    }

    return true;
}

static int64_t ParseContentLength(Span<const char> str)
{
    int64_t len = 0;

    if (!str.len) [[unlikely]]
        goto error;

    for (char c: str) {
        int digit = c - '0';

        // The overflow check below is overly strict and rejects valid values near INT64_MAX
        if ((unsigned int)digit > 9) [[unlikely]]
            goto error;
        if (len > (INT64_MAX - 9) / 10) [[unlikely]]
            goto error;

        len = len * 10 + digit;
    }

    return len;

error:
    LogError("Invalid Content-Length value '%1'", str);
    return -1;
}

static void MapKeys(Span<http_KeyValue> pairs, HashTable<const char *, http_KeyHead> *out_map)
{
    for (http_KeyValue &pair: pairs) {
        http_KeyHead *head = out_map->InsertOrGet({ pair.key, &pair, &pair });

        head->last->next = &pair;
        head->last = &pair;
        pair.next = nullptr;
    }
}

http_RequestStatus http_IO::ParseRequest()
{
    Span<char> intro = {};
    bool keepalive = false;
    bool close = false;
    bool upgrade = false;
    Size headers = 0;
    int64_t body_len = 0;
    bool explicit_len = false;
    LocalArray<const char *, 16> xffs;

    // Find end of request headers (CRLF+CRLF)
    {
        uint8_t *end = (uint8_t *)MemMem(incoming.buf.ptr + incoming.pos, incoming.buf.len - incoming.pos, "\r\n\r\n", 4);

        if (!end) {
            incoming.pos = std::max((Size)0, incoming.buf.len - 3);

            if (incoming.pos >= daemon->max_request_size) [[unlikely]] {
                SendAbort(431, "Excessive request size");
                return http_RequestStatus::Shutdown;
            }

            return http_RequestStatus::Busy;
        }

        intro = MakeSpan((char *)incoming.buf.ptr, end - incoming.buf.ptr);
        incoming.pos = end - incoming.buf.ptr + 4;

        if (incoming.pos >= daemon->max_request_size) [[unlikely]] {
            SendAbort(431, "Excessive request size");
            return http_RequestStatus::Shutdown;
        }
    }

    // Parse request line
    {
        Span<char> line = SplitStr(intro, "\r\n", &intro);

        Span<char> method = SplitStr(line, ' ', &line);
        Span<char> url = SplitStr(line, ' ', &line);
        Span<char> protocol = SplitStr(line, ' ', &line);

        if (line.len) {
            SendAbort(400, "Unexpected data after request line");
            return http_RequestStatus::Shutdown;
        }
        if (!method.len) {
            SendAbort(400, "Empty HTTP method");
            return http_RequestStatus::Shutdown;
        }
        if (!StartsWith(url, "/")) {
            SendAbort(400, "Request URL does not start with '/'");
            return http_RequestStatus::Shutdown;
        }
        if (url.len > daemon->max_url_len) {
            SendAbort(414, "Request URL is too long");
            return http_RequestStatus::Shutdown;
        }
        if (TestStr(protocol, "HTTP/1.0")) {
            request.version = 10;
            keepalive = false;
        } else if (TestStr(protocol, "HTTP/1.1")) {
            request.version = 11;
            keepalive = true;
        } else {
            SendAbort(400, "Invalid HTTP version");
            return http_RequestStatus::Shutdown;
        }

        if (TestStr(method, "HEAD")) {
            request.method = http_RequestMethod::Get;
            request.head = true;
        } else if (OptionToEnum(http_RequestMethodNames, method, &request.method)) {
            request.head = false;
        } else {
            SendAbort(501, "Unsupported HTTP method");
            return http_RequestStatus::Shutdown;
        }
        request.client_addr = peer;

        Span<char> query;
        Span<char> path = SplitStr(url, '?', &query);

        path.len = ParsePath(path);
        if (path.len < 0) {
            SendAbort(400, "Unsafe URL path");
            return http_RequestStatus::Shutdown;
        }
        path.ptr[path.len] = 0;
        request.path = path.ptr;

        // Safety checks
        if (PathContainsDotDot(path)) {
            SendAbort(403, "Unsafe URL containing '..' components");
            return http_RequestStatus::Shutdown;
        }
#if defined(_WIN32)
        if (path.len > 1) {
            Span<const char> remain = path.Take(1, path.len - 1);

            do {
                if (PathIsAbsolute(remain)) {
                    SendAbort(400, "Unsafe URL with dangerous path-like components");
                    return http_RequestStatus::Shutdown;
                }

                SplitStr(remain, '/', &remain);
            } while (remain.len);
        }
#endif

        // Parse query string
        {
            bool success = ParseQueryString(query, daemon->max_query_values, [&](Span<const char> key, Span<const char> value) {
                http_KeyValue pair = { key.ptr, value.ptr, nullptr };
                request.values.Append(pair);

                return true;
            });
            if (!success) {
                SendAbort(400, "Unsafe URL query string");
                return http_RequestStatus::Shutdown;
            }
        }
    }

    // Parse headers
    while (intro.len) {
        Span<char> line = SplitStr(intro, "\r\n", &intro);

        Span<char> key = SplitStr(line, ':', &line);
        Span<char> value = TrimStr(line);

        if (line.ptr == key.end()) [[unlikely]] {
            SendAbort(400, "Missing colon in header line");
            return http_RequestStatus::Shutdown;
        }
        if (!key.len || !IsFieldKeyValid(key)) [[unlikely]] {
            SendAbort(400, "Malformed header key");
            return http_RequestStatus::Shutdown;
        }
        if (!IsFieldValueValid(value)) {
            SendAbort(400, "Malformed header value");
            return http_RequestStatus::Shutdown;
        }
        if (++headers > daemon->max_request_headers) {
            SendAbort(431, "Too many headers");
            return http_RequestStatus::Shutdown;
        }

        // Canonicalize header key
        bool upper = true;
        for (char &c: key.As<char>()) {
            c = upper ? UpperAscii(c) : LowerAscii(c);
            upper = (c == '-');
        }

        // Handle special headers
        if (key == "Host") {
            if (!value.len) [[unlikely]] {
                SendAbort(400, "Refusing empty Host value");
                return http_RequestStatus::Shutdown;
            }
            if (request.host) [[unlikely]] {
                SendAbort(400, "Refusing multiple Host headers");
                return http_RequestStatus::Shutdown;
            }

            value.ptr[value.len] = 0;
            request.host = value.ptr;
        } else if (key == "Cookie") {
            Span<char> remain = value;

            while (remain.len) {
                Span<char> name = TrimStr(SplitStr(remain, '=', &remain));
                Span<char> value = TrimStr(SplitStr(remain, ';', &remain));

                if (!IsFieldKeyValid(name)) [[unlikely]] {
                    SendAbort(400, "Malformed cookie name");
                    return http_RequestStatus::Shutdown;
                }
                if (!IsFieldValueValid(value)) [[unlikely]] {
                    SendAbort(400, "Malformed cookie value");
                    return http_RequestStatus::Shutdown;
                }

                name.ptr[name.len] = 0;
                value.ptr[value.len] = 0;

                if (request.cookies.len >= daemon->max_request_cookies) [[unlikely]] {
                    SendAbort(431, "Too many cookies");
                    return http_RequestStatus::Shutdown;
                }

                request.cookies.Append({ name.ptr, value.ptr, nullptr });
            }
        } else if (key == "Connection") {
            while (value.len) {
                Span<const char> part = TrimStr(SplitStr(value, ',', &value));

                keepalive |= TestStrI(part, "keep-alive");
                close |= TestStrI(part, "close");
                upgrade |= TestStrI(part, "upgrade");
            }
        } else if (key == "Content-Length") {
            int64_t len = ParseContentLength(value);

            if (len < 0) [[unlikely]] {
                SendAbort(400, "Invalid Content-Length value");
                return http_RequestStatus::Shutdown;
            }

            if (len && request.method == http_RequestMethod::Get) [[unlikely]] {
                SendAbort(400, "Refusing to process GET request with body");
                return http_RequestStatus::Shutdown;
            }
            if (explicit_len && len != body_len) [[unlikely]] {
                SendAbort(400, "Refusing mismatched Content-Length values");
                return http_RequestStatus::Shutdown;
            }

            body_len = len;
            explicit_len = true;
        } else if (key == "X-Forwarded-For") {
            if (trust_addr) {
                while (value.len) {
                    Span<char> part = TrimStr(SplitStr(value, ',', &value));

                    if (part.len) {
                        if (!xffs.Available()) [[unlikely]] {
                            SendAbort(400, "Request has too many X-Forwarded-For values");
                            return http_RequestStatus::Shutdown;
                        }

                        part.ptr[part.len] = 0;
                        xffs.Append(part.ptr);
                    }
                }
            }
        } else if (key == "X-Forwarded-Proto") {
            if (trust_addr) {
                while (value.len) {
                    Span<const char> part = TrimStr(SplitStr(value, ',', &value));
                    request.secure |= TestStrI(part, "https");
                }
            }
        } else if (StartsWith(key, "X-Forwarded-") || key == "X-Real-Ip" || key == "Forwarded") {
            // Untrusted headers, drop them
        } else if (key == "Transfer-Encoding") [[unlikely]] {
            SendAbort(501, "Requests with Transfer-Encoding are not supported");
            return http_RequestStatus::Shutdown;
        } else if (key == "Content-Encoding") [[unlikely]] {
            SendAbort(415, "Requests with Content-Encoding are not supported");
            return http_RequestStatus::Shutdown;
        } else {
            key.ptr[key.len] = 0;
            value.ptr[value.len] = 0;

            request.headers.Append({ key.ptr, value.ptr, nullptr });
        }
    }

    if (request.version >= 11 && !request.host) [[unlikely]] {
        SendAbort(400, "Missing Host header in HTTP/1.1 request");
        return http_RequestStatus::Shutdown;
    }

    if (xffs.len) {
        int family = 0;
        uint8_t bytes[16];

        for (Size i = xffs.len - 1; i >= 0; i--) {
            family = DecodeAddress(xffs[i], bytes);

            if (family < 0) [[unlikely]] {
                SendAbort(400, "Malformed address in X-Forwarded-For header");
                return http_RequestStatus::Shutdown;
            }

            if (!daemon->IsTrustedProxy(family, bytes)) {
                FormatAddress(family, bytes, addr);
                request.client_addr = addr;

                break;
            }
        }

        if (request.client_addr != addr) {
            // If all addresses are trusted, pick the leftmost one
            FormatAddress(family, bytes, addr);
            request.client_addr = addr;
        }
    }

    // Map keys for faster access
    MapKeys(request.values, &request.values_map);
    MapKeys(request.headers, &request.headers_map);
    MapKeys(request.cookies, &request.cookies_map);

    // Set at the end so any error before would lead to "Connection: close"
    request.upgrade = upgrade;
    request.body_len = body_len;
    this->keepalive = keepalive && !close;

    SetTimeout(GetMonotonicClock() + daemon->handle_timeout);

    return http_RequestStatus::Ready;
}

void http_IO::SendAbort(int status, const char *msg)
{
    // This should only ever be called by ParseRequest!
    // It may be called by a dispatcher thread, so it must not block. The easy way to do this
    // is to keep the socket in non-blocking mode.
    // If the buffer is full (unlikely because that's pretty much the first thing we write to it),
    // it just does not get sent. Since this is only called for request parse errors, it's okay!.
    // Side note: the peer address gets used in the log instead of client_addr which is
    // not trusted at this stage.

    K_ASSERT(!keepalive);

#if defined(K_DEBUG)
    // We want to keep the debug-only source code context
    {
        PushLogFilter([&](LogLevel level, const char *ctx, const char *msg, FunctionRef<LogFunc> func) {
            char ctx_buf[512];
            Fmt(ctx_buf, "%1%2: ", ctx ? ctx : "", peer);

            func(level, ctx_buf, msg);
        });
        K_DEFER { PopLogFilter(); };

        LogError("%1", msg);
    }
#else
    {
        char ctx_buf[512];
        Fmt(ctx_buf, "Error: %1: ", peer);

        Log(LogLevel::Error, ctx_buf, "%1", msg);
    }
#endif

    incoming.buf.len = 0;
    incoming.pos = 0;

    daemon->StartWrite(socket, false);
    K_DEFER { daemon->EndWrite(socket); };

    LocalArray<char, 2048> buf;
    {
        const char *protocol = (request.version == 11) ? "HTTP/1.1" : "HTTP/1.0";
        const char *details = http_ErrorMessages.FindValue(status, "Unknown");
        Span<const char> body = msg;

        buf.len = Fmt(buf.data, "%1 %2 %3\r\nConnection: close\r\nContent-Length: %4\r\n\r\n%5", protocol, status, details, body.len, body).len;
    }

    daemon->WriteSocket(socket, buf.As<const uint8_t>(), true);
}

bool http_IO::StartResponse()
{
    K_ASSERT(socket);
    K_ASSERT(!response.started);

    if (response.started) [[unlikely]] {
        LogWarning("Send multiple HTTP responses (bug)");

        keepalive = false;
        return false;
    }

    daemon->StartWrite(socket, true);

    // Unfortunately, we need to discard the whole body before we can respond, even if it
    // was not used / we don't care about it. But do it within limits, and ignore otherwise.
    {
        int64_t remaining = request.body_len - incoming.read;

        if (remaining) {
            int64_t max = Kibibytes(64);
            bool full = remaining < max;
            int64_t discard = incoming.read + (full ? remaining : max);

            while (incoming.read < discard) {
                uint8_t buf[65535];

                if (ReadDirect(buf) < 0) {
                    keepalive = false;
                    return false;
                }
            }

            // Avoid desync
            keepalive &= full;
        }
    }

    response.started = true;
    SetTimeout(GetMonotonicClock() + daemon->idle_timeout);

    return true;
}

Span<const char> http_IO::PrepareResponse(int status, CompressionType encoding, int64_t len, bool chunked)
{
    K_ASSERT(len < 0 || !chunked);

    HeapArray<char> buf(&allocator);
    buf.Grow(Kibibytes(2));

    const char *protocol = (request.version == 11) ? "HTTP/1.1" : "HTTP/1.0";
    const char *details = http_ErrorMessages.FindValue(status, "Unknown");
    const char *connection = keepalive ? "keep-alive" : "close";

    Fmt(&buf, "%1 %2 %3\r\n", protocol, status, details);

    for (const http_KeyValue &header: response.headers) {
        K_ASSERT(!TestStrI(header.key, "Content-Length"));
        K_ASSERT(!TestStrI(header.key, "Transfer-Encoding"));
        K_ASSERT(!TestStrI(header.key, "Content-Encoding") || encoding == CompressionType::None);

        // Header values are a mess, so the caller is responsible for proper encoding
        // But we still want to avoid the possibility of response splitting.
        Fmt(&buf, "%1: %2\r\n", header.key, FmtNoControl(header.value, " "));

        if (TestStr(header.key, "Connection")) {
            connection = nullptr;
        }
    }

    switch (encoding) {
        case CompressionType::None: {} break;
        case CompressionType::Zlib: { Fmt(&buf, "Content-Encoding: deflate\r\n"); } break;
        case CompressionType::Gzip: { Fmt(&buf, "Content-Encoding: gzip\r\n"); } break;
        case CompressionType::Brotli: { Fmt(&buf, "Content-Encoding: br\r\n"); } break;
        case CompressionType::Zstd: { Fmt(&buf, "Content-Encoding: zstd\r\n"); } break;
    }
    if (connection) {
        Fmt(&buf, "Connection: %1\r\n", connection);
    }

    if (len >= 0) {
        Fmt(&buf, "Content-Length: %1\r\n\r\n", len);
    } else if (chunked) {
        Fmt(&buf, "Transfer-Encoding: chunked\r\n\r\n");
    } else {
        buf.Append("\r\n");
    }

    return buf.TrimAndLeak();
}

Size http_IO::ReadDirect(Span<uint8_t> buf)
{
    buf.len = std::min((int64_t)buf.len, request.body_len - incoming.read);

    Size start_len = buf.len;

    if (incoming.pos < incoming.buf.len) {
        Size available = incoming.buf.len - incoming.pos;
        Size copy_len = std::min(buf.len, available);

        MemCpy(buf.ptr, incoming.buf.ptr + incoming.pos, copy_len);
        incoming.pos += copy_len;

        buf.ptr += copy_len;
        buf.len -= copy_len;
    }

    while (buf.len) {
        Size bytes = daemon->ReadSocket(socket, buf);

        if (bytes < 0)
            return -1;
        if (!bytes) {
            LogError("Connection closed unexpectedly");
            return -1;
        }

        buf.ptr += bytes;
        buf.len -= bytes;
    }

    incoming.read += start_len - buf.len;
    return start_len - buf.len;
}

bool http_IO::WriteDirect(Span<const uint8_t> data)
{
    if (!data.len) {
        daemon->EndWrite(socket);
        return true;
    }

    if (!daemon->WriteSocket(socket, data)) {
        keepalive = false;
        return false;
    }

    return true;
}

bool http_IO::WriteChunked(Span<const uint8_t> data)
{
    if (!data.len) {
        uint8_t end[5] = { '0', '\r', '\n', '\r', '\n' };

        if (!daemon->WriteSocket(socket, end)) {
            keepalive = false;
            return false;
        }
        daemon->EndWrite(socket);

        return true;
    }

    if (data.len > (Size)16 * 0xFFFF) [[unlikely]] {
        do {
            Size take = std::min((Size)16 * 0xFFFF, data.len);
            Span<const uint8_t> frag = data.Take(0, take);

            if (!WriteChunked(frag))
                return false;

            data.ptr += take;
            data.len -= take;
        } while (data.len);

        return true;
    }

    uint8_t full[8] = { '\r', '\n', 'F', 'F', 'F', 'F', '\r', '\n' };
    uint8_t last[8] = { '\r', '\n', 0, 0, 0, 0, '\r', '\n' };

    LocalArray<Span<const uint8_t>, 2 * 16 + 1> parts;

    while (data.len >= 0xFFFF) {
        parts.Append(MakeSpan(full, K_SIZE(full)));
        parts.Append(MakeSpan(data.ptr, 0xFFFF));

        data.ptr += 0xFFFF;
        data.len -= 0xFFFF;
    }

    if (data.len) {
        static const char literals[] = "0123456789ABCDEF";

        last[2] = literals[((size_t)data.len >> 12) & 0xF];
        last[3] = literals[((size_t)data.len >> 8) & 0xF];
        last[4] = literals[((size_t)data.len >> 4) & 0xF];
        last[5] = literals[((size_t)data.len >> 0) & 0xF];

        parts.Append(MakeSpan(last, K_SIZE(last)));
        parts.Append(MakeSpan(data.ptr, data.len));
    }

    parts[0].ptr += 2;
    parts[0].len -= 2;
    parts.Append(MakeSpan(full, 2));

    return daemon->WriteSocket(socket, parts);
}

int http_IO::StartLinger()
{
    int expected = 0;
    int desired = (int)Mebibytes(1);

    if (!linger.compare_exchange_strong(expected, desired, std::memory_order_relaxed))
        return expected;

    SetTimeout(GetMonotonicClock() + daemon->linger_timeout);
    return 0;
}

bool http_IO::GiveSocket(ws_Socket *ws)
{
    if (!daemon->GiveSocket(socket, ws))
        return false;

    int expected = 0;
    int desired = -1;

    if (!linger.compare_exchange_strong(expected, desired, std::memory_order_relaxed)) {
        ws->Release(false);
        return false;
    }

    keepalive = false;

    return true;
}

bool http_IO::Rearm(int64_t now)
{
    bool reuse = keepalive && (now >= 0);

    if (reuse) {
        // Make sure the client gets some extra time when in Keep-Alive time to avoid
        // abrupt disconnection once we have sent "Connection: keep-alive" to the client.
        int64_t keepalive_timeout = std::max(socket_start + daemon->keepalive_time, now + 5000);

        SetTimeout(keepalive_timeout);

        MemMove(incoming.buf.ptr, incoming.buf.ptr + incoming.pos, incoming.buf.len - incoming.pos);
        incoming.buf.len -= incoming.pos;
    } else {
        SetTimeout(now + 5000);

        if (incoming.buf.capacity < Kibibytes(8)) {
            incoming.buf.len = 0;
        } else {
            incoming.buf.Clear();
        }
    }

    keepalive = false;

    incoming.pos = 0;
    incoming.read = 0;
    incoming.reading = false;

    request.version = 10;
    request.host = nullptr;
    request.secure = false;
    request.values.RemoveFrom(0);
    request.headers.RemoveFrom(0);
    request.cookies.RemoveFrom(0);
    request.values_map.RemoveAll();
    request.headers_map.RemoveAll();
    request.cookies_map.RemoveAll();
    request.body_len = 0;
    request.upgrade = false;

    response.headers.RemoveFrom(0);
    response.started = false;
    last_err = nullptr;

    if (reuse) {
        allocator.Reset();
    } else {
        allocator.ReleaseAll();
    }

    return reuse;
}

bool http_IO::IsBusy() const
{
    if (!incoming.buf.len)
        return false;
    if (incoming.reading && incoming.read == request.body_len)
        return false;
    if (linger.load(std::memory_order_relaxed))
        return false;

    return true;
}

Size http_ParsePath(Span<char> str) { return ParsePath(str); }
bool http_ParseQueryString(Span<char> str, int max_values, FunctionRef<bool(Span<const char>, Span<const char>)> func)
    { return ParseQueryString(str, max_values, func); }

}
