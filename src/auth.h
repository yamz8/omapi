#pragma once

#include "backend.h"

#include <QByteArray>
#include <QString>

// Where an API key is attached. Header names compare case-insensitively;
// query names do not, because only header names are case-insensitive on the
// wire.
enum class ApiKeyIn { Header, Query };

// Adds the key, or replaces every row of that name. Other headers stay, and
// so does the bearer or basic choice: an API key is another row, not a
// replacement for that.
Request applyApiKey(Request request, const QString &name, const QString &value, ApiKeyIn where);

// The token-endpoint request for the client-credentials grant. An empty
// tokenUrl is copied through; the caller decides whether that is an error.
struct TokenRequest {
    QString url;
    QByteArray body;
    QString contentType;
    QString authorization;
};

TokenRequest oauthClientCredentials(const QString &tokenUrl, const QString &clientId, const QString &clientSecret,
                                    const QString &scope);

// access_token, token_type, and expires_in from a token response. A body
// without an access_token sets error, including an OAuth error object.
struct TokenResult {
    QString accessToken;
    QString tokenType;
    int expiresIn = 0;
    QString error;
};

TokenResult parseOAuthToken(const QByteArray &json);
