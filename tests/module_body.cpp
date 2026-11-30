#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>

#include "auth.h"
#include "body.h"

class ModuleBody : public QObject {
    Q_OBJECT

private slots:
    void urlEncodedEncodesASpaceAndSkipsADisabledPair();
    void multipartBodyContainsTheBoundary();
    void graphqlBodyIsAVariablesObject();
    void graphqlInvalidVariablesSetAnError();
    void apiKeyReplacesAHeader();
    void apiKeyAddsAQueryParam();
    void oauthBodyContainsTheClientCredentialsGrant();
    void parseOAuthTokenReadsASuccessfulResponse();
    void parseOAuthTokenReadsAnErrorObject();
    void bodyModeLabelFallsBackToRaw();
};

void ModuleBody::urlEncodedEncodesASpaceAndSkipsADisabledPair() {
    const QVector<Pair> fields{
        {QStringLiteral("q"), QStringLiteral("a b"), true},
        {QStringLiteral("off"), QStringLiteral("hidden"), false},
        {QStringLiteral(""), QStringLiteral("nameless"), true},
        {QStringLiteral("plus"), QStringLiteral("c+d"), true},
    };
    QCOMPARE(encodeUrlEncoded(fields), QByteArray("q=a%20b&plus=c%2Bd"));
}

void ModuleBody::multipartBodyContainsTheBoundary() {
    const QString boundary = QStringLiteral("omapiBoundary");
    const QVector<Pair> fields{
        {QStringLiteral("title"), QStringLiteral("Ada Lovelace"), true},
        {QStringLiteral("off"), QStringLiteral("hidden"), false},
        {QStringLiteral(""), QStringLiteral("nameless"), true},
    };
    const Multipart part = encodeMultipart(fields, boundary);
    const QByteArray marker = boundary.toUtf8();
    QVERIFY2(part.body.contains(marker), part.body.constData());
    QVERIFY(part.body.contains("--" + marker + "\r\n"));
    QVERIFY(part.body.endsWith("--" + marker + "--\r\n"));
    QCOMPARE(part.contentType, QByteArray("multipart/form-data; boundary=") + marker);
    QVERIFY(part.body.contains("name=\"title\""));
    QVERIFY(part.body.contains("Ada Lovelace"));
    QVERIFY(!part.body.contains("hidden"));
    QVERIFY(!part.body.contains("nameless"));
}

void ModuleBody::graphqlBodyIsAVariablesObject() {
    const QString query = QStringLiteral("query { hero(name: \"Ada\") }");
    const GraphqlBody result = encodeGraphql(query, QStringLiteral("{\"id\":7}"));
    QVERIFY(result.error.isEmpty());
    QCOMPARE(result.contentType, QStringLiteral("application/json"));
    const QJsonObject object = QJsonDocument::fromJson(result.body.toUtf8()).object();
    QCOMPARE(object.value(QStringLiteral("query")).toString(), query);
    QCOMPARE(object.value(QStringLiteral("variables")).toObject().value(QStringLiteral("id")).toInt(), 7);
    QCOMPARE(object.size(), 2);

    const GraphqlBody omitted = encodeGraphql(QStringLiteral("{ ping }"), {});
    QVERIFY(omitted.error.isEmpty());
    const QJsonObject emptyVars =
        QJsonDocument::fromJson(omitted.body.toUtf8()).object().value(QStringLiteral("variables")).toObject();
    QVERIFY(emptyVars.isEmpty());
}

void ModuleBody::graphqlInvalidVariablesSetAnError() {
    const GraphqlBody broken = encodeGraphql(QStringLiteral("{ ping }"), QStringLiteral("{"));
    QCOMPARE(broken.error, QStringLiteral("variables are not valid JSON"));
    QVERIFY(broken.body.isEmpty());

    const GraphqlBody array = encodeGraphql(QStringLiteral("{ ping }"), QStringLiteral("[1]"));
    QCOMPARE(array.error, QStringLiteral("variables must be a JSON object"));
    QVERIFY(array.body.isEmpty());
}

void ModuleBody::apiKeyReplacesAHeader() {
    Request request;
    request.id = QStringLiteral("req-1");
    request.auth = QStringLiteral("bearer");
    request.token = QStringLiteral("tok");
    request.url = QStringLiteral("https://example.test/items");
    // HTTP header names are case-insensitive, so this must replace the
    // existing row rather than add a second key.
    request.headers = {
        {QStringLiteral("Accept"), QStringLiteral("application/json"), true},
        {QStringLiteral("x-api-key"), QStringLiteral("old"), false},
    };
    request.params = {{QStringLiteral("page"), QStringLiteral("1"), true}};

    const Request updated = applyApiKey(request, QStringLiteral("X-Api-Key"), QStringLiteral("secret"), ApiKeyIn::Header);
    QCOMPARE(updated.headers.size(), 2);
    QCOMPARE(updated.headers.at(0).key, QStringLiteral("Accept"));
    QCOMPARE(updated.headers.at(0).value, QStringLiteral("application/json"));
    QCOMPARE(updated.headers.at(1).key, QStringLiteral("X-Api-Key"));
    QCOMPARE(updated.headers.at(1).value, QStringLiteral("secret"));
    QVERIFY(updated.headers.at(1).included);
    QCOMPARE(updated.params, request.params);
    QCOMPARE(updated.id, request.id);
    QCOMPARE(updated.auth, request.auth);
    QCOMPARE(updated.token, request.token);
    QCOMPARE(updated.url, request.url);
}

void ModuleBody::apiKeyAddsAQueryParam() {
    Request request;
    request.headers = {{QStringLiteral("Accept"), QStringLiteral("application/json"), true}};
    request.params = {{QStringLiteral("page"), QStringLiteral("1"), true}};

    const Request added = applyApiKey(request, QStringLiteral("api_key"), QStringLiteral("secret"), ApiKeyIn::Query);
    QCOMPARE(added.headers, request.headers);
    QCOMPARE(added.params.size(), 2);
    QCOMPARE(added.params.at(0).key, QStringLiteral("page"));
    QCOMPARE(added.params.at(0).value, QStringLiteral("1"));
    QCOMPARE(added.params.at(1).key, QStringLiteral("api_key"));
    QCOMPARE(added.params.at(1).value, QStringLiteral("secret"));
    QVERIFY(added.params.at(1).included);

    const Request replaced = applyApiKey(added, QStringLiteral("api_key"), QStringLiteral("next"), ApiKeyIn::Query);
    QCOMPARE(replaced.params.size(), 2);
    QCOMPARE(replaced.params.at(1).value, QStringLiteral("next"));
    QCOMPARE(replaced.headers, request.headers);

    // Query names are case-sensitive, unlike header names.
    const Request distinct = applyApiKey(replaced, QStringLiteral("API_KEY"), QStringLiteral("other"), ApiKeyIn::Query);
    QCOMPARE(distinct.params.size(), 3);
    QCOMPARE(distinct.headers, request.headers);
}

void ModuleBody::oauthBodyContainsTheClientCredentialsGrant() {
    const TokenRequest token = oauthClientCredentials(QStringLiteral("https://auth.example/token"), QStringLiteral("id"),
                                                      QStringLiteral("sec:ret"), QStringLiteral("read write"));
    QVERIFY2(token.body.contains("grant_type=client_credentials"), token.body.constData());
    QVERIFY(token.body.contains("scope=read%20write"));
    QCOMPARE(token.contentType, QStringLiteral("application/x-www-form-urlencoded"));
    QCOMPARE(token.url, QStringLiteral("https://auth.example/token"));
    QCOMPARE(token.authorization, QStringLiteral("Basic aWQ6c2VjOnJldA=="));

    const TokenRequest open = oauthClientCredentials({}, QStringLiteral("id"), QStringLiteral("secret"), {});
    QCOMPARE(open.url, QString());
    QCOMPARE(open.body, QByteArray("grant_type=client_credentials"));
    QVERIFY(!open.body.contains("scope"));
    QCOMPARE(open.authorization, QStringLiteral("Basic aWQ6c2VjcmV0"));
}

void ModuleBody::parseOAuthTokenReadsASuccessfulResponse() {
    const TokenResult result = parseOAuthToken(
        "{\"access_token\":\"tok\",\"token_type\":\"Bearer\",\"expires_in\":3600}");
    QCOMPARE(result.accessToken, QStringLiteral("tok"));
    QCOMPARE(result.tokenType, QStringLiteral("Bearer"));
    QCOMPARE(result.expiresIn, 3600);
    QVERIFY(result.error.isEmpty());
}

void ModuleBody::parseOAuthTokenReadsAnErrorObject() {
    const TokenResult result = parseOAuthToken("{\"error\":\"invalid_client\",\"error_description\":\"bad secret\"}");
    QVERIFY(result.accessToken.isEmpty());
    QCOMPARE(result.tokenType, QString());
    QCOMPARE(result.expiresIn, 0);
    QCOMPARE(result.error, QStringLiteral("invalid_client: bad secret"));

    const TokenResult missing = parseOAuthToken("{}");
    QCOMPARE(missing.error, QStringLiteral("missing access_token"));
    QVERIFY(missing.accessToken.isEmpty());

    const TokenResult junk = parseOAuthToken("not-json");
    QCOMPARE(junk.error, QStringLiteral("response is not valid JSON"));
}

void ModuleBody::bodyModeLabelFallsBackToRaw() {
    QCOMPARE(bodyModeLabel(QStringLiteral("raw")), QStringLiteral("raw"));
    QCOMPARE(bodyModeLabel(QStringLiteral("json")), QStringLiteral("json"));
    QCOMPARE(bodyModeLabel(QStringLiteral("text")), QStringLiteral("text"));
    QCOMPARE(bodyModeLabel(QStringLiteral("xml")), QStringLiteral("xml"));
    QCOMPARE(bodyModeLabel(QStringLiteral("form")), QStringLiteral("form"));
    QCOMPARE(bodyModeLabel(QStringLiteral("multipart")), QStringLiteral("multipart"));
    QCOMPARE(bodyModeLabel(QStringLiteral("graphql")), QStringLiteral("graphql"));
    QCOMPARE(bodyModeLabel(QStringLiteral("JSON")), QStringLiteral("raw"));
    QCOMPARE(bodyModeLabel(QStringLiteral("binary")), QStringLiteral("raw"));
    QCOMPARE(bodyModeLabel({}), QStringLiteral("raw"));
}

QTEST_MAIN(ModuleBody)
#include "module_body.moc"
