#include "curl.h"

#include <QHash>
#include <QUrl>

#include <algorithm>

namespace {

struct UrlParts {
    QString head;
    QString query;
    QString fragment;
};

// Split on the first ? and the first #, without asking QUrl to parse it.
// A template such as {{host}}/v1 is not a URL yet, and QUrl would mangle it.
UrlParts splitUrl(const QString &url) {
    const int hash = url.indexOf(QLatin1Char('#'));
    const QString fragment = hash < 0 ? QString() : url.mid(hash);
    const QString main = hash < 0 ? url : url.left(hash);
    const int query = main.indexOf(QLatin1Char('?'));
    if (query < 0)
        return {main, {}, fragment};
    return {main.left(query), main.mid(query + 1), fragment};
}

// Percent-encode, but leave {{name}} alone so a variable survives a round
// trip through the query string.
QString encodeKeepingVars(const QString &text) {
    QString out;
    int i = 0;
    while (i < text.size()) {
        const int start = text.indexOf(QStringLiteral("{{"), i);
        if (start < 0) {
            out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(i)));
            break;
        }
        out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(i, start - i)));
        const int end = text.indexOf(QStringLiteral("}}"), start + 2);
        if (end < 0) {
            out += QString::fromUtf8(QUrl::toPercentEncoding(text.mid(start)));
            break;
        }
        out += text.mid(start, end + 2 - start);
        i = end + 2;
    }
    return out;
}

QString decodeComponent(const QString &text) {
    return QUrl::fromPercentEncoding(text.toUtf8());
}

QVector<Pair> parseQuery(const QString &query) {
    QVector<Pair> pairs;
    if (query.isEmpty())
        return pairs;
    for (const QString &part : query.split(QLatin1Char('&'))) {
        if (part.isEmpty())
            continue;
        const int eq = part.indexOf(QLatin1Char('='));
        const QString key = eq < 0 ? part : part.left(eq);
        const QString value = eq < 0 ? QString() : part.mid(eq + 1);
        pairs.append({decodeComponent(key), decodeComponent(value), true});
    }
    return pairs;
}

QString buildQuery(const QVector<Pair> &pairs) {
    QStringList parts;
    for (const Pair &pair : pairs) {
        if (!pair.included || pair.key.isEmpty())
            continue;
        parts << encodeKeepingVars(pair.key) + QLatin1Char('=') + encodeKeepingVars(pair.value);
    }
    return parts.join(QLatin1Char('&'));
}

// The param list is the query editor's copy of the query. When it has rows,
// it replaces the URL's query so a disabled row disappears. When it has none,
// the URL is kept as stored, query and all.
QString urlWithQuery(const Request &request) {
    bool any = false;
    for (const Pair &pair : request.params) {
        if (pair.included && !pair.key.isEmpty()) {
            any = true;
            break;
        }
    }
    if (!any)
        return request.url;
    const UrlParts parts = splitUrl(request.url);
    const QString query = buildQuery(request.params);
    QString url = parts.head;
    if (!query.isEmpty())
        url += QLatin1Char('?') + query;
    url += parts.fragment;
    return url;
}

struct Tokens {
    QStringList args;
    QString error;
};

QChar ansiEscape(QChar escaped) {
    switch (escaped.unicode()) {
    case 'n':
        return QLatin1Char('\n');
    case 'r':
        return QLatin1Char('\r');
    case 't':
        return QLatin1Char('\t');
    case '\\':
        return QLatin1Char('\\');
    case '\'':
        return QLatin1Char('\'');
    case '"':
        return QLatin1Char('"');
    case 'a':
        return QLatin1Char('\a');
    case 'b':
        return QLatin1Char('\b');
    case 'f':
        return QLatin1Char('\f');
    case 'v':
        return QLatin1Char('\v');
    default:
        return escaped;
    }
}

// Split a command the way a shell would, without running one. Nothing is
// expanded: a pasted token must stay the token, and a $(...) must not execute.
Tokens tokenize(const QString &command) {
    Tokens tokens;
    QString current;
    bool inArg = false;
    bool single = false;
    bool dbl = false;
    for (qsizetype i = 0; i < command.size(); ++i) {
        const QChar c = command.at(i);
        if (single) {
            if (c == QLatin1Char('\''))
                single = false;
            else
                current += c;
            inArg = true;
            continue;
        }
        if (dbl) {
            if (c == QLatin1Char('\\') && i + 1 < command.size()) {
                const QChar next = command.at(i + 1);
                if (next == QLatin1Char('\n') || next == QLatin1Char('\r')) {
                    ++i;
                    if (next == QLatin1Char('\r') && i + 1 < command.size() && command.at(i + 1) == QLatin1Char('\n'))
                        ++i;
                    continue;
                }
                // In double quotes only these escapes are special. The rest
                // keep the backslash, which is what a shell would do.
                if (next == QLatin1Char('"') || next == QLatin1Char('\\') || next == QLatin1Char('$')
                    || next == QLatin1Char('`')) {
                    current += next;
                    ++i;
                    continue;
                }
            }
            if (c == QLatin1Char('"')) {
                dbl = false;
                inArg = true;
                continue;
            }
            current += c;
            inArg = true;
            continue;
        }
        if (c == QLatin1Char('\\') && i + 1 < command.size()) {
            const QChar next = command.at(i + 1);
            // A trailing backslash joins the next line. It is not part of the
            // argument, which is how a pasted multi-line curl stays one command.
            if (next == QLatin1Char('\n') || next == QLatin1Char('\r')) {
                ++i;
                if (next == QLatin1Char('\r') && i + 1 < command.size() && command.at(i + 1) == QLatin1Char('\n'))
                    ++i;
                continue;
            }
            current += next;
            ++i;
            inArg = true;
            continue;
        }
        if (c == QLatin1Char('\'')) {
            single = true;
            inArg = true;
            continue;
        }
        if (c == QLatin1Char('"')) {
            dbl = true;
            inArg = true;
            continue;
        }
        // $'...' is how a one-line export carries a newline without a shell.
        if (c == QLatin1Char('$') && i + 1 < command.size() && command.at(i + 1) == QLatin1Char('\'')) {
            i += 2;
            inArg = true;
            bool closed = false;
            for (; i < command.size(); ++i) {
                const QChar n = command.at(i);
                if (n == QLatin1Char('\'')) {
                    closed = true;
                    break;
                }
                if (n == QLatin1Char('\\') && i + 1 < command.size()) {
                    const QChar escaped = command.at(++i);
                    // \xHH is what a one-line export uses for a control character
                    // other than newline, so the import has to read both digits.
                    if (escaped == QLatin1Char('x') && i + 2 < command.size()) {
                        bool ok = false;
                        const uint value = command.mid(i + 1, 2).toUInt(&ok, 16);
                        if (ok) {
                            current += QChar(ushort(value));
                            i += 2;
                            continue;
                        }
                    }
                    // \uHHHH and \UHHHHHHHH are how bash writes a character outside ASCII.
                    if ((escaped == QLatin1Char('u') || escaped == QLatin1Char('U')) && i + 1 < command.size()) {
                        const int most = escaped == QLatin1Char('u') ? 4 : 8;
                        int digits = 0;
                        while (digits < most && i + 1 + digits < command.size()
                               && QStringLiteral("0123456789abcdefABCDEF").contains(command.at(i + 1 + digits)))
                            ++digits;
                        if (digits > 0) {
                            const char32_t code = command.mid(i + 1, digits).toUInt(nullptr, 16);
                            current += QString::fromUcs4(&code, 1);
                            i += digits;
                            continue;
                        }
                    }
                    // \NNN is the same in octal, up to three digits.
                    if (escaped >= QLatin1Char('0') && escaped <= QLatin1Char('7')) {
                        int digits = 1;
                        while (digits < 3 && i + digits < command.size() && command.at(i + digits) >= QLatin1Char('0')
                               && command.at(i + digits) <= QLatin1Char('7'))
                            ++digits;
                        current += QChar(ushort(command.mid(i, digits).toUInt(nullptr, 8)));
                        i += digits - 1;
                        continue;
                    }
                    current += ansiEscape(escaped);
                    continue;
                }
                current += n;
            }
            if (!closed) {
                tokens.error = QStringLiteral("Unclosed quote");
                return {};
            }
            continue;
        }
        if (c.isSpace()) {
            if (inArg) {
                tokens.args << current;
                current.clear();
                inArg = false;
            }
            continue;
        }
        current += c;
        inArg = true;
    }
    if (single || dbl) {
        tokens.error = QStringLiteral("Unclosed quote");
        return {};
    }
    if (inArg)
        tokens.args << current;
    return tokens;
}

bool programIsCurl(const QString &program) {
    const int slash = std::max(program.lastIndexOf(QLatin1Char('/')), program.lastIndexOf(QLatin1Char('\\')));
    const QString base = program.mid(slash + 1);
    // curl.exe is the same program on Windows, so a pasted command from there
    // still imports.
    return base.compare(QLatin1String("curl"), Qt::CaseInsensitive) == 0
        || base.compare(QLatin1String("curl.exe"), Qt::CaseInsensitive) == 0;
}

enum class LongOpt {
    Unknown,
    Flag,
    IgnoredValue,
    Request,
    Header,
    Data,
    DataUrlencode,
    User,
    Agent,
    Url,
    Get,
    Head,
    Bearer,
    Referer,
    Cookie
};

LongOpt classifyLong(const QString &name) {
    static const QHash<QString, LongOpt> known{
        {QStringLiteral("request"), LongOpt::Request},
        {QStringLiteral("header"), LongOpt::Header},
        {QStringLiteral("data"), LongOpt::Data},
        {QStringLiteral("data-raw"), LongOpt::Data},
        {QStringLiteral("data-binary"), LongOpt::Data},
        {QStringLiteral("data-ascii"), LongOpt::Data},
        {QStringLiteral("data-urlencode"), LongOpt::DataUrlencode},
        {QStringLiteral("user"), LongOpt::User},
        {QStringLiteral("user-agent"), LongOpt::Agent},
        {QStringLiteral("url"), LongOpt::Url},
        {QStringLiteral("get"), LongOpt::Get},
        {QStringLiteral("head"), LongOpt::Head},
        {QStringLiteral("oauth2-bearer"), LongOpt::Bearer},
        {QStringLiteral("referer"), LongOpt::Referer},
        {QStringLiteral("referrer"), LongOpt::Referer},
        {QStringLiteral("cookie"), LongOpt::Cookie},
        {QStringLiteral("compressed"), LongOpt::Flag},
        {QStringLiteral("silent"), LongOpt::Flag},
        {QStringLiteral("show-error"), LongOpt::Flag},
        {QStringLiteral("insecure"), LongOpt::Flag},
        {QStringLiteral("location"), LongOpt::Flag},
        {QStringLiteral("location-trusted"), LongOpt::Flag},
        {QStringLiteral("include"), LongOpt::Flag},
        {QStringLiteral("verbose"), LongOpt::Flag},
        {QStringLiteral("fail"), LongOpt::Flag},
        {QStringLiteral("fail-early"), LongOpt::Flag},
        {QStringLiteral("fail-with-body"), LongOpt::Flag},
        {QStringLiteral("progress-bar"), LongOpt::Flag},
        {QStringLiteral("netrc"), LongOpt::Flag},
        {QStringLiteral("globoff"), LongOpt::Flag},
        {QStringLiteral("http1.0"), LongOpt::Flag},
        {QStringLiteral("http1.1"), LongOpt::Flag},
        {QStringLiteral("http2"), LongOpt::Flag},
        {QStringLiteral("http2-prior-knowledge"), LongOpt::Flag},
        {QStringLiteral("path-as-is"), LongOpt::Flag},
        {QStringLiteral("raw"), LongOpt::Flag},
        {QStringLiteral("no-buffer"), LongOpt::Flag},
        {QStringLiteral("ipv4"), LongOpt::Flag},
        {QStringLiteral("ipv6"), LongOpt::Flag},
        {QStringLiteral("remote-header-name"), LongOpt::Flag},
        {QStringLiteral("remote-name"), LongOpt::Flag},
        {QStringLiteral("create-dirs"), LongOpt::Flag},
        {QStringLiteral("anyauth"), LongOpt::Flag},
        {QStringLiteral("basic"), LongOpt::Flag},
        {QStringLiteral("digest"), LongOpt::Flag},
        {QStringLiteral("ntlm"), LongOpt::Flag},
        {QStringLiteral("negotiate"), LongOpt::Flag},
        {QStringLiteral("no-keepalive"), LongOpt::Flag},
        {QStringLiteral("tcp-nodelay"), LongOpt::Flag},
        {QStringLiteral("tr-encoding"), LongOpt::Flag},
        {QStringLiteral("proxytunnel"), LongOpt::Flag},
        {QStringLiteral("post301"), LongOpt::Flag},
        {QStringLiteral("post302"), LongOpt::Flag},
        {QStringLiteral("post303"), LongOpt::Flag},
        {QStringLiteral("output"), LongOpt::IgnoredValue},
        {QStringLiteral("max-time"), LongOpt::IgnoredValue},
        {QStringLiteral("connect-timeout"), LongOpt::IgnoredValue},
        {QStringLiteral("write-out"), LongOpt::IgnoredValue},
        {QStringLiteral("cookie-jar"), LongOpt::IgnoredValue},
        {QStringLiteral("proxy"), LongOpt::IgnoredValue},
        {QStringLiteral("proxy-user"), LongOpt::IgnoredValue},
        {QStringLiteral("upload-file"), LongOpt::IgnoredValue},
        {QStringLiteral("form"), LongOpt::IgnoredValue},
        {QStringLiteral("form-string"), LongOpt::IgnoredValue},
        {QStringLiteral("config"), LongOpt::IgnoredValue},
        {QStringLiteral("range"), LongOpt::IgnoredValue},
        {QStringLiteral("time-cond"), LongOpt::IgnoredValue},
        {QStringLiteral("continue-at"), LongOpt::IgnoredValue},
        {QStringLiteral("dump-header"), LongOpt::IgnoredValue},
        {QStringLiteral("speed-time"), LongOpt::IgnoredValue},
        {QStringLiteral("speed-limit"), LongOpt::IgnoredValue},
        {QStringLiteral("cert"), LongOpt::IgnoredValue},
        {QStringLiteral("key"), LongOpt::IgnoredValue},
        {QStringLiteral("cacert"), LongOpt::IgnoredValue},
        {QStringLiteral("capath"), LongOpt::IgnoredValue},
        {QStringLiteral("retry"), LongOpt::IgnoredValue},
        {QStringLiteral("retry-delay"), LongOpt::IgnoredValue},
        {QStringLiteral("retry-max-time"), LongOpt::IgnoredValue},
        {QStringLiteral("max-redirs"), LongOpt::IgnoredValue},
        {QStringLiteral("interface"), LongOpt::IgnoredValue},
        {QStringLiteral("resolve"), LongOpt::IgnoredValue},
        {QStringLiteral("connect-to"), LongOpt::IgnoredValue},
        {QStringLiteral("unix-socket"), LongOpt::IgnoredValue},
        {QStringLiteral("abstract-unix-socket"), LongOpt::IgnoredValue},
        {QStringLiteral("proxy-header"), LongOpt::IgnoredValue},
        {QStringLiteral("ftp-port"), LongOpt::IgnoredValue},
        {QStringLiteral("limit-rate"), LongOpt::IgnoredValue},
        {QStringLiteral("max-filesize"), LongOpt::IgnoredValue},
        {QStringLiteral("local-port"), LongOpt::IgnoredValue},
        {QStringLiteral("stderr"), LongOpt::IgnoredValue},
        {QStringLiteral("trace"), LongOpt::IgnoredValue},
        {QStringLiteral("trace-ascii"), LongOpt::IgnoredValue},
        {QStringLiteral("keepalive-time"), LongOpt::IgnoredValue},
        {QStringLiteral("expect100-timeout"), LongOpt::IgnoredValue},
    };
    return known.value(name, LongOpt::Unknown);
}

enum class ShortOpt { Unknown, Flag, IgnoredValue, Request, Header, Data, User, Agent, Get, Head, Referer, Cookie };

ShortOpt classifyShort(QChar letter) {
    switch (letter.unicode()) {
    case 'G':
        return ShortOpt::Get;
    case 'I':
        return ShortOpt::Head;
    case 'X':
        return ShortOpt::Request;
    case 'H':
        return ShortOpt::Header;
    case 'd':
        return ShortOpt::Data;
    case 'u':
        return ShortOpt::User;
    case 'A':
        return ShortOpt::Agent;
    case 'e':
        return ShortOpt::Referer;
    case 'b':
        return ShortOpt::Cookie;
    case 's':
    case 'S':
    case 'k':
    case 'L':
    case 'i':
    case 'v':
    case 'f':
    case '#':
    case 'n':
    case 'q':
    case 'g':
    case 'N':
    case '0':
    case '4':
    case '6':
    case 'J':
    case 'O':
    case 'p':
        return ShortOpt::Flag;
    case 'o':
    case 'm':
    case 'w':
    case 'c':
    case 'x':
    case 'U':
    case 'T':
    case 'F':
    case 'K':
    case 'r':
    case 'z':
    case 'C':
    case 'D':
    case 'y':
    case 'Y':
    case 'E':
    case 'P':
    case 't':
        return ShortOpt::IgnoredValue;
    default:
        return ShortOpt::Unknown;
    }
}

struct Parsed {
    QString method;
    bool methodSet = false;
    bool get = false;
    bool sawData = false;
    QString data;
    QString url;
    QVector<Pair> headers;
    QString auth = QStringLiteral("none");
    QString token;
    QString username;
    QString password;
    QString contentType;
    bool sawContentType = false;
};

void addData(Parsed *parsed, const QString &value) {
    parsed->sawData = true;
    if (!parsed->data.isEmpty())
        parsed->data += QLatin1Char('&');
    parsed->data += value;
}

bool applyAuthorization(Parsed *parsed, const QString &value) {
    const QString trimmed = value.trimmed();
    if (trimmed.startsWith(QLatin1String("Bearer "), Qt::CaseInsensitive)) {
        parsed->auth = QStringLiteral("bearer");
        parsed->token = trimmed.mid(7).trimmed();
        return true;
    }
    if (trimmed.startsWith(QLatin1String("Basic "), Qt::CaseInsensitive)) {
        const QByteArray decoded = QByteArray::fromBase64(trimmed.mid(6).trimmed().toUtf8());
        const int colon = decoded.indexOf(':');
        parsed->auth = QStringLiteral("basic");
        parsed->username = QString::fromUtf8(colon < 0 ? decoded : decoded.left(colon));
        parsed->password = colon < 0 ? QString() : QString::fromUtf8(decoded.mid(colon + 1));
        return true;
    }
    return false;
}

void addHeader(Parsed *parsed, const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    // "Name;" is curl's way to delete a header it would have added. Drop the
    // row so the imported request does not send what the command suppressed.
    if (trimmed.endsWith(QLatin1Char(';')) && !trimmed.contains(QLatin1Char(':'))) {
        const QString name = trimmed.chopped(1).trimmed();
        parsed->headers.removeIf(
            [&](const Pair &pair) { return pair.key.compare(name, Qt::CaseInsensitive) == 0; });
        return;
    }
    const int colon = trimmed.indexOf(QLatin1Char(':'));
    const QString key = (colon < 0 ? trimmed : trimmed.left(colon)).trimmed();
    const QString value = colon < 0 ? QString() : trimmed.mid(colon + 1).trimmed();
    if (key.isEmpty())
        return;
    if (key.compare(QLatin1String("Authorization"), Qt::CaseInsensitive) == 0 && applyAuthorization(parsed, value))
        return;
    if (key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
        parsed->contentType = value;
        parsed->sawContentType = true;
    }
    if (key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0) {
        parsed->headers.removeIf([](const Pair &pair) {
            return pair.key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0;
        });
    }
    parsed->headers.append({key, value, true});
}

void setUser(Parsed *parsed, const QString &value) {
    // -u is HTTP basic auth. The password is everything after the first colon,
    // because a password may itself contain one.
    const int colon = value.indexOf(QLatin1Char(':'));
    parsed->auth = QStringLiteral("basic");
    parsed->username = colon < 0 ? value : value.left(colon);
    parsed->password = colon < 0 ? QString() : value.mid(colon + 1);
}

void setUserAgent(Parsed *parsed, const QString &value) {
    parsed->headers.removeIf(
        [](const Pair &pair) { return pair.key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0; });
    parsed->headers.append({QStringLiteral("User-Agent"), value, true});
}

void setMethod(Parsed *parsed, const QString &value) {
    parsed->method = value.trimmed().toUpper();
    parsed->methodSet = !parsed->method.isEmpty();
}

QString appendQuery(const QString &url, const QString &data) {
    if (data.isEmpty())
        return url;
    const int hash = url.indexOf(QLatin1Char('#'));
    const QString fragment = hash < 0 ? QString() : url.mid(hash);
    QString main = hash < 0 ? url : url.left(hash);
    main += main.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?');
    main += data;
    return main + fragment;
}

Request finishRequest(const Parsed &parsed) {
    Request request;
    request.method = parsed.methodSet ? parsed.method : QStringLiteral("GET");
    if (request.method.isEmpty())
        request.method = QStringLiteral("GET");
    QString url = parsed.url;
    if (parsed.sawData && parsed.get) {
        // -G is how curl turns -d into a query string and keeps GET, unless
        // -X already chose a method.
        url = appendQuery(url, parsed.data);
        if (!parsed.methodSet)
            request.method = QStringLiteral("GET");
    } else if (parsed.sawData) {
        request.body = parsed.data;
        if (!parsed.methodSet)
            request.method = QStringLiteral("POST");
    }
    request.url = url;
    // The app keeps the query editor in step with the URL, so an imported
    // command fills both.
    request.params = parseQuery(splitUrl(url).query);
    request.headers = parsed.headers;
    request.auth = parsed.auth;
    request.token = parsed.token;
    request.username = parsed.username;
    request.password = parsed.password;
    if (parsed.sawContentType)
        request.contentType = parsed.contentType;
    else if (parsed.sawData && !parsed.get && !request.body.isEmpty())
        // curl sends this type for -d unless the command already set one.
        request.contentType = QStringLiteral("application/x-www-form-urlencoded");
    return request;
}

CurlImport failed(const QString &error) {
    CurlImport result;
    result.error = error;
    // The type defaults method to GET. Clear it so an error is not mistaken
    // for a parsed GET with no URL.
    result.request.method.clear();
    return result;
}

bool takeValue(const QStringList &args, qsizetype *index, bool hasAttached, const QString &attached, const QString &option,
               QString *value, QString *error) {
    if (hasAttached) {
        *value = attached;
        return true;
    }
    if (*index + 1 >= args.size()) {
        *error = QStringLiteral("Missing value for %1").arg(option);
        return false;
    }
    *value = args.at(++*index);
    return true;
}

QString urlencodeData(const QString &text) {
    const int eq = text.indexOf(QLatin1Char('='));
    if (eq < 0)
        return QString::fromUtf8(QUrl::toPercentEncoding(text));
    return QString::fromUtf8(QUrl::toPercentEncoding(text.left(eq))) + QLatin1Char('=')
        + QString::fromUtf8(QUrl::toPercentEncoding(text.mid(eq + 1)));
}

void applyNamed(Parsed *parsed, LongOpt kind, const QString &value) {
    switch (kind) {
    case LongOpt::Request:
        setMethod(parsed, value);
        break;
    case LongOpt::Header:
        addHeader(parsed, value);
        break;
    case LongOpt::Data:
        // @filename is not read. A pasted command must not open a file it names.
        addData(parsed, value);
        break;
    case LongOpt::DataUrlencode:
        addData(parsed, urlencodeData(value));
        break;
    case LongOpt::User:
        setUser(parsed, value);
        break;
    case LongOpt::Agent:
        setUserAgent(parsed, value);
        break;
    case LongOpt::Url:
        parsed->url = value;
        break;
    case LongOpt::Bearer:
        parsed->auth = QStringLiteral("bearer");
        parsed->token = value;
        break;
    case LongOpt::Referer:
        addHeader(parsed, QStringLiteral("Referer: ") + value);
        break;
    case LongOpt::Cookie:
        if (value.contains(QLatin1Char('=')))
            addHeader(parsed, QStringLiteral("Cookie: ") + value);
        break;
    case LongOpt::Get:
    case LongOpt::Head:
    case LongOpt::Flag:
    case LongOpt::IgnoredValue:
    case LongOpt::Unknown:
        break;
    }
}

void applyShort(Parsed *parsed, ShortOpt kind, const QString &value) {
    switch (kind) {
    case ShortOpt::Request:
        setMethod(parsed, value);
        break;
    case ShortOpt::Header:
        addHeader(parsed, value);
        break;
    case ShortOpt::Data:
        addData(parsed, value);
        break;
    case ShortOpt::User:
        setUser(parsed, value);
        break;
    case ShortOpt::Agent:
        setUserAgent(parsed, value);
        break;
    case ShortOpt::Referer:
        addHeader(parsed, QStringLiteral("Referer: ") + value);
        break;
    case ShortOpt::Cookie:
        if (value.contains(QLatin1Char('=')))
            addHeader(parsed, QStringLiteral("Cookie: ") + value);
        break;
    case ShortOpt::Get:
    case ShortOpt::Head:
    case ShortOpt::Flag:
    case ShortOpt::IgnoredValue:
    case ShortOpt::Unknown:
        break;
    }
}

bool needsShellAnsi(const QString &text) {
    for (const QChar c : text) {
        if (c.unicode() < 0x20)
            return true;
    }
    return false;
}

// Single quotes, with an embedded quote closed and reopened, so the line can
// be pasted into a shell. A newline cannot live inside that form and stay one
// line, so those arguments use bash $'...'.
QString shellQuote(const QString &text) {
    if (!needsShellAnsi(text)) {
        QString quoted = text;
        quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QLatin1Char('\'') + quoted + QLatin1Char('\'');
    }
    QString body;
    for (const QChar c : text) {
        switch (c.unicode()) {
        case '\\':
            body += QStringLiteral("\\\\");
            break;
        case '\'':
            body += QStringLiteral("\\'");
            break;
        case '\n':
            body += QStringLiteral("\\n");
            break;
        case '\r':
            body += QStringLiteral("\\r");
            break;
        case '\t':
            body += QStringLiteral("\\t");
            break;
        default:
            if (c.unicode() < 0x20)
                body += QStringLiteral("\\x%1").arg(int(c.unicode()), 2, 16, QLatin1Char('0'));
            else
                body += c;
            break;
        }
    }
    return QStringLiteral("$'") + body + QLatin1Char('\'');
}

QString quoteCode(const QString &text) {
    QString out;
    out += QLatin1Char('"');
    for (const QChar c : text) {
        switch (c.unicode()) {
        case '\\':
            out += QStringLiteral("\\\\");
            break;
        case '"':
            out += QStringLiteral("\\\"");
            break;
        case '\n':
            out += QStringLiteral("\\n");
            break;
        case '\r':
            out += QStringLiteral("\\r");
            break;
        case '\t':
            out += QStringLiteral("\\t");
            break;
        default:
            if (c.unicode() < 0x20)
                out += QStringLiteral("\\u%1").arg(int(c.unicode()), 4, 16, QLatin1Char('0'));
            else
                out += c;
            break;
        }
    }
    out += QLatin1Char('"');
    return out;
}

struct ExportHeader {
    QString key;
    QString value;
};

// Disabled rows are left out. An Authorization row is left out when auth is
// set, because bearer or basic replaces it the same way a send does.
QVector<ExportHeader> exportHeaders(const Request &request, bool bearer, bool basic) {
    QVector<ExportHeader> headers;
    bool hasContentType = false;
    for (const Pair &pair : request.headers) {
        if (!pair.included || pair.key.trimmed().isEmpty())
            continue;
        const QString key = pair.key.trimmed();
        if (key.compare(QLatin1String("Authorization"), Qt::CaseInsensitive) == 0 && request.auth != QLatin1String("none"))
            continue;
        if (key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0)
            hasContentType = true;
        headers.append({key, pair.value});
    }
    if (!request.body.isEmpty() && !request.contentType.isEmpty() && !hasContentType)
        headers.append({QStringLiteral("Content-Type"), request.contentType});
    if (bearer && request.auth == QLatin1String("bearer") && !request.token.isEmpty())
        headers.append({QStringLiteral("Authorization"), QStringLiteral("Bearer ") + request.token});
    if (basic && request.auth == QLatin1String("basic")) {
        const QByteArray encoded = (request.username + QLatin1Char(':') + request.password).toUtf8().toBase64();
        headers.append({QStringLiteral("Authorization"), QStringLiteral("Basic ") + QString::fromLatin1(encoded)});
    }
    return headers;
}

QString methodOf(const Request &request) {
    return request.method.isEmpty() ? QStringLiteral("GET") : request.method;
}

} // namespace

CurlImport importCurl(const QString &command) {
    const Tokens tokens = tokenize(command);
    if (!tokens.error.isEmpty())
        return failed(tokens.error);
    if (tokens.args.isEmpty() || !programIsCurl(tokens.args.first()))
        return failed(QStringLiteral("Not a curl command"));

    Parsed parsed;
    QString error;
    const QStringList &args = tokens.args;
    for (qsizetype i = 1; i < args.size() && error.isEmpty(); ++i) {
        const QString arg = args.at(i);
        if (arg == QLatin1String("--")) {
            for (++i; i < args.size(); ++i)
                parsed.url = args.at(i);
            break;
        }
        if (arg.startsWith(QLatin1String("--"))) {
            const QString body = arg.mid(2);
            const int eq = body.indexOf(QLatin1Char('='));
            const bool hasAttached = eq >= 0;
            const QString name = hasAttached ? body.left(eq) : body;
            const QString attached = hasAttached ? body.mid(eq + 1) : QString();
            if (name == QLatin1String("json")) {
                // --json is --data with the two JSON headers.
                QString value;
                if (!takeValue(args, &i, hasAttached, attached, QStringLiteral("--json"), &value, &error))
                    break;
                addData(&parsed, value);
                addHeader(&parsed, QStringLiteral("Content-Type: application/json"));
                addHeader(&parsed, QStringLiteral("Accept: application/json"));
                continue;
            }
            const LongOpt kind = classifyLong(name);
            // curl has hundreds of options, and most say how to connect
            // rather than what to send. One this does not know is passed
            // over, so a command copied from a browser or a README imports.
            if (kind == LongOpt::Unknown)
                continue;
            if (kind == LongOpt::Flag || kind == LongOpt::Get || kind == LongOpt::Head) {
                if (hasAttached) {
                    error = QStringLiteral("Option --%1 does not take a value").arg(name);
                    break;
                }
                if (kind == LongOpt::Get)
                    parsed.get = true;
                else if (kind == LongOpt::Head)
                    setMethod(&parsed, QStringLiteral("HEAD"));
                continue;
            }
            QString value;
            if (!takeValue(args, &i, hasAttached, attached, QStringLiteral("--") + name, &value, &error))
                break;
            if (kind == LongOpt::IgnoredValue)
                continue;
            applyNamed(&parsed, kind, value);
            continue;
        }
        if (arg.startsWith(QLatin1Char('-')) && arg.size() > 1) {
            for (int j = 1; j < arg.size(); ++j) {
                const QChar letter = arg.at(j);
                const ShortOpt kind = classifyShort(letter);
                if (kind == ShortOpt::Unknown)
                    continue;
                if (kind == ShortOpt::Flag) {
                    continue;
                }
                if (kind == ShortOpt::Get) {
                    parsed.get = true;
                    continue;
                }
                if (kind == ShortOpt::Head) {
                    setMethod(&parsed, QStringLiteral("HEAD"));
                    continue;
                }
                const bool attached = j + 1 < arg.size();
                QString value = attached ? arg.mid(j + 1) : QString();
                if (!attached && !takeValue(args, &i, false, {}, QStringLiteral("-") + letter, &value, &error))
                    break;
                if (kind != ShortOpt::IgnoredValue)
                    applyShort(&parsed, kind, value);
                break;
            }
            continue;
        }
        // The last URL wins: curl would fetch every one, and a request has one.
        parsed.url = arg;
    }
    if (!error.isEmpty())
        return failed(error);

    CurlImport result;
    result.request = finishRequest(parsed);
    return result;
}

QString exportCurl(const Request &request) {
    QStringList parts;
    parts << QStringLiteral("curl");
    parts << QStringLiteral("-X") << shellQuote(methodOf(request));
    parts << shellQuote(urlWithQuery(request));
    if (request.auth == QLatin1String("basic"))
        parts << QStringLiteral("-u") << shellQuote(request.username + QLatin1Char(':') + request.password);
    // Bearer has no short curl flag that round-trips through -u, so it is a
    // header. Basic stays -u, which is what import reads as basic auth.
    for (const ExportHeader &header : exportHeaders(request, true, false))
        parts << QStringLiteral("-H") << shellQuote(header.key + QStringLiteral(": ") + header.value);
    if (!request.body.isEmpty())
        parts << QStringLiteral("--data-raw") << shellQuote(request.body);
    return parts.join(QLatin1Char(' '));
}

QString exportPython(const Request &request) {
    // data= sends the body unchanged. json= would parse and re-encode it.
    const QVector<ExportHeader> headers = exportHeaders(request, true, false);
    QStringList lines;
    lines << QStringLiteral("import requests");
    lines << QString();
    lines << QStringLiteral("response = requests.request(");
    lines << QStringLiteral("    ") + quoteCode(methodOf(request)) + QLatin1Char(',');
    lines << QStringLiteral("    ") + quoteCode(urlWithQuery(request)) + QLatin1Char(',');
    if (!headers.isEmpty()) {
        lines << QStringLiteral("    headers={");
        for (const ExportHeader &header : headers)
            lines << QStringLiteral("        ") + quoteCode(header.key) + QStringLiteral(": ") + quoteCode(header.value)
                    + QLatin1Char(',');
        lines << QStringLiteral("    },");
    }
    if (request.auth == QLatin1String("basic"))
        lines << QStringLiteral("    auth=(") + quoteCode(request.username) + QStringLiteral(", ")
                + quoteCode(request.password) + QStringLiteral("),");
    if (!request.body.isEmpty()) {
        // requests encodes a str body as Latin-1 and fails on anything else,
        // so a body with other characters is handed over as UTF-8 bytes.
        bool ascii = true;
        for (const QChar ch : request.body)
            ascii = ascii && ch.unicode() < 0x80;
        lines << QStringLiteral("    data=") + quoteCode(request.body)
                     + (ascii ? QString() : QStringLiteral(".encode(\"utf-8\")")) + QLatin1Char(',');
    }
    lines << QStringLiteral(")");
    return lines.join(QLatin1Char('\n'));
}

QString exportJavaScript(const Request &request) {
    const QVector<ExportHeader> headers = exportHeaders(request, true, true);
    QStringList lines;
    lines << QStringLiteral("fetch(") + quoteCode(urlWithQuery(request)) + QStringLiteral(", {");
    lines << QStringLiteral("    method: ") + quoteCode(methodOf(request)) + QLatin1Char(',');
    if (!headers.isEmpty()) {
        lines << QStringLiteral("    headers: {");
        for (const ExportHeader &header : headers)
            lines << QStringLiteral("        ") + quoteCode(header.key) + QStringLiteral(": ") + quoteCode(header.value)
                    + QLatin1Char(',');
        lines << QStringLiteral("    },");
    }
    if (!request.body.isEmpty())
        lines << QStringLiteral("    body: ") + quoteCode(request.body) + QLatin1Char(',');
    lines << QStringLiteral("});");
    return lines.join(QLatin1Char('\n'));
}
